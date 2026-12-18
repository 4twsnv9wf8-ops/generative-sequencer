// Ableton Link in the app (docs/APPLE.md, "Ableton Link"): a beat shared with other apps. The render thread asks a
// `BeatLeader` before each pass whether a shared beat leads the engine (gs_host_process_follow) and where it is.
// `LinkFollower` is that leader for a Link session: it is written against `LinkSession`, which the app gives over
// LinkKit's C API (ABLLink.h) and the tests over a simulated session. Nothing here is used unless the app sets a leader.
// From Soniforma (e0d65bf).

import Foundation
import GenSeqCore

/// The render thread's question, every pass: does a shared beat lead, and where is it? `musicBeat` is the music's beat
/// now (gs_host_beat_at), NaN while stopped.
public protocol BeatLeader: AnyObject {
    func lead(nowNs: UInt64, presentationNs: UInt64, lookaheadNs: UInt64, musicBeat: Double, into f: inout gs_follow) -> Bool
}

/// A leader that also has the transport while it leads: the interface's Play, Stop and tempo go to it instead of the
/// engine (Sequencer routes them).
public protocol SharedTransport: BeatLeader {
    /// Whether it leads now (Link enabled by the musician). Interface thread.
    var leads: Bool { get }
    /// Whether other apps are in the session while it leads. Interface thread.
    var withOthers: Bool { get }
    func requestPlay()
    func requestStop()
    func requestTempo(_ bpm: Double)
    /// The app's own tempo, set while it does not lead: what a session of its own starts at.
    func ownTempo(_ bpm: Double)
    /// The session's tempo as last seen (for display), 0 before any.
    var sessionTempo: Double { get }
}

/// What a Link session offers, on a session state captured on the render thread (ABLLink.h's audio-thread pair). Times
/// are host nanoseconds at the output; the app's implementation converts them to host ticks. Every call is real-time
/// safe.
public protocol LinkSession: AnyObject {
    associatedtype State
    func capture() -> State
    func commit(_ s: State)
    func tempo(_ s: State) -> Double
    func setTempo(_ s: State, _ bpm: Double, atNs: UInt64)
    func beat(_ s: State, atNs: UInt64, quantum: Double) -> Double
    /// Alone: the beat is at that time from now on. With others: at the next time after it with the beat's phase.
    func requestBeat(_ s: State, _ beat: Double, atNs: UInt64, quantum: Double)
    func isPlaying(_ s: State) -> Bool
    func setPlaying(_ s: State, _ playing: Bool, atNs: UInt64)
    func setPlayingAndRequestBeat(_ s: State, _ beat: Double, atNs: UInt64, quantum: Double)
    /// The beat at the time the session's transport started (a start from another app, with Start Stop Sync).
    func requestBeatAtStartPlaying(_ s: State, _ beat: Double, quantum: Double)
}

/// Follows a Link session (§7, Stage 7). The music's beat 0 is where its Play put it: alone at once, with others on the
/// next bar line of four (the quantum). Above 400 bpm two of the session's beats are one of the music's (four above
/// 800), so it stays in time. Enabling it adopts nothing when alone: the session takes the music's tempo and beat.
public final class LinkFollower<S: LinkSession>: SharedTransport, @unchecked Sendable {
    public let session: S
    public let quantum: Double

    public init(session: S, quantum: Double = 4, ownTempo: Double = 120) {
        self.session = session
        self.quantum = quantum
        flags.initialize(repeating: 0, count: 3)
        doubles.initialize(repeating: 0, count: 3)
        store(ownTempo, 1)
    }
    deinit { flags.deallocate(); doubles.deallocate() }

    // MARK: Interface thread

    /// The musician's switch (LinkKit's enabled state), set by the app when it changes.
    public var enabled: Bool {
        get { OSAtomicAdd32(0, flags) != 0 }
        set { OSAtomicCompareAndSwap32Barrier(flags.pointee, newValue ? 1 : 0, flags) }
    }
    /// Whether other apps are in the session (LinkKit's connected state), set by the app when it changes.
    public var connected: Bool {
        get { OSAtomicAdd32(0, flags + 1) != 0 }
        set { OSAtomicCompareAndSwap32Barrier(flags[1], newValue ? 1 : 0, flags + 1) }
    }
    public var leads: Bool { enabled }
    public var withOthers: Bool { enabled && connected }
    public func requestPlay() { OSAtomicCompareAndSwap32Barrier(flags[2], 1, flags + 2) }
    public func requestStop() { OSAtomicCompareAndSwap32Barrier(flags[2], 2, flags + 2) }
    public func requestTempo(_ bpm: Double) { if bpm >= 20 && bpm <= 999 { store(bpm, 0) } }
    public func ownTempo(_ bpm: Double) { if bpm >= 10 && bpm <= 400 { store(bpm, 1) } }
    public var sessionTempo: Double { load(2) }

