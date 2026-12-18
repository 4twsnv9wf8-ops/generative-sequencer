import Foundation
import Combine
import CoreMIDI
import AudioToolbox
import GenSeqCore

/// The real-time thread: wakes every `periodMs`, renders up to the lookahead and sends the MIDI.
final class RenderThread: @unchecked Sendable {
    private let host: OpaquePointer
    private let midi: MidiIO
    private let periodNs: UInt64
    private var thread: Thread?
    private let stopFlag = UnsafeMutablePointer<Int32>.allocate(capacity: 1)
    /// Wake-up lateness, for the timing report: how late each wake-up was, in microseconds, by bucket of 100 µs (the last: ≥ 3 ms).
    let lateness = UnsafeMutablePointer<UInt32>.allocate(capacity: 31)
    /// 1 once the scheduler has granted the real-time policy, −1 if it refused, 0 before the thread starts.
    let realtime = UnsafeMutablePointer<Int32>.allocate(capacity: 1)

    /// The shared beat that leads the engine (Ableton Link), as a retained `LeaderBox`; set once.
    private let leaderSlot = UnsafeMutablePointer<UnsafeMutableRawPointer?>.allocate(capacity: 1)
    private let lookaheadNs: UInt64
    final class LeaderBox { let leader: BeatLeader; init(_ l: BeatLeader) { leader = l } }
    func setLeader(_ l: BeatLeader) {
        guard leaderSlot.pointee == nil else { return }
        OSMemoryBarrier()
        leaderSlot.pointee = Unmanaged.passRetained(LeaderBox(l)).toOpaque()   // kept for the thread's life
        OSMemoryBarrier()
    }

    init(host: OpaquePointer, midi: MidiIO, periodMs: Double = 2, lookaheadMs: Double = 15) {
        self.host = host
        self.midi = midi
        self.periodNs = UInt64(periodMs * 1e6)
        self.lookaheadNs = UInt64(lookaheadMs * 1e6)
        stopFlag.initialize(to: 0)
        realtime.initialize(to: 0)
        lateness.initialize(repeating: 0, count: 31)
        leaderSlot.initialize(to: nil)
    }

    deinit {
        stopFlag.deallocate()
        lateness.deallocate()
        realtime.deallocate()
        leaderSlot.deallocate()
    }

    func start() {
        let t = Thread { [host, midi, periodNs, stopFlag, lateness, realtime, leaderSlot, lookaheadNs] in
            let granted = HostClock.makeRealtime(periodNs: periodNs, computationNs: periodNs / 4, constraintNs: periodNs / 2)
            OSAtomicCompareAndSwap32(0, granted ? 1 : -1, realtime)
            let ctx = Unmanaged.passUnretained(midi).toOpaque()
            let sink: gs_sink = { ctx, events, count in
                guard let ctx, let events, count > 0 else { return }
                Unmanaged<MidiIO>.fromOpaque(ctx).takeUnretainedValue().send(events, count: Int(count))
            }
            var next = HostClock.nowNs
            while OSAtomicAdd32(0, stopFlag) == 0 {
                let now = HostClock.nowNs
                let late = now > next ? now - next : 0
                lateness[min(30, Int(late / 100_000))] &+= 1
                if let raw = leaderSlot.pointee {                  // a shared beat (Ableton Link) may lead
                    let box = Unmanaged<LeaderBox>.fromOpaque(raw).takeUnretainedValue()
                    var f = gs_follow()
                    // MIDI goes out as it is rendered: the music at `now` is heard at once (no presentation offset)
                    if box.leader.lead(nowNs: now, presentationNs: 0, lookaheadNs: lookaheadNs,
                                       musicBeat: gs_host_beat_at(host, now), into: &f) {
                        gs_host_process_follow(host, now, &f, sink, ctx)
                    } else {
                        gs_host_process_follow(host, now, nil, sink, ctx)
                    }
                } else {
                    gs_host_process(host, now, sink, ctx)
                }
                next = max(next + periodNs, now)
                mach_wait_until(HostClock.ticks(fromNs: next))
            }
        }
        t.name = "Numerus render"
        t.qualityOfService = .userInteractive
        t.stackSize = 1 << 23
        thread = t
        t.start()
    }

    func stop() { OSAtomicIncrement32(stopFlag) }
}

/// A note an offline render started (`Sequencer.render`).
public struct RenderedNote: Sendable, Hashable {
    public let channel: Int
    public let key: Int
    public let bar: Double
}

/// One voice as the interface shows it.
public struct VoiceInfo: Identifiable, Hashable, Sendable {
    public let index: Int
    public let id: String
    public let name: String
}

/// What the engine is doing now, for the interface (refreshed about 30 times a second).
public struct EngineState: Sendable {
    public var playing = false
    public var bpm = 120.0
    public var bar = 0, beat = 0.0, beatsPerBar = 4
    /// The meter's unit: 4 quarters, 8 eighths. `beat` counts quarters whatever the unit.
    public var beatUnit = 4
    /// A bar's length in quarter notes (7/8: 3.5).
    public var barQuarters: Double { Double(max(1, beatsPerBar)) * 4 / Double(beatUnit == 8 ? 8 : 4) }
    public var tonic = 0, scale = 0, chordRoot = -1
    public var chordPitchClasses: UInt16 = 0
    public var macros = [Double](repeating: 0.5, count: Int(GS_MACROS))
    /// Each macro with its modulator, as the music hears it now.
    public var macrosLive = [Double](repeating: 0.5, count: Int(GS_MACROS))
    public var lfos = [MacroLFO](repeating: MacroLFO(), count: Int(GS_MACROS))
    public var formSection = -1, formBar = 0, formPasses = 0, formEnded = false
    public var automation = [AutomationLane](repeating: AutomationLane(), count: Int(GS_MACROS))
    public var voices: [VoiceState] = []
    public var lateEvents = 0
    /// Each lane's range (0 … 1), when it has one; where the form is taking each macro, if it is.
    public var laneRange = [ClosedRange<Double>?](repeating: nil, count: Int(GS_MACROS))
    public var formTarget = [Double?](repeating: nil, count: Int(GS_MACROS))
    /// Scene-wide live controls. nil: off (gravity), as written (tension), none (budget).
    public var gravity: Double?
    public var chromaticism = 0.0
    public var harmonyTension: Double?
    public var harmonyRate = 1.0
    public var tensionBudget: Double?
    /// Now, in quarter notes from the start; and when that was read (seconds, system uptime).
    public var positionBeats = 0.0
    public var sampledAt = ProcessInfo.processInfo.systemUptime
    /// Where the music is at a moment after it was read: for drawing every frame between reads.
    public func position(at uptime: TimeInterval) -> Double {
        guard playing else { return positionBeats }
        return positionBeats + min(max(0, uptime - sampledAt), 0.25) * bpm / 60
    }
    public var sceneTonic = 0, sceneScale = 0
    public var harmonyHold = false
    public var harmonyMoves = false
    /// Recording what is played: off, waiting for the bar line, recording, or full; and the messages so far.
    public enum Recording: Int, Sendable { case off = 0, waiting = 1, on = 2, full = 3 }
    public var recording = Recording.off
    public var recorded = 0
    /// Moves on when a scene loaded or changed is the one playing.
    public var sceneGeneration: UInt32 = 0
    /// The tempo is the MIDI clock coming in.
    public var clockFollowing = false

