import CoreAudioKit
import SwiftUI
import GenSeqKit

/// The plug-in's factory and view. The view is the app's Performance page as far as a plug-in can have it
/// (docs/APPLE.md): the same palette, type and controls (Theme.swift is shared), and a Scenes page.
public final class AudioUnitViewController: AUViewController, AUAudioUnitFactory {
    private var audioUnit: NumerusAudioUnit?

    nonisolated public func createAudioUnit(with componentDescription: AudioComponentDescription) throws -> AUAudioUnit {
        let au = try NumerusAudioUnit(componentDescription: componentDescription, options: [])
        DispatchQueue.main.async { [weak self] in
            MainActor.assumeIsolated {
                self?.audioUnit = au
                self?.show()
            }
        }
        return au
    }

    public override func viewDidLoad() {
        super.viewDidLoad()
        preferredContentSize = CGSize(width: 900, height: 680)
        show()
    }

    private func show() {
        guard isViewLoaded, children.isEmpty, let au = audioUnit else { return }
        let host = UIHostingController(rootView: PluginRoot(model: PluginModel(au: au)))
        addChild(host)
        host.view.frame = view.bounds
        host.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(host.view)
        host.didMove(toParent: self)
    }
}

/// What a voice played over the last bars, for its roll.
struct Span: Equatable { let note: UInt8; let start: Double; var end: Double? }

@MainActor
final class PluginModel: ObservableObject {
    let au: NumerusAudioUnit
    @Published var scenes: [Preset] = []
    @Published var state = PluginEngine.State()
    @Published var sceneName = ""
    @Published var voiceNames: [String] = []
    @Published var sections: [(name: String, bars: Int)] = []
    @Published var history: [[Span]] = []
    @Published var message: String?
    @Published var page = 0                                    // 0 performance, 1 scenes
    private var seen = UInt32.max
    private var timer: Timer?

    init(au: NumerusAudioUnit) {
        self.au = au
        reloadScenes()
        sceneName = au.engine.sceneName
        let t = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.poll() }
        }
        RunLoop.main.add(t, forMode: .common)                  // and while a slider or a list is being dragged
        timer = t
    }

    deinit { timer?.invalidate() }

    func reloadScenes() {
        scenes = PresetLibrary.shared() + PresetLibrary.bundled()
        pieces = ComposeModel.sharedPieces()
    }
    /// The pieces saved in the app (its copies in the App Group), newest first.
    @Published var pieces: [ComposeModel.Piece] = []
    /// A piece from the app, in place of the scene: from the next bar line while the host plays.
    func choose(piece p: ComposeModel.Piece) {
        au.play(piece: p)
        message = nil
        page = 0
    }

    /// The scene playing, as the library knows it (title, tags), if it is one of them.
    var current: Preset? { scenes.first { $0.name == sceneName } }

    private func poll() {
        let was = state
        var h = history
        if h.count != PluginEngine.maxVoices { h = Array(repeating: [], count: PluginEngine.maxVoices) }
        let next = au.engine.state(notesAfter: &seen) { v, note, on, beats in
            guard v >= 0 && v < h.count else { return }
            if on { h[v].append(Span(note: note, start: beats, end: nil)) }
            else if let i = h[v].lastIndex(where: { $0.note == note && $0.end == nil }) { h[v][i].end = beats }
        }
        if next.playing && !was.playing || next.positionBeats + 0.01 < was.positionBeats {   // started again, or jumped back
            h = h.map { $0.filter { $0.start >= next.positionBeats - 0.01 } }
        }
        if !next.playing { for v in h.indices { for i in h[v].indices where h[v][i].end == nil { h[v][i].end = next.positionBeats } } }
        let keep = next.positionBeats - 24
        for v in h.indices { h[v].removeAll { ($0.end ?? .infinity) < keep } }
        history = h
        state = next
        let name = au.engine.sceneName
        if name != sceneName || voiceNames.count != next.voices.count {   // a scene came in: its voices and form
            if name != sceneName { history = Array(repeating: [], count: PluginEngine.maxVoices) }   // the old voices' notes go
            sceneName = name
            voiceNames = au.engine.voiceNames
            sections = au.engine.sections
        }
    }

    func choose(_ p: Preset, tries: Int = 20) {
        au.sceneChosen = true
        if au.piecePlayer != nil { au.leavePiece() }           // a scene again: the piece stops where it is
        switch au.engine.load(url: p.url, playing: state.playing) {
        case .loaded:                                          // its voices, form and name: the next poll takes them all
            message = nil; sceneName = ""; page = 0
        case .waiting:
            guard tries > 0 else { message = "The last change is still arriving"; return }
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { MainActor.assumeIsolated { self.choose(p, tries: tries - 1) } }
        case .failed(let e): message = e
        }
    }

    /// Through the parameter, so the host hears of it (and records it as automation if it is recording).
    func setMacro(_ k: Int, _ v: Double) {
        au.parameterTree?.parameter(withAddress: AUParameterAddress(k))?.setValue(AUValue(min(1, max(0, v))), originator: nil)
    }
}

