import AudioToolbox
import AVFoundation
import GenSeqKit
import Combine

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
        /// A piece's sequencer: set once, on the main thread, before `pieceOn` first turns 1; never set again.
        var pieceSeq: Sequencer?
        /// 1 while a piece plays (the render blocks go to its sequencer), 0 while a scene does.
        let pieceOn = UnsafeMutablePointer<Int32>.allocate(capacity: 1)
        init() { pieceOn.initialize(to: 0) }
        deinit { pieceOn.deallocate() }
    }
    private let r = Render()
    /// The host gives a beat and tempo: its transport leads. Without one, Play and Stop in the plug-in's view.
    public private(set) var hostLeads = false
    /// The piece playing, made in the app (nil: a scene plays). It goes with the host's session.
    @MainActor private(set) var piecePlayer: PiecePlayer?
    private var midiOut: AUMIDIOutputEventBlock?

    /// A piece from the app, in place of the scene: it plays from the next bar line if the host is playing.
    @MainActor func play(piece: ComposeModel.Piece) {
        let seq: Sequencer
        if let s = r.pieceSeq { seq = s } else {
            seq = Sequencer(hostedBy: midiOut)
            r.pieceSeq = seq
        }
        piecePlayer = PiecePlayer(piece: piece, seq: seq, engine: engine)
        OSAtomicCompareAndSwap32Barrier(0, 1, r.pieceOn)
        Self.shared?.set(piece.name, forKey: Self.lastPieceKey)
    }
    private static let shared = UserDefaults(suiteName: "group.studio.numerus")
    private static let lastPieceKey = "plugin.lastPiece"
    /// The host's session gave the plug-in its scene or piece: what it opens with is the session's, not the last piece.
    @MainActor private(set) var restored = false
    /// A scene was chosen in the view.
    @MainActor var sceneChosen = false
    /// A new instance opens with the piece last played in any instance (or, with none, the newest piece). False when
    /// there is no piece to open, or the session or the musician already chose what plays.
    @MainActor @discardableResult func openLastPiece() -> Bool {
        guard piecePlayer == nil, !restored, !sceneChosen else { return piecePlayer != nil }
        let pieces = ComposeModel.sharedPieces()
        let name = Self.shared?.string(forKey: Self.lastPieceKey)
        guard let p = pieces.first(where: { $0.name == name }) ?? pieces.first else { return false }
        play(piece: p)
        return true
    }
    /// A scene again (the scene's engine takes the render blocks back).
    @MainActor func leavePiece() {
        OSAtomicCompareAndSwap32Barrier(1, 0, r.pieceOn)
        r.pieceSeq?.stop()
        piecePlayer = nil
    }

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
        // a piece, not that scene, unless the host's session says otherwise (its state, if any, comes in after this)
        DispatchQueue.main.async { [weak self] in MainActor.assumeIsolated { _ = self?.openLastPiece() } }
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
        midiOut = midiOutputEventBlock
        engine.setOutput(midiOutputEventBlock)
        r.pieceSeq?.setHostedOutput(midiOutputEventBlock)
    }

    public override func deallocateRenderResources() {
        engine.setOutput(nil)
        r.pieceSeq?.setHostedOutput(nil)
        midiOut = nil
        super.deallocateRenderResources()
    }

    public override var internalRenderBlock: AUInternalRenderBlock {
        let engine = self.engine, r = self.r
        return { _, timestamp, frames, _, outputData, events, _ in
            for b in UnsafeMutableAudioBufferListPointer(outputData) {   // no sound of its own: silence
                if let d = b.mData { memset(d, 0, Int(b.mDataByteSize)) }
            }
            let piece = OSAtomicAdd32Barrier(0, r.pieceOn) != 0 ? r.pieceSeq : nil
            var e = events
            while let ev = e {
                let type = ev.pointee.head.eventType
                if type == .parameter || type == .parameterRamp {   // automation: at the block's start (the engine takes macros at control rate)
                    let p = ev.pointee.parameter                    // (a piece takes them from here too, on the main thread)
                    engine.setMacro(Int(p.parameterAddress), Double(p.value))
                } else if type == .MIDI {
                    var m = ev.pointee.MIDI
                    let len = Int(m.length)
                    withUnsafeBytes(of: &m.data) {
                        let b = $0.baseAddress!.assumingMemoryBound(to: UInt8.self)
                        if let piece { piece.hostedMidiIn(sampleTime: m.eventSampleTime, sampleRate: r.sampleRate, bytes: b, length: len) }
                        else { engine.midiIn(sampleTime: m.eventSampleTime, bytes: b, length: len) }
                    }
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
            let at = AUEventSampleTime(timestamp.pointee.mSampleTime)
            if let piece { piece.renderBlock(sampleTime: at, frames: frames, sampleRate: r.sampleRate, transport: transport) }
            else { engine.render(sampleTime: at, frames: frames, sampleRate: r.sampleRate, transport: transport) }
            return noErr
        }
    }

    // The scene, or the piece, goes with the host's session.
    public override var fullState: [String: Any]? {
        get {
            var s = super.fullState ?? [:]
            let read = { MainActor.assumeIsolated { [weak self] in (self?.piecePlayer?.piece, self?.piecePlayer?.model.direction.at) } }
            let (piece, direction) = Thread.isMainThread ? read() : DispatchQueue.main.sync(execute: read)
            if let p = piece, let d = try? JSONEncoder().encode(p) { s["numerus.piece"] = d }
            if piece != nil, let at = direction { s["numerus.direction"] = at }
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
            let piece = (newValue?["numerus.piece"] as? Data).flatMap { try? JSONDecoder().decode(ComposeModel.Piece.self, from: $0) }
            let direction = newValue?["numerus.direction"] as? [Double]
            let fromSession = newValue?["numerus.scene"] != nil || piece != nil
            let apply = { [weak self] in
                MainActor.assumeIsolated {
                    guard let self else { return }
                    if fromSession { self.restored = true }
                    if let piece {
                        self.play(piece: piece)
                        if let direction, let p = self.piecePlayer {   // the axes where the session left them
                            for a in DirectionAxis.allCases where direction.indices.contains(a.rawValue) {
                                p.model.setAxis(a, direction[a.rawValue], p.seq)
                            }
                        }
                    } else if self.piecePlayer != nil { self.leavePiece() }
                }
            }
            if Thread.isMainThread { apply() } else { DispatchQueue.main.async(execute: apply) }
        }
    }
}

/// A piece from the app, playing in the plug-in: the app's own model of it (its sections, processes, key motion and
/// players coming in) on a sequencer the host's render blocks drive. It hears the engine as the app's ComposeDriver
/// does: each bar line, each cycle of a process, each new scene.
@MainActor final class PiecePlayer: ObservableObject {
    let piece: ComposeModel.Piece
    let seq: Sequencer
    let model = ComposeModel()
    private let engine: PluginEngine
    private var watch: AnyCancellable?
    private var bar = -1, playing = false
    private var ticks: [Int] = [], pending: [Bool] = []
    private var generation: UInt32 = 0, ids: [String] = []
    private var macrosSent = [Double?](repeating: nil, count: PluginEngine.macroCount)

    init(piece: ComposeModel.Piece, seq: Sequencer, engine: PluginEngine) {
        self.piece = piece
        self.seq = seq
        self.engine = engine
        model.begin(piece, seq)
        playing = seq.state.playing
        bar = seq.state.bar
        watch = seq.$state.sink { [weak self] s in
            DispatchQueue.main.async { MainActor.assumeIsolated { self?.heard(s) } }   // after the sequencer's state is set
        }
    }

    private func heard(_ s: EngineState) {
        let c = s.voices.map(\.cycles), p = s.voices.map(\.varPending)
        if c != ticks || p != pending { ticks = c; pending = p; model.tick(seq) }
        if s.bar != bar { bar = s.bar; model.barTick(seq) }
        if s.playing != playing { playing = s.playing; if !s.playing { model.hostStopped(seq) } }
        let v = seq.voices.map(\.id)
        if s.sceneGeneration != generation || v != ids { generation = s.sceneGeneration; ids = v; model.sync(seq) }
        for k in 0..<PluginEngine.macroCount {                          // the host's macros (its automation, its knobs)
            if let w = engine.macroSet(k), w != macrosSent[k] { macrosSent[k] = w; seq.setMacro(k, w) }
        }
    }
}
