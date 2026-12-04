import SwiftUI
import GenSeqKit

/// Every voice in every scene (the bundled ones and the musician's own), to add to a scene or start one with.
struct CatalogVoice: Identifiable {
    let id: String              // scene id + voice id
    let voiceID: String
    let name: String
    let engine: String
    let channel: Int
    let follows: [String]       // the names of the voices it brings with it
    let sceneTitle: String
    let sceneJSON: String
}

enum VoiceCatalog {
    static func load(_ presets: [Preset]) -> [CatalogVoice] {
        var out: [CatalogVoice] = []
        for p in presets {
            guard let json = Sequencer.resolvedScene(at: p.url),
                  let obj = try? JSONSerialization.jsonObject(with: Data(json.utf8)) as? [String: Any],
                  let voices = obj["voices"] as? [[String: Any]] else { continue }
            let ids = Set(voices.compactMap { $0["id"] as? String })
            let nameOf = { (id: String) in (voices.first { $0["id"] as? String == id }?["name"] as? String) ?? id }
            for v in voices {
                guard let id = v["id"] as? String else { continue }
                var named = Set<String>()
                strings(v, into: &named)
                named.remove(id)
                out.append(CatalogVoice(id: p.id + "#" + id, voiceID: id, name: (v["name"] as? String) ?? id,
                                        engine: (v["engine"] as? String) ?? "steps", channel: (v["channel"] as? Int) ?? 1,
                                        follows: named.intersection(ids).sorted().map(nameOf),
                                        sceneTitle: p.title, sceneJSON: json))
            }
        }
        return out
    }

    private static func strings(_ x: Any, into s: inout Set<String>) {
        if let t = x as? String { s.insert(t) }
        else if let a = x as? [Any] { a.forEach { strings($0, into: &s) } }
        else if let o = x as? [String: Any] { o.values.forEach { strings($0, into: &s) } }
    }
}

/// The catalog, by engine or by scene, searchable. `pick` is given the voice chosen.
struct VoicePicker: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    let pick: (CatalogVoice) -> Void
    @State private var voices: [CatalogVoice] = []
    @State private var search = ""
    @State private var byScene = false

    private var groups: [(String, [CatalogVoice])] {
        let q = search.trimmingCharacters(in: .whitespaces).lowercased()
        let list = q.isEmpty ? voices : voices.filter {
            $0.name.lowercased().contains(q) || $0.engine.contains(q) || $0.sceneTitle.lowercased().contains(q)
        }
        let key = { (v: CatalogVoice) in byScene ? v.sceneTitle : VoiceSheet.engineName(v.engine) }
        return Dictionary(grouping: list, by: key).sorted { $0.key.localizedCompare($1.key) == .orderedAscending }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(spacing: 12) {
                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundStyle(c.quiet)
                    TextField("Search voices", text: $search).font(Typeface.text(16)).foregroundStyle(c.ink)
                        .textInputAutocapitalization(.never).autocorrectionDisabled()
                }
                .padding(.horizontal, 12).frame(height: 44)
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                Choice(options: ["By engine", "By scene"], selected: byScene ? 1 : 0) { byScene = $0 == 1 }.frame(width: 260)
            }
            .padding(.bottom, 12)
            if voices.isEmpty { ProgressView().frame(maxWidth: .infinity).padding(40) }
            ScrollView {
                LazyVStack(alignment: .leading, spacing: 0) {
                    ForEach(groups, id: \.0) { g in
                        Text(g.0).font(Typeface.text(13, .medium)).foregroundStyle(c.quiet).padding(.top, 18).padding(.bottom, 4)
                        ForEach(g.1) { v in row(v) }
                    }
                }
            }
            .scrollIndicators(.hidden)
        }
        .task { if voices.isEmpty { voices = VoiceCatalog.load(app.presets) } }
    }

    private func row(_ v: CatalogVoice) -> some View {
        Button { pick(v) } label: {
            HStack(spacing: 14) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(v.name).font(Typeface.text(17)).foregroundStyle(c.ink).lineLimit(1)
                    Text(byScene ? VoiceSheet.engineName(v.engine) : "from \(v.sceneTitle)").font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(1)
                }
                Spacer()
                if !v.follows.isEmpty {
                    Text("with " + v.follows.joined(separator: ", ")).font(Typeface.text(13)).foregroundStyle(c.accent).lineLimit(1)
                }
                Image(systemName: "plus").font(.system(size: 14, weight: .medium)).foregroundStyle(c.quiet).frame(width: 30)
            }
            .frame(minHeight: 56).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
    }
}

