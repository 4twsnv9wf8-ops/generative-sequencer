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
                if Fixtures.wanted { Task { await Fixtures.run(model, compose); exit(0) } }
                if Continuity.wanted { Task { await Continuity.run(model, compose); exit(0) } }
                #endif
            }
            .onChange(of: phase) { _, p in
                if p != .active { compose.saveNow() }                     // the last changes, before it may be ended
                model.phaseChanged(p)
            }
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
    }

    @Published var sequencer: Sequencer?
    @Published var startError: String?
    @Published var page = Page.line
    @Published private(set) var currentID: String?
    /// The scenes the engine can load; among the bundled ones is compose.json, which the piece is compiled over.
    @Published private(set) var presets = PresetLibrary.user() + PresetLibrary.bundled()
    @Published var message: String?
    /// The first time the app opens: the welcome, with the choices for a first piece.
    @Published var welcoming = false
    /// The tour's stop, while it is shown.
    @Published var tourStep: Int?
    static let welcomedKey = "welcomed"
    /// Ableton Link leads (enabled in Ableton's pane): Play, Stop and the tempo are the session's.
    @Published private(set) var linkLeads = false
    /// Other Link apps are in the session.
    @Published private(set) var linkWithOthers = false
    /// Ableton Link: one per app, once the sequencer runs.
    private(set) var link: AbletonLink?

    /// Link is made with the sequencer and leads its render thread from then on; it does nothing until the musician
    /// enables it in Ableton's pane (Settings → Ableton Link).
    private func startLink(_ seq: Sequencer) {
        guard link == nil else { return }
        let l = AbletonLink(tempo: seq.state.bpm > 0 ? seq.state.bpm : 120)
        link = l
        seq.lead(by: l.follower)
        l.onChange = { [weak self] in self?.linkChanged() }
        linkChanged()
    }
    private func linkChanged() {
        guard let l = link else { return }
        if linkLeads != l.enabled { linkLeads = l.enabled }
        if linkWithOthers != (l.enabled && l.connected) { linkWithOthers = l.enabled && l.connected }
        sequencer?.keepsAwake = l.keepsAwake
    }
    /// In the background Link stays active only while the music plays or Start Stop Sync may start it.
    func phaseChanged(_ p: ScenePhase) {
        guard p != .inactive else { return }
        link?.phaseChanged(active: p == .active, playing: sequencer?.state.playing ?? false)
    }

    var current: Preset? { presets.first { $0.id == currentID } }

    init() {
        UserDefaults.standard.register(defaults: ["previewSound": true])   // heard at once, with no synth set up
        // the welcome: once, on a first launch (nothing kept yet), never under a test's launch arguments unless asked
        let args = ProcessInfo.processInfo.arguments
        let tested = args.dropFirst().contains { $0.hasPrefix("-") }
        welcoming = args.contains("-welcome") || (!tested && !UserDefaults.standard.bool(forKey: Self.welcomedKey)
            && UserDefaults.standard.data(forKey: ComposeModel.savedKey) == nil)
        startSequencer()
        PresetLibrary.shareWithPlugIn()
        ComposeModel.sharePiecesWithPlugIn()
    }

    /// Core MIDI can refuse a client for a moment (just after the app was ended and opened again): try again
    /// by itself a few times, then leave it to the "Try again" button.
    func startSequencer(attempt: Int = 0) {
        guard sequencer == nil else { return }
        do {
            let seq = try Sequencer()
            sequencer = seq; startError = nil
            startLink(seq)
            if attempt > 0 { start() }
        } catch {
            startError = "MIDI could not start: \(error)"
            if attempt < 5 {
                Task { @MainActor in try? await Task.sleep(for: .seconds(1)); self.startSequencer(attempt: attempt + 1) }
            }
        }
    }

    /// The tour, from its first stop.
    func beginTour() { goTour(0) }
    /// A stop of the tour: its page shown (the line as a score, for the stops about the line).
    func goTour(_ i: Int) {
        guard TourStop.all.indices.contains(i) else { return endTour() }
        let stop = TourStop.all[i]
        if stop.page == .line { UserDefaults.standard.set("score", forKey: "composeSurface") }
        page = stop.page
        tourStep = i
    }
    func endTour() {
        tourStep = nil
        if page == .library { page = .line }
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
