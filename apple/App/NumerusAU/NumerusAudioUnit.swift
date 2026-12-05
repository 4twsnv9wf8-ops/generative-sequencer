import AudioToolbox
import AVFoundation
import GenSeqKit

/// Numerus as an AUv3 MIDI processor (`aumi`), for AUM, Logic and other hosts: the host's transport plays and
/// stops it, its tempo and beat lead, and the MIDI goes out through the host, to the sample (docs/APPLE.md).
public final class NumerusAudioUnit: AUAudioUnit {
    public let engine = PluginEngine()
    private var outputBus: AUAudioUnitBus!
    private var outputs: AUAudioUnitBusArray!
    private var inputs: AUAudioUnitBusArray!
    /// What the render block reads: set when render resources are allocated, never while rendering.
    private final class Render: @unchecked Sendable {
        var context: AUHostMusicalContextBlock?
        var transport: AUHostTransportStateBlock?
        var sampleRate = 48000.0
    }
    private let r = Render()
    /// The host gives a beat and tempo: its transport leads. Without one, Play and Stop in the plug-in's view.
    public private(set) var hostLeads = false

    public override init(componentDescription: AudioComponentDescription, options: AudioComponentInstantiationOptions = []) throws {
        try super.init(componentDescription: componentDescription, options: options)
        let format = AVAudioFormat(standardFormatWithSampleRate: 48000, channels: 2)!
        outputBus = try AUAudioUnitBus(format: format)
        outputBus.maximumChannelCount = 8
        outputs = AUAudioUnitBusArray(audioUnit: self, busType: .output, busses: [outputBus])
        inputs = AUAudioUnitBusArray(audioUnit: self, busType: .input, busses: [])
        maximumFramesToRender = 4096
        // the macros, for the host to show and automate
        let params = PluginEngine.macroNames.enumerated().map { k, name in
            AUParameterTree.createParameter(withIdentifier: "macro\(k)", name: name.prefix(1).uppercased() + name.dropFirst(),
                                            address: AUParameterAddress(k), min: 0, max: 1, unit: .generic, unitName: nil,
                                            flags: [.flag_IsReadable, .flag_IsWritable, .flag_CanRamp], valueStrings: nil, dependentParameters: nil)
        }
        let tree = AUParameterTree.createTree(withChildren: params)
        let e = engine
        tree.implementorValueObserver = { p, v in e.setMacro(Int(p.address), Double(v)) }
        tree.implementorValueProvider = { p in AUValue(e.macro(Int(p.address))) }
        parameterTree = tree
        if let url = Bundle.main.url(forResource: "reich_phase", withExtension: "json", subdirectory: "presets") { _ = engine.load(url: url, playing: false) }
    }

    public override var outputBusses: AUAudioUnitBusArray { outputs }
    public override var inputBusses: AUAudioUnitBusArray { inputs }
    public override var midiOutputNames: [String] { ["Numerus"] }
    public override var channelCapabilities: [NSNumber]? { [0, 2] }

    public override func allocateRenderResources() throws {
        try super.allocateRenderResources()
        r.context = musicalContextBlock
        r.transport = transportStateBlock
        r.sampleRate = outputBus.format.sampleRate
        hostLeads = musicalContextBlock != nil
        engine.setOutput(midiOutputEventBlock)
    }

    public override func deallocateRenderResources() {
        engine.setOutput(nil)
        super.deallocateRenderResources()
    }

    public override var internalRenderBlock: AUInternalRenderBlock {
        let engine = self.engine, r = self.r
        return { _, timestamp, frames, _, outputData, events, _ in
            for b in UnsafeMutableAudioBufferListPointer(outputData) {   // no sound of its own: silence
                if let d = b.mData { memset(d, 0, Int(b.mDataByteSize)) }
            }
            var e = events
            while let ev = e {
                let type = ev.pointee.head.eventType
                if type == .parameter || type == .parameterRamp {   // automation: at the block's start (the engine takes macros at control rate)
                    let p = ev.pointee.parameter
                    engine.setMacro(Int(p.parameterAddress), Double(p.value))
                } else if type == .MIDI {
                    var m = ev.pointee.MIDI
                    let len = Int(m.length)
                    withUnsafeBytes(of: &m.data) { engine.midiIn(sampleTime: m.eventSampleTime, bytes: $0.baseAddress!.assumingMemoryBound(to: UInt8.self), length: len) }
                }
                e = UnsafePointer(ev.pointee.head.next)
            }
            var transport: (playing: Bool, beat: Double, bpm: Double)?
            var tempo = 0.0, beat = 0.0
            if let context = r.context, context(&tempo, nil, nil, &beat, nil, nil), tempo > 0 {
                var playing = true
                var flags = AUHostTransportStateFlags()
                if let t = r.transport, t(&flags, nil, nil, nil) { playing = flags.contains(.moving) }
                transport = (playing, beat, tempo)
            }
            engine.render(sampleTime: AUEventSampleTime(timestamp.pointee.mSampleTime), frames: frames, sampleRate: r.sampleRate, transport: transport)
            return noErr
        }
    }

    // The scene goes with the host's session.
    public override var fullState: [String: Any]? {
        get {
            var s = super.fullState ?? [:]
            if let j = engine.sceneJSON { s["numerus.scene"] = j }
            s["numerus.macros"] = (0..<PluginEngine.macroCount).map { engine.macro($0) }
            s["numerus.voices"] = engine.state().voices.map { [$0.muted ? 1.0 : 0.0, $0.density, Double($0.octave)] }
            return s
        }
        set {
            super.fullState = newValue
            if let j = newValue?["numerus.scene"] as? String { _ = engine.load(json: j, playing: engine.state().playing) }
            if let vs = newValue?["numerus.voices"] as? [[Double]] {   // after the scene: its voices as they were set
                for (i, v) in vs.enumerated() where v.count == 3 {
                    engine.mute(i, v[0] != 0); engine.setDensity(i, v[1]); engine.setOctave(i, Int(v[2]))
                }
            }
            if let m = newValue?["numerus.macros"] as? [Double] {
                for (k, v) in m.enumerated() where k < PluginEngine.macroCount { parameterTree?.parameter(withAddress: AUParameterAddress(k))?.value = AUValue(v) }
            }
        }
    }
}
