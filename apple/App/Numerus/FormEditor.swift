import SwiftUI
import GenSeqKit

// MARK: The form, as a scene file has it (docs/FORM.md)

struct FormKey: Codable, Equatable {
    var tonic: String
    var scale: String
}

struct FormSection: Codable, Identifiable, Equatable {
    var id = UUID()
    var name: String?
    var bars: Int = 8
    var ramp: Int?                      // nil: the whole section; 0: at once
    var macros: [String: Double] = [:]  // macro name → target
    var mute: [String] = []
    var unmute: [String] = []
    var key: FormKey?

    enum CodingKeys: String, CodingKey { case name, bars, ramp, macros, mute, unmute, key }

    init(name: String? = nil, bars: Int = 8) { self.name = name; self.bars = bars }

    init(from d: Decoder) throws {
        let c = try d.container(keyedBy: CodingKeys.self)
        name = try c.decodeIfPresent(String.self, forKey: .name)
        bars = try c.decodeIfPresent(Int.self, forKey: .bars) ?? 8
        ramp = try c.decodeIfPresent(Int.self, forKey: .ramp)
        macros = try c.decodeIfPresent([String: Double].self, forKey: .macros) ?? [:]
        func ids(_ k: CodingKeys) -> [String] {
            if let one = try? c.decode(String.self, forKey: k) { return [one] }
            return (try? c.decode([String].self, forKey: k)) ?? []
        }
        mute = ids(.mute); unmute = ids(.unmute)
        key = try c.decodeIfPresent(FormKey.self, forKey: .key)
    }

    func encode(to e: Encoder) throws {
        var c = e.container(keyedBy: CodingKeys.self)
        if let name, !name.isEmpty { try c.encode(name, forKey: .name) }
        try c.encode(bars, forKey: .bars)
        try c.encodeIfPresent(ramp, forKey: .ramp)
        if !macros.isEmpty { try c.encode(macros, forKey: .macros) }
        if !mute.isEmpty { try c.encode(mute, forKey: .mute) }
        if !unmute.isEmpty { try c.encode(unmute, forKey: .unmute) }
        try c.encodeIfPresent(key, forKey: .key)
    }
}

struct FormModel: Codable, Equatable {
    var end = "loop"
    var sections: [FormSection] = []

    enum CodingKeys: String, CodingKey { case end, sections }
    init() {}
    init(from d: Decoder) throws {
        if let c = try? d.container(keyedBy: CodingKeys.self), c.contains(.sections) {
            end = try c.decodeIfPresent(String.self, forKey: .end) ?? "loop"
            sections = try c.decode([FormSection].self, forKey: .sections)
        } else {
            sections = try [FormSection](from: d)       // the array form loops
        }
    }

    /// The scene's form, or nil if it has none.
    static func of(_ sceneJSON: String?) -> FormModel? {
        guard let s = sceneJSON, let obj = (try? JSONSerialization.jsonObject(with: Data(s.utf8))) as? [String: Any],
              let f = obj["form"], let data = try? JSONSerialization.data(withJSONObject: f) else { return nil }
        return try? JSONDecoder().decode(FormModel.self, from: data)
    }

    var json: String {
        let e = JSONEncoder()
        e.outputFormatting = [.sortedKeys]
        return (try? e.encode(self)).flatMap { String(data: $0, encoding: .utf8) } ?? "null"
    }
}

// MARK: The editor