// MARK: The window

struct PluginRoot: View {
    @ObservedObject var model: PluginModel
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        let c = scheme == .dark ? Palette.dark : Palette.light
        FitWidth(design: 900, least: 0.55) {
            VStack(spacing: 0) {
                PluginTopBar(model: model)
                Rectangle().fill(c.rule).frame(height: 1)
                if model.page == 1 { PluginScenes(model: model) }
                else if let p = model.au.piecePlayer { PluginPiece(model: model, player: p, compose: p.model, seq: p.seq) }
                else { PluginPerformance(model: model) }
            }
            .background(c.ground)
        }
        .background(c.ground.ignoresSafeArea())
        .environment(\.palette, c)
        .tint(c.accent)
        .onAppear {
            model.reloadScenes()                              // the app may have saved a piece or scene since
            // a new instance opens with a piece: the last played, else the newest; with none, the Library
            if !model.au.openLastPiece() && model.au.piecePlayer == nil && !model.au.restored && !model.au.sceneChosen { model.page = 1 }
        }
    }
}

private struct PluginTopBar: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c

    var body: some View {
        HStack(alignment: .center, spacing: 0) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text("numerus").font(Typeface.text(22, .semibold)).foregroundStyle(c.ink)
                Text("plug-in").font(Typeface.text(13)).foregroundStyle(c.quiet)
            }
            Spacer()
            HStack(spacing: 28) {
                tab(model.au.piecePlayer == nil ? "Scene" : "Piece", 0)
                tab("Library", 1)
            }
            Spacer()
            if let seq = model.au.piecePlayer?.seq { PieceHostStatus(leads: model.au.hostLeads, seq: seq) }
            else {
                Text(model.au.hostLeads ? (model.state.playing ? "with the host" : "waiting for the host to play") : "no host transport")
                    .font(Typeface.text(14)).foregroundStyle(c.quiet)
            }
        }
        .padding(.horizontal, 24).frame(height: 60)
    }

    private func tab(_ title: String, _ i: Int) -> some View {
        Button { model.page = i } label: {
            VStack(spacing: 4) {
                Text(title).font(Typeface.text(16, model.page == i ? .medium : .regular)).foregroundStyle(model.page == i ? c.ink : c.quiet)
                Rectangle().fill(model.page == i ? c.accent : Color.clear).frame(height: 2)
            }
            .fixedSize().frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

// MARK: Performance

private struct PluginPerformance: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c

    var body: some View {
        ScrollView(.vertical) {
            VStack(alignment: .leading, spacing: 26) {
                PluginHeader(model: model)
                if let m = model.message { Text(m).font(Typeface.text(14)).foregroundStyle(c.accent) }
                if !model.sections.isEmpty { PluginForm(model: model) }
                PluginVoices(model: model)
                PluginFaders(model: model)
            }
            .padding(.horizontal, 24).padding(.vertical, 20)
        }
    }
}

private struct PluginHeader: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c
    private static let pcNames = ["C", "D♭", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]
    private static let numerals = ["I", "♭II", "II", "♭III", "III", "IV", "♯IV", "V", "♭VI", "VI", "♭VII", "VII"]

    var body: some View {
        let s = model.state
        HStack(alignment: .bottom, spacing: 0) {
            VStack(alignment: .leading, spacing: 6) {
                Button { model.page = 1 } label: {
                    HStack(alignment: .firstTextBaseline, spacing: 10) {
                        Text(model.current?.title ?? (model.sceneName.isEmpty ? "Choose a scene" : model.sceneName))
                            .font(Typeface.title(34)).foregroundStyle(c.ink).lineLimit(1).minimumScaleFactor(0.6)
                        Image(systemName: "chevron.down").font(.system(size: 13, weight: .semibold)).foregroundStyle(c.quiet)
                    }
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Scene: \(model.sceneName). Choose another")
                if let p = model.current {
                    Text(p.tags.joined(separator: " · ")).font(Typeface.text(14)).foregroundStyle(c.quiet).lineLimit(1)
                }
            }
            Spacer(minLength: 24)
            HStack(alignment: .bottom, spacing: 30) {
                if !model.au.hostLeads {
                    Button { s.playing ? model.au.engine.stop() : model.au.engine.play() } label: {
                        ZStack {
                            Rectangle().fill(s.playing ? c.ink : Color.clear)
                            Rectangle().strokeBorder(c.ink, lineWidth: 1.5)
                            Image(systemName: s.playing ? "stop.fill" : "play.fill").font(.system(size: 20))
                                .foregroundStyle(s.playing ? c.ground : c.ink)
                        }
                        .frame(width: 56, height: 56)
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(s.playing ? "Stop" : "Play")
                }
                readout(model.au.hostLeads ? "tempo · host" : "tempo") {
                    Text(String(format: "%.0f", s.bpm)).font(Typeface.number(34)).foregroundStyle(c.ink).frame(minWidth: 72, alignment: .leading)
                }
                readout("bar · beat") {
                    Text(String(format: "%d·%d", s.bar + 1, Int(s.beat * Double(s.beatUnit) / 4) + 1)).font(Typeface.number(34)).foregroundStyle(c.ink)
                        .frame(minWidth: 96, alignment: .leading)
                }
                readout("\(Self.pcNames[((s.tonic % 12) + 12) % 12]) \(PluginEngine.scaleName(s.scale).lowercased())") {
                    Text(chord(s)).font(Typeface.number(34)).foregroundStyle(c.accent).frame(minWidth: 70, alignment: .leading)
                }
            }
        }
    }

    private func readout<V: View>(_ label: String, @ViewBuilder _ v: () -> V) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            v()
            Text(label).font(Typeface.text(13)).foregroundStyle(c.quiet)
        }
    }

    private func chord(_ s: PluginEngine.State) -> String {
        guard s.chordRoot >= 0 else { return "–" }
        let r = s.chordRoot % 12
        let has = { (i: Int) in (s.chordPitchClasses >> UInt16((r + i) % 12)) & 1 == 1 }
        var n = Self.numerals[(r - s.tonic % 12 + 12) % 12]
        if has(3) && !has(4) { n = n.lowercased() }
        return n
    }
}

