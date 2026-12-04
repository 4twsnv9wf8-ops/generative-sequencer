import SwiftUI
import GenSeqKit

@main
struct NumerusApp: App {
    @StateObject private var model = AppModel()

    var body: some Scene {
        WindowGroup {
            Group {
                if let seq = model.sequencer {
                    ContentView(presets: model.presets).environmentObject(seq)
                } else {
                    Text(model.startError ?? "Starting…").foregroundStyle(Theme.ink).padding()
                }
            }
            .preferredColorScheme(.dark)
            .tint(Theme.accent)
        }
    }
}

@MainActor
final class AppModel: ObservableObject {
    @Published var sequencer: Sequencer?
    @Published var startError: String?
    let presets = PresetLibrary.bundled()

    init() {
        do { sequencer = try Sequencer() } catch { startError = "MIDI could not start: \(error)" }
    }
}

enum Theme {
    static let ground = Color(red: 0.075, green: 0.07, blue: 0.065)
    static let panel = Color(red: 0.12, green: 0.112, blue: 0.104)
    static let line = Color(white: 1, opacity: 0.09)
    static let ink = Color(red: 0.93, green: 0.9, blue: 0.84)
    static let quiet = Color(red: 0.93, green: 0.9, blue: 0.84).opacity(0.55)
    static let accent = Color(red: 0.86, green: 0.62, blue: 0.36)
    static let record = Color(red: 0.86, green: 0.3, blue: 0.26)
    static let mono = Font.system(.caption, design: .monospaced)
}