    // three requests and values between the threads: [enabled, connected, play request]; [tempo request, own tempo,
    // session tempo]
    private let flags = UnsafeMutablePointer<Int32>.allocate(capacity: 3)
    private let doubles = UnsafeMutablePointer<Int64>.allocate(capacity: 3)
    private func store(_ x: Double, _ i: Int) {
        let p = doubles + i
        var old = p.pointee
        while !OSAtomicCompareAndSwap64Barrier(old, Int64(bitPattern: x.bitPattern), p) { old = p.pointee }
    }
    private func load(_ i: Int) -> Double { Double(bitPattern: UInt64(bitPattern: OSAtomicAdd64(0, doubles + i))) }
    private func takeTempo() -> Double? {
        let p = doubles
        let v = OSAtomicAdd64(0, p)
        guard v != 0, OSAtomicCompareAndSwap64Barrier(v, 0, p) else { return nil }
        return Double(bitPattern: UInt64(bitPattern: v))
    }
    private func takeRequest() -> Int32 {
        let p = flags + 2
        let v = OSAtomicAdd32(0, p)
        guard v != 0, OSAtomicCompareAndSwap32Barrier(v, 0, p) else { return 0 }
        return v
    }

    // MARK: Render thread

    private var wasLeading = false, lastPlaying = false, ownStart = false, musicPlaying = false
    /// Session beats to one of the music's, and where that ratio last changed: the music's beat is
    /// (session beat − l0) / factor + m0.
    private var factor = 1.0, l0 = 0.0, m0 = 0.0

    @inline(__always) private static func factor(for bpm: Double) -> Double {
        var f = 1.0
        while bpm / f > 400 { f *= 2 }
        return f
    }

    public func lead(nowNs: UInt64, presentationNs: UInt64, lookaheadNs: UInt64, musicBeat: Double, into f: inout gs_follow) -> Bool {
        guard enabled else { wasLeading = false; return false }
        let heard = nowNs &+ presentationNs                  // Link's times are at the output: the music at now is heard then
        let s = session.capture()
        var dirty = false
        if !wasLeading {                                     // Link has just been enabled (or the app has started with it)
            wasLeading = true
            factor = 1; l0 = 0; m0 = 0
            if !connected { session.setTempo(s, load(1), atNs: heard) }   // a session of its own: the music's tempo (TEMPO-5)
            if musicBeat.isFinite {
                // playing: the session's beat becomes the music's (alone, at once: BEATTIME-1; with others, at the next
                // time its phase matches theirs, which the engine meets as one jump)
                session.setPlayingAndRequestBeat(s, musicBeat, atNs: heard, quantum: quantum)
                ownStart = true
            }
            // the music's transport is its own: a session already playing does not start it, nor is it stopped
            // (STARTSTOPSTATE-2); only what changes from now on is followed
            musicPlaying = musicBeat.isFinite
            lastPlaying = session.isPlaying(s)
            dirty = true
        }
        switch takeRequest() {
        case 1:                                              // Play: beat 0 a lookahead from now, or the next bar line
            factor = Self.factor(for: session.tempo(s)); l0 = 0; m0 = 0
            session.setPlayingAndRequestBeat(s, 0, atNs: heard &+ lookaheadNs, quantum: quantum * factor)
            ownStart = true; musicPlaying = true; dirty = true
        case 2:
            session.setPlaying(s, false, atNs: heard); musicPlaying = false; dirty = true
        default: break
        }
        if let t = takeTempo() { session.setTempo(s, t, atNs: heard); dirty = true }
        let playing = session.isPlaying(s)
        if playing && !lastPlaying && !ownStart {            // another app started the session (Start Stop Sync)
            factor = Self.factor(for: session.tempo(s)); l0 = 0; m0 = 0
            session.requestBeatAtStartPlaying(s, 0, quantum: quantum * factor)
            musicPlaying = true; dirty = true
        }
        if !playing && lastPlaying { musicPlaying = false }  // the session stopped (another app, with Start Stop Sync)
        if playing { ownStart = false }
        lastPlaying = playing
        if dirty { session.commit(s) }

        let bpm = session.tempo(s)
        let nf = Self.factor(for: bpm)
        if nf != factor {
            // past 400 (or back): the music's beats go on from about where they are, each on one of the session's
            // (every other one, or every fourth), so it stays in time (TEMPO-4); it moves by at most a quarter of its
            // beat, once
            let was = (session.beat(s, atNs: heard, quantum: quantum * factor) - l0) / factor + m0
            let now = session.beat(s, atNs: heard, quantum: quantum * nf)
            l0 = -(was * nf - now).rounded(); m0 = 0; factor = nf
        }
        f.ns = nowNs
        f.beat = (session.beat(s, atNs: heard, quantum: quantum * factor) - l0) / factor + m0
        f.bpm = bpm / factor
        f.playing = musicPlaying ? 1 : 0
        store(bpm, 2)
        return true
    }
}
