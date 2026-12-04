import Foundation
import Combine
import CoreMIDI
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

    init(host: OpaquePointer, midi: MidiIO, periodMs: Double = 2) {
        self.host = host
        self.midi = midi
        self.periodNs = UInt64(periodMs * 1e6)
        stopFlag.initialize(to: 0)
        realtime.initialize(to: 0)
        lateness.initialize(repeating: 0, count: 31)
    }

    deinit {
        stopFlag.deallocate()
        lateness.deallocate()
        realtime.deallocate()
    }

    func start() {
        let t = Thread { [host, midi, periodNs, stopFlag, lateness, realtime] in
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
                gs_host_process(host, now, sink, ctx)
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
        public init(step: Int64 = 0, notes: [UInt8] = [], muted: Bool = false, channel: Int = 1) {
            self.step = step; self.notes = notes; self.muted = muted; self.channel = channel
        }
    }

    init() {}

    init(_ s: gs_snapshot) {
        playing = s.playing != 0
        bpm = s.bpm
        bar = Int(s.bar); beat = s.beat; beatsPerBar = Int(s.beats_per_bar)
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
            return VoiceState(step: v.step, notes: notes, muted: v.muted != 0, channel: Int(v.channel))
        }
        lateEvents = Int(s.late_events)
    }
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
    @Published public var selectedDestinations: Set<MIDIUniqueID> = [] {
        didSet { midi.setDestinations(selectedDestinations) }
    }
    @Published public private(set) var lastError: String?

    private let host: OpaquePointer
    public let midi: MidiIO
    private let thread: RenderThread
    private var timer: Timer?

    public init(lookaheadMs: Double = 15) throws {
        host = gs_host_create()
        midi = try MidiIO()
        gs_host_set_lookahead_ms(host, lookaheadMs)
        thread = RenderThread(host: host, midi: midi)
        let h = host
        midi.onInput = { ns, bytes in bytes.withUnsafeBufferPointer { gs_host_midi_in(h, ns, 0, $0.baseAddress, Int32($0.count)) } }
        midi.onSetupChanged = { [weak self] in Task { @MainActor in self?.refreshDestinations() } }
        refreshDestinations()
        thread.start()
        timer = Timer.scheduledTimer(withTimeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.poll() }
        }
    }

    deinit {
        thread.stop()
        timer?.invalidate()
        // the render thread may still be inside gs_host_process for one period: the host is left to the process's end
    }

    // MARK: Scenes

    @discardableResult
    public func load(url: URL) -> Bool {
        load { err, n in gs_host_load_file(host, url.path, err, n) }
    }

    @discardableResult
    public func load(json: String) -> Bool {
        load { err, n in gs_host_load_json(host, json, err, n) }
    }

    private func load(_ body: (UnsafeMutablePointer<CChar>, Int32) -> Int32) -> Bool {
        if state.playing { stop(); Thread.sleep(forTimeInterval: 0.02) }   // the render thread takes the stop
        var err = [CChar](repeating: 0, count: 512)
        let ok = err.withUnsafeMutableBufferPointer { body($0.baseAddress!, Int32($0.count)) } == 1
        if ok {
            sceneName = String(cString: gs_host_scene_name(host))
            voices = (0..<Int(gs_host_voice_count(host))).map {
                VoiceInfo(index: $0, id: String(cString: gs_host_voice_id(host, Int32($0))), name: String(cString: gs_host_voice_name(host, Int32($0))))
            }
            sections = (0..<Int(gs_host_form_section_count(host))).map {
                (String(cString: gs_host_form_section_name(host, Int32($0))), Int(gs_host_form_section_bars(host, Int32($0))))
            }
            lastError = nil
        } else {
            lastError = String(cString: err)
        }
        return ok
    }

    // MARK: Transport and controls

    public func play() { gs_host_play(host) }
    public func stop() { gs_host_stop(host) }
    public func setTempo(_ bpm: Double) { gs_host_set_tempo(host, bpm) }
    public func setMacro(_ k: Int, _ value: Double) { gs_host_set_macro(host, Int32(k), value) }
    /// Sets a macro's modulator (nil: every macro). Depth 0 or beats 0 turns it off.
    public func setLFO(macro: Int?, _ lfo: EngineState.MacroLFO) {
        gs_host_macro_lfo(host, Int32(macro ?? -1), Int32(lfo.shape.rawValue), lfo.beats, lfo.depth)
    }
    public func recordAutomation(macro: Int?, bars: Int) { gs_host_auto_record(host, Int32(macro ?? -1), Int32(bars)) }
    public func automation(macro: Int?, _ op: AutomationOp) { gs_host_auto_lane(host, Int32(macro ?? -1), op.rawValue) }
    public func goToSection(_ s: Int?) { gs_host_form_goto(host, Int32(s ?? -1)) }
    public func setMuted(voice: Int, _ muted: Bool) { gs_host_mute(host, Int32(voice), muted ? 1 : 0) }

    public enum AutomationOp: Int32 { case stop = 0, play = 1, clear = 2 }

    public func refreshDestinations() {
        destinations = MidiIO.availableDestinations()
        midi.connectAllSources()
        midi.setDestinations(selectedDestinations)
    }

    /// Wake-up lateness of the render thread so far: counts by 100 µs bucket (the last: 3 ms or more).
    public func wakeLateness() -> [UInt32] { (0..<31).map { thread.lateness[$0] } }
    /// Whether the scheduler granted the render thread its real-time policy (nil: not known yet).
    public var realtimeGranted: Bool? { let r = OSAtomicAdd32(0, thread.realtime); return r == 0 ? nil : r > 0 }

    private func poll() {
        var s = gs_snapshot()
        if gs_host_snapshot(host, &s) == 1 { state = EngineState(s) }
    }
}
