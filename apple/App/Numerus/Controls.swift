import SwiftUI
import GenSeqKit

// MARK: The controls

/// Every live control the performance page can show: the nine macros and the scene-wide controls.
enum ControlID: String, CaseIterable, Codable, Identifiable {
    case memory, density, complexity, evolution, tension, space, motion, phraseLength, resolution
    case gravity, chromaticism, harmonyTension, harmonyRate, tensionBudget
    var id: String { rawValue }

    static let defaultPinned: [ControlID] = [.memory, .density, .evolution, .tension, .gravity, .resolution]
    static let maxPinned = 8

    var macro: Int? { Self.macros.firstIndex(of: self) }
    private static let macros: [ControlID] = [.memory, .density, .complexity, .evolution, .tension, .space, .motion, .phraseLength, .resolution]

    var name: String {
        switch self {
        case .memory: "Memory"; case .density: "Density"; case .complexity: "Complexity"; case .evolution: "Evolution"
        case .tension: "Tension"; case .space: "Space"; case .motion: "Motion"; case .phraseLength: "Phrase length"
        case .resolution: "Resolution"; case .gravity: "Gravity"; case .chromaticism: "Chromaticism"
        case .harmonyTension: "Harmony tension"; case .harmonyRate: "Harmony rate"; case .tensionBudget: "Tension budget"
        }
    }
    var group: String { macro != nil ? "Macros" : (self == .gravity || self == .chromaticism ? "Character" : "Harmony") }
}

/// What a fader shows: the setting (handle), the live value (dot), the range of movement (band) and
/// where the form is taking it (ring), with a caption saying what moves it.
struct Reading {
    var base: Double?                  // nil: off, or as written
    var valueText: String
    var live: Double?
    var band: ClosedRange<Double>?
    var bandOutlined = false
    var target: Double?
    var caption = ""
    var moving = false
    var stepped = false                // the live value jumps (a random step), so it is not smoothed
}

extension ControlID {
    func reading(_ st: EngineState) -> Reading {
        let f = { (v: Double) in String(format: "%.2f", v) }
        if let k = macro {
            let base = st.macros[k]
            var r = Reading(base: base, valueText: f(base))
            var why: [String] = []
            let lane = st.automation[k], lfo = st.lfos[k]
            switch lane.state {
            case .armed: why.append("Recording from the next bar"); r.moving = true
            case .recording: why.append("Recording"); r.moving = true
            case .playing:
                r.band = st.laneRange[k]; r.moving = true
                if lane.held { r.bandOutlined = true; why.append("Held, the loop returns") } else { why.append("Recorded loop") }
            default: break
            }
            if lfo.active {
                let half = abs(lfo.depth) / 2
                r.band = max(0, base - half)...min(1, base + half); r.bandOutlined = false
                r.live = st.macrosLive[k]
                r.stepped = lfo.shape == .random
                why.append("LFO \(Self.period(lfo.beats, st.beatsPerBar)), now \(f(st.macrosLive[k]))")
                r.moving = true
            }
            if let t = st.formTarget[k] { r.target = t; why.append("Form, to \(f(t))"); r.moving = true }
            r.caption = why.joined(separator: " · ")
            return r
        }
        switch self {
        case .gravity:
            return st.gravity.map { Reading(base: $0, valueText: f($0)) } ?? Reading(base: nil, valueText: "off", caption: "Off in this scene")
        case .chromaticism:
            return Reading(base: st.chromaticism, valueText: st.chromaticism == 0 ? "off" : f(st.chromaticism))
        case .harmonyTension:
            return st.harmonyTension.map { Reading(base: $0, valueText: f($0)) } ?? Reading(base: nil, valueText: "as written")
        case .harmonyRate:
            let r = st.harmonyRate
            return Reading(base: (log2(r) + 3) / 6, valueText: r >= 1 ? String(format: "%g×", (r * 100).rounded() / 100) : String(format: "%.2f×", r))
        case .tensionBudget:
            return st.tensionBudget.map { Reading(base: $0, valueText: f($0)) } ?? Reading(base: nil, valueText: "none")
        default:
            return Reading(base: nil, valueText: "")
        }
    }

