import SwiftUI
import GenSeqKit

struct VoiceRef: Identifiable { let id: Int }

/// One voice, live: how much and where it plays, how it follows the harmony, what it does to its own
/// pattern, takes, and what its engine offers.
struct VoiceSheet: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @State private var removing = false
    struct EditRef: Identifiable { let id: String; let definition: String }
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss
    let index: Int

    private var info: VoiceInfo? { seq.voices.first { $0.index == index } }
    private var st: EngineState.VoiceState { index < seq.state.voices.count ? seq.state.voices[index] : EngineState.VoiceState() }
    private var patterned: Bool { ["steps", "euclidean", "turing"].contains(st.engine) }

    var body: some View {
        VStack(spacing: 0) {
            SheetBar(title: "", trailing: [SheetBar.Action(label: "Done", strong: true) { dismiss() }])
            ScrollView {
                VStack(alignment: .leading, spacing: 0) {
                    header
                    section("MIDI") {
                        StepRow(name: "Channel", value: st.channel, range: 1...16, text: "\(st.channel)") { seq.setVoice(index, .channel, Double($0)) }
                        Text(channelNote).font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.top, 4)
                    }
                    section("Playing") {
                        LineSlider(name: "Density", value: st.density, range: 0...2, home: 1, text: pct(st.density)) { seq.setVoice(index, .density, $0) }
                        StepRow(name: "Octave", value: st.octave, range: -3...3, text: st.octave == 0 ? "as written" : String(format: "%+d", st.octave)) { seq.setVoice(index, .octave, Double($0)) }
                        LineSlider(name: "Velocity", value: Double(st.velocity), range: -64...64, home: 0, text: st.velocity == 0 ? "as written" : String(format: "%+d", st.velocity)) { seq.setVoice(index, .velocity, $0) }
                        LineSlider(name: "Length", value: st.length, range: 0.1...2, home: 1, text: pct(st.length)) { seq.setVoice(index, .length, $0) }
                        LineSlider(name: "Swing", value: st.swing, range: 0.5...0.75, home: 0.5, text: st.swing <= 0.5005 ? "straight" : String(format: "%.0f%%", st.swing * 100)) { seq.setVoice(index, .swing, $0) }
                    }
                    section("Harmony") {
                        Choice(options: ["Key", "Root", "Chord tones", "Its own"], selected: st.follow) { seq.follow(index, $0) }
                        Text(followNote).font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.top, 6)
                    }
                    engineSection
                    if st.varies {
                        section("Variation") { VariationPanel(index: index, st: st) }
                    }
                    section("Takes") {
                        HStack(spacing: 8) {
                            Text("Loop the last").font(Typeface.text(15)).foregroundStyle(c.quiet).frame(width: 120, alignment: .leading)
                            ForEach([1, 2, 4, 8], id: \.self) { b in
                                Button("\(b) bar\(b == 1 ? "" : "s")") { seq.take(index, bars: b) }.buttonStyle(OutlineButtonStyle())
                            }
                        }
                        HStack(spacing: 8) {
                            Text(takeText).font(Typeface.text(15)).foregroundStyle(st.take == 2 ? c.accent : c.quiet).frame(width: 120, alignment: .leading)
                            if st.take == 2 { Button("Release") { seq.take(index, bars: 0) }.buttonStyle(OutlineButtonStyle()) }
                            if st.take == 1 { Button("Play the take again") { seq.take(index, bars: -1) }.buttonStyle(OutlineButtonStyle()) }
                            if patterned {
                                StableMenu(key: seq.voices) {
                                    Section("What it played") {
                                        ForEach([1, 2, 4, 8], id: \.self) { b in Button("The last \(b) bar\(b == 1 ? "" : "s")") { seq.recordPattern(index, from: nil, bars: b) } }
                                    }
                                    Section("What another voice played, the last 4 bars") {
                                        ForEach(seq.voices.filter { $0.index != index }) { o in Button(o.name) { seq.recordPattern(index, from: o.index, bars: 4) } }
                                    }
                                } label: { Text("Make it the pattern").frame(maxWidth: .infinity) }
                                .equatable()
                                .buttonStyle(OutlineButtonStyle())
                            }
                        }
                        .padding(.top, 8)
                    }
                    if let id = info?.id {
                        Button("Edit the definition…") {
                            guard case .success(let scene) = seq.sceneWithLive(name: seq.sceneName),
                                  let d = Sequencer.voiceDefinition(scene, id) else { return }
                            dismiss()                                // the editor needs the page's width
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.45) { app.editVoice = EditRef(id: id, definition: d) }
                        }
                        .buttonStyle(OutlineButtonStyle()).padding(.top, 28)
                    }
                    if seq.voices.count > 1, let id = info?.id {
                        Button("Remove the voice…") { removing = true }
                            .font(Typeface.text(15)).foregroundStyle(c.accent).padding(.top, 28)
                            .ask($removing, palette: c) {
                                Ask(title: "Remove “\(info?.name ?? id)” from the scene?",
                                    message: "The scene plays again without it. Save to keep the change.",
                                    choices: [.init(label: "Remove", destructive: true) {
                                        DispatchQueue.main.async { if app.edit({ Sequencer.scene($0, removingVoice: id) }) { dismiss() } }
                                    }])
                            }
                    }
                }
                .padding(.horizontal, 32).padding(.bottom, 32)
            }
        }
        .background(c.ground)
        .tint(c.accent)

    }

    private var header: some View {
        HStack(alignment: .firstTextBaseline) {
            VStack(alignment: .leading, spacing: 4) {
                Text(info?.name ?? "Voice").font(Typeface.title(30)).foregroundStyle(c.ink)
                Text("\(Self.engineName(st.engine)) · channel \(st.channel)").font(Typeface.text(14)).foregroundStyle(c.quiet)
            }
            Spacer()
            Button(st.muted ? "Muted" : "Mute") { seq.setMuted(voice: index, !st.muted) }
                .font(Typeface.text(15)).foregroundStyle(st.muted ? c.ground : c.ink)
                .frame(width: 96, height: 44).background(st.muted ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(st.muted ? c.ink : c.rule, lineWidth: 1))
                .buttonStyle(.plain)
        }
        .padding(.top, 8).padding(.bottom, 8)
    }

    @ViewBuilder private var engineSection: some View {
        switch st.engine {
        case "turing":
            section("Turing machine") {
                LineSlider(name: "Change", value: st.knob, range: -1...1, home: 1, text: knobText) { seq.turingKnob(index, $0) }
                HStack(spacing: 8) {
                    Text("The register").font(Typeface.text(15)).foregroundStyle(c.quiet).frame(width: 120, alignment: .leading)
                    Button("Rotate back") { seq.turingRotate(index, by: -1) }.buttonStyle(OutlineButtonStyle())
                    Button("Rotate on") { seq.turingRotate(index, by: 1) }.buttonStyle(OutlineButtonStyle())
                    Button("Invert") { seq.turingInvert(index) }.buttonStyle(OutlineButtonStyle())
                }
                .padding(.top, 8)
            }
        case "euclidean":
            section("Euclidean rhythm") {
                StepRow(name: "Pulses", value: st.pulses, range: 0...max(1, st.euclidSteps), text: "\(st.pulses) of \(st.euclidSteps)") { seq.pulses(index, $0) }
                Text("From its next cycle.").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.top, 4)
            }
        case "motif":
            section("Motif") {
                HStack(spacing: 8) {
                    Toggle("Keep the motif as it is", isOn: Binding(get: { st.motifLocked }, set: { seq.motifLock(index, $0) })).toggleStyle(OutlineToggle())
                    Button("Return to the original") { seq.pattern(index, .original) }.buttonStyle(OutlineButtonStyle())
                }
            }
        case "markov":
            section("Markov chain") {
                HStack(spacing: 8) {
                    Toggle("Keep listening", isOn: Binding(get: { st.markovListening }, set: { seq.markov(index, .listen, $0 ? 1 : 0) })).toggleStyle(OutlineToggle())
                    StableMenu(key: seq.voices) {
                        ForEach(seq.voices.filter { $0.index != index }) { o in
                            Menu(o.name) { ForEach([2, 4, 8, 16], id: \.self) { b in Button("Its last \(b) bars") { seq.markov(index, .learn, o.index, b) } } }
                        }
                    } label: { Text("Learn from…").frame(maxWidth: .infinity) }
                    .equatable()
                    .buttonStyle(OutlineButtonStyle())
                    Button("Forget what it learned") { seq.markov(index, .forget) }.buttonStyle(OutlineButtonStyle())
                    Button("Clear") { seq.markov(index, .clear) }.buttonStyle(OutlineButtonStyle())
                }
            }
        default:
            EmptyView()
        }
    }

    private func section<V: View>(_ title: String, @ViewBuilder _ content: () -> V) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(Typeface.text(14, .medium)).foregroundStyle(c.quiet).padding(.bottom, 6)
            content()
        }
        .padding(.vertical, 18)
        .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
    }

    private func pct(_ x: Double) -> String { abs(x - 1) < 0.005 ? "as written" : String(format: "%.0f%%", x * 100) }
    private var knobText: String {
        let k = st.knob
        if k >= 0.995 { return "locked" }
        if k <= -0.995 { return "locked, doubled" }
        if abs(k) < 0.02 { return "random" }
        return String(format: "%+.2f", k)
    }
    private var takeText: String { st.take == 2 ? "Take playing" : (st.take == 1 ? "A take is kept" : "No take") }
    private var channelNote: String {
        let others = seq.voices.filter { $0.index != index && $0.index < seq.state.voices.count && seq.state.voices[$0.index].channel == st.channel }.map(\.name)
        let t = "Changes at once; a note sounding ends on the channel it began on. Saved with the scene."
        return others.isEmpty ? t : "Shares channel \(st.channel) with \(others.joined(separator: ", ")). " + t
    }
    private var followNote: String {
        switch st.follow {
        case 0: "Moves with key changes; ignores the chords."
        case 1: "Moves with each chord's root."
        case 2: "Moves with each chord and leans on its tones."
        default: "Keeps its own key, whatever the harmony does."
        }
    }

    static func engineName(_ e: String) -> String {
        [
            "steps": "Step pattern", "turing": "Turing machine", "euclidean": "Euclidean rhythm", "drone": "Drone",
            "tintinnabuli-melody": "Tintinnabuli melody", "tintinnabuli": "Tintinnabuli voice", "isorhythm": "Isorhythm",
            "pendulum": "Pendulum", "additive": "Additive process", "canon": "Canon", "chords": "Chords",
            "counterpoint": "Counterpoint", "echo": "Echo", "live": "Live input", "motif": "Motif", "markov": "Markov chain",
            "cellular": "Cellular automaton",
        ][e] ?? e
    }
}

