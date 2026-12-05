import SwiftUI
import GenSeqKit

/// A voice's definition, as the scene file has it: its basics, its hand-written pattern, every other setting,
/// and the whole of it as text. Apply rewrites the scene with it and plays on.
struct VoiceEditor: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss
    let voiceID: String
    @State private var def: [String: Any]
    @State private var text: String
    @State private var page = Screenshot.wants("voice-pattern") ? 1 : 0
    @State private var error: String?
    private let engineAtStart: String

    init(voiceID: String, definition: String) {
        self.voiceID = voiceID
        engineAtStart = (Def.parse(definition)?["engine"] as? String) ?? "steps"
        _def = State(initialValue: (try? JSONSerialization.jsonObject(with: Data(definition.utf8))) as? [String: Any] ?? ["id": voiceID])
        _text = State(initialValue: definition)
    }

    var body: some View {
        NavigationStack {
            VStack(alignment: .leading, spacing: 0) {
                Choice(options: ["Settings", "Pattern", "As text"], selected: page) { p in
                    if page == 2, p != 2, let d = Def.parse(text) { def = d }      // what was typed carries over
                    if p == 2 { text = Def.text(def) }
                    page = p
                }
                .frame(width: 420).padding(.bottom, 14)
                if let e = error { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.bottom, 10) }
                ScrollView {
                    switch page {
                    case 0: SettingsPage(def: $def, engineAtStart: engineAtStart)
                    case 1: PatternPage(def: $def)
                    default:
                        TextEditor(text: $text).font(.system(size: 14, design: .monospaced)).foregroundStyle(c.ink)
                            .scrollContentBackground(.hidden).frame(minHeight: 640)
                            .autocorrectionDisabled().textInputAutocapitalization(.never)
                            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                    }
                }
                .scrollIndicators(.hidden)
            }
            .padding(.horizontal, 28).padding(.top, 14)
            .background(c.ground)
            .navigationTitle((def["name"] as? String) ?? voiceID).navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Apply") { apply() }.font(Typeface.text(16, .semibold))
                }
            }
        }
        .tint(c.accent)
    }

    private func apply() {
        let out = page == 2 ? text : Def.text(def)
        guard Def.parse(out) != nil else { error = "The text is not a JSON object"; return }
        var why: String?
        let ok = app.edit { scene in
            let r = Sequencer.scene(scene, replacingVoice: voiceID, with: out)
            if case .failure(let e) = r { why = e.message }
            return r
        }
        if ok { app.message = "Voice changed"; dismiss() } else { error = why ?? app.message; app.message = nil }
    }
}

// MARK: The definition

enum Def {
    static func parse(_ s: String) -> [String: Any]? { (try? JSONSerialization.jsonObject(with: Data(s.utf8))) as? [String: Any] }
    static func text(_ d: Any) -> String {
        guard let data = try? JSONSerialization.data(withJSONObject: d, options: [.prettyPrinted, .sortedKeys, .fragmentsAllowed]) else { return "{}" }
        return String(decoding: data, as: UTF8.self)
    }
    static func isBool(_ x: Any) -> Bool { (x as? NSNumber).map { CFGetTypeID($0) == CFBooleanGetTypeID() } ?? false }
    static func number(_ x: Any?) -> Double? {
        guard let n = x as? NSNumber, CFGetTypeID(n) != CFBooleanGetTypeID() else { return nil }
        return n.doubleValue
    }