/// The scene's sections in proportion, with where the music is. Tap a section to go to it.
private struct PluginForm: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c

    var body: some View {
        let s = model.state
        let total = max(1, model.sections.map(\.bars).reduce(0, +))
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text("Form").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Text(status(s)).font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.leading, 8)
            }
            GeometryReader { g in
                HStack(spacing: 0) {
                    ForEach(Array(model.sections.enumerated()), id: \.offset) { i, sec in
                        let w = g.size.width * CGFloat(sec.bars) / CGFloat(total)
                        let current = i == s.formSection
                        ZStack(alignment: .topLeading) {
                            Rectangle().fill(current ? c.faint : Color.clear)
                            Rectangle().fill(c.rule).frame(width: 1)
                            Text(sec.name).font(Typeface.text(14, current ? .medium : .regular))
                                .foregroundStyle(current ? c.ink : c.quiet).lineLimit(1).padding(.leading, 8).padding(.top, 8)
                            if current {
                                Rectangle().fill(c.accent).frame(width: 2, height: 16)
                                    .offset(x: w * CGFloat(s.formBar) / CGFloat(max(1, sec.bars)), y: 28)
                            }
                        }
                        .frame(width: w)
                        .contentShape(Rectangle())
                        .onTapGesture { model.au.engine.goToSection(i) }
                        .accessibilityElement(children: .ignore)
                        .accessibilityLabel("\(sec.name), \(sec.bars) bars")
                        .accessibilityAddTraits(.isButton)
                    }
                }
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
                .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
                .overlay(alignment: .trailing) { Rectangle().fill(c.rule).frame(width: 1) }
            }
            .frame(height: 44)
        }
    }

    private func status(_ s: PluginEngine.State) -> String {
        if s.formEnded { return "Ended" }
        guard s.formSection >= 0, s.formSection < model.sections.count else { return "" }
        let sec = model.sections[s.formSection]
        return "\(sec.name), bar \(s.formBar + 1) of \(sec.bars)"
    }
}