// MARK: Controls for the sheet

/// A horizontal line with a handle: drag to set; double-tap for the value as written.
struct LineSlider: View {
    @Environment(\.palette) private var c
    let name: String
    let value: Double
    let range: ClosedRange<Double>
    let home: Double
    let text: String
    let set: (Double) -> Void
    @State private var drag: Double?
    @State private var start: Double?

    var body: some View {
        HStack(spacing: 16) {
            Text(name).font(Typeface.text(16)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
            GeometryReader { g in
                let w = g.size.width
                let span = range.upperBound - range.lowerBound
                let x = { (v: Double) in CGFloat((v - range.lowerBound) / span) * (w - 12) + 6 }
                let shown = drag ?? value
                ZStack(alignment: .leading) {
                    Rectangle().fill(c.track).frame(height: 2).offset(y: 0)
                    Rectangle().fill(c.quiet).frame(width: 1, height: 12).offset(x: x(home))
                    RoundedRectangle(cornerRadius: 2).fill(c.ink).frame(width: 10, height: 26).offset(x: x(shown) - 5)
                }
                .frame(maxHeight: .infinity)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0)
                    .onChanged { gs in
                        let s0 = start ?? value
                        if start == nil { start = s0 }
                        let v = min(range.upperBound, max(range.lowerBound, s0 + Double(gs.translation.width / (w - 12)) * span))
                        drag = v; set(v)
                    }
                    .onEnded { _ in start = nil; drag = nil })
                .onTapGesture(count: 2) { set(home) }
            }
            .frame(height: 44)
            Text(drag.map { _ in text } ?? text).font(Typeface.number(14)).foregroundStyle(c.ink).frame(width: 110, alignment: .trailing)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(name).accessibilityValue(text)
        .accessibilityAdjustableAction { d in set(min(range.upperBound, max(range.lowerBound, value + (d == .increment ? 1 : -1) * (range.upperBound - range.lowerBound) / 40))) }
    }
}

