import XCTest
import GenSeqCore
@testable import GenSeqKit

/// Ableton Link (docs/APPLE.md; from Soniforma e0d65bf): the engine led by a Link session through `LinkFollower`, run offline tick by
/// tick against a simulated session that behaves as Link documents it (requestBeatAtTime alone and with others,
/// start/stop, tempo). The cases follow Ableton's test plan where it applies (TEMPO, BEATTIME, STARTSTOPSTATE).
final class AbletonLinkTests: XCTestCase {

    /// A Link session as one peer sees it: a timeline (beat = b0 + (t − t0)·bpm/60) and a transport. `peers` stands
    /// for other apps in the session; `live` is the session's state, changed by commits and by those other apps.
    final class FakeLink: LinkSession {
        final class State { var t0: UInt64 = 0, b0 = 0.0, bpm = 120.0, playing = false, startNs: UInt64 = 0 }
        var live = State()
        var peers = false
        func capture() -> State {
            let s = State(); s.t0 = live.t0; s.b0 = live.b0; s.bpm = live.bpm; s.playing = live.playing; s.startNs = live.startNs
            return s
        }
        func commit(_ s: State) { live = s }
        func tempo(_ s: State) -> Double { s.bpm }
        func setTempo(_ s: State, _ bpm: Double, atNs: UInt64) { s.b0 = beat(s, atNs: atNs, quantum: 4); s.t0 = atNs; s.bpm = bpm }
        func beat(_ s: State, atNs: UInt64, quantum: Double) -> Double {
            s.b0 + Double(Int64(bitPattern: atNs &- s.t0)) * s.bpm / 60e9
        }
        func requestBeat(_ s: State, _ b: Double, atNs: UInt64, quantum: Double) {
            if !peers { s.b0 = b; s.t0 = atNs; return }
            // with others: the next time from atNs at which the session's phase is the beat's
            let now = beat(s, atNs: atNs, quantum: quantum)
            var wait = (b - now).truncatingRemainder(dividingBy: quantum)
            if wait < 0 { wait += quantum }
            let at = atNs &+ UInt64(wait * 60e9 / s.bpm)
            s.b0 = b; s.t0 = at
        }
        func isPlaying(_ s: State) -> Bool { s.playing }
        func setPlaying(_ s: State, _ p: Bool, atNs: UInt64) { s.playing = p; s.startNs = atNs }
        func setPlayingAndRequestBeat(_ s: State, _ b: Double, atNs: UInt64, quantum: Double) {
            setPlaying(s, true, atNs: atNs); requestBeat(s, b, atNs: atNs, quantum: quantum)
        }
        func requestBeatAtStartPlaying(_ s: State, _ b: Double, quantum: Double) {
            if s.playing { requestBeat(s, b, atNs: s.startNs, quantum: quantum) }
        }
        // another app in the session
        func peerSetsTempo(_ bpm: Double, atNs: UInt64) { setTempo(live, bpm, atNs: atNs) }
        func peerStarts(atNs: UInt64) { live.playing = true; live.startNs = atNs }
        func peerStops(atNs: UInt64) { live.playing = false; live.startNs = atNs }
    }

    final class Box { var ons: [UInt64] = []; var offs: [UInt64] = [] }
    /// a quarter note on every beat
    static let scene = """
    { "seed": 3, "tempo": 120, "voices": [
        { "id": "a", "engine": "euclidean", "channel": 1, "step": "1/4", "register": "C4", "euclid": { "steps": 4, "pulses": 4 } } ] }
    """
    static let ms: UInt64 = 1_000_000
    let lookahead: UInt64 = 30 * ms

    var host: OpaquePointer!
    var link: FakeLink!
    var follower: LinkFollower<FakeLink>!
    let box = Box()
    var ns: UInt64 = 1_000 * ms
    var presentation: UInt64 = 0

    override func setUp() {
        host = gs_host_create()
        var err = [CChar](repeating: 0, count: 256)
        XCTAssertEqual(gs_host_load_json(host, Self.scene, &err, Int32(err.count)), 1)
        gs_host_set_lookahead_ms(host, Double(lookahead) / 1e6)
        link = FakeLink()
        follower = LinkFollower(session: link, ownTempo: 120)
    }
    override func tearDown() { gs_host_destroy(host) }

