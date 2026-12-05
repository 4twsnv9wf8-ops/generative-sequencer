import CoreAudioKit
import SwiftUI
import GenSeqKit

/// The plug-in's factory and view: a list of the scenes, and what is playing.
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
        preferredContentSize = CGSize(width: 520, height: 420)
        show()
    }

    private func show() {
        guard isViewLoaded, children.isEmpty, let au = audioUnit else { return }
        let host = UIHostingController(rootView: PluginView(model: PluginModel(au: au)))
        addChild(host)
        host.view.frame = view.bounds
        host.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(host.view)
        host.didMove(toParent: self)
    }
}

@MainActor
final class PluginModel: ObservableObject {
    struct Scene: Identifiable, Hashable { let id: String; let url: URL; let name: String; var mine = false }
    let au: NumerusAudioUnit
    @Published var scenes: [Scene] = []
    @Published var state = PluginEngine.State()
    @Published var sceneName = ""
    @Published var voiceNames: [String] = []
    @Published var sections: [(name: String, bars: Int)] = []
    @Published var message: String?
    private var timer: Timer?

    init(au: NumerusAudioUnit) {
        self.au = au
        scenes = PluginModel.bundled()
        sceneName = au.engine.sceneName
        timer = Timer.scheduledTimer(withTimeInterval: 1.0 / 15, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.poll() }
        }
    }

    deinit { timer?.invalidate() }

    private func poll() {
        state = au.engine.state()
        let name = au.engine.sceneName
        if name != sceneName || voiceNames.count != state.voices.count {   // a scene came in: its voices and form
            sceneName = name
            voiceNames = au.engine.voiceNames
            sections = au.engine.sections
        }
    }

    func choose(_ s: Scene, tries: Int = 20) {
        switch au.engine.load(url: s.url, playing: state.playing) {
        case .loaded: message = nil; sceneName = au.engine.sceneName
        case .waiting:
            guard tries > 0 else { message = "The last change is still arriving"; return }
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { MainActor.assumeIsolated { self.choose(s, tries: tries - 1) } }
        case .failed(let e): message = e
        }
    }

    /// Through the parameter, so the host hears of it (and records it as automation if it is recording).
    func setMacro(_ k: Int, _ v: Double) {
        au.parameterTree?.parameter(withAddress: AUParameterAddress(k))?.setValue(AUValue(v), originator: nil)
    }

    /// The scenes in the plug-in's presets folder, by name (performances, which are not scenes, left out).
    static func bundled() -> [Scene] {
        guard let root = Bundle.main.url(forResource: "presets", withExtension: nil),
              let walker = FileManager.default.enumerator(at: root, includingPropertiesForKeys: nil) else { return [] }
        var out: [Scene] = []
        for case let url as URL in walker where url.pathExtension == "json" {
            let rel = url.path.replacingOccurrences(of: root.path + "/", with: "")
            if rel.contains("performances/") { continue }
            let json = (try? Data(contentsOf: url)).flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] }
            let name = json?["name"] as? String ?? url.deletingPathExtension().lastPathComponent.replacingOccurrences(of: "_", with: " ")
            out.append(Scene(id: rel, url: url, name: name))
        }
        out.sort { $0.name.localizedCompare($1.name) == .orderedAscending }
        return mine() + out
    }

    /// The musician's own scenes, as the app shares them (App Group), first.
    static func mine() -> [Scene] {
        guard let dir = FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: "group.studio.numerus")?.appendingPathComponent("Scenes"),
              let files = try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil) else { return [] }
        return files.filter { $0.pathExtension == "json" }.map { url in
            let json = (try? Data(contentsOf: url)).flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] }
            return Scene(id: "mine/" + url.lastPathComponent, url: url, name: json?["name"] as? String ?? url.deletingPathExtension().lastPathComponent, mine: true)
        }
        .sorted { $0.name.localizedCompare($1.name) == .orderedAscending }
    }
}