/// Each voice as a roll of what it played over the last bars, with its settings and Mute.
private struct PluginVoices: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c
    @State private var open: Int?

    private static let engineNames = [
        "steps": "step pattern", "turing": "turing machine", "euclidean": "euclidean rhythm", "drone": "drone",
        "tintinnabuli-melody": "tintinnabuli melody", "tintinnabuli": "tintinnabuli voice", "isorhythm": "isorhythm",
        "pendulum": "pendulum", "additive": "additive process", "canon": "canon", "chords": "chords",
        "counterpoint": "counterpoint", "echo": "echo", "live": "live input", "motif": "motif", "markov": "markov chain",
        "cellular": "cellular automaton"]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("Voices").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet).frame(minHeight: 32, alignment: .leading)
            ForEach(Array(model.voiceNames.enumerated()), id: \.offset) { i, name in
                let v = i < model.state.voices.count ? model.state.voices[i] : PluginEngine.Voice()
                HStack(spacing: 16) {
                    Button { open = i } label: {
                        VStack(alignment: .leading, spacing: 1) {
                            HStack(spacing: 6) {
                                Text(name).font(Typeface.text(16)).foregroundStyle(v.muted ? c.quiet : c.ink).lineLimit(1)
                                Image(systemName: "chevron.right").font(.system(size: 10, weight: .semibold)).foregroundStyle(c.quiet)
                            }
                            Text(settings(v)).font(Typeface.text(12)).foregroundStyle(v.density != 1 || v.octave != 0 ? c.accent : c.quiet).lineLimit(1)
                        }
                        .frame(width: 150, height: 44, alignment: .leading)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("\(name): its settings")
                    .popover(isPresented: Binding(get: { open == i }, set: { if !$0 { open = nil } })) {
                        PluginVoiceSettings(model: model, index: i, name: name).environment(\.palette, c)
                    }
                    PluginRoll(spans: i < model.history.count ? model.history[i] : [], now: model.state.positionBeats,
                               beatsPerBar: model.state.barQuarters, muted: v.muted)
                        .frame(height: 44)
                    Button { model.au.engine.mute(i, !v.muted) } label: {
                        Text(v.muted ? "Muted" : "Mute").font(Typeface.text(14))
                            .foregroundStyle(v.muted ? c.ground : c.quiet)
                            .frame(width: 72, height: 44)
                            .background(v.muted ? c.ink : Color.clear)
                            .overlay(Rectangle().strokeBorder(v.muted ? c.ink : c.rule, lineWidth: 1))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(v.muted ? "Unmute \(name)" : "Mute \(name)")
                }
                .padding(.vertical, 6)
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
            }
        }
    }

    private func settings(_ v: PluginEngine.Voice) -> String {
        var parts = [Self.engineNames[v.engine] ?? v.engine]
        if v.density != 1 { parts.append(String(format: "density %.2f", v.density)) }
        if v.octave != 0 { parts.append("octave \(v.octave > 0 ? "+" : "")\(v.octave)") }
        return parts.joined(separator: " · ")
    }
}

/// A voice's density and octave, as the host's session keeps them.
private struct PluginVoiceSettings: View {
    @ObservedObject var model: PluginModel
    let index: Int, name: String
    @Environment(\.palette) private var c

    var body: some View {
        let v = index < model.state.voices.count ? model.state.voices[index] : PluginEngine.Voice()
        VStack(alignment: .leading, spacing: 18) {
            Text(name).font(Typeface.title(24)).foregroundStyle(c.ink)
            HStack(spacing: 14) {
                Text("Density").font(Typeface.text(15)).foregroundStyle(c.ink).frame(width: 70, alignment: .leading)
                Slider(value: Binding(get: { v.density }, set: { model.au.engine.setDensity(index, $0) }), in: 0...2)
                Text(v.density == 1 ? "as written" : String(format: "%.2f", v.density))
                    .font(Typeface.number(14)).foregroundStyle(c.quiet).lineLimit(1).fixedSize().frame(minWidth: 96, alignment: .trailing)
            }
            HStack(spacing: 14) {
                Text("Octave").font(Typeface.text(15)).foregroundStyle(c.ink).frame(width: 70, alignment: .leading)
                Button { model.au.engine.setOctave(index, v.octave - 1) } label: { Image(systemName: "minus").frame(width: 44, height: 44) }
                    .buttonStyle(.plain).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1)).disabled(v.octave <= -3)
                    .accessibilityLabel("Octave down")
                Text(v.octave == 0 ? "as written" : "\(v.octave > 0 ? "+" : "")\(v.octave)")
                    .font(Typeface.number(14)).foregroundStyle(c.ink).frame(width: 90)
                Button { model.au.engine.setOctave(index, v.octave + 1) } label: { Image(systemName: "plus").frame(width: 44, height: 44) }
                    .buttonStyle(.plain).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1)).disabled(v.octave >= 3)
                    .accessibilityLabel("Octave up")
            }
            .foregroundStyle(c.ink)
            Button("Back to as written") { model.au.engine.setDensity(index, 1); model.au.engine.setOctave(index, 0) }
                .font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 44)
        }
        .padding(24).frame(width: 460)
        .background(c.ground)
    }
}

