import SwiftUI
import GenSeqKit

@main
struct NumerusApp: App {
    @StateObject private var model = AppModel()
    @StateObject private var library = SceneLibrary()
    @StateObject private var compose = ComposeModel()
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue

    var body: some Scene {
        WindowGroup {
            let c = Palette.of(Appearance(rawValue: appearance) ?? .light)
            Group {
                if Screenshot.wants("plugin") {
                    PluginPreviewView()                                   // --show plugin: the plug-in's view, as a host shows it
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
            .environmentObject(library)
            .environmentObject(compose)
            .environment(\.palette, c)
            .preferredColorScheme(c.scheme)
            .tint(c.accent)
            .onAppear {
                model.library = library; model.start()
                if SelfTest.wanted { Task { await SelfTest.run(model); exit(0) } }
                if Listening.wanted { Task { await Listening.run(model, compose) } }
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
    @Published var page = ProcessInfo.processInfo.arguments.contains("--scene") ? Page.perform : Page.line   // a scene asked for: its performance page
    @Published private(set) var currentID: String?
    @Published private(set) var presets = PresetLibrary.user() + PresetLibrary.bundled()
    @Published var message: String?
    /// The scene playing was changed (its form, its voices) and not saved yet.
    @Published var edited = false
    /// The scene as it was before each change (form, voices, definitions), the latest last.
    @Published private(set) var undoStack: [String] = []
    /// The voice whose definition is being edited (VoiceEditor, over the performance page).
    weak var library: SceneLibrary?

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

    func start() {
        guard currentID == nil else { return }
        let args = ProcessInfo.processInfo.arguments                        // --scene <id>: for screenshots
        let last = args.firstIndex(of: "--scene").flatMap { $0 + 1 < args.count ? args[$0 + 1] : nil } ?? UserDefaults.standard.string(forKey: "currentScene")
        if let p = presets.first(where: { $0.id == last }) ?? presets.first(where: { $0.id.hasSuffix("form_arc.json") }) ?? presets.first {
            open(p, show: false)
        }
        if Screenshot.wants("new-scene") { page = .library }
    }

    func reloadLibrary() {
        presets = PresetLibrary.user() + PresetLibrary.bundled()
        PresetLibrary.shareWithPlugIn()
    }

    /// Save the scene playing, with what was set live, as one of the musician's own. Over the current one
    /// if it is already theirs and `replace` is set.
    @discardableResult
    func save(as name: String, replace: Bool) -> Bool {
        guard let seq = sequencer else { return false }
        switch seq.sceneWithLive(name: name) {
        case .failure(let e):
            message = "Could not save: \(e.message)"
            return false
        case .success(let text):
            let url = replace && current?.mine == true ? current!.url : PresetLibrary.freshURL(for: name)
            do { try text.write(to: url, atomically: true, encoding: .utf8) } catch {
                message = "Could not save: \(error.localizedDescription)"
                return false
            }
            reloadLibrary()
            let id = PresetLibrary.userPrefix + url.lastPathComponent
            library?.carryOver(from: currentID, to: id)
            currentID = id
            UserDefaults.standard.set(id, forKey: "currentScene")
            library?.played(id)
            message = "Saved “\(name)”"
            edited = false
            return true
        }
    }

    /// Change the scene playing: `change` rewrites its file (with what was set live) and the result plays in
    /// its place, from `section` if given. False, with a message, if the change would not load.
    @discardableResult
    func edit(goTo section: Int? = nil, _ change: (String) -> Result<String, SceneError>) -> Bool {
        guard let seq = sequencer else { return false }
        guard case .success(let before) = seq.sceneWithLive(name: seq.sceneName) else { message = "The scene could not be read"; return false }
        switch change(before) {
        case .failure(let e): message = e.message; return false
        case .success(let json):
            guard seq.replace(json: json, goTo: section) else { message = seq.lastError ?? "The scene would not load"; return false }
            undoStack.append(before)
            if undoStack.count > 30 { undoStack.removeFirst() }
            edited = true
            return true
        }
    }

    /// A new scene of the musician's own, written to their folder and opened.
    @discardableResult
    func create(_ json: String, name: String) -> Bool {
        let url = PresetLibrary.freshURL(for: name)
        do { try json.write(to: url, atomically: true, encoding: .utf8) } catch {
            message = "Could not create: \(error.localizedDescription)"
            return false
        }
        reloadLibrary()
        guard let p = presets.first(where: { $0.url.standardizedFileURL == url.standardizedFileURL }) else { return false }
        open(p)
        message = "Created “\(name)”"
        return true
    }

    /// The scene as it was before the last change, playing on.
    /// The recording just stopped, written to Documents/Recordings as a MIDI file named for the scene and the time.
    func keepRecording() -> RecordedFile? {
        guard let seq = sequencer else { return nil }
        guard let data = seq.recordingMIDI() else { message = "Nothing was recorded"; return nil }
        let dir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Recordings", isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let f = DateFormatter(); f.dateFormat = "yyyy-MM-dd HH.mm.ss"
        let name = (current?.title ?? seq.sceneName).replacingOccurrences(of: "/", with: "-")
        let url = dir.appendingPathComponent("\(name) \(f.string(from: Date())).mid")
        do { try data.write(to: url) } catch { message = "The recording could not be written"; return nil }
        return RecordedFile(url: url)
    }

    func undoEdit() {
        guard let seq = sequencer, let before = undoStack.popLast() else { return }
        if seq.replace(json: before, goTo: nil) { message = "Undone"; edited = true }
        else { message = seq.lastError ?? "Could not undo" }
    }

    func delete(_ p: Preset) {
        guard p.mine else { return }
        try? FileManager.default.removeItem(at: p.url)
        reloadLibrary()
    }

    func rename(_ p: Preset, to name: String) {
        guard p.mine, let text = try? String(contentsOf: p.url, encoding: .utf8), let r = Sequencer.renamedScene(text, name) else { return }
        try? r.write(to: p.url, atomically: true, encoding: .utf8)
        reloadLibrary()
    }

    /// Load a scene and go to the performance page.
    func open(_ p: Preset, show: Bool = true) {
        guard let seq = sequencer else { return }
        let wasPlaying = seq.state.playing
        guard seq.load(url: p.url) else { return }
        currentID = p.id
        edited = false
        undoStack = []
        UserDefaults.standard.set(p.id, forKey: "currentScene")
        library?.played(p.id)
        if wasPlaying || ProcessInfo.processInfo.arguments.contains("--autoplay") { seq.play() }   // --autoplay: for screenshots and tests
        if show { page = .perform }
    }
}