/// A whole-number value with − and + buttons.
struct StepRow: View {
    @Environment(\.palette) private var c
    let name: String
    let value: Int
    let range: ClosedRange<Int>
    let text: String
    let set: (Int) -> Void

    var body: some View {
        HStack(spacing: 16) {
            Text(name).font(Typeface.text(16)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
            HStack(spacing: 0) {
                button("minus", value - 1).disabled(value <= range.lowerBound)
                Text(text).font(Typeface.number(15)).foregroundStyle(c.ink).frame(minWidth: 120).frame(height: 44)
                    .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
                    .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
                button("plus", value + 1).disabled(value >= range.upperBound)
            }
            Spacer()
        }
    }

    private func button(_ icon: String, _ to: Int) -> some View {
        Button { set(to) } label: {
            Image(systemName: icon).font(.system(size: 14, weight: .medium)).foregroundStyle(c.ink)
                .frame(width: 44, height: 44).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
        }
        .buttonStyle(.plain)
        .accessibilityLabel(icon == "minus" ? "\(name) down" : "\(name) up")
    }
}

/// One of a few, as adjoining outlined buttons.
struct Choice: View {
    @Environment(\.palette) private var c
    let options: [String]
    let selected: Int
    let set: (Int) -> Void

    var body: some View {
        HStack(spacing: 0) {
            ForEach(Array(options.enumerated()), id: \.offset) { i, o in
                let on = i == selected
                Button { set(i) } label: {
                    Text(o).font(Typeface.text(15, on ? .medium : .regular)).foregroundStyle(on ? c.ground : c.ink)
                        .frame(maxWidth: .infinity, minHeight: 44).background(on ? c.ink : Color.clear)
                        .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                }
                .buttonStyle(.plain)
            }
        }
    }
}

/// A toggle drawn as an outlined button, filled when on.
struct OutlineToggle: ToggleStyle {
    @Environment(\.palette) private var c
    func makeBody(configuration: Configuration) -> some View {
        Button { configuration.isOn.toggle() } label: {
            configuration.label.font(Typeface.text(15)).foregroundStyle(configuration.isOn ? c.ground : c.ink)
                .padding(.horizontal, 14).frame(minHeight: 44).frame(maxWidth: .infinity)
                .background(configuration.isOn ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(configuration.isOn ? c.ink : c.rule, lineWidth: 1))
        }
        .buttonStyle(.plain)
    }
}

/// Variation (docs/VARIATION.md): what a Vary press changes, how much, how, and when; its own undo and redo,
/// four places to keep a version, a reference to vary from, freezing the voice's own evolution, and protection.
struct VariationPanel: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    let index: Int
    let st: EngineState.VoiceState