/// What a voice played over the last four bars, the playhead two thirds across (as the app draws it).
private struct PluginRoll: View {
    @Environment(\.palette) private var c
    let spans: [Span]
    let now: Double
    let beatsPerBar: Double              // a bar in quarter notes
    let muted: Bool

    var body: some View {
        Canvas { ctx, size in
            let bpb = max(1, beatsPerBar)
            let window = 4 * bpb, lead = 0.7
            let start = now - window * lead
            let x = { (b: Double) in CGFloat((b - start) / window) * size.width }
            let px = x(now)
            ctx.fill(Path(CGRect(x: px, y: 0, width: size.width - px, height: size.height)), with: .color(c.after))
            var b = (start / bpb).rounded(.up) * bpb
            while b < start + window {
                ctx.fill(Path(CGRect(x: x(b), y: 0, width: 1, height: size.height)), with: .color(c.faint))
                b += bpb
            }
            let visible = spans.filter { ($0.end ?? now) >= start }
            if let lo = visible.map(\.note).min(), let hi = visible.map(\.note).max() {
                let low = Double(lo) - 1, range = max(10, Double(hi) - low + 1)
                let rowH = max(2, min(5, (size.height - 4) / CGFloat(range)))
                for sp in visible {
                    let y = size.height - 2 - CGFloat((Double(sp.note) - low) / range) * (size.height - 4) - rowH / 2
                    let x0 = max(0, x(sp.start)), x1 = min(px, x(sp.end ?? now))
                    ctx.fill(Path(CGRect(x: x0, y: y, width: max(2, x1 - x0), height: rowH)),
                             with: .color(muted ? c.track : (sp.end == nil ? c.accent : c.cells)))
                }
            }
            ctx.fill(Path(CGRect(x: px - 0.75, y: 0, width: 1.5, height: size.height)), with: .color(c.accent))
        }
        .accessibilityHidden(true)
    }
}

/// The nine macros as the app's faders: calibration, a handle for the setting, a dot for the value the
/// music hears (with modulation), a ring for where the form is taking it. They are the host's parameters too.
private struct PluginFaders: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Performance").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
            HStack(alignment: .top, spacing: 18) {
                ForEach(0..<PluginEngine.macroCount, id: \.self) { k in
                    PluginFader(name: Self.title(PluginEngine.macroNames[k]), base: model.au.engine.macro(k),
                                live: model.state.macrosLive[k], target: model.state.formTarget[k]) { model.setMacro(k, $0) }
                }
            }
        }
    }

    static func title(_ key: String) -> String {
        key == "phraseLength" ? "Phrase" : key.prefix(1).uppercased() + key.dropFirst()
    }
}

private struct PluginFader: View {
    @Environment(\.palette) private var c
    let name: String
    let base: Double
    let live: Double
    let target: Double?
    let set: (Double) -> Void
    var height: CGFloat = 190
    @State private var dragStart: Double?
    @State private var dragValue: Double?

    var body: some View {
        let shown = dragValue ?? base
        VStack(spacing: 0) {
            Text(name).font(Typeface.text(15)).foregroundStyle(c.ink).lineLimit(1).minimumScaleFactor(0.75)
            track(shown)
                .frame(width: 75, height: height)
                .padding(.top, 8)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 2)
                    .onChanged { g in
                        let start = dragStart ?? base
                        if dragStart == nil { dragStart = start }
                        let v = min(1, max(0, start - g.translation.height / (height - 12)))
                        dragValue = v
                        set(v)
                    }
                    .onEnded { _ in dragStart = nil; dragValue = nil })
            Text(String(format: "%.2f", shown)).font(Typeface.number(16)).foregroundStyle(c.ink).padding(.top, 10)
        }
        .frame(width: 78)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(name)
        .accessibilityValue(String(format: "%.2f", shown))
        .accessibilityAdjustableAction { d in set(base + (d == .increment ? 0.05 : -0.05)) }
    }

    private func track(_ base: Double) -> some View {
        let h = height, pad: CGFloat = 6
        let y = { (v: Double) in pad + CGFloat(1 - v) * (h - 2 * pad) }
        return ZStack(alignment: .topLeading) {
            Canvas { ctx, _ in
                for i in 0...10 {
                    let major = i % 5 == 0
                    let yy = y(Double(i) / 10)
                    ctx.fill(Path(CGRect(x: major ? 14 : 18, y: yy - 0.5, width: major ? 12 : 8, height: 1)), with: .color(c.quiet))
                }
                ctx.fill(Path(CGRect(x: 36, y: 0, width: 2, height: h)), with: .color(c.track))
                if let t = target {
                    ctx.stroke(Path(ellipseIn: CGRect(x: 31, y: y(t) - 6, width: 12, height: 12).insetBy(dx: 1, dy: 1)), with: .color(c.accent), lineWidth: 2)
                }
                ctx.fill(Path(roundedRect: CGRect(x: 25, y: y(base) - 4.5, width: 24, height: 9), cornerRadius: 2), with: .color(c.ink))
            }
            if abs(live - base) > 0.005 {
                Circle().fill(c.accent).frame(width: 12, height: 12)
                    .offset(x: 31, y: y(live) - 6)
                    .animation(.linear(duration: 1.0 / 30), value: live)
            }
        }
    }
}

