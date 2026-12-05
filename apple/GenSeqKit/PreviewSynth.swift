import AVFoundation
import Foundation
import GenSeqCore

/// The preview sound: a small FM synth inside the app, so the music can be heard without another synth.
///
/// The render thread hands it the same timed messages it sends over MIDI (`push`, lock-free, one producer).
/// The audio thread plays each one at its host time, to the sample, allowing for the output's latency.
///
/// While the engine runs, the app has audio going, and iOS lets a background-audio app keep running only
/// then. So `Sequencer` keeps the engine running while it plays (or follows clock), even with the sound off.
public final class PreviewSynth: @unchecked Sendable {
    private static let ringSize = 4096                  // a power of two
    private static let maxVoices = 32
    private static let maxPending = 2048

    private struct Voice {
        var active = false, held = false
        var channel: UInt8 = 0, note: UInt8 = 0
        var phase = 0.0, modPhase = 0.0, step = 0.0     // in cycles; step per sample
        var amp: Float = 0, env: Float = 0, modEnv: Float = 0, index: Float = 0
        var attack: Float = 0                           // samples into the attack, until it ends
        var panL: Float = 0, panR: Float = 0
        var age: Int64 = 0
    }
    private final class Shared: @unchecked Sendable {                         // what the audio thread works on: allocated once
        let ring = UnsafeMutablePointer<gs_midi>.allocate(capacity: PreviewSynth.ringSize)
        let head = UnsafeMutablePointer<Int64>.allocate(capacity: 1)       // the render thread writes
        let tail = UnsafeMutablePointer<Int64>.allocate(capacity: 1)       // the audio thread writes
        let sounding = UnsafeMutablePointer<Int32>.allocate(capacity: 1)
        let pending = UnsafeMutablePointer<gs_midi>.allocate(capacity: PreviewSynth.maxPending)
        var pendingCount = 0
        let voices = UnsafeMutablePointer<Voice>.allocate(capacity: PreviewSynth.maxVoices)
        var ages: Int64 = 0
        var latencyNs: UInt64 = 0
        /// How far behind its MIDI the preview is heard: the messages come only the lookahead ahead of their
        /// time, less than the output's latency and buffer, so the sound waits, by the same amount for every note.
        /// It starts from the buffer's length and grows (to 100 ms at most) whenever a note would be late.
        var delayNs: UInt64 = 0
        var sampleRate = 48000.0
        // for the self-test
        let notesPlayed = UnsafeMutablePointer<Int64>.allocate(capacity: 1)
        let peak = UnsafeMutablePointer<Float>.allocate(capacity: 1)
        let late = UnsafeMutablePointer<Int64>.allocate(capacity: 1)       // played more than 1 ms after their time
        let lead = UnsafeMutablePointer<Int64>.allocate(capacity: 1)       // the least time ahead a message came, in µs
        init() {
            head.initialize(to: 0); tail.initialize(to: 0); sounding.initialize(to: 0)
            voices.initialize(repeating: Voice(), count: PreviewSynth.maxVoices)
            notesPlayed.initialize(to: 0); peak.initialize(to: 0); late.initialize(to: 0); lead.initialize(to: .max)
        }
    }
    private let s = Shared()
    private var engine: AVAudioEngine?
    private var observers: [NSObjectProtocol] = []
    public private(set) var running = false
    private var failedAt: Date?                          // the last start that failed: wait before trying again

    public init() {}

    /// The preview sound on or off; the engine itself runs or stops with `setRunning`.
    public var sounding: Bool {
        get { OSAtomicAdd32(0, s.sounding) != 0 }
        set { OSAtomicCompareAndSwap32Barrier(newValue ? 0 : 1, newValue ? 1 : 0, s.sounding) }
    }
    /// Notes the synth has started, and its loudest sample since the last `resetMeter` (for the self-test).
    public var notesPlayed: Int64 { OSAtomicAdd64(0, s.notesPlayed) }
    public var peak: Float { s.peak.pointee }
    public func resetMeter() { s.peak.pointee = 0; s.late.pointee = 0; s.lead.pointee = .max }
    /// Messages played more than 1 ms late, and the least time ahead of its due time a message arrived (µs).
    public var lateCount: Int64 { s.late.pointee }
    public var leastLeadMicros: Int64 { s.lead.pointee }
    /// How far behind its MIDI the preview is heard now (ms).
    public var delayMs: Double { Double(s.delayNs) / 1e6 }

    // MARK: Render thread

