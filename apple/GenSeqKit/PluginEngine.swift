import AudioToolbox
import Foundation
import GenSeqCore

/// The engine inside a plug-in (the AUv3 MIDI processor, docs/APPLE.md): the plug-in host's render blocks drive it,
/// with its transport, beat and tempo, and the MIDI goes out through the host's MIDI output block, sample-accurate.
///
/// `render` and `midiIn` are called on the host's render thread and never allocate; the rest on the interface.
public final class PluginEngine: @unchecked Sendable {
    private let host: OpaquePointer
    private struct Output { var block: AUMIDIOutputEventBlock?; var sampleTime: AUEventSampleTime; var sampleRate: Double }
    private let out = UnsafeMutablePointer<Output>.allocate(capacity: 1)
    /// The macros as the host's parameters set them (NaN: not set, the scene's own), written from any thread;
    /// only the render thread sends them to the engine, so its command queue keeps one producer.
    public static let macroCount = Int(GS_MACROS)
    public static let maxVoices = Int(GS_MAX_VOICES)
    public static let macroNames: [String] = (0..<macroCount).map { String(cString: gs_macro_name(Int32($0))) }
    private let macroWant = UnsafeMutablePointer<Double>.allocate(capacity: PluginEngine.macroCount)
    private let macroSent = UnsafeMutablePointer<Double>.allocate(capacity: PluginEngine.macroCount)   // render thread
    private let loads = UnsafeMutablePointer<Int>.allocate(capacity: 2)   // [0] scenes loaded (interface), [1] as the render thread saw
    /// Requests from the view (mute, a voice's settings, a section): the render thread carries them out, so
    /// the engine's command queue keeps one producer. A lock the view holds only to append; the render thread
    /// only tries it, and leaves the requests to the next block if it is held.
    private struct Request { var kind: Int32, a: Int32, b: Int32, c: Int32 }
    private let reqs = UnsafeMutablePointer<Request>.allocate(capacity: 64)
    private let reqCount = UnsafeMutablePointer<Int>.allocate(capacity: 1)
    private let reqLock = UnsafeMutablePointer<os_unfair_lock>.allocate(capacity: 1)
    private let snapLock = UnsafeMutablePointer<os_unfair_lock>.allocate(capacity: 1)   // the snapshot has one reader at a time

    public init() {
        host = gs_host_create()
        out.initialize(to: Output(block: nil, sampleTime: 0, sampleRate: 48000))
        macroWant.initialize(repeating: .nan, count: Self.macroCount)
        macroSent.initialize(repeating: .nan, count: Self.macroCount)
        loads.initialize(repeating: 0, count: 2)
        reqCount.initialize(to: 0)
        reqLock.initialize(to: os_unfair_lock())
        snapLock.initialize(to: os_unfair_lock())
    }

    deinit {
        macroWant.deallocate(); macroSent.deallocate(); loads.deallocate()
        reqs.deallocate(); reqCount.deallocate(); reqLock.deallocate(); snapLock.deallocate()
        out.deinitialize(count: 1)
        out.deallocate()
        gs_host_destroy(host)
    }

    // MARK: Interface

    /// The scene file playing (as loaded), what the plug-in's state keeps.
    public private(set) var sceneJSON: String?
    public var sceneName: String { String(cString: gs_host_scene_name(host)) }

    public enum Loaded: Equatable { case loaded, waiting, failed(String) }

    /// A scene in place of the one playing: while the host plays, it comes in at the next bar line without
    /// stopping; `.waiting` if the last change is still arriving (try again shortly).
    public func load(json: String, playing: Bool) -> Loaded {
        var err = [CChar](repeating: 0, count: 512)
        let ok: Int32
        if playing && sceneJSON != nil {
            ok = gs_host_change_json(host, json, -1, &err, Int32(err.count))
            if ok == 0 && String(cString: err).contains("still arriving") { return .waiting }
        } else {
            var loaded = gs_host_load_json(host, json, &err, Int32(err.count))
            if loaded == 0 && sceneJSON != nil && String(cString: err).contains("stop the transport") {   // the host has just started
                loaded = gs_host_change_json(host, json, -1, &err, Int32(err.count))
                if loaded == 0 && String(cString: err).contains("still arriving") { return .waiting }
            }
            ok = loaded
        }
        guard ok != 0 else { return .failed(String(cString: err)) }
        sceneJSON = json
        gs_atomic_add_long(loads, 1)                     // a new scene forgets the hand's macros: send them again
        return .loaded
    }