    private var s: Sequencer.VarySettings { seq.varySettings(index) }
    private func set(_ f: (inout Sequencer.VarySettings) -> Void) { var x = s; f(&x); seq.varySettings[index] = x }
    static let ops: [(String, Sequencer.VarySettings.Op)] = [("Vary", .vary), ("New", .regenerate), ("Rotate", .rotate),
        ("Reverse", .reverse), ("Invert", .invert)]
    static let lanes = ["Pitch", "Rhythm", "Velocity", "Length", "Octave"]

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                Button { seq.vary(index) } label: {
                    Text(st.varPending ? "Waiting…" : "Vary").font(Typeface.text(16, .semibold)).foregroundStyle(c.ground)
                        .frame(width: 120, height: 44).background(c.accent)
                        .overlay(Rectangle().strokeBorder(st.varPending ? c.ink : Color.clear, lineWidth: 2))
                }
                .buttonStyle(.plain).accessibilityIdentifier("Vary")
                Button("Keep") { seq.varyMemory(index, .promote) }.buttonStyle(OutlineButtonStyle()).disabled(!st.varDiffers)
                    .accessibilityHint("Makes what plays the reference that variations start from")
                Button(st.varUndo > 0 ? "Undo (\(st.varUndo))" : "Undo") { seq.varyMemory(index, .undo) }
                    .buttonStyle(OutlineButtonStyle()).disabled(st.varUndo == 0)
                Button("Redo") { seq.varyMemory(index, .redo) }.buttonStyle(OutlineButtonStyle()).disabled(st.varRedo == 0)
            }
            row("Change") {
                ForEach(Array(Self.lanes.enumerated()), id: \.offset) { i, n in
                    Toggle(n, isOn: Binding(get: { s.targets >> i & 1 == 1 },
                                            set: { on in set { $0.targets = on ? $0.targets | (1 << i) : $0.targets & ~(1 << i) } }))
                        .toggleStyle(OutlineToggle()).disabled(st.varLanes >> i & 1 == 0)
                }
            }
            row("How") { Choice(options: Self.ops.map(\.0), selected: Self.ops.firstIndex { $0.1 == s.op } ?? -1) { i in set { $0.op = Self.ops[i].1 } } }
            row("How many") { Choice(options: ["One", "A few", "Half", "Most", "All"], selected: Int(s.extent)) { e in set { $0.extent = Int32(e) } } }
            LineSlider(name: "Intensity", value: s.intensity, range: 0...1, home: 0.5, text: String(format: "%.0f%%", s.intensity * 100)) { v in set { $0.intensity = v } }
            row("From") { Choice(options: ["The reference", "What plays"], selected: Int(s.source)) { i in set { $0.source = Int32(i) } } }
            row("When") { Choice(options: ["Beat", "Bar", "Its cycle", "Phrase"], selected: Int(s.when) - 1) { w in set { $0.when = Int32(w + 1) } } }
            row("Back to") {
                Button("Reference") { seq.varyMemory(index, .reference) }.buttonStyle(OutlineButtonStyle()).disabled(!st.varDiffers)
                Button("Original") { seq.varyMemory(index, .original) }.buttonStyle(OutlineButtonStyle())
            }
            row("Places") {
                ForEach(0..<4, id: \.self) { k in
                    let full = st.varSlots >> k & 1 == 1
                    let name = ["A", "B", "C", "D"][k]
                    Button { seq.varyMemory(index, full ? .recall : .store, k) } label: {
                        Text(full ? "Play \(name)" : "Keep in \(name)").font(Typeface.text(15)).foregroundStyle(full ? c.ground : c.ink)
                            .frame(maxWidth: .infinity, minHeight: 44).background(full ? c.ink : Color.clear)
                            .overlay(Rectangle().strokeBorder(full ? c.ink : c.rule, lineWidth: 1))
                    }
                    .buttonStyle(.plain)
                    .contextMenu { Button("Keep what plays now in \(name)") { seq.varyMemory(index, .store, k) } }
                }
            }
            row("") {
                Toggle("Freeze evolution", isOn: Binding(get: { st.varFrozen }, set: { seq.varyMemory(index, .freeze, $0 ? 1 : 0) }))
                    .toggleStyle(OutlineToggle())
            }
            row("Protect") {
                ForEach(Array(["Pitch", "Rhythm", "Velocity"].enumerated()), id: \.offset) { i, n in
                    Toggle(n, isOn: Binding(get: { st.locks >> i & 1 == 1 }, set: { seq.lock(index, layer: i, $0) }))
                        .toggleStyle(OutlineToggle())
                }
            }
            Text(note).font(Typeface.text(13)).foregroundStyle(c.quiet)
        }
    }

    private var note: String {
        var t = "Each Vary starts from the reference, so you can try many and Keep the one you like; from what plays, they build on each other. "
        t += "A variation changes the notes, never the voice's settings. A filled place plays again at the chosen moment; hold it to keep what plays now there. "
        t += "Protected lanes never change, by a variation or by the voice's own evolution."
        if st.engine == "turing" { t += " Pitch and rhythm vary independently over the Turing register." }
        if st.engine == "euclidean" { t += " A Euclidean rhythm stays Euclidean: vary its pulses above instead." }
        return t
    }

    private func row<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        HStack(spacing: 8) {
            Text(name).font(Typeface.text(15)).foregroundStyle(c.quiet).frame(width: 96, alignment: .leading)
            content()
        }
    }
}