    @MainActor func set(_ v: Double, _ seq: Sequencer) {
        let v = min(1, max(0, v))
        if let k = macro { seq.setMacro(k, v); return }
        switch self {
        case .gravity: seq.setGravity(v)
        case .chromaticism: seq.setChromaticism(v)
        case .harmonyTension: seq.setHarmonyTension(v)
        case .harmonyRate: seq.setHarmonyRate(pow(2, v * 6 - 3))
        case .tensionBudget: seq.setTensionBudget(v)
        default: break
        }
    }

    /// Back to the scene's own value (macros: the middle, 0.5).
    @MainActor func reset(_ seq: Sequencer) {
        if let k = macro { seq.setMacro(k, 0.5); return }
        switch self {
        case .gravity: seq.setGravity(nil)
        case .chromaticism: seq.setChromaticism(nil)
        case .harmonyTension: seq.setHarmonyTension(nil)
        case .harmonyRate: seq.setHarmonyRate(1)
        case .tensionBudget: seq.setTensionBudget(nil)
        default: break
        }
    }

    static func period(_ beats: Double, _ beatsPerBar: Int) -> String {
        let bpb = Double(max(1, beatsPerBar))
        if beats >= bpb, beats.truncatingRemainder(dividingBy: bpb) == 0 { let n = Int(beats / bpb); return n == 1 ? "1 bar" : "\(n) bars" }
        if beats >= 1 { return beats == 1 ? "1 beat" : String(format: "%g beats", beats) }
        return "1/\(Int((4 / beats).rounded()))"
    }
}

// MARK: Layout per scene

/// The controls pinned to the performance page, saved with each scene, and whether moving controls
/// that are not pinned are shown too.
@MainActor
final class PerformanceLayout: ObservableObject {
    struct Entry: Codable { var pinned: [ControlID]; var showMoving: Bool }
    @Published private var entries: [String: Entry] = [:]
    private let key = "performanceLayouts"

    init() {
        if let d = UserDefaults.standard.data(forKey: key), let e = try? JSONDecoder().decode([String: Entry].self, from: d) { entries = e }
    }

    func pinned(_ scene: String) -> [ControlID] { entries[scene]?.pinned ?? ControlID.defaultPinned }
    func showMoving(_ scene: String) -> Bool { entries[scene]?.showMoving ?? true }
    func isPinned(_ id: ControlID, _ scene: String) -> Bool { pinned(scene).contains(id) }

    func pin(_ id: ControlID, _ scene: String) {
        var p = pinned(scene)
        guard !p.contains(id), p.count < ControlID.maxPinned else { return }
        p.append(id); save(scene, pinned: p)
    }
    func unpin(_ id: ControlID, _ scene: String) { save(scene, pinned: pinned(scene).filter { $0 != id }) }
    func move(_ from: IndexSet, _ to: Int, _ scene: String) { var p = pinned(scene); p.move(fromOffsets: from, toOffset: to); save(scene, pinned: p) }
    func setShowMoving(_ on: Bool, _ scene: String) { save(scene, showMoving: on) }
    func reset(_ scene: String) { entries[scene] = nil; persist() }

    private func save(_ scene: String, pinned: [ControlID]? = nil, showMoving: Bool? = nil) {
        var e = entries[scene] ?? Entry(pinned: ControlID.defaultPinned, showMoving: true)
        if let pinned { e.pinned = pinned }
        if let showMoving { e.showMoving = showMoving }
        entries[scene] = e
        persist()
    }
    private func persist() { if let d = try? JSONEncoder().encode(entries) { UserDefaults.standard.set(d, forKey: key) } }
}

// MARK: The fader