    /// A macro's modulator. `beats`: period in quarter notes; depth −1 … 1 (±1 swings the macro ±0.5).
    public struct MacroLFO: Sendable, Equatable {
        public enum Shape: Int, Sendable, CaseIterable { case sine, triangle, rampUp, rampDown, square, random, smooth }
        public var shape = Shape.sine
        public var beats = 0.0
        public var depth = 0.0
        public var active: Bool { beats > 0 && depth != 0 }
        public init(shape: Shape = .sine, beats: Double = 0, depth: Double = 0) {
            self.shape = shape; self.beats = beats; self.depth = depth
        }
    }
    public struct AutomationLane: Sendable, Equatable {
        public enum State: Int, Sendable { case empty, armed, recording, playing, stopped }
        public var state = State.empty
        public var position = 0.0          // 0 … 1 through the lane
        public var held = false
        public init(state: State = .empty, position: Double = 0, held: Bool = false) {
            self.state = state; self.position = position; self.held = held
        }
    }
    public struct VoiceState: Sendable, Equatable {
        public var step: Int64 = 0
        public var notes: [UInt8] = []     // MIDI notes sounding now
        public var muted = false
        public var channel = 1
        public var engine = ""            // "steps", "turing", "markov" …
        public var take = 0               // 0 none, 1 kept, 2 playing
        public var locks = 0              // bit 0 pitch, 1 rhythm, 2 velocity
        public var follow = 0             // 0 key, 1 root, 2 tones, 3 fixed
        public var motifLocked = false, markovListening = false
        public var markovHeard = 0                  // a Markov voice: notes learned by listening, beyond its written material
        public var pulses = 0, euclidSteps = 0
        public var knob = 0.0             // −1 … 1
        public var undo = 0
        public var density = 1.0, octave = 0, velocity = 0, length = 1.0, swing = 0.5
        public var gate = 0.0                    // the share of each note's value that sounds; 0 as written
        // Variation (docs/VARIATION.md)
        public var varies = false, varPending = false, varFrozen = false, varDiffers = false
        public var varUndo = 0, varRedo = 0, varSlots = 0, varLanes = 0, varSerial = 0
        /// When the waiting variation lands, in beats; nil none; −2 at the voice's next cycle.
        public var varAt: Double? = nil
        // Phasing: offset in steps (+ ahead); state 0 still, 1 moving, 2 by itself, 3 returning;
        // mode 0 none, 1 continuous, 2 discrete; transition and hold in beats.
        public var phaseOffset = 0.0, phaseState = 0, phaseMode = 0, phaseDirection = 1
        public var phaseTransition = 0.0, phaseHold = 0.0
        /// Times its pattern has come round; where in it the voice is, and its length, in rhythm steps.
        public var cycles = 0, cyclePos = 0, cycleLen = 0
        /// In beats: where its pattern last began (at or before now; −1 not known), and the pattern's length.
        public var cycleStart = -1.0, cycleBeats = 0.0
        public var phaseGoal = 0.0                 // phaseState 3: where the glide goes, in steps ahead
        /// The MIDI note its tonic is placed nearest.
        public var registerBase = 60
        public init(step: Int64 = 0, notes: [UInt8] = [], muted: Bool = false, channel: Int = 1) {
            self.step = step; self.notes = notes; self.muted = muted; self.channel = channel
        }
    }

    init() {}

    init(_ s: gs_snapshot) {
        playing = s.playing != 0
        bpm = s.bpm
        bar = Int(s.bar); beat = s.beat; beatsPerBar = Int(s.beats_per_bar); beatUnit = s.beat_unit == 8 ? 8 : 4
        tonic = Int(s.tonic); scale = Int(s.scale); chordRoot = Int(s.chord_root)
        chordPitchClasses = s.chord_pcs
        var m = s.macros
        macros = withUnsafeBytes(of: &m) { Array($0.bindMemory(to: Int16.self)).map { Double($0) / 1000 } }
        var ml = s.macros_live, ls = s.lfo_shape, ld = s.lfo_depth, lb = s.lfo_beats
        macrosLive = withUnsafeBytes(of: &ml) { Array($0.bindMemory(to: Int16.self)).map { Double($0) / 1000 } }
        let shapes = withUnsafeBytes(of: &ls) { Array($0.bindMemory(to: UInt8.self)) }
        let depths = withUnsafeBytes(of: &ld) { Array($0.bindMemory(to: Int16.self)) }
        let periods = withUnsafeBytes(of: &lb) { Array($0.bindMemory(to: Double.self)) }
        lfos = (0..<Int(GS_MACROS)).map { k in
            MacroLFO(shape: MacroLFO.Shape(rawValue: Int(shapes[k])) ?? .sine, beats: periods[k], depth: Double(depths[k]) / 1000)
        }
        formSection = Int(s.form_section); formBar = Int(s.form_bar); formPasses = Int(s.form_passes); formEnded = s.form_ended != 0
        var st = s.auto_state, pos = s.auto_pos
        let states = withUnsafeBytes(of: &st) { Array($0.bindMemory(to: UInt8.self)) }
        let positions = withUnsafeBytes(of: &pos) { Array($0.bindMemory(to: UInt16.self)) }
        automation = (0..<Int(GS_MACROS)).map { k in
            AutomationLane(state: AutomationLane.State(rawValue: Int(states[k])) ?? .empty,
                           position: Double(positions[k]) / 1000, held: (s.auto_held >> k) & 1 == 1)
        }
        var vs = s.voices
        let all = withUnsafeBytes(of: &vs) { Array($0.bindMemory(to: gs_voice_state.self)) }
        voices = all.prefix(Int(s.voice_count)).map { v in
            var notes: [UInt8] = []
            for n in 0..<128 where (n < 64 ? v.notes.0 >> n : v.notes.1 >> (n - 64)) & 1 == 1 { notes.append(UInt8(n)) }
            var o = VoiceState(step: v.step, notes: notes, muted: v.muted != 0, channel: Int(v.channel))
            o.engine = String(cString: gs_engine_name(Int32(v.engine)))
            o.take = Int(v.take); o.locks = Int(v.locks); o.follow = Int(v.follow)
            o.motifLocked = v.motif_locked != 0; o.markovListening = v.markov_listening != 0; o.markovHeard = Int(v.markov_heard)
            o.pulses = Int(v.euclid_pulses); o.euclidSteps = Int(v.euclid_steps)
            o.knob = Double(v.turing_knob) / 1000; o.undo = Int(v.undo)
            o.density = Double(v.density) / 1000; o.octave = Int(v.octave); o.velocity = Int(v.velocity)
            o.length = Double(v.length) / 1000; o.swing = Double(v.swing) / 1000; o.gate = Double(v.gate) / 1000
            o.varies = v.varies != 0; o.varPending = v.var_pending != 0
            o.varFrozen = v.var_frozen != 0; o.varDiffers = v.var_differs != 0
            o.varUndo = Int(v.var_undo); o.varRedo = Int(v.var_redo); o.varSlots = Int(v.var_slots)
            o.varLanes = Int(v.var_lanes); o.varSerial = Int(v.var_serial)
            o.varAt = v.var_at == -1 ? nil : v.var_at
            o.phaseOffset = v.phase_offset; o.phaseState = Int(v.phase_state)
            o.phaseMode = Int(v.phase_mode); o.phaseDirection = Int(v.phase_direction)
            o.phaseTransition = v.phase_transition; o.phaseHold = v.phase_hold
            o.cycles = Int(v.cycles); o.cyclePos = Int(v.cycle_pos); o.cycleLen = Int(v.cycle_len)
            o.registerBase = Int(v.register_base)
            o.cycleStart = v.cycle_start; o.cycleBeats = v.cycle_beats; o.phaseGoal = v.phase_goal
            return o
        }
        lateEvents = Int(s.late_events)
        var lo = s.auto_lo, hi = s.auto_hi, ft = s.form_target
        let los = withUnsafeBytes(of: &lo) { Array($0.bindMemory(to: UInt16.self)) }
        let his = withUnsafeBytes(of: &hi) { Array($0.bindMemory(to: UInt16.self)) }
        let fts = withUnsafeBytes(of: &ft) { Array($0.bindMemory(to: Int16.self)) }
        laneRange = (0..<Int(GS_MACROS)).map { k in
            automation[k].state == .empty || his[k] < los[k] ? nil : Double(los[k]) / 1000 ... Double(his[k]) / 1000
        }
        formTarget = fts.map { $0 < 0 ? nil : Double($0) / 1000 }
        gravity = s.gravity < 0 ? nil : Double(s.gravity) / 1000
        chromaticism = Double(max(0, s.chromaticism)) / 1000
        harmonyTension = s.harmony_tension < 0 ? nil : Double(s.harmony_tension) / 1000
        harmonyRate = Double(s.harmony_rate) / 1000
        tensionBudget = s.tension_budget < 0 ? nil : Double(s.tension_budget) / 1000
        positionBeats = s.position_beats
        sampledAt = ProcessInfo.processInfo.systemUptime
        sceneTonic = Int(s.scene_tonic); sceneScale = Int(s.scene_scale)
        harmonyHold = s.harmony_hold != 0
        harmonyMoves = s.harmony_moves != 0
        sceneGeneration = s.scene_generation
        recording = Recording(rawValue: Int(s.recording)) ?? .off
        recorded = Int(s.recorded)
        clockFollowing = s.clock_following != 0
    }
}