    static let pcNames = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
    /// "C4" = 60, as the engine reads them.
    static func midi(_ s: String) -> Int? {
        let base: [Character: Int] = ["C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11]
        var rest = Substring(s.trimmingCharacters(in: .whitespaces))
        guard let l = rest.first.flatMap({ base[Character($0.uppercased())] }) else { return nil }
        rest = rest.dropFirst()
        var pc = l
        while let a = rest.first, "#b♯♭".contains(a) { pc += (a == "#" || a == "♯") ? 1 : -1; rest = rest.dropFirst() }
        guard let oct = Int(rest) else { return nil }
        return (oct + 1) * 12 + pc
    }
    static func name(_ m: Int) -> String { "\(pcNames[((m % 12) + 12) % 12])\(Int((Double(m) / 12).rounded(.down)) - 1)" }

    /// Engines that need nothing but their name, and those that follow another voice.
    static let standalone = ["steps", "turing", "euclidean", "markov", "cellular", "motif", "drone", "tintinnabuli-melody", "pendulum", "additive", "isorhythm", "chords"]
    static let following = ["tintinnabuli", "canon", "echo", "counterpoint"]
    /// Engine-specific blocks, by the member's name.
    static let blocks: Set<String> = ["steps", "turing", "markov", "cellular", "euclid", "drone", "melody", "tintinnabuli", "isorhythm",
                                      "pendulum", "additive", "canon", "chords", "counterpoint", "echo", "motif", "live"]
    /// The voice on another engine: its basics kept, the old engine's block gone, the new one's defaults in.
    static func switching(_ d: [String: Any], to engine: String, source: String?) -> [String: Any] {
        var out = d.filter { !blocks.contains($0.key) }
        out["engine"] = engine
        if engine == "euclidean", var p = out["pattern"] as? [String: Any] { p["rhythm"] = nil; out["pattern"] = p.isEmpty ? nil : p }   // the rhythm is Euclid's
        else if engine != "steps" { out["pattern"] = nil }
        switch engine {
        case "motif": out["motif"] = ["notes": [0, 2, 4, 2, 0]]
        case "additive": out["additive"] = ["phrase": [0, 1, 2, 3, 4]]
        case "isorhythm": out["isorhythm"] = ["color": [0, 2, 4, 5], "talea": [2, 1, 1]]
        case "tintinnabuli": out["tintinnabuli"] = ["source": source ?? "", "positions": [-1]]
        case "canon": out["canon"] = ["source": source ?? "", "delay": "2 beats"]
        case "echo": out["echo"] = ["source": source ?? "", "time": "3/16"]
        case "counterpoint": out["counterpoint"] = ["source": source ?? ""]
        default: break
        }
        return out
    }

    /// The members the settings page shows in its own way.
    static let basics: Set<String> = ["id", "name", "engine", "port", "channel", "step", "register", "range", "velocity", "gate", "pattern"]
}

// MARK: Settings

private struct SettingsPage: View {
    @Environment(\.palette) private var c
    @EnvironmentObject var seq: Sequencer
    @Binding var def: [String: Any]
    let engineAtStart: String