/// A flat vertical fader (docs/DESIGN.md): fine calibration, a handle for the setting, a dot for the live
/// value, a band for the range of movement, a ring for where the form is taking it. Drag to set it.
struct Fader: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var layout: PerformanceLayout
    @Environment(\.palette) private var c
    let id: ControlID
    var height: CGFloat = 210
    @State private var dragStart: Double?
    @State private var dragValue: Double?
    @State private var editLFO = false

    var body: some View {
        let r = id.reading(seq.state)
        let base = dragValue ?? r.base
        VStack(spacing: 0) {
            Text(id.name).font(Typeface.text(15)).foregroundStyle(c.ink).lineLimit(1).minimumScaleFactor(0.75)
            track(r, base: base)
                .frame(width: 75, height: height)
                .padding(.top, 8)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 2)
                    .onChanged { g in
                        let start = dragStart ?? r.base ?? 0
                        if dragStart == nil { dragStart = start }
                        let v = min(1, max(0, start - g.translation.height / (height - 12)))
                        dragValue = v
                        id.set(v, seq)
                    }
                    .onEnded { _ in dragStart = nil; dragValue = nil })
                .contextMenu { menu }
                .popover(isPresented: $editLFO) { if let k = id.macro { LFOEditor(macro: k).environmentObject(seq).environment(\.palette, c) } }
            Text(dragValue.map { String(format: "%.2f", $0) } ?? r.valueText)
                .font(Typeface.number(16)).foregroundStyle(r.base == nil && dragValue == nil ? c.quiet : c.ink).padding(.top, 10)
            Text(r.caption).font(Typeface.text(12)).foregroundStyle(r.moving ? c.accent : c.quiet)
                .multilineTextAlignment(.center).lineLimit(2).frame(maxWidth: 96, minHeight: 32, alignment: .top).padding(.top, 2)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(id.name)
        .accessibilityValue(r.valueText)
        .accessibilityAdjustableAction { d in id.set((r.base ?? 0) + (d == .increment ? 0.05 : -0.05), seq) }
    }

    private func track(_ r: Reading, base: Double?) -> some View {
        let h = height, pad: CGFloat = 6
        let y = { (v: Double) in pad + CGFloat(1 - v) * (h - 2 * pad) }
        return ZStack(alignment: .topLeading) {
            Canvas { ctx, _ in
                for i in 0...10 {
                    let major = i % 5 == 0
                    let yy = y(Double(i) / 10)
                    ctx.fill(Path(CGRect(x: major ? 14 : 18, y: yy - 0.5, width: major ? 12 : 8, height: 1)), with: .color(c.quiet))
                }
                if let b = r.band {
                    let rect = CGRect(x: 30, y: y(b.upperBound), width: 14, height: max(2, y(b.lowerBound) - y(b.upperBound)))
                    if r.bandOutlined { ctx.stroke(Path(rect.insetBy(dx: 0.5, dy: 0.5)), with: .color(c.quiet), lineWidth: 1) }
                    else { ctx.fill(Path(rect), with: .color(c.band)) }
                }
                ctx.fill(Path(CGRect(x: 36, y: 0, width: 2, height: h)), with: .color(c.track))
                if let t = r.target {
                    ctx.stroke(Path(ellipseIn: CGRect(x: 31, y: y(t) - 6, width: 12, height: 12).insetBy(dx: 1, dy: 1)), with: .color(c.accent), lineWidth: 2)
                }
                let handle = Path(roundedRect: CGRect(x: 25, y: y(base ?? 0) - 4.5, width: 24, height: 9), cornerRadius: 2)
                if base == nil { ctx.stroke(handle, with: .color(c.quiet), lineWidth: 1.5) } else { ctx.fill(handle, with: .color(c.ink)) }
            }
            if let live = r.live {
                Circle().fill(c.accent).frame(width: 12, height: 12)
                    .offset(x: 31, y: y(live) - 6)
                    .animation(r.stepped ? nil : .linear(duration: 1.0 / 30), value: live)
            }
        }
    }

    @ViewBuilder private var menu: some View {
        let scene = seq.sceneName
        if layout.isPinned(id, scene) {
            Button { layout.unpin(id, scene) } label: { Label("Unpin from the performance page", systemImage: "pin.slash") }
        } else {
            Button { layout.pin(id, scene) } label: { Label("Pin to the performance page", systemImage: "pin") }
        }
        if let k = id.macro {
            Button { editLFO = true } label: { Label("Modulation…", systemImage: "waveform.path") }
            Menu {
                ForEach([1, 2, 4, 8, 16], id: \.self) { b in Button("\(b) bar\(b == 1 ? "" : "s")") { seq.recordAutomation(macro: k, bars: b) } }
            } label: { Label("Record moves", systemImage: "record.circle") }
            Button { seq.automation(macro: k, .play) } label: { Label("Play recorded loop", systemImage: "play") }
            Button { seq.automation(macro: k, .stop) } label: { Label("Stop recorded loop", systemImage: "pause") }
            Button(role: .destructive) { seq.automation(macro: k, .clear) } label: { Label("Clear recorded loop", systemImage: "trash") }
            Button { id.reset(seq) } label: { Label("Back to the middle", systemImage: "arrow.uturn.backward") }
        } else if id == .tensionBudget {
            Button { seq.setTensionBudget(nil) } label: { Label("No budget", systemImage: "xmark") }
        } else {
            Button { id.reset(seq) } label: { Label(id == .gravity ? "Off, as the scene has it" : "As the scene has it", systemImage: "arrow.uturn.backward") }
        }
    }
}