    /// Every 2 ms for `ms` milliseconds, as the render thread does.
    func run(_ duration: UInt64) {
        let sink: gs_sink = { ctx, events, count in
            guard let ctx, let events, count > 0 else { return }
            let b = Unmanaged<Box>.fromOpaque(ctx).takeUnretainedValue()
            for i in 0..<Int(count) where events[i].bytes.0 & 0xF0 == 0x90 || events[i].bytes.0 & 0xF0 == 0x80 {
                if events[i].bytes.0 & 0xF0 == 0x90 && events[i].bytes.2 > 0 { b.ons.append(events[i].host_ns) } else { b.offs.append(events[i].host_ns) }
            }
        }
        let ctx = Unmanaged.passUnretained(box).toOpaque()
        let end = ns + duration
        while ns < end {
            var f = gs_follow()
            if follower.lead(nowNs: ns, presentationNs: presentation, lookaheadNs: lookahead, musicBeat: gs_host_beat_at(host, ns), into: &f) {
                gs_host_process_follow(host, ns, &f, sink, ctx)
            } else {
                gs_host_process_follow(host, ns, nil, sink, ctx)
            }
            ns += 2 * Self.ms
        }
    }
    /// The session's beat at which a note sent for `t` is heard.
    func sessionBeat(_ t: UInt64) -> Double { link.beat(link.live, atNs: t + presentation, quantum: 4) }
    func offBeatMs(_ t: UInt64) -> Double { let b = sessionBeat(t); return abs(b - b.rounded()) * 60e3 / link.live.bpm }
    func ons(after t: UInt64) -> [UInt64] { box.ons.filter { $0 >= t } }

    // MARK: Cases

    /// Alone, Play starts a lookahead from now, as without Link; the notes are on the session's beats, heard (P later).
    func testAlonePlayStartsAtOnceOnTheSessionsBeats() {
        presentation = 40 * Self.ms
        follower.enabled = true
        run(100 * Self.ms)
        let pressed = ns
        follower.requestPlay()
        run(3_000 * Self.ms)
        let n = box.ons
        XCTAssertGreaterThanOrEqual(n.count, 5)
        XCTAssertEqual(Double(n[0]), Double(pressed + lookahead), accuracy: 3e6)   // within a tick of a lookahead
        XCTAssertEqual(sessionBeat(n[0]), 0, accuracy: 1e-4)
        for t in n { XCTAssertLessThan(offBeatMs(t), 0.05) }
    }

    /// With others, Play waits for the session's next bar line (quantized launch), less than a bar.
    func testWithOthersPlayStartsOnTheNextBarLine() {
        link.peers = true
        link.live.t0 = ns; link.live.b0 = 5.3            // the session is 1.3 beats into a bar
        follower.connected = true
        follower.enabled = true
        run(10 * Self.ms)
        let pressed = ns
        follower.requestPlay()
        run(4_000 * Self.ms)
        let n = box.ons
        XCTAssertGreaterThanOrEqual(n.count, 4)
        let phase = sessionBeat(n[0]).truncatingRemainder(dividingBy: 4)
        XCTAssertTrue(phase < 1e-3 || phase > 4 - 1e-3, "phase \(phase)")
        XCTAssertLessThan(Double(n[0] - pressed), 2_000e6)  // a bar at 120 bpm is 2 s
        for t in n { XCTAssertLessThan(offBeatMs(t), 0.05) }
    }

    /// TEMPO-5, BEATTIME-1: enabling Link while playing alone moves neither the tempo nor the beat; the session takes them.
    func testEnablingWhilePlayingAloneChangesNothing() {
        gs_host_set_tempo(host, 100)
        follower.ownTempo(100)
        gs_host_play(host)
        run(2_003 * Self.ms)
        follower.enabled = true
        run(3_000 * Self.ms)
        let n = box.ons
        XCTAssertGreaterThanOrEqual(n.count, 8)
        for i in 1..<n.count { XCTAssertEqual(Double(n[i] - n[i - 1]), 600e6, accuracy: 0.05e6) }
        XCTAssertEqual(link.live.bpm, 100, accuracy: 1e-9)
        XCTAssertEqual(follower.sessionTempo, 100, accuracy: 1e-9)
        for t in ons(after: ns - 2_000 * Self.ms) { XCTAssertLessThan(offBeatMs(t), 0.05) }
    }

    /// TEMPO-1: another app's tempo is followed; the musician's tempo goes to the session.
    func testTempoBothWays() {
        follower.enabled = true
        follower.requestPlay()
        run(2_000 * Self.ms)
        link.peerSetsTempo(90, atNs: ns + 7 * Self.ms)
        run(3_000 * Self.ms)
        XCTAssertEqual(follower.sessionTempo, 90, accuracy: 1e-9)
        for t in ons(after: ns - 2_500 * Self.ms) { XCTAssertLessThan(offBeatMs(t), 0.05) }
        follower.requestTempo(132)
        run(3_000 * Self.ms)
        XCTAssertEqual(link.live.bpm, 132, accuracy: 1e-9)
        var s = gs_snapshot(); gs_host_snapshot(host, &s)
        XCTAssertEqual(s.bpm, 132, accuracy: 1e-9)
        for t in ons(after: ns - 2_500 * Self.ms) { XCTAssertLessThan(offBeatMs(t), 0.05) }
    }