    private static let steps = ["1/2", "1/4", "1/8", "1/12", "1/16", "1/24", "1/32"]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            group("The voice") {
                row("Name") {
                    TextField("Name", text: Binding(get: { def["name"] as? String ?? "" }, set: { def["name"] = $0 }))
                        .font(Typeface.text(16)).foregroundStyle(c.ink)
                }
                row("Engine") {
                    Text(VoiceSheet.engineName(def["engine"] as? String ?? "steps")).font(Typeface.text(16)).foregroundStyle(c.ink)
                    StableMenu(key: [AnyHashable(seq.voices), AnyHashable(def["id"] as? String ?? "")]) {
                        Section("On its own") {
                            ForEach(Def.standalone, id: \.self) { e in Button(VoiceSheet.engineName(e)) { def = Def.switching(def, to: e, source: nil) } }
                        }
                        let others = seq.voices.filter { $0.id != def["id"] as? String }
                        if !others.isEmpty {
                            ForEach(Def.following, id: \.self) { e in
                                Menu(VoiceSheet.engineName(e) + ", following…") {
                                    ForEach(others) { o in Button(o.name) { def = Def.switching(def, to: e, source: o.id) } }
                                }
                            }
                        }
                    } label: { Text("Change…").font(Typeface.text(15)).foregroundStyle(c.accent) }
                    .equatable()
                }
                if (def["engine"] as? String ?? "steps") != engineAtStart {
                    Text("The new engine starts from its defaults. Its settings are under Everything else.")
                        .font(Typeface.text(13)).foregroundStyle(c.quiet)
                }
                StepRow(name: "Channel", value: def["channel"] as? Int ?? 1, range: 1...16, text: "\(def["channel"] as? Int ?? 1)") { def["channel"] = $0 }
                row("Step") {
                    let cur = def["step"] as? String ?? "1/16"
                    StableMenu(key: cur) {
                        ForEach(Self.steps, id: \.self) { s in Button(s) { def["step"] = s } }
                    } label: {
                        HStack { Text(cur).font(Typeface.number(15)).foregroundStyle(c.ink); Image(systemName: "chevron.up.chevron.down").foregroundStyle(c.quiet) }
                            .padding(.horizontal, 12).frame(minHeight: 40).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                    }
                    .equatable()
                }
            }
            group("Pitch") {
                noteRow("Register", get: { Def.midi(def["register"] as? String ?? "") ?? 48 }, set: { def["register"] = Def.name($0) })
                let range = (def["range"] as? [Any])?.compactMap { ($0 as? String).flatMap(Def.midi) ?? ($0 as? Int) } ?? []
                let reg = Def.midi(def["register"] as? String ?? "") ?? 48
                let lo = range.count == 2 ? range[0] : reg - 5, hi = range.count == 2 ? range[1] : reg + 19
                noteRow("Lowest", get: { lo }, set: { def["range"] = [Def.name(min($0, hi)), Def.name(hi)] })
                noteRow("Highest", get: { hi }, set: { def["range"] = [Def.name(lo), Def.name(max($0, lo))] })
                if def["range"] != nil {
                    Button("Range from the register") { def["range"] = nil }.font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 40)
                }
            }
            group("Playing") {
                let vel = (def["velocity"] as? [Any])?.compactMap { Def.number($0).map { Int($0) } } ?? [70, 100]
                let vlo = vel.first ?? 70, vhi = vel.count > 1 ? vel[1] : vlo
                StepRow(name: "Softest", value: vlo, range: 1...127, text: "\(vlo)") { def["velocity"] = [min($0, vhi), vhi] }
                StepRow(name: "Loudest", value: vhi, range: 1...127, text: "\(vhi)") { def["velocity"] = [vlo, max($0, vlo)] }
                let gate = Def.number(def["gate"]) ?? 0.5
                LineSlider(name: "Gate", value: gate, range: 0.05...2, home: 0.5, text: String(format: "%.2f", gate)) { def["gate"] = ($0 * 100).rounded() / 100 }
            }
            let others = def.keys.filter { !Def.basics.contains($0) }.sorted()
            if !others.isEmpty {
                group("Everything else") {
                    ForEach(others, id: \.self) { k in
                        MemberEditor(name: k, value: Binding(get: { def[k] ?? NSNull() }, set: { def[k] = $0 }), remove: { def[k] = nil })
                    }
                }
            }
        }
    }

    private func group<V: View>(_ title: String, @ViewBuilder _ content: () -> V) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(title).font(Typeface.text(13, .medium)).foregroundStyle(c.quiet).padding(.top, 18)
            content()
        }
        .padding(.bottom, 12)
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
    }

    private func row<V: View>(_ name: String, @ViewBuilder _ content: () -> V) -> some View {
        HStack(spacing: 12) {
            Text(name).font(Typeface.text(15)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
            content()
            Spacer()
        }
        .frame(minHeight: 44)
    }

    private func noteRow(_ name: String, get: () -> Int, set: @escaping (Int) -> Void) -> some View {
        let m = get()
        return StepRow(name: name, value: m, range: 12...115, text: Def.name(m), set: set)
    }
}