/// The scene's sections: their order and length, where each takes the macros and how fast, which voices
/// enter and leave, a change of key; and what happens after the last.
struct FormEditor: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss
    @State private var form: FormModel
    @State private var selected: UUID?
    private let original: FormModel?

    init(form: FormModel?) {
        original = form
        var f = form ?? FormModel()
        if f.sections.isEmpty { f.sections = [FormSection(name: "Opening", bars: 8)] }
        _form = State(initialValue: f)
        _selected = State(initialValue: f.sections.first?.id)
    }

    private var index: Int? { form.sections.firstIndex { $0.id == selected } }

    var body: some View {
        NavigationStack {
            HStack(spacing: 0) {
                sectionList.frame(width: 300)
                Rectangle().fill(c.rule).frame(width: 1)
                ScrollView {
                    if let i = index { SectionDetail(section: $form.sections[i], number: i + 1).padding(28) }
                }
            }
            .background(c.ground)
            .navigationTitle(original == nil ? "A new form" : "Form")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                if original != nil {
                    ToolbarItem(placement: .destructiveAction) {
                        Button("Remove the form", role: .destructive) {
                            if app.edit({ Sequencer.scene($0, setting: "form", to: nil) }) { dismiss() }
                        }
                    }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Apply") {
                        let json = form.json
                        if app.edit(goTo: index, { Sequencer.scene($0, setting: "form", to: json) }) { dismiss() }
                    }
                    .font(Typeface.text(16, .semibold))
                }
            }
        }
        .tint(c.accent)
    }

    private var sectionList: some View {
        VStack(alignment: .leading, spacing: 0) {
            proportions.padding(.horizontal, 16).padding(.top, 16)
            List {
                ForEach(Array(form.sections.enumerated()), id: \.element.id) { i, s in
                    Button { selected = s.id } label: {
                        HStack {
                            Text(s.name?.isEmpty == false ? s.name! : "Section \(i + 1)").font(Typeface.text(16, s.id == selected ? .medium : .regular)).foregroundStyle(c.ink)
                            Spacer()
                            Text("\(s.bars) bars").font(Typeface.number(13)).foregroundStyle(c.quiet)
                        }
                        .frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .listRowBackground(s.id == selected ? c.faint : c.ground)
                }
                .onMove { form.sections.move(fromOffsets: $0, toOffset: $1) }
                .onDelete { form.sections.remove(atOffsets: $0); if index == nil { selected = form.sections.first?.id } }
            }
            .listStyle(.plain)
            .scrollContentBackground(.hidden)
            .environment(\.editMode, .constant(.active))
            VStack(spacing: 8) {
                HStack(spacing: 8) {
                    Button("Add") {
                        var n = FormSection(name: "Section \(form.sections.count + 1)", bars: 8)
                        n.ramp = nil
                        let at = (index ?? form.sections.count - 1) + 1
                        form.sections.insert(n, at: at); selected = n.id
                    }
                    .buttonStyle(OutlineButtonStyle())
                    Button("Duplicate") {
                        guard let i = index else { return }
                        var d = form.sections[i]; d.id = UUID(); d.name = (d.name ?? "Section") + " again"
                        form.sections.insert(d, at: i + 1); selected = d.id
                    }
                    .buttonStyle(OutlineButtonStyle()).disabled(index == nil)
                }
                .disabled(form.sections.count >= 64)
                HStack(spacing: 12) {
                    Text("After the last").font(Typeface.text(14)).foregroundStyle(c.quiet)
                    Spacer()
                }
                Choice(options: ["Loop", "Hold", "Stop"], selected: ["loop", "hold", "stop"].firstIndex(of: form.end) ?? 0) {
                    form.end = ["loop", "hold", "stop"][$0]
                }
            }
            .padding(16)
        }
        .background(c.ground)
    }

    private var proportions: some View {
        GeometryReader { g in
            let total = max(1, form.sections.map(\.bars).reduce(0, +))
            HStack(spacing: 0) {
                ForEach(form.sections) { s in
                    Rectangle().fill(s.id == selected ? c.accent : c.track)
                        .frame(width: max(2, g.size.width * CGFloat(s.bars) / CGFloat(total) - 2))
                        .padding(.trailing, 2)
                }
            }
        }
        .frame(height: 10)
    }
}