/// A note a voice played: from `start` to `end` (nil: still sounding), in quarter notes.
public struct SceneError: Error, Sendable { public let message: String; public init(message: String) { self.message = message } }

public struct NoteSpan: Sendable, Equatable {
    public let note: UInt8
    public let start: Double
    public var end: Double?
}

/// The sequencer for the interface: load a scene, play, stop, change tempo and macros, and watch.
@MainActor
public final class Sequencer: ObservableObject {
    public static let macroNames: [String] = (0..<Int(GS_MACROS)).map { String(cString: gs_macro_name(Int32($0))) }

    @Published public private(set) var state = EngineState()
    @Published public private(set) var sceneName = ""
    @Published public private(set) var voices: [VoiceInfo] = []
    /// The scene's long form, if it has one: each section's name and length in bars.
    @Published public private(set) var sections: [(name: String, bars: Int)] = []
    @Published public private(set) var destinations: [MidiEndpointInfo] = []
    /// MIDI clock out (24 a quarter, Start and Stop) to every destination; remembered between launches.
    @Published public var sendsClock: Bool = UserDefaults.standard.bool(forKey: "sendsClock") {
        didSet { gs_host_clock_out(host, sendsClock ? 1 : 0); UserDefaults.standard.set(sendsClock, forKey: "sendsClock") }
    }
    /// Following MIDI clock from every source: Start and Stop play and stop, the tempo and beat follow.
    @Published public var followsClock: Bool = UserDefaults.standard.bool(forKey: "followsClock") {
        didSet { gs_host_clock_in(host, followsClock ? 1 : 0); UserDefaults.standard.set(followsClock, forKey: "followsClock") }
    }
    /// The preview sound (`PreviewSynth`), to hear the music without another synth; remembered between launches.
    /// The preview's sound (PreviewSynth.instruments): the electric piano unless chosen otherwise.
    @Published public var previewInstrument: Int = UserDefaults.standard.object(forKey: "previewInstrument") as? Int ?? 1 {
        didSet { midi?.preview.instrument = previewInstrument; UserDefaults.standard.set(previewInstrument, forKey: "previewInstrument") }
    }
    @Published public var previewSound: Bool = UserDefaults.standard.bool(forKey: "previewSound") {
        didSet { midi?.previewNotes = previewSound; UserDefaults.standard.set(previewSound, forKey: "previewSound") }
    }
    /// What is heard of what the musician plays on a keyboard; remembered between launches.
    @Published public var inputMonitor: MidiIO.Monitor = MidiIO.Monitor(rawValue: Int32(UserDefaults.standard.object(forKey: "inputMonitor") as? Int ?? 1)) ?? .device {
        didSet { midi?.monitor = inputMonitor; UserDefaults.standard.set(Int(inputMonitor.rawValue), forKey: "inputMonitor") }
    }
    private var audioIdleSince: Date?
    @Published public var selectedDestinations: Set<MIDIUniqueID> = [] {
        didSet { midi?.setDestinations(selectedDestinations) }
    }
    @Published public private(set) var lastError: String?
    /// What each voice played over the last bars, for drawing (kept to `historyBeats`).
    @Published public private(set) var history: [[NoteSpan]] = []
    public var historyBeats = 24.0
    private var logSeen: UInt32 = 0
    nonisolated public static func scaleName(_ i: Int) -> String { String(cString: gs_scale_name(Int32(i))) }
    /// The scales for a picker (aliases left out), by family: (index, name, family 0 … 7).
    /// The scale's steps in semitones above the tonic.
    nonisolated public static func scaleSteps(_ i: Int) -> [Int] { let m = gs_scale_pcs(Int32(i)); return (0..<12).filter { (m >> $0) & 1 == 1 } }
    /// The seven-note mode phrases are read in, in this scale: phrases are written in seven degrees, and in a scale of
    /// another size play at its nearest note (core pitch.hpp). A seven-note scale is its own.
    nonisolated public static func phraseFrame(_ i: Int) -> Int { Int(gs_scale_phrase_frame(Int32(i))) }
    /// A phrase's degree (in seven) as the degree of this scale it plays at.
    nonisolated public static func phraseDegree(_ d: Int, in i: Int) -> Int { Int(gs_scale_phrase_degree(Int32(i), Int32(d))) }
    nonisolated public static func scaleKey(_ i: Int) -> String { String(cString: gs_scale_key(Int32(i))) }
    nonisolated public static func canonicalScale(_ i: Int) -> Int { Int(gs_scale_canonical(Int32(i))) }
    nonisolated public static let scales: [(index: Int, name: String, family: Int)] = (0..<Int(gs_scale_count())).compactMap { i in
        let f = Int(gs_scale_category(Int32(i)))
        return f < 0 ? nil : (i, scaleName(i), f)
    }