/// One member of the definition: a number, a switch, a word, or (for lists and groups) its parts.
private struct MemberEditor: View {
    @Environment(\.palette) private var c
    let name: String
    @Binding var value: Any
    let remove: (() -> Void)?
    @State private var open = false
    @State private var draft = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(spacing: 12) {
                Text(name).font(Typeface.text(15)).foregroundStyle(c.ink).frame(width: 150, alignment: .leading).lineLimit(1)
                editor
                Spacer(minLength: 0)
                if let remove {
                    Button { remove() } label: { Image(systemName: "xmark").font(.system(size: 12)).foregroundStyle(c.quiet).frame(width: 36, height: 36) }
                        .buttonStyle(.plain).accessibilityLabel("Remove \(name)")
                }
            }
            .frame(minHeight: 44)
            if open, let obj = value as? [String: Any] {
                VStack(alignment: .leading, spacing: 0) {
                    ForEach(obj.keys.sorted(), id: \.self) { k in
                        MemberEditor(name: k, value: Binding(get: { (value as? [String: Any])?[k] ?? NSNull() }, set: { nv in
                            var o = value as? [String: Any] ?? [:]; o[k] = nv; value = o
                        }), remove: { var o = value as? [String: Any] ?? [:]; o[k] = nil; value = o })
                    }
                }
                .padding(.leading, 18)
                .overlay(alignment: .leading) { Rectangle().fill(c.rule).frame(width: 1) }
            }
        }
    }

    @ViewBuilder private var editor: some View {
        if Def.isBool(value) {
            Toggle("", isOn: Binding(get: { (value as? Bool) ?? false }, set: { value = NSNumber(value: $0) })).labelsHidden()
        } else if let n = Def.number(value) {
            NumberField(value: n) { value = $0 }
        } else if let s = value as? String {
            TextField(name, text: Binding(get: { s }, set: { value = $0 })).font(Typeface.text(15)).foregroundStyle(c.ink)
                .textInputAutocapitalization(.never).autocorrectionDisabled()
                .padding(.horizontal, 10).frame(minHeight: 38).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
        } else if value is [String: Any] {
            Button(open ? "Close" : "\((value as? [String: Any])?.count ?? 0) settings") { open.toggle() }
                .font(Typeface.text(14)).foregroundStyle(c.accent)
        } else {
            // a list, or anything else: as text, taken when it reads
            TextField("JSON", text: Binding(get: { draft.isEmpty ? Def.text(value) .replacingOccurrences(of: "\n", with: " ") : draft }, set: { t in
                draft = t
                if let d = t.data(using: .utf8), let x = try? JSONSerialization.jsonObject(with: d, options: [.fragmentsAllowed]) { value = x }
            }))
            .font(.system(size: 14, design: .monospaced)).foregroundStyle(c.ink)
            .textInputAutocapitalization(.never).autocorrectionDisabled()
            .padding(.horizontal, 10).frame(minHeight: 38).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
        }
    }
}

private struct NumberField: View {
    @Environment(\.palette) private var c
    let value: Double
    let set: (Any) -> Void
    @State private var text: String?

    var body: some View {
        let shown = value == value.rounded() && abs(value) < 1e9 ? String(Int(value)) : String(value)
        TextField("0", text: Binding(get: { text ?? shown }, set: { t in
            text = t
            if let i = Int(t) { set(i) } else if let d = Double(t) { set(d) }
        }))
        .keyboardType(.numbersAndPunctuation)
        .font(Typeface.number(15)).foregroundStyle(c.ink)
        .padding(.horizontal, 10).frame(width: 120, height: 38).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
    }
}

// MARK: Pattern

/// The hand-written pattern: a rhythm of steps (note, rest, tie, ratchet) and a line of scale degrees.
private struct PatternPage: View {
    @Environment(\.palette) private var c
    @Binding var def: [String: Any]