private struct SectionDetail: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @Binding var section: FormSection
    let number: Int

    private static let macroKeys = ["memory", "density", "complexity", "evolution", "tension", "space", "motion", "phraseLength", "resolution"]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            TextField("Section \(number)", text: Binding(get: { section.name ?? "" }, set: { section.name = $0 }))
                .font(Typeface.title(28)).foregroundStyle(c.ink).padding(.bottom, 14)
            group("Length") {
                StepRow(name: "Bars", value: section.bars, range: 1...512, text: "\(section.bars)") { section.bars = $0 }
                HStack(spacing: 6) {
                    Text("").frame(width: 136)
                    ForEach([4, 8, 16, 32], id: \.self) { b in
                        Button("\(b)") { section.bars = b }.buttonStyle(OutlineButtonStyle()).frame(width: 64)
                    }
                    Spacer()
                }
            }
            group("Macros") {
                Text("Where this section takes each macro. Those left alone stay where they are.")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.bottom, 6)
                ForEach(Array(Self.macroKeys.enumerated()), id: \.offset) { k, key in
                    let name = ControlID.allCases[k].name
                    if let v = section.macros[key] {
                        HStack(spacing: 8) {
                            LineSlider(name: name, value: v, range: 0...1, home: 0.5, text: String(format: "%.2f", v)) { section.macros[key] = ($0 * 100).rounded() / 100 }
                            Button { section.macros[key] = nil } label: { Image(systemName: "xmark").frame(width: 44, height: 44) }
                                .buttonStyle(.plain).foregroundStyle(c.quiet).accessibilityLabel("Leave \(name) alone")
                        }
                    } else {
                        HStack {
                            Text(name).font(Typeface.text(16)).foregroundStyle(c.quiet).frame(width: 120, alignment: .leading)
                            Button("Set a target") { section.macros[key] = seq.state.macros[k] }
                                .font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 44)
                            Spacer()
                        }
                    }
                }
                HStack(spacing: 16) {
                    Text("Getting there").font(Typeface.text(16)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
                    Choice(options: ["Over the section", "At once", "In bars"], selected: section.ramp == nil ? 0 : (section.ramp == 0 ? 1 : 2)) {
                        section.ramp = $0 == 0 ? nil : ($0 == 1 ? 0 : min(4, section.bars))
                    }
                }
                .padding(.top, 8)
                if let r = section.ramp, r > 0 {
                    StepRow(name: "Ramp", value: r, range: 1...max(1, section.bars), text: "\(r) bar\(r == 1 ? "" : "s")") { section.ramp = $0 }
                }
            }
            group("Voices") {
                ForEach(seq.voices) { v in
                    let state = section.unmute.contains(v.id) ? 1 : (section.mute.contains(v.id) ? 2 : 0)
                    HStack(spacing: 16) {
                        Text(v.name).font(Typeface.text(16)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
                        Choice(options: ["As before", "Enters", "Leaves"], selected: state) { n in
                            section.mute.removeAll { $0 == v.id }; section.unmute.removeAll { $0 == v.id }
                            if n == 1 { section.unmute.append(v.id) } else if n == 2 { section.mute.append(v.id) }
                        }
                    }
                }
            }
            group("Key") {
                if let k = section.key {
                    HStack(spacing: 8) {
                        StableMenu(key: k.tonic) {
                            ForEach(Array(KeyName.pcNames.enumerated()), id: \.offset) { pc, n in
                                Button(n) { section.key?.tonic = Self.fileTonic[pc] }
                            }
                        } label: { Text(Self.display(k.tonic)).frame(maxWidth: .infinity) }
                        .equatable()
                        .buttonStyle(OutlineButtonStyle()).frame(width: 90)
                        StableMenu(key: k.scale) {
                            ForEach(Sequencer.scales, id: \.index) { sc in Button(sc.name) { section.key?.scale = Self.fileScale(sc.index) } }
                        } label: { Text(Self.scaleDisplay(k.scale)).frame(maxWidth: .infinity) }
                        .equatable()
                        .buttonStyle(OutlineButtonStyle())
                        Button { section.key = nil } label: { Image(systemName: "xmark").frame(width: 44, height: 44) }
                            .buttonStyle(.plain).foregroundStyle(c.quiet).accessibilityLabel("No change of key")
                    }
                } else {
                    Button("Change key at this section") {
                        section.key = FormKey(tonic: Self.fileTonic[((seq.state.tonic % 12) + 12) % 12], scale: Self.fileScale(seq.state.scale))
                    }
                    .font(Typeface.text(15)).foregroundStyle(c.accent).frame(minHeight: 44)
                }
            }
        }
    }

    private func group<V: View>(_ title: String, @ViewBuilder _ content: () -> V) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(Typeface.text(14, .medium)).foregroundStyle(c.quiet).padding(.bottom, 6)
            content()
        }
        .padding(.vertical, 16)
        .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
    }

    static let fileTonic = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
    static func display(_ t: String) -> String { t.replacingOccurrences(of: "b", with: "♭").replacingOccurrences(of: "#", with: "♯") }
    /// The scale's key in scene files ("natural-minor"), from its index.
    static func fileScale(_ i: Int) -> String { Sequencer.scaleKey(Sequencer.canonicalScale(i)) }
    static func scaleDisplay(_ key: String) -> String {
        Sequencer.scales.first { Sequencer.scaleKey($0.index) == key }?.name ?? key
    }
}