struct PluginView: View {
    @ObservedObject var model: PluginModel
    @State private var page = 0

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .firstTextBaseline, spacing: 16) {
                Text("Numerus").font(.system(size: 22, weight: .semibold, design: .serif))
                Text(model.sceneName).font(.system(size: 17)).foregroundStyle(.secondary).lineLimit(1)
                Spacer()
                Text(model.state.playing
                     ? String(format: "%d·%d  %.0f BPM", model.state.bar + 1, Int(model.state.beat) + 1, model.state.bpm)
                     : (model.au.hostLeads ? "waiting for the host to play" : "stopped"))
                    .font(.system(size: 15).monospacedDigit()).foregroundStyle(.secondary)
                if !model.au.hostLeads {
                    Button(model.state.playing ? "Stop" : "Play") {
                        if model.state.playing { model.au.engine.stop() } else { model.au.engine.play() }
                    }
                    .buttonStyle(.bordered)
                }
            }
            .padding(16)
            if let m = model.message {
                Text(m).font(.system(size: 13)).foregroundStyle(.red).padding(.horizontal, 16).padding(.bottom, 8)
            }
            HStack(spacing: 10) {                           // the macros: the host sees and automates them too
                ForEach(0..<PluginEngine.macroCount, id: \.self) { k in
                    VStack(spacing: 4) {
                        MacroBar(value: model.state.macros[k]) { model.setMacro(k, $0) }
                        Text(PluginEngine.macroNames[k].prefix(5)).font(.system(size: 11)).foregroundStyle(.secondary).lineLimit(1)
                    }
                }
            }
            .padding(.horizontal, 16).padding(.bottom, 12)
            Picker("Page", selection: $page) {
                Text("Scenes").tag(0)
                Text("Voices").tag(1)
                Text("Form").tag(2)
            }
            .pickerStyle(.segmented).padding(.horizontal, 16).padding(.bottom, 8)
            Divider()
            switch page {
            case 0:
                List(model.scenes) { s in
                    Button { model.choose(s) } label: {
                        HStack {
                            Text(s.name)
                            if s.mine { Text("mine").font(.system(size: 12)).foregroundStyle(.secondary) }
                            Spacer()
                            if s.name == model.sceneName { Image(systemName: "checkmark") }
                        }
                    }
                }
                .listStyle(.plain)
            case 1:
                List(Array(model.voiceNames.enumerated()), id: \.offset) { i, name in
                    let v = i < model.state.voices.count ? model.state.voices[i] : PluginEngine.Voice()
                    HStack(spacing: 14) {
                        Button { model.au.engine.mute(i, !v.muted) } label: {
                            Image(systemName: v.muted ? "speaker.slash" : "speaker.wave.2").frame(width: 28)
                        }
                        .buttonStyle(.borderless)
                        .accessibilityLabel(v.muted ? "Unmute \(name)" : "Mute \(name)")
                        Text(name).frame(width: 120, alignment: .leading).lineLimit(1).foregroundStyle(v.muted ? .secondary : .primary)
                        Text("density").font(.system(size: 12)).foregroundStyle(.secondary)
                        Slider(value: Binding(get: { v.density }, set: { model.au.engine.setDensity(i, $0) }), in: 0...2)
                        Stepper("octave \(v.octave > 0 ? "+" : "")\(v.octave)", value: Binding(get: { v.octave }, set: { model.au.engine.setOctave(i, $0) }), in: -3...3)
                            .font(.system(size: 13)).fixedSize()
                    }
                }
                .listStyle(.plain)
            default:
                if model.sections.isEmpty {
                    Text("This scene has no form: it plays as one section.").foregroundStyle(.secondary).padding(16)
                    Spacer()
                } else {
                    List(Array(model.sections.enumerated()), id: \.offset) { i, sec in
                        Button { model.au.engine.goToSection(i) } label: {
                            HStack {
                                Text(sec.name.isEmpty ? "Section \(i + 1)" : sec.name)
                                Text("\(sec.bars) bars").font(.system(size: 13)).foregroundStyle(.secondary)
                                Spacer()
                                if model.state.formSection == i { Image(systemName: "play.fill") }
                            }
                        }
                    }
                    .listStyle(.plain)
                }
            }
        }
        .onAppear { model.scenes = PluginModel.bundled() }   // the app may have saved a scene since
    }
}

/// A macro as a vertical bar: drag to set.
struct MacroBar: View {
    let value: Double
    let set: (Double) -> Void
    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .bottom) {
                Rectangle().strokeBorder(Color.primary.opacity(0.4), lineWidth: 1)
                Rectangle().fill(Color.primary.opacity(0.75)).frame(height: g.size.height * value)
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { d in set(min(1, max(0, 1 - d.location.y / g.size.height))) })
        }
        .frame(minWidth: 28, maxWidth: 44, minHeight: 64, maxHeight: 64)
    }
}