    private var pattern: [String: Any] { def["pattern"] as? [String: Any] ?? [:] }
    /// The rhythm's steps: what each is (x . - or a ratchet count) and how many steps it lasts ("x*3").
    private var rhythm: [(ch: Character, len: Int)] { RhythmText.steps((pattern["rhythm"] as? String) ?? "") }
    /// Degrees, nil for a rest; nil overall when the pitches are written some other way (names, chords).
    private var degrees: [Int?]? { parsed?.map { $0?.degree } }
    /// Each step: a degree and its alteration as written ("#", "b", ""), or nil for a rest.
    private var parsed: [(degree: Int, alt: String)?]? {
        guard let a = pattern["pitch"] as? [Any] else { return pattern["pitch"] == nil ? [] : nil }
        var out: [(degree: Int, alt: String)?] = []
        for x in a {
            if x is NSNull { out.append(nil) }
            else if let n = Def.number(x), n == n.rounded() { out.append((Int(n), "")) }
            else if let t = x as? String, t.range(of: #"^-?\d+[#b]*$"#, options: .regularExpression) != nil {
                let digits = t.prefix { $0 == "-" || $0.isNumber }
                guard let d = Int(digits) else { return nil }
                out.append((d, String(t.dropFirst(digits.count))))
            } else { return nil }
        }
        return out
    }
    /// The pitch layer for these degrees: a step left on its degree keeps its alteration.
    private func pitchValue(_ a: [Int?]) -> [Any] {
        let old = parsed ?? []
        return a.enumerated().map { i, d -> Any in
            guard let d else { return NSNull() }
            if i < old.count, let o = old[i], o.degree == d, !o.alt.isEmpty { return "\(d)\(o.alt)" }
            return NSNumber(value: d)
        }
    }

