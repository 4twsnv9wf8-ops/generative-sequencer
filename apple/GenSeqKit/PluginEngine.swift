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

    public init() {
        host = gs_host_create()
        out.initialize(to: Output(block: nil, sampleTime: 0, sampleRate: 48000))
    }

    deinit {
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

    public struct State: Sendable {
        public var playing = false, bar = 0, beat = 0.0, beatsPerBar = 4, bpm = 120.0
        public init(playing: Bool = false, bar: Int = 0, beat: Double = 0, beatsPerBar: Int = 4, bpm: Double = 120) {
            self.playing = playing; self.bar = bar; self.beat = beat; self.beatsPerBar = beatsPerBar; self.bpm = bpm
        }
    }
    public func state() -> State {
        var s = gs_snapshot()
        gs_host_snapshot(host, &s)
        return State(playing: s.playing != 0, bar: Int(s.bar), beat: s.beat, beatsPerBar: Int(s.beats_per_bar), bpm: s.bpm)
    }

    // MARK: Render thread

    public func setOutput(_ block: AUMIDIOutputEventBlock?) { out.pointee.block = block }

    /// One render block. `beat`/`bpm`/`playing` from the host's musical context and transport, if it gives them.
    public func render(sampleTime: AUEventSampleTime, frames: AUAudioFrameCount, sampleRate: Double,
                       transport: (playing: Bool, beat: Double, bpm: Double)?) {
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