    /// The engine's messages, as sent over MIDI. Only channel messages are kept; none if the sound is off.
    public func push(_ events: UnsafePointer<gs_midi>, count: Int) {
        guard OSAtomicAdd32(0, s.sounding) != 0 else { return }
        var h = s.head.pointee
        let t = OSAtomicAdd64Barrier(0, s.tail)
        for i in 0..<count {
            let e = events[i]
            guard e.bytes.0 >= 0x80 && e.bytes.0 < 0xF0 else { continue }
            if h - t >= Int64(Self.ringSize) { break }                    // full (the audio is not running): drop
            s.ring[Int(h & Int64(Self.ringSize - 1))] = e
            h += 1
        }
        OSMemoryBarrier()
        s.head.pointee = h
    }

    // MARK: Interface

    /// Starts or stops the audio engine (and, on iOS, the audio session, mixing with other apps).
    public func setRunning(_ on: Bool) {
        guard on != running else { return }
        if on {
            if let f = failedAt, Date().timeIntervalSince(f) < 2 { return }
            running = start()
            failedAt = running ? nil : Date()
            if !running { halt() }                           // leave nothing half started (the session active)
        } else { halt() }
    }

    private func start() -> Bool {
        #if os(iOS)
        let session = AVAudioSession.sharedInstance()
        do {
            try session.setCategory(.playback, mode: .default, options: [.mixWithOthers])
            try session.setActive(true)
        } catch { return false }
        #endif
        let engine = AVAudioEngine()
        let out = engine.outputNode.outputFormat(forBus: 0)
        let rate = out.sampleRate > 0 ? out.sampleRate : 48000
        guard let format = AVAudioFormat(standardFormatWithSampleRate: rate, channels: 2) else { return false }
        s.sampleRate = rate
        #if os(iOS)
        s.latencyNs = UInt64(max(0, session.outputLatency + session.ioBufferDuration) * 1e9)
        s.delayNs = UInt64(max(0, session.ioBufferDuration) * 2e9)
        #else
        s.latencyNs = UInt64(Double(engine.outputNode.presentationLatency) * 1e9)
        s.delayNs = 10_000_000
        #endif
        s.tail.pointee = s.head.pointee                                    // nothing stale from before
        s.pendingCount = 0
        let shared = s
        let node = AVAudioSourceNode(format: format) { _, stamp, frames, buffers in
            PreviewSynth.render(shared, stamp, Int(frames), UnsafeMutableAudioBufferListPointer(buffers))
            return noErr
        }
        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        engine.mainMixerNode.outputVolume = 1
        do { try engine.start() } catch { return false }
        self.engine = engine
        let nc = NotificationCenter.default
        observers.append(nc.addObserver(forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main) { [weak self] _ in
            guard let self, self.running else { return }
            self.halt(); self.running = self.start()                       // a new route: a new sample rate, a new latency
        })
        #if os(iOS)
        observers.append(nc.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] n in
            guard let self, self.running,
                  let raw = n.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  AVAudioSession.InterruptionType(rawValue: raw) == .ended else { return }
            try? AVAudioSession.sharedInstance().setActive(true)
            try? self.engine?.start()
        })
        #endif
        return true
    }

    private func halt() {
        for o in observers { NotificationCenter.default.removeObserver(o) }
        observers = []
        engine?.stop()
        engine = nil
        running = false
        #if os(iOS)
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
        #endif
    }

    // MARK: Audio thread

    private static func render(_ s: Shared, _ stamp: UnsafePointer<AudioTimeStamp>, _ frames: Int, _ abl: UnsafeMutableAudioBufferListPointer) {
        guard abl.count >= 2, let lp = abl[0].mData?.assumingMemoryBound(to: Float.self),
              let rp = abl[1].mData?.assumingMemoryBound(to: Float.self) else { return }
        for i in 0..<frames { lp[i] = 0; rp[i] = 0 }
        let sounding = OSAtomicAdd32(0, s.sounding) != 0
        if !sounding {                                                     // switched off: silence, and forget
            for v in 0..<maxVoices { s.voices[v].active = false }
            s.pendingCount = 0
            s.tail.pointee = OSAtomicAdd64Barrier(0, s.head)
            return
        }
        // the messages that have come, kept in time order
        let head = OSAtomicAdd64Barrier(0, s.head)
        var t = s.tail.pointee
        while t < head && s.pendingCount < maxPending {
            let e = s.ring[Int(t & Int64(ringSize - 1))]
            var j = s.pendingCount
            while j > 0 && s.pending[j - 1].host_ns > e.host_ns { s.pending[j] = s.pending[j - 1]; j -= 1 }
            s.pending[j] = e
            s.pendingCount += 1
            t += 1
        }
        OSMemoryBarrier()
        s.tail.pointee = t

        // this block is heard from `start` on
        let valid = stamp.pointee.mFlags.contains(.hostTimeValid)
        let start = (valid ? HostClock.ns(fromTicks: stamp.pointee.mHostTime) : HostClock.nowNs) &+ s.latencyNs &- s.delayNs
        let nsPerFrame = 1e9 / s.sampleRate
        var frame = 0, used = 0
        while frame < frames {
            // the next message's frame, or the block's end
            var until = frames
            while used < s.pendingCount {
                let e = s.pending[used]
                let at = e.host_ns <= start ? 0 : Int(Double(e.host_ns - start) / nsPerFrame)
                if at > frame { until = min(frames, at); break }
                if start > e.host_ns + 50_000_000 { used += 1; continue }  // stale (the audio was stopped): skip
                if frame == 0 && at == 0 && e.bytes.0 & 0xF0 == 0x90 {
                    let ahead = Int64(e.host_ns) - Int64(start)
                    if ahead < -1_000_000 {
                        s.late.pointee += 1
                        s.delayNs = min(100_000_000, s.delayNs + UInt64(-ahead) + 2_000_000)
                    }
                    if ahead / 1000 < s.lead.pointee { s.lead.pointee = ahead / 1000 }
                }
                apply(s, e)
                used += 1
            }
            if used >= s.pendingCount { until = frames }
            if until > frame { synthesize(s, lp, rp, frame, until) }
            frame = until
        }
        if used > 0 {
            for k in used..<s.pendingCount { s.pending[k - used] = s.pending[k] }
            s.pendingCount -= used
        }
        var pk = s.peak.pointee
        for i in 0..<frames { pk = max(pk, abs(lp[i]), abs(rp[i])) }
        s.peak.pointee = pk
    }

    private static func apply(_ s: Shared, _ e: gs_midi) {
        let status = e.bytes.0 & 0xF0, ch = e.bytes.0 & 0x0F, note = e.bytes.1, vel = e.bytes.2
        switch status {
        case 0x90 where vel > 0:
            var pick = -1, oldest = Int64.max, oldestAt = 0
            for v in 0..<maxVoices {
                let x = s.voices[v]
                if x.active && x.channel == ch && x.note == note { pick = v; break }      // played again: the same voice
                if !x.active && pick < 0 { pick = v }
                if x.age < oldest { oldest = x.age; oldestAt = v }
            }
            if pick < 0 { pick = oldestAt }                                   // all busy: the oldest gives way
            let f = 440 * pow(2, (Double(note) - 69) / 12)
            let g = Float(vel) / 127
            // each channel a place in the stereo field
            let pan = Float((Int(ch) * 5) % 16) / 15 * 0.8 - 0.4
            let angle = (pan + 1) * .pi / 4
            s.ages += 1
            s.voices[pick] = Voice(active: true, held: true, channel: ch, note: note,
                                   phase: 0, modPhase: 0, step: f / s.sampleRate,
                                   amp: 0.16 * g * g + 0.02, env: 0, modEnv: 1, index: 0.6 + 1.6 * g,
                                   attack: 0, panL: cos(angle), panR: sin(angle), age: s.ages)
            OSAtomicIncrement64(s.notesPlayed)
        case 0x80, 0x90:
            for v in 0..<maxVoices where s.voices[v].active && s.voices[v].held && s.voices[v].channel == ch && s.voices[v].note == note {
                s.voices[v].held = false
            }
        case 0xB0 where note == 120 || note == 123:                           // all sound off, all notes off
            for v in 0..<maxVoices where s.voices[v].channel == ch { s.voices[v].held = false }
        default: break
        }
    }

    private static func synthesize(_ s: Shared, _ lp: UnsafeMutablePointer<Float>, _ rp: UnsafeMutablePointer<Float>, _ from: Int, _ to: Int) {
        let sr = Float(s.sampleRate)
        let attackLen = 0.004 * sr
        let decay = exp(-1 / (1.6 * sr)), release = exp(-1 / (0.12 * sr)), modDecay = exp(-1 / (0.35 * sr))
        let twoPi = 2 * Double.pi
        for v in 0..<maxVoices where s.voices[v].active {
            var x = s.voices[v]
            for i in from..<to {
                if x.attack < attackLen { x.attack += 1; x.env = x.attack / attackLen }
                else { x.env *= x.held ? decay : release }
                x.modEnv *= modDecay
                let mod = sin(twoPi * x.modPhase) * Double(x.index * (0.25 + 0.75 * x.modEnv))
                let y = Float(sin(twoPi * x.phase + mod)) * x.amp * x.env
                lp[i] += y * x.panL
                rp[i] += y * x.panR
                x.phase += x.step; if x.phase >= 1 { x.phase -= 1 }
                x.modPhase += x.step; if x.modPhase >= 1 { x.modPhase -= 1 }
            }
            if x.attack >= attackLen && x.env < 0.0005 { x.active = false }
            s.voices[v] = x
        }
        for i in from..<to { lp[i] = tanh(lp[i]); rp[i] = tanh(rp[i]) }   // many voices at once: round off, never clip
    }
}