// MARK: Scenes

private struct PluginScenes: View {
    @ObservedObject var model: PluginModel
    @Environment(\.palette) private var c
    @State private var search = ""

    var body: some View {
        let shown = model.scenes.filter { search.isEmpty || $0.title.localizedCaseInsensitiveContains(search) || $0.tags.contains { $0.localizedCaseInsensitiveContains(search) } }
        let mine = shown.filter(\.mine), others = shown.filter { !$0.mine }
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .firstTextBaseline) {
                Text("Library").font(Typeface.title(30)).foregroundStyle(c.ink)
                Text("\(model.pieces.count) piece\(model.pieces.count == 1 ? "" : "s") · \(model.scenes.count) scenes").font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.leading, 12)
                Spacer()
                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundStyle(c.quiet)
                    TextField("Search", text: $search).font(Typeface.text(15)).foregroundStyle(c.ink)
                }
                .padding(.horizontal, 12).frame(width: 260, height: 40)
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
            }
            .padding(.horizontal, 24).padding(.top, 20).padding(.bottom, 12)
            if model.au.hostLeads && model.state.playing {
                Text("Chosen while the host plays, a piece or scene comes in at the next bar line.")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.horizontal, 24).padding(.bottom, 8)
            }
            ScrollView(.vertical) {
                LazyVStack(alignment: .leading, spacing: 0) {
                    let pieces = model.pieces.filter { search.isEmpty || $0.name.localizedCaseInsensitiveContains(search) }
                    group("Your pieces")
                    if pieces.isEmpty {
                        Text(model.pieces.isEmpty ? "Pieces you save in the Numerus app (Save… in its top bar) appear here."
                                                  : "No piece of yours matches.")
                            .font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.vertical, 10)
                    }
                    ForEach(pieces) { pieceRow($0) }
                    if !mine.isEmpty {
                        group("Your scenes")
                        ForEach(mine) { row($0) }
                    }
                    group("Included scenes")
                    ForEach(others) { row($0) }
                }
                .padding(.horizontal, 24).padding(.bottom, 24)
            }
        }
    }

    private func group(_ t: String) -> some View {
        Text(t).font(Typeface.text(14, .medium)).foregroundStyle(c.quiet).padding(.top, 14).padding(.bottom, 6)
    }

    private func pieceRow(_ p: ComposeModel.Piece) -> some View {
        let playing = model.au.piecePlayer?.piece.id == p.id
        return Button { model.choose(piece: p) } label: {
            HStack(alignment: .center, spacing: 16) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(p.name).font(Typeface.title(20)).foregroundStyle(c.ink).lineLimit(1)
                    let sections = p.saved.form?.count ?? 0
                    Text("\(p.players) player\(p.players == 1 ? "" : "s")" + (sections > 0 ? " · \(sections) section\(sections == 1 ? "" : "s")" : ""))
                        .font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1)
                }
                Spacer()
                if playing { Text("Playing").font(Typeface.text(13)).foregroundStyle(c.accent) }
                Text(p.key).font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 140, alignment: .trailing)
                Text(String(p.tempo)).font(Typeface.number(15)).foregroundStyle(c.ink).frame(width: 44, alignment: .trailing)
            }
            .padding(.horizontal, 10).frame(minHeight: 56)
            .background(playing ? c.faint : Color.clear)
            .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(p.name + (playing ? ", playing" : ""))
        .accessibilityIdentifier("plugin.piece.\(p.name)")
    }

    private func row(_ p: Preset) -> some View {
        let playing = model.au.piecePlayer == nil && p.name == model.sceneName
        return Button { model.choose(p) } label: {
            HStack(alignment: .center, spacing: 16) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(p.title).font(Typeface.title(20)).foregroundStyle(c.ink).lineLimit(1)
                    if !p.tags.isEmpty { Text(p.tags.joined(separator: " · ")).font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1) }
                }
                Spacer()
                if playing { Text("Playing").font(Typeface.text(13)).foregroundStyle(c.accent) }
                Text(p.key).font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 140, alignment: .trailing)
                Text(p.tempo.map(String.init) ?? "").font(Typeface.number(15)).foregroundStyle(c.ink).frame(width: 44, alignment: .trailing)
            }
            .padding(.horizontal, 10).frame(minHeight: 56)
            .background(playing ? c.faint : Color.clear)
            .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(p.title + (playing ? ", playing" : ""))
    }
}