    /// Resolves a scene file (a variant merged over its base) and loads it.
    public func load(url: URL, playing: Bool) -> Loaded {
        var err = [CChar](repeating: 0, count: 512)
        guard let p = gs_scene_resolve_file(url.path, &err, Int32(err.count)) else { return .failed(String(cString: err)) }
        defer { gs_free(p) }
        return load(json: String(cString: p), playing: playing)
    }

    /// Without a transport from the host: play and stop by hand, at the scene's tempo.
    public func play() { gs_host_play(host) }
    public func stop() { gs_host_stop(host) }

    public struct Voice: Sendable, Equatable {
        public var muted = false
        public var density = 1.0                     // 0 … 2, 1 as written
        public var octave = 0                        // −3 … 3
        public var engine = ""                       // "markov", "cellular" … (gs_engine_name)
        public init() {}
    }
    public struct State: Sendable {
        public var playing = false, bar = 0, beat = 0.0, beatsPerBar = 4, bpm = 120.0
        public var beatUnit = 4
        public var barQuarters: Double { Double(max(1, beatsPerBar)) * 4 / Double(beatUnit == 8 ? 8 : 4) }
        public var macros = [Double](repeating: 0.5, count: PluginEngine.macroCount)   // as the music hears them, 0 … 1
        public var voices: [Voice] = []
        public var formSection = -1                  // −1: no form
        public var formBar = 0, formEnded = false
        public var macrosLive = [Double](repeating: 0.5, count: PluginEngine.macroCount)   // with modulation, now
        public var formTarget = [Double?](repeating: nil, count: PluginEngine.macroCount)  // where the form takes each
        public var tonic = 0, scale = 0, chordRoot = -1, chordPitchClasses: UInt16 = 0
        public var positionBeats = 0.0
        public init(playing: Bool = false, bar: Int = 0, beat: Double = 0, beatsPerBar: Int = 4, bpm: Double = 120) {
            self.playing = playing; self.bar = bar; self.beat = beat; self.beatsPerBar = beatsPerBar; self.bpm = bpm
        }
    }

    /// The scene's voices and form, as loaded (interface).
    public var voiceNames: [String] { (0..<Int(gs_host_voice_count(host))).map { String(cString: gs_host_voice_name(host, Int32($0))) } }
    public var sections: [(name: String, bars: Int)] {
        (0..<Int(gs_host_form_section_count(host))).map { (String(cString: gs_host_form_section_name(host, Int32($0))), Int(gs_host_form_section_bars(host, Int32($0)))) }
    }
    public func mute(_ v: Int, _ on: Bool) { request(Request(kind: 0, a: Int32(v), b: on ? 1 : 0, c: 0)) }
    public func setDensity(_ v: Int, _ d: Double) { request(Request(kind: 1, a: Int32(v), b: 0, c: Int32((min(2, max(0, d)) * 1000).rounded()))) }
    public func setOctave(_ v: Int, _ o: Int) { request(Request(kind: 1, a: Int32(v), b: 1, c: Int32(min(3, max(-3, o))))) }
    public func goToSection(_ i: Int) { request(Request(kind: 2, a: Int32(i), b: 0, c: 0)) }
    private func request(_ r: Request) {
        os_unfair_lock_lock(reqLock)
        if reqCount.pointee < 64 { reqs[reqCount.pointee] = r; reqCount.pointee += 1 }
        os_unfair_lock_unlock(reqLock)
    }

    /// A macro from the host's parameter (any thread, the render thread included): sent at the next render block.
    public func setMacro(_ k: Int, _ v: Double) {
        guard k >= 0 && k < Self.macroCount else { return }
        gs_atomic_store_double(macroWant + k, min(1, max(0, v)))
    }
    /// The value the host (or the hand) has set this macro to, if it has.
    public func macroSet(_ k: Int) -> Double? {
        guard k >= 0 && k < Self.macroCount else { return nil }
        let w = gs_atomic_load_double(macroWant + k)
        return w.isNaN ? nil : w
    }
    /// What the host's parameter reads: the value set, else the scene's.
    public func macro(_ k: Int) -> Double {
        guard k >= 0 && k < Self.macroCount else { return 0.5 }
        let w = gs_atomic_load_double(macroWant + k)
        return w.isNaN ? state().macros[k] : w
    }
    public static func scaleName(_ i: Int) -> String { String(cString: gs_scale_name(Int32(i))) }

    public func state() -> State { var seen = UInt32.max; return state(notesAfter: &seen) { _, _, _, _ in } }