/// A small horizontal reading of a control that is moving but not pinned.
struct MiniMeter: View {
    @Environment(\.palette) private var c
    let r: Reading

    var body: some View {
        Canvas { ctx, size in
            let w = size.width, x = { (v: Double) in 5 + CGFloat(v) * (w - 10) }
            if let b = r.band { ctx.fill(Path(CGRect(x: x(b.lowerBound), y: 3, width: max(2, x(b.upperBound) - x(b.lowerBound)), height: 14)), with: .color(c.band)) }
            ctx.fill(Path(CGRect(x: 0, y: 9, width: w, height: 2)), with: .color(c.track))
            if let t = r.target { ctx.stroke(Path(ellipseIn: CGRect(x: x(t) - 6, y: 4, width: 12, height: 12).insetBy(dx: 1, dy: 1)), with: .color(c.accent), lineWidth: 2) }
            if let b = r.base { ctx.fill(Path(roundedRect: CGRect(x: x(b) - 4.5, y: 0, width: 9, height: 20), cornerRadius: 2), with: .color(c.ink)) }
            if let l = r.live { ctx.fill(Path(ellipseIn: CGRect(x: x(l) - 5, y: 5, width: 10, height: 10)), with: .color(c.accent)) }
        }
        .frame(width: 120, height: 20)
    }
}

// MARK: Sheets