    private func setPattern(_ key: String, _ v: Any?) {
        var p = pattern; p[key] = v
        def["pattern"] = p.isEmpty ? nil : p
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("A hand-written pattern replaces what the engine would generate for that layer. Layers may differ in length: each cycles on its own.")
                .font(Typeface.text(14)).foregroundStyle(c.quiet)
            rhythmEditor
            pitchEditor
            velocityEditor
            if def["pattern"] != nil {
                Button("Remove the pattern: the engine generates it") { def["pattern"] = nil }
                    .font(Typeface.text(15)).foregroundStyle(c.accent).frame(minHeight: 44)
            }
        }
        .padding(.top, 6)
    }

    // x note · . rest · - tie · 2–4 ratchet
    private static let cycle: [Character] = ["x", ".", "-", "2", "3", "4"]

    private var rhythmEditor: some View {
        let r = rhythm
        return VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text("Rhythm").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                Text(r.isEmpty ? "generated" : "\(r.count) steps").font(Typeface.text(14)).foregroundStyle(c.quiet)
                Spacer()
                lengthButtons(r.count) { n in
                    var a = r
                    if n < a.count { a = Array(a.prefix(n)) } else { a += Array(repeating: (Character("."), 1), count: n - a.count) }
                    setPattern("rhythm", a.isEmpty ? nil : RhythmText.text(a))
                }
            }
            Text("Tap a step: note, rest, tie, then two to four repeats.").font(Typeface.text(13)).foregroundStyle(c.quiet)
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 4), count: 16), spacing: 4) {
                ForEach(Array(r.enumerated()), id: \.offset) { i, step in
                    let ch = step.ch
                    Button {
                        var a = r
                        let k = Self.cycle.firstIndex(of: ch) ?? 0
                        a[i].ch = Self.cycle[(k + 1) % Self.cycle.count]
                        setPattern("rhythm", RhythmText.text(a))
                    } label: {
                        Text(ch == "x" ? "" : ch == "." ? "" : ch == "-" ? "—" : String(ch))
                            .font(Typeface.number(14)).foregroundStyle(ch == "x" || ch.isNumber ? c.ground : c.ink)
                            .frame(maxWidth: .infinity, minHeight: 44)
                            .background(ch == "x" || ch.isNumber ? c.ink : ch == "-" ? c.faint : Color.clear)
                            .overlay(Rectangle().strokeBorder(i % 4 == 0 ? c.quiet : c.rule, lineWidth: 1))
                            .overlay(alignment: .bottomTrailing) {
                                if step.len > 1 {
                                    Text("×\(step.len)").font(Typeface.number(10))
                                        .foregroundStyle(ch == "x" || ch.isNumber ? c.ground : c.quiet).padding(3)
                                }
                            }
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Step \(i + 1): \(ch == "x" ? "note" : ch == "." ? "rest" : ch == "-" ? "tie" : "\(ch) repeats")\(step.len > 1 ? ", \(step.len) steps long" : "")")
                }
            }
        }
    }

    private var pitchEditor: some View {
        VStack(alignment: .leading, spacing: 8) {
            if let d = degrees {
                HStack {
                    Text("Pitch").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                    Text(d.isEmpty ? "generated" : "\(d.count) notes, scale degrees from the voice's tonic").font(Typeface.text(14)).foregroundStyle(c.quiet)
                    Spacer()
                    lengthButtons(d.count) { n in
                        var a = d
                        if n < a.count { a = Array(a.prefix(n)) } else { a += Array(repeating: Optional(0), count: n - a.count) }
                        setPattern("pitch", a.isEmpty ? nil : pitchValue(a))
                    }
                }
                Text("Tap a cell to put the note on that degree; tap it again for a rest.").font(Typeface.text(13)).foregroundStyle(c.quiet)
                if !d.isEmpty {
                    let top = max(9, (d.compactMap { $0 }.max() ?? 0) + 2), bottom = min(-2, (d.compactMap { $0 }.min() ?? 0) - 1)
                    ScrollView(.horizontal) {
                        VStack(spacing: 2) {
                            ForEach((bottom...top).reversed(), id: \.self) { deg in
                                HStack(spacing: 2) {
                                    Text(deg == 0 ? "1" : "\(deg >= 0 ? deg + 1 : deg)").font(Typeface.number(11))
                                        .foregroundStyle(deg % 7 == 0 ? c.ink : c.quiet).frame(width: 28, alignment: .trailing)
                                    ForEach(Array(d.enumerated()), id: \.offset) { i, v in
                                        let on = v == deg
                                        Button {
                                            var a = d
                                            a[i] = on ? nil : deg
                                            setPattern("pitch", pitchValue(a))
                                        } label: {
                                            let alt = on ? (parsed?[i]?.alt ?? "") : ""
                                            Rectangle().fill(on ? c.accent : (deg % 7 == 0 ? c.faint : Color.clear))
                                                .frame(width: 34, height: 20)
                                                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 0.5))
                                                .overlay { if !alt.isEmpty { Text(alt.replacingOccurrences(of: "#", with: "♯").replacingOccurrences(of: "b", with: "♭")).font(Typeface.text(11, .semibold)).foregroundStyle(c.ground) } }
                                        }
                                        .buttonStyle(.plain)
                                    }
                                }
                            }
                            HStack(spacing: 2) {
                                Spacer().frame(width: 28)
                                ForEach(Array(d.enumerated()), id: \.offset) { i, v in
                                    Text(v == nil ? "rest" : "\(i + 1)").font(Typeface.number(10)).foregroundStyle(c.quiet).frame(width: 34)
                                }
                            }
                        }
                    }
                    .scrollIndicators(.hidden)
                }
            } else {
                Text("Pitch").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                Text("Written as note names or chords: edit it on the Settings page or as text.").font(Typeface.text(14)).foregroundStyle(c.quiet)
            }
        }
    }

    private var velocities: [Int]? {
        guard let a = pattern["velocity"] as? [Any] else { return pattern["velocity"] == nil ? [] : nil }
        let v = a.compactMap { Def.number($0).map { Int($0) } }
        return v.count == a.count ? v : nil
    }

    private var velocityEditor: some View {
        VStack(alignment: .leading, spacing: 8) {
            if let v = velocities {
                HStack {
                    Text("Velocity").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                    Text(v.isEmpty ? "generated" : "\(v.count) steps").font(Typeface.text(14)).foregroundStyle(c.quiet)
                    Spacer()
                    lengthButtons(v.count) { n in
                        var a = v
                        if n < a.count { a = Array(a.prefix(n)) } else { a += Array(repeating: a.last ?? 90, count: n - a.count) }
                        setPattern("velocity", a.isEmpty ? nil : a)
                    }
                }
                if !v.isEmpty {
                    Text("Drag a bar up or down.").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    ScrollView(.horizontal) {
                        HStack(alignment: .bottom, spacing: 2) {
                            ForEach(Array(v.enumerated()), id: \.offset) { i, x in
                                VStack(spacing: 2) {
                                    GeometryReader { g in
                                        ZStack(alignment: .bottom) {
                                            Rectangle().fill(c.faint)
                                            Rectangle().fill(c.ink).frame(height: g.size.height * CGFloat(x) / 127)
                                        }
                                        .contentShape(Rectangle())
                                        .gesture(DragGesture(minimumDistance: 0).onChanged { d in
                                            var a = v
                                            a[i] = max(1, min(127, Int((1 - d.location.y / g.size.height) * 127)))
                                            setPattern("velocity", a)
                                        })
                                    }
                                    .frame(width: 34, height: 96)
                                    Text("\(x)").font(Typeface.number(10)).foregroundStyle(c.quiet)
                                }
                                .accessibilityElement().accessibilityLabel("Step \(i + 1) velocity").accessibilityValue("\(x)")
                                .accessibilityAdjustableAction { dir in
                                    var a = v
                                    a[i] = max(1, min(127, x + (dir == .increment ? 4 : -4)))
                                    setPattern("velocity", a)
                                }
                            }
                        }
                    }
                    .scrollIndicators(.hidden)
                }
            }
        }
    }

    private func lengthButtons(_ n: Int, _ set: @escaping (Int) -> Void) -> some View {
        HStack(spacing: 6) {
            Button { set(max(0, n - 1)) } label: { Image(systemName: "minus").frame(width: 44, height: 40) }
                .buttonStyle(.plain).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1)).disabled(n == 0)
            Button { set(min(64, n + 1)) } label: { Image(systemName: "plus").frame(width: 44, height: 40) }
                .buttonStyle(.plain).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
            ForEach([8, 16], id: \.self) { k in
                Button("\(k)") { set(k) }.font(Typeface.number(14)).foregroundStyle(c.ink).frame(width: 44, height: 40)
                    .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1)).buttonStyle(.plain)
            }
        }
        .foregroundStyle(c.ink)
    }
}

/// A pattern's rhythm as written: steps of x . - or a ratchet count, each optionally "*n" steps long.
enum RhythmText {
    static func steps(_ text: String) -> [(ch: Character, len: Int)] {
        var out: [(ch: Character, len: Int)] = []
        let a = Array(text)
        var i = 0
        while i < a.count {
            let ch = a[i]; i += 1
            if ch == " " || ch == "|" { continue }
            var len = 1
            if i < a.count, a[i] == "*" {
                var j = i + 1, n = 0
                while j < a.count, let d = a[j].wholeNumberValue { n = n * 10 + d; j += 1 }
                if n > 0 { len = n }
                i = j
            }
            out.append((ch, len))
        }
        return out
    }
    static func text(_ steps: [(ch: Character, len: Int)]) -> String {
        var out = ""
        for s in steps {
            if s.ch.isNumber, out.last?.isNumber == true { out += " " }   // "-*2 3", not "-*23"
            out += s.len > 1 ? "\(s.ch)*\(s.len)" : String(s.ch)
        }
        return out
    }
}