    /// The state, and each note that started or ended since `seen` (voice, note, on, beats), oldest first;
    /// `seen` moves on. For drawing what the voices play.
    public func state(notesAfter seen: inout UInt32, _ note: (Int, UInt8, Bool, Double) -> Void) -> State {
        var s = gs_snapshot()
        os_unfair_lock_lock(snapLock)
        gs_host_snapshot(host, &s)
        os_unfair_lock_unlock(snapLock)
        let end = s.note_log_end
        if seen == .max || seen > end { seen = end }
        if end > seen {
            let first = max(seen, end > UInt32(GS_NOTE_LOG) ? end - UInt32(GS_NOTE_LOG) : 0)
            withUnsafeBytes(of: &s.note_log) { raw in
                let log = raw.bindMemory(to: gs_note_event.self)
                for q in first..<end {
                    let e = log[Int(q % UInt32(GS_NOTE_LOG))]
                    note(Int(e.voice), e.note, e.on != 0, e.beats)
                }
            }
            seen = end
        }
        var st = State(playing: s.playing != 0, bar: Int(s.bar), beat: s.beat, beatsPerBar: Int(s.beats_per_bar), bpm: s.bpm)
        st.beatUnit = s.beat_unit == 8 ? 8 : 4
        var m = s.macros
        st.macros = withUnsafeBytes(of: &m) { Array($0.bindMemory(to: Int16.self)).map { Double($0) / 1000 } }
        var vs = s.voices
        let n = max(0, min(Int(GS_MAX_VOICES), Int(s.voice_count)))
        st.voices = withUnsafeBytes(of: &vs) { raw in
            Array(raw.bindMemory(to: gs_voice_state.self).prefix(n)).map { v in
                var o = Voice(); o.muted = v.muted != 0; o.density = Double(v.density) / 1000; o.octave = Int(v.octave)
                o.engine = String(cString: gs_engine_name(Int32(v.engine))); return o
            }
        }
        st.formSection = Int(s.form_section)
        st.formBar = Int(s.form_bar); st.formEnded = s.form_ended != 0
        var ml = s.macros_live
        st.macrosLive = withUnsafeBytes(of: &ml) { Array($0.bindMemory(to: Int16.self)).map { Double($0) / 1000 } }
        var ft = s.form_target
        st.formTarget = withUnsafeBytes(of: &ft) { Array($0.bindMemory(to: Int16.self)).map { $0 < 0 ? nil : Double($0) / 1000 } }
        st.tonic = Int(s.tonic); st.scale = Int(s.scale); st.chordRoot = Int(s.chord_root); st.chordPitchClasses = s.chord_pcs
        st.positionBeats = s.position_beats
        return st
    }

    // MARK: Render thread

    public func setOutput(_ block: AUMIDIOutputEventBlock?) { out.pointee.block = block }

    /// One render block. `beat`/`bpm`/`playing` from the host's musical context and transport, if it gives them.
    public func render(sampleTime: AUEventSampleTime, frames: AUAudioFrameCount, sampleRate: Double,
                       transport: (playing: Bool, beat: Double, bpm: Double)?) {
        let loaded = gs_atomic_load_long(loads)
        if loads[1] != loaded {                          // a scene came: the host's macros go on it again
            loads[1] = loaded
            macroSent.update(repeating: .nan, count: Self.macroCount)
        }
        if os_unfair_lock_trylock(reqLock) {
            for i in 0..<reqCount.pointee {
                let r = reqs[i]
                switch r.kind {
                case 0: _ = gs_host_mute(host, r.a, r.b)
                case 1: _ = gs_host_voice_set(host, r.a, r.b, r.c)
                default: _ = gs_host_form_goto(host, r.a)
                }
            }
            reqCount.pointee = 0
            os_unfair_lock_unlock(reqLock)
        }
        for k in 0..<Self.macroCount {
            let w = gs_atomic_load_double(macroWant + k)
            if !w.isNaN && w != macroSent[k] { if gs_host_set_macro(host, Int32(k), w) != 0 { macroSent[k] = w } }
        }
        out.pointee.sampleTime = sampleTime
        out.pointee.sampleRate = sampleRate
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
            let o = ctx.assumingMemoryBound(to: Output.self)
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

    /// MIDI from the host (a keyboard into a Markov voice, say), `offset` samples into the coming block.
    public func midiIn(sampleTime: AUEventSampleTime, bytes: UnsafePointer<UInt8>, length: Int) {
        let ns = UInt64(Double(max(0, sampleTime)) * 1e9 / out.pointee.sampleRate) + 1_000_000_000   // the host's sample clock, as gs_host_process_block counts it
        gs_host_midi_in(host, ns, 0, bytes, Int32(length))
    }
}