/// Which controls are on the performance page, in what order, and whether moving ones are shown too.
struct CustomizeSheet: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var layout: PerformanceLayout
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        let scene = seq.sceneName
        let pinned = layout.pinned(scene)
        let others = ControlID.allCases.filter { !pinned.contains($0) }
        let moving = others.filter { $0.reading(seq.state).moving }
        NavigationStack {
            List {
                Section {
                    ForEach(pinned) { id in row(id, pinned: true) }
                        .onMove { layout.move($0, $1, scene) }
                } header: { header("On the performance page, in order", "\(pinned.count) of \(ControlID.maxPinned)") }
                if !moving.isEmpty {
                    Section { ForEach(moving) { id in row(id, pinned: false) } } header: { header("Moving now", "", accent: true) }
                }
                ForEach(["Macros", "Character", "Harmony"], id: \.self) { g in
                    let items = others.filter { $0.group == g && !moving.contains($0) }
                    if !items.isEmpty { Section { ForEach(items) { id in row(id, pinned: false) } } header: { header(g, "") } }
                }
                Section {
                    Picker("Show controls that are moving", selection: Binding(get: { layout.showMoving(scene) }, set: { layout.setShowMoving($0, scene) })) {
                        Text("Always").tag(true)
                        Text("Pinned only").tag(false)
                    }
                    .pickerStyle(.segmented)
                    .listRowBackground(c.ground)
                    Button("Reset to the standard layout") { layout.reset(scene) }
                        .font(Typeface.text(15)).foregroundStyle(c.accent).listRowBackground(c.ground)
                } header: { header("Show what is moving", "") }
            }
            .environment(\.editMode, .constant(.active))
            .scrollContentBackground(.hidden)
            .background(c.ground)
            .navigationTitle("Performance layout · \(seq.sceneName)")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() }.font(Typeface.text(16, .semibold)) } }
        }
        .tint(c.accent)
    }

    private func header(_ t: String, _ right: String, accent: Bool = false) -> some View {
        HStack { Text(t); Spacer(); Text(right) }.font(Typeface.text(13)).foregroundStyle(accent ? c.accent : c.quiet).textCase(nil)
    }

    private func row(_ id: ControlID, pinned: Bool) -> some View {
        let r = id.reading(seq.state)
        return HStack(spacing: 12) {
            Text(id.name).font(Typeface.text(17)).foregroundStyle(c.ink)
            Spacer()
            Text(r.caption).font(Typeface.text(13)).foregroundStyle(r.moving ? c.accent : c.quiet).lineLimit(1)
            Text(r.valueText).font(Typeface.number(15)).foregroundStyle(c.ink).frame(width: 84, alignment: .trailing)
            Button(pinned ? "Unpin" : "Pin") { pinned ? layout.unpin(id, seq.sceneName) : layout.pin(id, seq.sceneName) }
                .font(Typeface.text(15)).foregroundStyle(pinned ? c.quiet : c.accent).frame(minWidth: 56, minHeight: 44)
                .buttonStyle(.plain)
                .disabled(!pinned && layout.pinned(seq.sceneName).count >= ControlID.maxPinned)
        }
        .listRowBackground(c.ground)
    }
}

/// Every control, as faders.
struct AllControlsSheet: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 7), spacing: 28) {
                    ForEach(ControlID.allCases) { id in Fader(id: id, height: 190) }
                }
                .padding(28)
            }
            .background(c.ground)
            .navigationTitle("All controls")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() }.font(Typeface.text(16, .semibold)) } }
        }
        .tint(c.accent)
    }
}

// MARK: Macro modulation