    private let host: OpaquePointer
    /// Core MIDI and the preview sound: nil when hosted (a plug-in's host takes the MIDI).
    public let midi: MidiIO!
    private let thread: RenderThread?
    private var timer: Timer?
    /// Hosted (inside a plug-in): the host's render blocks drive the engine, and its MIDI output block takes the notes.
    public let hosted: Bool
    private struct HostedOutput { var block: AUMIDIOutputEventBlock?; var sampleTime: AUEventSampleTime }
    private let hostedOut: UnsafeMutablePointer<HostedOutput>?

    /// A sequencer inside a plug-in: no thread and no Core MIDI of its own. The host's render thread calls
    /// `renderBlock`; everything else is called on the main thread, as in the app, so the engine's command queue
    /// keeps one producer.
    public init(hostedBy output: AUMIDIOutputEventBlock?) {
        host = gs_host_create()
        midi = nil
        thread = nil
        hosted = true
        let o = UnsafeMutablePointer<HostedOutput>.allocate(capacity: 1)
        o.initialize(to: HostedOutput(block: output, sampleTime: 0))
        hostedOut = o
        let t = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.poll() }
        }
        RunLoop.main.add(t, forMode: .common)
        timer = t
    }

    /// Hosted: where the notes go (the host's MIDI output block, once it has given one). Set while not rendering.
    nonisolated public func setHostedOutput(_ block: AUMIDIOutputEventBlock?) { hostedOut?.pointee.block = block }
    /// Hosted: MIDI from the host, `sampleTime` as the render blocks count it.
    nonisolated public func hostedMidiIn(sampleTime: AUEventSampleTime, sampleRate: Double, bytes: UnsafePointer<UInt8>, length: Int) {
        let ns = UInt64(Double(max(0, sampleTime)) * 1e9 / sampleRate) + 1_000_000_000   // as gs_host_process_block counts it
        gs_host_midi_in(host, ns, 0, bytes, Int32(length))
    }

    /// Hosted: one render block, on the host's render thread. `transport` from the host's musical context.
    nonisolated public func renderBlock(sampleTime: AUEventSampleTime, frames: AUAudioFrameCount, sampleRate: Double,
                            transport: (playing: Bool, beat: Double, bpm: Double)?) {
        guard let out = hostedOut else { return }
        out.pointee.sampleTime = sampleTime
        var b = gs_block()
        b.sample_time = Int64(sampleTime)
        b.sample_rate = sampleRate
        b.frames = UInt32(frames)
        if let t = transport {
            b.has_beat = 1
            b.playing = t.playing ? 1 : 0
            b.beat = t.beat
            b.bpm = t.bpm
        }
        let sink: gs_sink = { ctx, events, count in
            guard let ctx, let events else { return }
            let o = ctx.assumingMemoryBound(to: HostedOutput.self)
            guard let send = o.pointee.block else { return }
            for i in 0..<Int(count) {
                var e = events[i]
                let len = Int(e.len)
                let at = o.pointee.sampleTime + AUEventSampleTime(e.host_ns)
                withUnsafeBytes(of: &e.bytes) { raw in
                    _ = send(at, 0, len, raw.baseAddress!.assumingMemoryBound(to: UInt8.self))
                }
            }
        }
        gs_host_process_block(host, &b, sink, UnsafeMutableRawPointer(out))
    }

    public init(lookaheadMs: Double = 15) throws {
        host = gs_host_create()
        gs_host_clock_out(host, UserDefaults.standard.bool(forKey: "sendsClock") ? 1 : 0)
        gs_host_clock_in(host, UserDefaults.standard.bool(forKey: "followsClock") ? 1 : 0)
        let m = try MidiIO()
        midi = m
        hosted = false
        hostedOut = nil
        m.previewNotes = UserDefaults.standard.bool(forKey: "previewSound")
        m.preview.instrument = UserDefaults.standard.object(forKey: "previewInstrument") as? Int ?? 1
        m.monitor = MidiIO.Monitor(rawValue: Int32(UserDefaults.standard.object(forKey: "inputMonitor") as? Int ?? 1)) ?? .device
        gs_host_set_lookahead_ms(host, lookaheadMs)
        let th = RenderThread(host: host, midi: m, lookaheadMs: lookaheadMs)
        thread = th
        let h = host
        m.onInput = { ns, bytes in bytes.withUnsafeBufferPointer { gs_host_midi_in(h, ns, 0, $0.baseAddress, Int32($0.count)) } }
        m.onSetupChanged = { [weak self] in Task { @MainActor in self?.refreshDestinations() } }
        refreshDestinations()
        th.start()
        let t = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.poll() }
        }
        RunLoop.main.add(t, forMode: .common)                  // and while a slider, a list or a drawing is being dragged
        timer = t
    }

    deinit {
        thread?.stop()
        timer?.invalidate()
        // the render thread may still be inside gs_host_process for one period: the host is left to the process's end
        // (hosted, the render block holds the sequencer, so no block is under way here)
        if let o = hostedOut { o.deinitialize(count: 1); o.deallocate(); gs_host_destroy(host) }
    }

    // MARK: Scenes

    /// The scene file playing, as it loads (a variant merged over its base): what Save as rewrites.
    public private(set) var sceneJSON: String?
    /// Compatibility fixtures (docs/STARTING_POINTS.md §12): while set, every call that gives the engine material or
    /// a setting is written here as a line, so a test can play the same calls offline (tests/golden/ensemble).
    public var tape: [String]?
    /// A phrase as a tape line: count, length, bar, kind, character, shape, surface, then each note's degree, alter,
    /// vel, gate, at, len.
    nonisolated public static func taped(_ c: gs_phrase) -> String {
        var s = "\(c.count) \(c.length) \(c.bar) \(c.kind) \(c.character) \(c.shape) \(c.surface)"
        withUnsafeBytes(of: c.notes) { raw in
            let n = raw.bindMemory(to: gs_phrase_note.self)
            for i in 0..<Int(c.count) { let x = n[i]; s += " \(x.degree) \(x.alter) \(x.vel) \(x.gate) \(x.at) \(x.len)" }
        }
        return s
    }

    @discardableResult
    public func load(url: URL) -> Bool {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_resolve_file(url.path, &err, Int32(err.count)) else {
            lastError = String(cString: err)
            return false
        }
        defer { gs_free(p) }
        return load(json: String(cString: p))
    }

    @discardableResult
    /// `keeping`: the same piece written again, so what its Markov players learned by listening stays.
    public func load(json: String, keeping: Bool = false) -> Bool {
        tape?.append("\(keeping ? "reload" : "load") \(json)")
        let ok = load { err, n in keeping ? gs_host_reload_json(host, json, err, n) : gs_host_load_json(host, json, err, n) }
        if ok { sceneJSON = json }
        return ok
    }

    /// A scene file with one top-level member replaced (value as JSON text; nil removes it), checked.
    nonisolated public static func scene(_ json: String, setting key: String, to value: String?) -> Result<String, SceneError> {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_with_member(json, key, value, &err, Int32(err.count)) else { return .failure(SceneError(message: String(cString: err))) }
        defer { gs_free(p) }
        return .success(String(cString: p))
    }

    /// An edited scene in place of the playing one. Playing, it takes over at the next bar line without stopping
    /// (voices written the same play on; `section` if given, else the section playing). Stopped, it loads.
    /// A change of meter, or one while the last is still arriving, stops and starts again instead.
    /// `harmonyInPlace`: an edit of the written chords: they go on from the chord they are at (docs/SECTION_HARMONY.md).
    @discardableResult
    public func replace(json: String, goTo section: Int? = nil, over bars: Int = 0, harmonyInPlace: Bool = false) -> Bool {
        let was = state.playing
        if was {
            switch change(json, section, bars, harmonyInPlace) {
            case .applied: pendingChange = nil; return true
            case .busy:                                             // the last change is still arriving: this one follows it
                guard Sequencer.checks(json) else { lastError = Sequencer.problem(json); return false }   // the queued one stays
                // in place only if every change waiting is an edit: a section on its way begins at its first chord
                pendingChange = (json, section ?? pendingChange?.section, bars, harmonyInPlace && (pendingChange?.inPlace ?? true))
                sceneJSON = json
                return true
            case .refused:                                          // another meter (stop and start again), or a bad scene
                guard Sequencer.checks(json) else { lastError = Sequencer.problem(json); return false }   // the music goes on
            }
        }
        pendingChange = nil
        guard load(json: json, keeping: true) else { return false }
        if was {
            play()
            if let section { goToSection(section) }
        }
        return true
    }

    private var pendingChange: (json: String, section: Int?, bars: Int, inPlace: Bool)?
    private enum Change { case applied, busy, refused }

    private func change(_ json: String, _ section: Int?, _ bars: Int = 0, _ inPlace: Bool = false) -> Change {
        if arriving != nil { return .busy }                         // the last one is not seen playing yet
        let before = voices.map(\.id)
        var err = [CChar](repeating: 0, count: 512)
        let ok = inPlace && section == nil && bars <= 0
            ? gs_host_edit_json(host, json, &err, Int32(err.count))
            : gs_host_change_json_over(host, json, Int32(section ?? -1), Int32(max(0, bars)), &err, Int32(err.count))
        guard ok == 1 else {
            return String(cString: err).contains("still arriving") ? .busy : .refused
        }
        sceneJSON = json
        lastError = nil
        arriving = (state.sceneGeneration, before)                  // the voice list changes when the sound does
        return .applied
    }

    /// A change sent and not yet playing: the scene generation it waits to pass, and the voice ids before it.
    private var arriving: (generation: UInt32, before: [String])?

    private func arrived(_ st: EngineState) {
        guard let a = arriving else { return }
        if st.sceneGeneration != a.generation {
            arriving = nil
            describe()
            let old = history                                       // what each voice played, under its new index
            if !old.isEmpty {
                var h = Array(repeating: [NoteSpan](), count: old.count)
                for (i, v) in voices.enumerated() where i < h.count {
                    if let j = a.before.firstIndex(of: v.id), j < old.count { h[i] = old[j] }
                }
                history = h
            }
        } else if !st.playing, let json = sceneJSON {               // stopped before it came in: load it
            arriving = nil
            pendingChange = nil
            _ = load(json: json)
        }
    }

    /// Whether a scene file parses and checks.
    nonisolated static func checks(_ json: String) -> Bool { problem(json) == nil }
    /// Why the engine would refuse this scene, or nil.
    nonisolated static func problem(_ json: String) -> String? {
        if case .failure(let e) = scene(json, setting: "-", to: nil) { return e.message }
        return nil
    }

    /// A scene file under another name.
    /// The scene with the voice `id` of the scene `from` added (and the voices it names).
    nonisolated public static func scene(_ json: String, addingVoice id: String, from: String) -> Result<String, SceneError> {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_add_voice(json, from, id, &err, Int32(err.count)) else { return .failure(SceneError(message: String(cString: err))) }
        defer { gs_free(p) }
        return .success(String(cString: p))
    }

    nonisolated public static func scene(_ json: String, removingVoice id: String) -> Result<String, SceneError> {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_remove_voice(json, id, &err, Int32(err.count)) else { return .failure(SceneError(message: String(cString: err))) }
        defer { gs_free(p) }
        return .success(String(cString: p))
    }

    /// A new scene with one voice from the scene `from`. `scale` indexes `scales`.
    nonisolated public static func newScene(name: String, bpm: Double, tonic: Int, scale: Int, beatsPerBar: Int, beatUnit: Int = 4, voice id: String, from: String) -> Result<String, SceneError> {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_new(name, bpm, Int32(tonic), Int32(scale), Int32(beatsPerBar), Int32(beatUnit), from, id, &err, Int32(err.count)) else { return .failure(SceneError(message: String(cString: err))) }
        defer { gs_free(p) }
        return .success(String(cString: p))
    }

    /// A scene file resolved to clean JSON (comments gone, includes in).
    nonisolated public static func resolvedScene(at url: URL) -> String? {
        var err = [CChar](repeating: 0, count: 256)
        guard let p = gs_scene_resolve_file(url.path, &err, Int32(err.count)) else { return nil }
        defer { gs_free(p) }
        return String(cString: p)
    }

    /// One voice's definition in a scene (JSON).
    nonisolated public static func voiceDefinition(_ json: String, _ id: String) -> String? {
        guard let p = gs_scene_voice(json, id) else { return nil }
        defer { gs_free(p) }
        return String(cString: p)
    }

    /// The scene with a voice's whole definition replaced (checked).
    nonisolated public static func scene(_ json: String, replacingVoice id: String, with definition: String) -> Result<String, SceneError> {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_with_voice(json, id, nil, definition, &err, Int32(err.count)) else { return .failure(SceneError(message: String(cString: err))) }
        defer { gs_free(p) }
        return .success(String(cString: p))
    }

    nonisolated public static func renamedScene(_ json: String, _ name: String) -> String? {
        guard let p = gs_scene_renamed(json, name) else { return nil }
        defer { gs_free(p) }
        return String(cString: p)
    }

    /// A passage kept (docs/LISTENING.md): the engine's whole state at the next bar line while playing. A token to
    /// collect it with, nil when not playing.
    public func requestCapture() -> Int32? {
        let t = gs_host_capture_request(host)
        return t == 0 ? nil : t
    }
    /// The state asked for with `token`, and the bar (from 0) it was taken at, once it is there.
    public func takeCapture(_ token: Int32) -> (state: String, bar: Int)? {
        var bar: Int64 = 0
        guard let p = gs_host_capture_take(host, token, &bar) else { return nil }
        defer { gs_free(p) }
        return (String(cString: p), Int(bar))
    }
    /// The scene with an engine state kept from it: Play goes on from that state (once), not from the start.
    @discardableResult
    public func loadResumed(json: String, state: String) -> Bool {
        let ok = load { err, n in gs_host_load_resumed(host, json, state, err, n) }
        if ok { sceneJSON = json }
        return ok
    }

    /// A scene played offline, in a host of its own, as fast as it renders: every note it starts, by channel
    /// (1–16), key and bar (from 0, fractional), over `bars` bars at the scene's tempo and meter. Nil if it does not load.
    nonisolated public static func render(json: String, bars: Int) -> [RenderedNote]? {
        let h: OpaquePointer = gs_host_create()
        defer { gs_host_destroy(h) }
        var err = [CChar](repeating: 0, count: 256)
        guard gs_host_load_json(h, json, &err, Int32(err.count)) == 1 else { return nil }
        final class Box { var notes: [(Int, Int, UInt64)] = [] }
        let box = Box()
        let ctx = Unmanaged.passUnretained(box).toOpaque()
        let sink: gs_sink = { ctx, events, count in
            guard let ctx, let events, count > 0 else { return }
            let b = Unmanaged<Box>.fromOpaque(ctx).takeUnretainedValue()
            for i in 0..<Int(count) {
                let m = events[i]
                if m.bytes.0 & 0xF0 == 0x90 && m.bytes.2 > 0 { b.notes.append((Int(m.bytes.0 & 0x0F) + 1, Int(m.bytes.1), m.host_ns)) }
            }
        }
        let t0: UInt64 = 1_000_000
        var ns = t0
        gs_host_process(h, ns, sink, ctx)
        gs_host_play(h)
        gs_host_process(h, ns, sink, ctx)
        var snap = gs_snapshot()
        gs_host_snapshot(h, &snap)
        let bpm = snap.bpm > 0 ? snap.bpm : 80
        let barNs = 60e9 / bpm * Double(max(1, Int(snap.beats_per_bar))) * (snap.beat_unit == 8 ? 0.5 : 1)
        let end = t0 + UInt64(barNs * Double(bars))
        while ns < end { ns += 4_000_000; gs_host_process(h, ns, sink, ctx) }
        return box.notes.compactMap { n in
            let bar = Double(n.2 &- t0) / barNs
            return n.2 >= t0 && bar < Double(bars) ? RenderedNote(channel: n.0, key: n.1, bar: bar) : nil
        }
    }

    /// The scene playing, with what was set live (and patterns that have moved), as a scene file named `name`.
    public func sceneWithLive(name: String) -> Result<String, SceneError> {
        guard let src = sceneJSON else { return .failure(SceneError(message: "No scene is loaded")) }
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_host_scene_with_live(host, src, name, &err, Int32(err.count)) else {
            return .failure(SceneError(message: String(cString: err)))
        }
        defer { gs_free(p) }
        return .success(String(cString: p))
    }

    private func describe() {
        sceneName = String(cString: gs_host_scene_name(host))
        voices = (0..<Int(gs_host_voice_count(host))).map {
            VoiceInfo(index: $0, id: String(cString: gs_host_voice_id(host, Int32($0))), name: String(cString: gs_host_voice_name(host, Int32($0))))
        }
        sections = (0..<Int(gs_host_form_section_count(host))).map {
            (String(cString: gs_host_form_section_name(host, Int32($0))), Int(gs_host_form_section_bars(host, Int32($0))))
        }
    }

    private func load(_ body: (UnsafeMutablePointer<CChar>, Int32) -> Int32) -> Bool {
        stop()                                                      // (the state read here can be a poll old)
        var err = [CChar](repeating: 0, count: 512)
        var ok = err.withUnsafeMutableBufferPointer { body($0.baseAddress!, Int32($0.count)) } == 1
        // the render thread takes the stop on its next pass (every 2 ms): wait for it, a quarter second at most
        for _ in 0..<50 where !ok && String(cString: err).contains("stop the transport") {
            Thread.sleep(forTimeInterval: 0.005)
            ok = err.withUnsafeMutableBufferPointer { body($0.baseAddress!, Int32($0.count)) } == 1
        }
        if ok {
            history = []
            describe()
            lastError = nil
        } else {
            lastError = String(cString: err)
        }
        return ok
    }

    // MARK: Transport and controls

    /// A shared beat (Ableton Link) that leads the engine while `leads`: Play, Stop and the tempo go to it, and the
    /// render thread follows its beat. Set once, in the app (never when hosted by a plug-in, whose host leads).
    public private(set) var transport: SharedTransport?
    public func lead(by t: SharedTransport) {
        guard transport == nil, let thread else { return }
        transport = t
        t.ownTempo(state.bpm)
        thread.setLeader(t)
    }
    public func play() { if let t = transport, t.leads { t.requestPlay() } else { gs_host_play(host) } }
    public func stop() { if let t = transport, t.leads { t.requestStop() } else { gs_host_stop(host) } }
    /// The tempo. While Link leads it is the session's: the musician's own change (`byHand`, the Tempo control) is
    /// sent to the session, for everyone in it; a piece's or a section's tempo is sent only while no other app is in
    /// the session, so opening a piece or reaching a section never pulls the others' tempo.
    public func setTempo(_ bpm: Double, byHand: Bool = false) {
        tape?.append("tempo \(bpm)")
        if let t = transport, t.leads { if byHand || !t.withOthers { t.requestTempo(bpm) }; return }
        gs_host_set_tempo(host, bpm)
        transport?.ownTempo(bpm)
    }
    public func setMacro(_ k: Int, _ value: Double) { tape?.append("macro \(k) \(value)"); gs_host_set_macro(host, Int32(k), value) }
    /// Sets a macro's modulator (nil: every macro). Depth 0 or beats 0 turns it off.
    public func setLFO(macro: Int?, _ lfo: EngineState.MacroLFO) {
        tape?.append("lfo \(macro ?? -1) \(lfo.shape.rawValue) \(lfo.beats) \(lfo.depth)")
        gs_host_macro_lfo(host, Int32(macro ?? -1), Int32(lfo.shape.rawValue), lfo.beats, lfo.depth)
    }
    public func recordAutomation(macro: Int?, bars: Int) { gs_host_auto_record(host, Int32(macro ?? -1), Int32(bars)) }
    public func automation(macro: Int?, _ op: AutomationOp) { tape?.append("autolane \(macro ?? -1) \(op.rawValue)"); gs_host_auto_lane(host, Int32(macro ?? -1), op.rawValue) }
    public func goToSection(_ s: Int?) { gs_host_form_goto(host, Int32(s ?? -1)) }
    public func setMuted(voice: Int, _ muted: Bool) { tape?.append("mute \(voice) \(muted ? 1 : 0)"); gs_host_mute(host, Int32(voice), muted ? 1 : 0) }

    // MARK: A voice, live
    public enum VoiceValue: Int32 { case density = 0, octave = 1, velocity = 2, length = 3, swing = 4, channel = 5, gate = 6 }
    public enum PatternOp: Int32 { case mutate = 0, undo = 1, original = 2 }
    public enum MarkovOp: Int32 { case forget = 0, clear = 1, learn = 2, listen = 3 }
    /// density, length, swing as fractions (1 = as written; swing 0.5 straight); octave, velocity as integers;
    /// gate as the share of each note's value that sounds (0.05 … 1.5), 0 as written.
    public func setVoice(_ v: Int, _ what: VoiceValue, _ value: Double) {
        let raw: Int32 = switch what {
        case .density, .length, .swing, .gate: Int32((value * 1000).rounded())
        case .octave, .velocity, .channel: Int32(value.rounded())
        }
        tape?.append("voice \(v) \(what.rawValue) \(raw)")
        gs_host_voice_set(host, Int32(v), what.rawValue, raw)
    }
    /// What a Vary press does to a voice (docs/VARIATION.md): kept per voice for this session.
    public struct VarySettings: Equatable, Sendable {
        public enum Op: Int32, CaseIterable, Sendable { case vary, regenerate, rotate, reverse, invert }
        public var op: Op = .vary
        public var targets: Int32 = 1          // bit 0 pitch, 1 rhythm, 2 velocity, 3 length, 4 octave
        public var extent: Int32 = 1           // 0 one, 1 a few, 2 half, 3 most, 4 all
        public var intensity = 0.5             // 0 … 1
        public var source: Int32 = 0           // 0 from the reference, 1 from what plays
        public var when: Int32 = 2             // 1 beat, 2 bar, 3 the voice's cycle, 4 phrase
        public init() {}
    }
    public enum VaryMemory: Int32 { case undo = 0, redo, original, store, recall, promote, reference, freeze }
    @Published public var varySettings: [Int: VarySettings] = [:]
    public func varySettings(_ v: Int) -> VarySettings { varySettings[v] ?? VarySettings() }
    /// Vary a voice with its settings (or the ones given); it lands at the settings' moment.
    public func vary(_ v: Int, _ s: VarySettings? = nil) {
        let s = s ?? varySettings(v)
        gs_host_voice_vary(host, Int32(v), s.op.rawValue, s.targets, s.extent, Int32((s.intensity * 1000).rounded()), s.source, s.when)
    }
    /// Undo, redo, original, reference and recall land at the voice's chosen moment; store, promote (Keep) and freeze act at once.
    public func varyMemory(_ v: Int, _ op: VaryMemory, _ b: Int = 0) {
        gs_host_voice_vary_memory(host, Int32(v), op.rawValue, Int32(b), varySettings(v).when)
    }
    /// A request still waiting (a variation or a phrase) is dropped.
    /// Phase ops: 0 go, 1 hold, 2 step ahead, 3 step behind, 4 return, 5 mode (1 discrete),
    /// 6 drift time, 7 hold time (both in 1/96 quarter), 8 reverse.
    /// target: glide to an offset (value in thousandths of a step ahead), then stay there.
    public enum PhaseOp: Int32 { case go = 0, hold, forward, back, returnToUnison, mode, transition, holdTime, reverse, target }
    public func phase(_ v: Int, _ op: PhaseOp, _ value: Int = 0) {
        tape?.append("phase \(v) \(op.rawValue) \(value)")
        gs_host_voice_phase(host, Int32(v), op.rawValue, Int32(value))
    }
    public func cancelPending(_ v: Int) { gs_host_voice_vary_memory(host, Int32(v), 9, 0, 0) }
    /// The voice plays the phrase from its start at `when` (1 beat, 2 bar …; at once while stopped).
    @discardableResult
    public func setPhrase(_ v: Int, _ p: Phrase, when: Int32 = 2, inPlace: Bool = false) -> Bool {
        var c = p.c
        tape?.append("phrase \(v) \(when) \(inPlace ? 1 : 0) " + Self.taped(c))
        return (inPlace ? gs_host_voice_set_phrase_in_place(host, Int32(v), &c, when) : gs_host_voice_set_phrase(host, Int32(v), &c, when)) == 1
    }
    /// The ostinato to a voice, landing as a phrase does (2 the bar, 3 the voice's cycle).
    @discardableResult
    public func setOstinato(_ v: Int, _ o: Ostinato, when: Int32 = 2, following chordVoice: Int = -1) -> Bool {
        var c = o.c
        c.chord_voice = Int32(chordVoice)
        tape?.append("ostinato \(v) \(when) " + withUnsafeBytes(of: c) { $0.map { String(format: "%02x", $0) }.joined() })
        return gs_host_voice_set_ostinato(host, Int32(v), &c, when) == 1
    }
    /// The voice follows the chords another voice holds (−1: the key alone), without starting again.
    @discardableResult
    public func follow(_ v: Int, chordsOf chordVoice: Int) -> Bool {
        tape?.append("chords \(v) \(chordVoice) 0 0 0")
        return gs_host_voice_chords(host, Int32(v), Int32(chordVoice), 0, nil, 0, 0) == 1
    }
    /// The chords a voice holds for others to follow: a root (scale degree) every `slot` of its steps, landing with
    /// the phrase it waits to play, if any.
    @discardableResult
    public func hold(_ v: Int, chordRoots roots: [Int], slot: Int) -> Bool {
        let r = roots.prefix(64).map { Int8(clamping: $0) }
        tape?.append("chords \(v) -1 \(slot) 1 \(r.count)" + r.map { " \($0)" }.joined())
        return r.withUnsafeBufferPointer { gs_host_voice_chords(host, Int32(v), -1, Int32(slot), $0.baseAddress, Int32($0.count), 1) == 1 }
    }
    /// What the voice plays now, read as a phrase.
    public func phrase(_ v: Int) -> Phrase? {
        var out = gs_phrase()
        return gs_host_voice_get_phrase(host, Int32(v), &out) == 1 ? Phrase(out) : nil
    }
    public func pattern(_ v: Int, _ op: PatternOp) { tape?.append("pattern \(v) \(op.rawValue)"); gs_host_voice_pattern(host, Int32(v), op.rawValue) }
    public func lock(_ v: Int, layer: Int, _ on: Bool) { tape?.append("lock \(v) \(layer) \(on ? 1 : 0)"); gs_host_voice_lock(host, Int32(v), Int32(layer), on ? 1 : 0) }
    public func follow(_ v: Int, _ mode: Int) { tape?.append("follow \(v) \(mode)"); gs_host_voice_follow(host, Int32(v), Int32(mode)) }
    /// bars > 0: loop the last bars it played; 0 release; −1 play the kept take again.
    /// Recording: on from the next bar line (or from play); off keeps it until the next one.
    public func record(_ on: Bool) { gs_host_record(host, on ? 1 : 0) }
    /// The last recording as a MIDI file (type 1: a conductor track and a track per voice), nil if empty.
    public func recordingMIDI() -> Data? {
        var n: Int32 = 0
        guard let p = gs_host_record_smf(host, &n), n > 0 else { return nil }
        defer { gs_free(UnsafeMutableRawPointer(p).assumingMemoryBound(to: CChar.self)) }
        return Data(bytes: p, count: Int(n))
    }
    public func take(_ v: Int, bars: Int) { gs_host_voice_take(host, Int32(v), Int32(bars)) }
    public func recordPattern(_ v: Int, from source: Int?, bars: Int) { gs_host_voice_record(host, Int32(v), Int32(source ?? -1), Int32(bars)) }
    public func turingKnob(_ v: Int, _ x: Double) { gs_host_voice_turing(host, Int32(v), 0, Int32((x * 1000).rounded())) }
    public func turingRotate(_ v: Int, by n: Int) { gs_host_voice_turing(host, Int32(v), 1, Int32(n)) }
    public func turingInvert(_ v: Int) { gs_host_voice_turing(host, Int32(v), 2, 0) }
    public func pulses(_ v: Int, _ n: Int) { tape?.append("pulses \(v) \(n)"); gs_host_voice_pulses(host, Int32(v), Int32(n)) }
    public func motifLock(_ v: Int, _ on: Bool) { tape?.append("motiflock \(v) \(on ? 1 : 0)"); gs_host_voice_motif_lock(host, Int32(v), on ? 1 : 0) }
    public func markov(_ v: Int, _ op: MarkovOp, _ b: Int = 0, _ c: Int = 0) { tape?.append("markov \(v) \(op.rawValue) \(b) \(c)"); gs_host_voice_markov(host, Int32(v), op.rawValue, Int32(b), Int32(c)) }
    /// Scene-wide live controls: nil returns each to the scene's own (the budget: nil is none).
    public func setGravity(_ v: Double?) { tape?.append("gravity \(v ?? -1)"); gs_host_set_gravity(host, v ?? -1) }
    public func setChromaticism(_ v: Double?) { tape?.append("chromaticism \(v ?? -1)"); gs_host_set_chromaticism(host, v ?? -1) }
    public func setHarmonyTension(_ v: Double?) { tape?.append("tension \(v ?? -1)"); gs_host_set_harmony_tension(host, v ?? -1) }
    public func setHarmonyRate(_ r: Double) { tape?.append("rate \(r)"); gs_host_set_harmony_rate(host, r) }
    public func setTensionBudget(_ v: Double?) { tape?.append("budget \(v ?? -2)"); gs_host_set_tension_budget(host, v ?? -2) }

    /// When a harmonic change takes effect.
    public enum Quantize: Int32, CaseIterable, Sendable { case now = 0, bar = 1, beat = 2, chord = 3, phrase = 4 }
    public enum HarmonyOp: Int32 { case next = 0, hold = 1, resume = 2, resolve = 3 }
    /// nil, nil: back to the scene's key.
    public func setKey(tonic: Int?, scale: Int?, _ q: Quantize) { tape?.append("key \(tonic ?? -1) \(scale ?? -1) \(q.rawValue)"); gs_host_set_key(host, Int32(tonic ?? -1), Int32(scale ?? -1), q.rawValue) }
    public func harmony(_ op: HarmonyOp, _ q: Quantize) { tape?.append("harmony \(op.rawValue) \(q.rawValue)"); gs_host_harmony(host, op.rawValue, q.rawValue) }
    @discardableResult
    public func selectChord(_ symbol: String, _ q: Quantize) -> Bool { tape?.append("select \(q.rawValue) \(symbol)"); return gs_host_harmony_select(host, symbol, q.rawValue) == 1 }

    public enum AutomationOp: Int32 { case stop = 0, play = 1, clear = 2 }

    public func refreshDestinations() {
        destinations = MidiIO.availableDestinations()
        midi?.connectAllSources()
        midi?.setDestinations(selectedDestinations)
    }

    /// Wake-up lateness of the render thread so far: counts by 100 µs bucket (the last: 3 ms or more).
    public func wakeLateness() -> [UInt32] { (0..<31).map { thread?.lateness[$0] ?? 0 } }
    /// Whether the scheduler granted the render thread its real-time policy (nil: not known yet).
    public var realtimeGranted: Bool? { guard let thread else { return nil }; let r = OSAtomicAdd32(0, thread.realtime); return r == 0 ? nil : r > 0 }

    private func readLog(_ s: inout gs_snapshot, _ st: EngineState) {
        let n = Int(GS_MAX_VOICES)
        if history.count != n { history = Array(repeating: [], count: n) }
        var h = history
        if st.playing && !state.playing || st.positionBeats + 0.01 < state.positionBeats { h = Array(repeating: [], count: n) }
        let end = s.note_log_end
        if end > logSeen {
            let first = max(logSeen, end > UInt32(GS_NOTE_LOG) ? end - UInt32(GS_NOTE_LOG) : 0)
            withUnsafeBytes(of: &s.note_log) { raw in
                let log = raw.bindMemory(to: gs_note_event.self)
                for q in first..<end {
                    let e = log[Int(q % UInt32(GS_NOTE_LOG))]
                    let v = Int(e.voice)
                    guard v >= 0 && v < n else { continue }
                    if e.on != 0 {
                        h[v].append(NoteSpan(note: e.note, start: e.beats, end: nil))
                    } else if let i = h[v].lastIndex(where: { $0.note == e.note && $0.end == nil }) {
                        h[v][i].end = e.beats
                    }
                }
            }
            logSeen = end
        }
        if !st.playing { for v in 0..<n { for i in h[v].indices where h[v][i].end == nil { h[v][i].end = st.positionBeats } } }
        let keep = st.positionBeats - historyBeats
        for v in 0..<n { h[v].removeAll { ($0.end ?? .infinity) < keep } }
        history = h
    }

    private func poll() {
        var s = gs_snapshot()
        guard gs_host_snapshot(host, &s) == 1 else { return }
        let next = EngineState(s)
        arrived(next)
        readLog(&s, next)
        state = next
        runAudio(next)
        if let p = pendingChange {
            if !next.playing { pendingChange = nil; _ = load(json: p.json, keeping: true) }
            else {
                switch change(p.json, p.section, p.bars, p.inPlace) {
                case .applied: pendingChange = nil
                case .busy: break
                case .refused:                                      // another meter: stop and start again
                    pendingChange = nil
                    if load(json: p.json, keeping: true) { play(); if let sec = p.section { goToSection(sec) } }
                }
            }
        }
    }

    /// Awake with nothing playing, for Ableton Link with Start Stop Sync: another app in the session may start the
    /// music while Numerus is in the background. Set by the app.
    public var keepsAwake = false

    /// The audio engine runs while the music plays (and, on iOS, while following clock or Link's Start Stop Sync,
    /// waiting for Start): it is the preview sound, and it is what lets iOS keep a background-audio app running. It
    /// stops two seconds after the music does, so the last notes ring out and the app can be suspended when idle.
    private func runAudio(_ s: EngineState) {
        #if os(iOS)
        let wanted = s.playing || followsClock || keepsAwake
        #else
        let wanted = s.playing && previewSound
        #endif
        if wanted { audioIdleSince = nil; midi?.preview.setRunning(true); return }
        guard midi?.preview.running == true else { return }
        let since = audioIdleSince ?? Date()
        audioIdleSince = since
        if Date().timeIntervalSince(since) > 2 { midi?.preview.setRunning(false); audioIdleSince = nil }
    }
}
