import SwiftUI
import GenSeqKit

@main
struct NumerusApp: App {
    @StateObject private var model = AppModel()
    @StateObject private var library = SceneLibrary()
    @StateObject private var layout = PerformanceLayout()
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue

    var body: some Scene {
        WindowGroup {
            let c = Palette.of(Appearance(rawValue: appearance) ?? .light)
            Group {
                if let seq = model.sequencer {
                    RootView().environmentObject(seq)
                } else {
                    Text(model.startError ?? "Starting…").font(Typeface.text(16)).foregroundStyle(c.ink).padding()
                }
            }
            .environmentObject(model)
            .environmentObject(library)
            .environmentObject(layout)
            .environment(\.palette, c)
            .preferredColorScheme(c.scheme)
            .tint(c.accent)
            .onAppear { model.library = library; model.start() }
        }
    }
}

@MainActor
final class AppModel: ObservableObject {
    enum Page: String, CaseIterable { case performance = "Performance", scenes = "Scenes" }

    @Published var sequencer: Sequencer?
    @Published var startError: String?
    @Published var page = Page.performance
    @Published private(set) var currentID: String?
    let presets = PresetLibrary.bundled()
    weak var library: SceneLibrary?

    var current: Preset? { presets.first { $0.id == currentID } }

    init() {
        do { sequencer = try Sequencer() } catch { startError = "MIDI could not start: \(error)" }
    }

    func start() {
        guard currentID == nil else { return }
        let last = UserDefaults.standard.string(forKey: "currentScene")
        if let p = presets.first(where: { $0.id == last }) ?? presets.first(where: { $0.id.hasSuffix("form_arc.json") }) ?? presets.first {
            open(p, show: false)
        }
    }

    /// Load a scene and go to the performance page.
    func open(_ p: Preset, show: Bool = true) {
        guard let seq = sequencer else { return }
        let wasPlaying = seq.state.playing
        guard seq.load(url: p.url) else { return }
        currentID = p.id
        UserDefaults.standard.set(p.id, forKey: "currentScene")
        library?.played(p.id)
        if wasPlaying || ProcessInfo.processInfo.arguments.contains("--autoplay") { seq.play() }   // --autoplay: for screenshots and tests
        if show { page = .performance }
    }
}