/// A macro's modulator (or every macro's): on or off, shape, rate and depth. Each change is heard at once.
struct LFOEditor: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    let macro: Int?
    @State private var on = true
    @State private var shape = EngineState.MacroLFO.Shape.sine
    @State private var beats = 16.0
    @State private var depth = 0.5

    /// Choosing a shape, a rate or a depth turns the modulator on: with it off, a choice was silently not heard.
    private func sending<T>(_ v: Binding<T>) -> Binding<T> {
        Binding(get: { v.wrappedValue }, set: { v.wrappedValue = $0; on = true; send() })
    }

    private static let shapeNames: [(EngineState.MacroLFO.Shape, String)] = [
        (.sine, "Sine"), (.triangle, "Triangle"), (.rampUp, "Rise"), (.rampDown, "Fall"), (.square, "Square"), (.random, "Steps"), (.smooth, "Drift")]

    private var rates: [(String, Double)] {
        let bpb = Double(max(1, seq.state.beatsPerBar))
        var r: [(String, Double)] = [("1/16", 0.25), ("1/8", 0.5), ("1/4", 1), ("1/2", 2)]
        for b in [1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 32, 64] { r.append((b == 1 ? "1 bar" : "\(b) bars", Double(b) * bpb)) }
        if !r.contains(where: { abs($0.1 - beats) < 1e-6 }) { r.append((ControlID.period(beats, seq.state.beatsPerBar), beats)); r.sort { $0.1 < $1.1 } }
        return r
    }

    private var quickRates: [(String, Double)] {
        let bpb = Double(max(1, seq.state.beatsPerBar))
        return [("1/4", 1), ("1/2", 2), ("1 bar", bpb), ("2", 2 * bpb), ("4", 4 * bpb), ("8", 8 * bpb), ("16", 16 * bpb), ("32", 32 * bpb)]
    }

    private func setRate(_ b: Double) { beats = b; on = true; send() }

    private func stepButton(_ image: String, _ label: String, _ d: Int) -> some View {
        Button {
            let r = rates.map(\.1)
            let i = r.firstIndex { abs($0 - beats) < 1e-6 } ?? r.firstIndex { $0 > beats } ?? r.count - 1
            setRate(r[min(r.count - 1, max(0, i + d))])
        } label: {
            Image(systemName: image).font(.system(size: 14, weight: .medium)).foregroundStyle(c.ink)
                .frame(width: 44, height: 36).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1)).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(label)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack {
                Text(macro.map { ControlID.allCases[$0].name } ?? "Every macro").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                Spacer()
                Toggle("Modulate", isOn: Binding(get: { on }, set: { on = $0; send(force: true) })).labelsHidden()
            }
            Picker("Shape", selection: sending($shape)) { ForEach(Self.shapeNames, id: \.0) { Text($0.1).tag($0.0) } }
                .pickerStyle(.segmented)
            // The rate as plain buttons, not a menu: the popover redraws with the music thirty times a second,
            // and a menu redrawn while open lost the choice on the iPad (it stayed on 4 bars).
            VStack(alignment: .leading, spacing: 8) {
                HStack(spacing: 10) {
                    Text("Rate").font(Typeface.text(15)).foregroundStyle(c.quiet)
                    Spacer()
                    stepButton("minus", "Faster", -1)
                    Text(rates.first { abs($0.1 - beats) < 1e-6 }?.0 ?? ControlID.period(beats, seq.state.beatsPerBar))
                        .font(Typeface.number(15)).foregroundStyle(c.ink).frame(minWidth: 84)
                        .accessibilityIdentifier("Rate value")
                    stepButton("plus", "Slower", 1)
                }
                HStack(spacing: 6) {
                    ForEach(quickRates, id: \.1) { r in
                        let sel = abs(r.1 - beats) < 1e-6
                        Button { setRate(r.1) } label: {
                            Text(r.0).font(Typeface.text(13)).foregroundStyle(sel ? c.ground : c.ink)
                                .frame(maxWidth: .infinity, minHeight: 36)
                                .background(sel ? c.ink : Color.clear)
                                .overlay(Rectangle().strokeBorder(sel ? c.ink : c.rule, lineWidth: 1))
                                .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel("Rate \(r.0)")
                    }
                }
            }
            VStack(alignment: .leading, spacing: 4) {
                HStack {
                    Text("Depth").font(Typeface.text(15)).foregroundStyle(c.quiet)
                    Spacer()
                    Text(String(format: "%+.2f", depth)).font(Typeface.number(15)).foregroundStyle(c.ink)
                }
                Slider(value: sending($depth), in: -1...1)
                HStack {
                    Text("inverted"); Spacer(); Button("0") { depth = 0; send() }; Spacer(); Text("full")
                }
                .font(Typeface.text(12)).foregroundStyle(c.quiet)
            }
            .opacity(on ? 1 : 0.4)
            if macro == nil {
                Button(role: .destructive) { on = false; send(force: true) } label: { Text("Turn every modulator off") }.font(Typeface.text(15))
            }
        }
        .padding(22)
        .frame(width: 460)
        .background(c.surface)
        .tint(c.accent)
        .preferredColorScheme(c.scheme)
        .onAppear(perform: load)
    }

    private func load() {
        let all = seq.state.lfos
        let current = macro.map { all[$0] } ?? all.first(where: \.active) ?? EngineState.MacroLFO()
        if current.active { shape = current.shape; beats = current.beats; depth = current.depth; on = true }
        else { beats = 4 * Double(max(1, seq.state.beatsPerBar)); depth = 0.5; on = false }
    }

    private func send(force: Bool = false) {
        guard on || force else { return }
        seq.setLFO(macro: macro, EngineState.MacroLFO(shape: shape, beats: beats, depth: on ? depth : 0))
    }
}
