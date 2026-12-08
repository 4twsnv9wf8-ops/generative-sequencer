import SwiftUI
import GenSeqKit

@main
struct NumerusApp: App {
    @StateObject private var model = AppModel()
    @StateObject private var compose = ComposeModel()
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue
    @Environment(\.scenePhase) private var phase

    var body: some Scene {
        WindowGroup {
            let c = Palette.of(Appearance(rawValue: appearance) ?? .light)
            Group {
                #if DEBUG
                let pluginView = Screenshot.wants("plugin")
                #else
                let pluginView = false
                #endif
                if pluginView {
                    #if DEBUG
                    PluginPreviewView()                                   // --show plugin: the plug-in's view, as a host shows it
                    #endif
                } else if let seq = model.sequencer {
                    if let w = Screenshot.narrowWidth {                        // --width N: as in Split View, for a layout check
                        RootView().environmentObject(seq).frame(width: w)
                            .environment(\.horizontalSizeClass, w < 600 ? .compact : .regular)
                            .border(Color.red).frame(maxWidth: .infinity, alignment: .leading)
                    } else {
                        RootView().environmentObject(seq)
                    }
                } else {
                    VStack(spacing: 16) {
                        Text(model.startError ?? "Starting…").font(Typeface.text(16)).foregroundStyle(c.ink)
                        if model.startError != nil {
                            Button("Try again") { model.startSequencer(attempt: 5) }
                                .font(Typeface.text(16)).frame(minHeight: 44)
                        }
                    }.padding()
                }
            }
            .environmentObject(model)
            .environmentObject(compose)
            .environment(\.palette, c)
            .preferredColorScheme(c.scheme)
            .tint(c.accent)
            .onAppear {
                model.start()
                if SelfTest.wanted { Task { await SelfTest.run(model); exit(0) } }
                #if DEBUG
                if Listening.wanted { Task { await Listening.run(model, compose) } }
                #endif
            }
            .onChange(of: phase) { _, p in if p != .active { compose.saveNow() } }   // the last changes, before it may be ended
        }
    }
}

@MainActor
final class AppModel: ObservableObject {
    /// The stages, in order (docs/DIRECTION.md, "Stages"), and the library, which is not a stage.
    enum Page: String, CaseIterable {
        case line = "Line", arrange = "Arrange", form = "Form", perform = "Perform", library = "Library"
        static let stages: [Page] = [.line, .arrange, .form, .perform]
        var number: Int? { Page.stages.firstIndex(of: self).map { $0 + 1 } }
        var next: Page? { number.flatMap { $0 < Page.stages.count ? Page.stages[$0] : nil } }
        /// What the page is for, in one sentence.
        var purpose: String {
            switch self {
            case .line: return "Make the line: generate it, shape it, develop it, or take it from the keyboard."
            case .arrange: return "Decide who plays with the line, and how each of them plays."
            case .form: return "Put arrangements in order as sections, to give the piece its shape."
            case .perform: return "Play the piece and steer it live."
            case .library: return "The pieces you have saved. Open one to go on with it."
            }
        }
        /// What the stage needs, and what it hands on.
        var needs: String? {
            switch self {
            case .line: return "Needs nothing: start here"
            case .arrange: return "Needs a line, from Line"
            case .form: return "Needs an arrangement kept on Arrange"
            case .perform: return "Needs a line; plays what Arrange set, or the sections in Form's order"
            case .library: return nil
            }
        }
        var hands: String? {
            switch self {
            case .line: return "Hands on the line, to Arrange"
            case .arrange: return "Hands on the players and their settings; kept as arrangements, to Form"
            case .form: return "Hands on the sections, in order, to Perform"
            case .perform, .library: return nil
            }
        }
    }

    @Published var sequencer: Sequencer?
    @Published var startError: String?
    @Published var page = Page.line
    @Published private(set) var currentID: String?
    /// The scenes the engine can load; among the bundled ones is compose.json, which the piece is compiled over.
    @Published private(set) var presets = PresetLibrary.user() + PresetLibrary.bundled()
    @Published var message: String?

    var current: Preset? { presets.first { $0.id == currentID } }

    init() {
        UserDefaults.standard.register(defaults: ["previewSound": true])   // heard at once, with no synth set up
        startSequencer()
        PresetLibrary.shareWithPlugIn()
    }

    /// Core MIDI can refuse a client for a moment (just after the app was ended and opened again): try again
    /// by itself a few times, then leave it to the "Try again" button.
    func startSequencer(attempt: Int = 0) {
        guard sequencer == nil else { return }
        do { sequencer = try Sequencer(); startError = nil; if attempt > 0 { start() } }
        catch {
            startError = "MIDI could not start: \(error)"
            if attempt < 5 {
                Task { @MainActor in try? await Task.sleep(for: .seconds(1)); self.startSequencer(attempt: attempt + 1) }
            }
        }
    }

    /// The engine starts on compose.json, the scene the piece is compiled over.
    func start() {
        guard currentID == nil else { return }
        if let p = presets.first(where: { $0.id.hasSuffix("compose.json") }) ?? presets.first { open(p) }
    }

    /// Load a scene into the engine (compose.json, or a scene the self-test asks for), playing on if it was playing.
    func open(_ p: Preset) {
        guard let seq = sequencer else { return }
        let wasPlaying = seq.state.playing
        guard seq.load(url: p.url) else { return }
        currentID = p.id
        if wasPlaying || ProcessInfo.processInfo.arguments.contains("--autoplay") { seq.play() }   // --autoplay: for screenshots and tests
    }
}