/// Add a voice from the catalog to the scene playing.
struct AddVoiceSheet: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            VoicePicker { v in
                if app.edit({ Sequencer.scene($0, addingVoice: v.voiceID, from: v.sceneJSON) }) {
                    app.message = "Added “\(v.name)”" + (v.follows.isEmpty ? "" : " with " + v.follows.joined(separator: ", "))
                    dismiss()
                }
            }
            .padding(.horizontal, 28).padding(.top, 12)
            .background(c.ground)
            .navigationTitle("Add a voice").navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } } }
        }
        .tint(c.accent)
    }
}

/// A new scene of the musician's own: a name, tempo, key and metre, and a first voice. More voices, and a form,
/// are added on the performance page.
struct NewSceneSheet: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss
    @State private var name = "New scene"
    @State private var tempo = 90.0
    @State private var tonic = 0
    @State private var scale = KeyPicker.common.first?.index ?? 0
    @State private var beats = 4
    @State private var error: String?

    var body: some View {
        NavigationStack {
            HStack(alignment: .top, spacing: 0) {
                VStack(alignment: .leading, spacing: 18) {
                    TextField("Name", text: $name).font(Typeface.title(26)).foregroundStyle(c.ink)
                        .padding(.bottom, 6).overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
                    LineSlider(name: "Tempo", value: tempo, range: 30...200, home: 90, text: "\(Int(tempo.rounded())) bpm") { tempo = $0.rounded() }
                    StepRow(name: "Beats a bar", value: beats, range: 1...12, text: "\(beats)") { beats = $0 }
                    Text("Key").font(Typeface.text(15)).foregroundStyle(c.quiet)
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 6), spacing: 6) {
                        ForEach(0..<12, id: \.self) { pc in
                            let on = tonic == pc
                            Button { tonic = pc } label: {
                                Text(KeyName.pcNames[pc]).font(Typeface.text(16, on ? .semibold : .regular))
                                    .foregroundStyle(on ? c.ground : c.ink).frame(maxWidth: .infinity, minHeight: 44)
                                    .background(on ? c.ink : Color.clear)
                                    .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    Menu {
                        Section("Common") { ForEach(KeyPicker.common, id: \.index) { s in Button(s.name) { scale = s.index } } }
                        Section("Every scale") { ForEach(Sequencer.scales, id: \.index) { s in Button(s.name) { scale = s.index } } }
                    } label: {
                        HStack { Text(Sequencer.scaleName(scale)).font(Typeface.text(16)).foregroundStyle(c.ink); Spacer(); Image(systemName: "chevron.up.chevron.down").foregroundStyle(c.quiet) }
                            .padding(.horizontal, 12).frame(minHeight: 44).overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                    }
                    if let e = error { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent) }
                    Spacer()
                }
                .frame(width: 320).padding(24)
                Rectangle().fill(c.rule).frame(width: 1)
                VStack(alignment: .leading, spacing: 6) {
                    Text("Start with a voice").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                    Text("It plays in your key and tempo. Add more voices, and a form, once the scene is open.")
                        .font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.bottom, 10)
                    VoicePicker { create($0) }
                }
                .padding(28)
            }
            .background(c.ground)
            .navigationTitle("New scene").navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } } }
        }
        .tint(c.accent)
    }

    private func create(_ v: CatalogVoice) {
        let n = name.trimmingCharacters(in: .whitespaces).isEmpty ? "New scene" : name
        switch Sequencer.newScene(name: n, bpm: tempo, tonic: tonic, scale: scale, beatsPerBar: beats, voice: v.voiceID, from: v.sceneJSON) {
        case .failure(let e): error = e.message
        case .success(let json): if app.create(json, name: n) { dismiss() }
        }
    }
}