    /// TEMPO-4: past 400 bpm the music counts two of the session's beats as one, and stays on them.
    func testAbove400TheMusicTakesTwoBeatsAsOne() {
        link.peers = true
        follower.connected = true
        follower.enabled = true
        follower.requestPlay()
        run(2_000 * Self.ms)
        link.peerSetsTempo(600, atNs: ns + 3 * Self.ms)
        run(3_000 * Self.ms)
        var s = gs_snapshot(); gs_host_snapshot(host, &s)
        XCTAssertEqual(s.bpm, 300, accuracy: 1e-9)
        XCTAssertEqual(follower.sessionTempo, 600, accuracy: 1e-9)
        let n = ons(after: ns - 2_000 * Self.ms)
        XCTAssertGreaterThanOrEqual(n.count, 8)
        for t in n { XCTAssertLessThan(offBeatMs(t), 0.05) }
        for i in 1..<n.count { XCTAssertEqual(sessionBeat(n[i]) - sessionBeat(n[i - 1]), 2, accuracy: 1e-3) }
        link.peerSetsTempo(120, atNs: ns + 3 * Self.ms)   // and back
        run(3_000 * Self.ms)
        let m = ons(after: ns - 2_000 * Self.ms)
        for i in 1..<m.count { XCTAssertEqual(sessionBeat(m[i]) - sessionBeat(m[i - 1]), 1, accuracy: 1e-3) }
    }

    /// STARTSTOPSTATE-1: another app's start plays the music from its next bar line; its stop stops it.
    func testAnotherAppsStartAndStop() {
        link.peers = true
        link.live.t0 = ns; link.live.b0 = 2.6
        follower.connected = true
        follower.enabled = true
        run(200 * Self.ms)
        XCTAssertTrue(box.ons.isEmpty)
        let started = ns + 5 * Self.ms
        link.peerStarts(atNs: started)
        run(4_000 * Self.ms)
        let n = box.ons
        XCTAssertGreaterThanOrEqual(n.count, 4)
        XCTAssertGreaterThanOrEqual(n[0] + presentation, started)
        let phase = sessionBeat(n[0]).truncatingRemainder(dividingBy: 4)
        XCTAssertTrue(phase < 1e-3 || phase > 4 - 1e-3, "phase \(phase)")
        link.peerStops(atNs: ns)
        run(500 * Self.ms)
        let after = box.ons.count
        run(2_000 * Self.ms)
        XCTAssertEqual(box.ons.count, after)              // stopped
        XCTAssertTrue(gs_host_beat_at(host, ns).isNaN)
    }

    /// STARTSTOPSTATE-2 in part: joining a playing session does not start the music.
    func testJoiningAPlayingSessionDoesNotStartTheMusic() {
        link.peers = true
        follower.connected = true
        follower.enabled = true
        link.peerStarts(atNs: ns)                         // already playing when Numerus comes in? set before the first tick
        run(1_000 * Self.ms)
        // the first tick found the session playing and Numerus stopped: it keeps its own transport stopped
        XCTAssertTrue(box.ons.isEmpty)
    }

    /// TEMPO-5, BEATTIME-1: disabling Link while playing keeps the tempo and the beat.
    func testDisablingWhilePlayingChangesNothing() {
        follower.enabled = true
        follower.requestTempo(108)
        follower.requestPlay()
        run(3_000 * Self.ms)
        follower.enabled = false
        run(3_000 * Self.ms)
        let n = ons(after: ns - 5_000 * Self.ms)
        XCTAssertGreaterThanOrEqual(n.count, 8)
        for i in 1..<n.count { XCTAssertEqual(Double(n[i] - n[i - 1]), 60e9 / 108, accuracy: 0.05e6) }
        var s = gs_snapshot(); gs_host_snapshot(host, &s)
        XCTAssertEqual(s.bpm, 108, accuracy: 1e-9)
    }

    /// AUDIOENGINE-2 (offline): the presentation offset changing while playing keeps the notes on the session's beats,
    /// heard.
    func testThePresentationOffsetChangingKeepsTheNotesOnTheBeat() {
        presentation = 20 * Self.ms
        follower.enabled = true
        follower.requestPlay()
        run(2_000 * Self.ms)
        presentation = 60 * Self.ms                       // headphones to a USB interface, say
        run(3_000 * Self.ms)
        for t in ons(after: ns - 2_500 * Self.ms) { XCTAssertLessThan(offBeatMs(t), 0.05) }
    }
}