// MARK: Piece

/// A piece from the app, played whole in the plug-in: its form, sections and players, driven here as in Compose.
private struct PluginPiece: View {
    @ObservedObject var model: PluginModel
    @ObservedObject var player: PiecePlayer
    @ObservedObject var compose: ComposeModel
    @ObservedObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var dragging: DirectionAxis?

    var body: some View {
        let s = seq.state
        ScrollView(.vertical) {
            VStack(alignment: .leading, spacing: 26) {
                HStack(alignment: .bottom, spacing: 0) {
                    VStack(alignment: .leading, spacing: 6) {
                        Button { model.page = 1 } label: {
                            HStack(alignment: .firstTextBaseline, spacing: 10) {
                                Text(player.piece.name).font(Typeface.title(34)).foregroundStyle(c.ink).lineLimit(1).minimumScaleFactor(0.6)
                                Image(systemName: "chevron.down").font(.system(size: 13, weight: .semibold)).foregroundStyle(c.quiet)
                            }
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel("Piece: \(player.piece.name). Choose another")
                        Text(["piece", "\(compose.players.count) player\(compose.players.count == 1 ? "" : "s")",
                              compose.form.isEmpty ? nil : "\(compose.form.count) section\(compose.form.count == 1 ? "" : "s")"]
                            .compactMap { $0 }.joined(separator: " · ")).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    }
                    Spacer(minLength: 24)
                    HStack(alignment: .bottom, spacing: 30) {
                        if !model.au.hostLeads {
                            Button { s.playing ? seq.stop() : seq.play() } label: {
                                ZStack {
                                    Rectangle().fill(s.playing ? c.ink : Color.clear)
                                    Rectangle().strokeBorder(c.ink, lineWidth: 1.5)
                                    Image(systemName: s.playing ? "stop.fill" : "play.fill").font(.system(size: 20))
                                        .foregroundStyle(s.playing ? c.ground : c.ink)
                                }
                                .frame(width: 56, height: 56)
                            }
                            .buttonStyle(.plain)
                            .accessibilityLabel(s.playing ? "Stop" : "Play")
                        }
                        readout(model.au.hostLeads ? "tempo · host" : "tempo") {
                            Text(String(format: "%.0f", s.bpm)).font(Typeface.number(34)).foregroundStyle(c.ink).frame(minWidth: 72, alignment: .leading)
                        }
                        readout("bar · beat") {
                            Text(String(format: "%d·%d", s.bar + 1, Int(s.beat * Double(s.beatUnit) / 4) + 1)).font(Typeface.number(34)).foregroundStyle(c.ink)
                                .frame(minWidth: 96, alignment: .leading)
                        }
                        readout("key") {
                            Text("\(ComposeModel.noteName(s.tonic)) \(Sequencer.scaleName(s.scale).lowercased())").font(Typeface.text(22)).foregroundStyle(c.accent)
                        }
                    }
                }
                if !compose.form.isEmpty { form }
                VStack(alignment: .leading, spacing: 0) {
                    HStack {
                        Text("Direction").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                        Spacer()
                        Button { compose.directionAsWritten(seq) } label: {
                            Text("As written").font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 44)
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("direction.asWritten")
                    }
                    ForEach(DirectionAxis.allCases, id: \.self) { a in axis(a) }
                }
                VStack(alignment: .leading, spacing: 0) {
                    Text("Players").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet).frame(minHeight: 32, alignment: .leading)
                    ForEach(compose.players) { p in
                        HStack {
                            Text(p.name).font(Typeface.text(16)).foregroundStyle(p.muted ? c.quiet : c.ink).lineLimit(1)
                            Spacer()
                            Text([p.technique.name == p.name ? nil : p.technique.name, p.muted ? "muted" : nil].compactMap { $0 }.joined(separator: " · "))
                                .font(Typeface.text(13)).foregroundStyle(c.quiet)
                        }
                        .frame(minHeight: 40)
                        .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
                    }
                }
                Text("Pieces are made in the Numerus app; the plug-in plays them as saved. Chosen pieces are kept with the host's session.")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet)
            }
            .padding(.horizontal, 24).padding(.vertical, 20)
        }
        .accessibilityIdentifier("plugin.piecePage")
    }

    private var form: some View {
        let total = max(1, compose.form.map(\.bars).reduce(0, +))
        return VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text("Form").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Text(status).font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.leading, 8)
            }
            GeometryReader { g in
                HStack(spacing: 0) {
                    ForEach(Array(compose.form.enumerated()), id: \.element.id) { i, sec in
                        let w = g.size.width * CGFloat(sec.bars) / CGFloat(total)
                        let current = i == compose.sectionPlaying
                        ZStack(alignment: .topLeading) {
                            Rectangle().fill(current ? c.faint : Color.clear)
                            Rectangle().fill(c.rule).frame(width: 1)
                            Text(sec.name).font(Typeface.text(14, current ? .medium : .regular))
                                .foregroundStyle(current ? c.ink : c.quiet).lineLimit(1).padding(.leading, 8).padding(.top, 8)
                            if current {
                                Rectangle().fill(c.accent).frame(width: 2, height: 16)
                                    .offset(x: w * CGFloat(min(compose.sectionBar, sec.bars)) / CGFloat(max(1, sec.bars)), y: 28)
                            }
                        }
                        .frame(width: w)
                        .contentShape(Rectangle())
                        .onTapGesture { compose.goToSection(i, seq) }
                        .accessibilityElement(children: .ignore)
                        .accessibilityLabel("\(sec.name), \(sec.bars) bars")
                        .accessibilityAddTraits(.isButton)
                    }
                }
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
                .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
                .overlay(alignment: .trailing) { Rectangle().fill(c.rule).frame(width: 1) }
            }
            .frame(height: 44)
        }
    }

    /// One of Perform's axes, as in the app: drag to move it (double-tap: as written); the dot is what the music hears.
    private func axis(_ a: DirectionAxis) -> some View {
        let heard = a.heard(seq.state.macrosLive)
        let hand = compose.direction.value(a)
        let shown = dragging == a ? hand : heard
        return HStack(spacing: 14) {
            Text(a.name).font(Typeface.text(16)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
            Text(a.low).font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 78, alignment: .trailing)
            GeometryReader { g in
                ZStack(alignment: .leading) {
                    Rectangle().fill(c.rule).frame(height: 1).frame(maxHeight: .infinity)
                    Rectangle().fill(c.quiet).frame(width: 1, height: 12).offset(x: g.size.width / 2)
                    Circle().fill(dragging == a ? c.accent : c.ink).frame(width: 12, height: 12)
                        .offset(x: max(0, min(g.size.width, shown * g.size.width)) - 6)
                }
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0)
                    .onChanged { v in dragging = a; compose.setAxis(a, v.location.x / max(1, g.size.width), seq) }
                    .onEnded { _ in dragging = nil })
                .simultaneousGesture(TapGesture(count: 2).onEnded { compose.setAxis(a, 0.5, seq) })
            }
            .frame(height: 44)
            .accessibilityElement()
            .accessibilityLabel(a.name)
            .accessibilityValue(a.word(heard))
            .accessibilityHint(a.about)
            .accessibilityAdjustableAction { d in compose.setAxis(a, hand + (d == .increment ? 0.1 : -0.1), seq) }
            .accessibilityIdentifier("direction.\(a.name)")
            Text(a.high).font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 78, alignment: .leading)
            Text(a.word(heard)).font(Typeface.text(13)).foregroundStyle(abs(heard - 0.5) < 0.04 ? c.quiet : c.ink)
                .frame(width: 130, alignment: .leading).lineLimit(1)
        }
    }

    private var status: String {
        guard let i = compose.sectionPlaying, compose.form.indices.contains(i) else { return "" }
        let sec = compose.form[i]
        return "\(sec.name), bar \(min(compose.sectionBar, sec.bars - 1) + 1) of \(sec.bars)"
    }

    private func readout<V: View>(_ label: String, @ViewBuilder _ v: () -> V) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            v()
            Text(label).font(Typeface.text(13)).foregroundStyle(c.quiet)
        }
    }
}

private struct PieceHostStatus: View {
    let leads: Bool
    @ObservedObject var seq: Sequencer
    @Environment(\.palette) private var c

    var body: some View {
        Text(leads ? (seq.state.playing ? "with the host" : "waiting for the host to play") : "no host transport")
            .font(Typeface.text(14)).foregroundStyle(c.quiet)
    }
}
