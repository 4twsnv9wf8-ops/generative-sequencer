import SwiftUI
import GenSeqKit
import CoreMIDI

/// The window: the wordmark, the two pages, MIDI out and appearance; then the page.
struct RootView: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var outer
    @AppStorage("shell") private var shell = Shell.classic.rawValue
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue

    /// The ink shell is a prototype for the Compose page only; Performance and Scenes keep their palette.
    private var ink: Bool { shell == Shell.ink.rawValue && app.page == .compose }
    private var c: Palette { ink ? Palette.ink(Appearance(rawValue: appearance) ?? .light) : outer }

    var body: some View {
        Typeface.ink = ink
        return FitWidth { page.id(ink) }                                // a new shell: the page drawn afresh in its type
            .background(c.ground.ignoresSafeArea())
            .environment(\.palette, c)
            .environment(\.inkShell, ink)
            .preferredColorScheme(c.scheme)
            .tint(c.accent)
    }

    private var page: some View {
        VStack(spacing: 0) {
            TopBar()
            Rectangle().fill(c.rule).frame(height: 1)
            switch app.page {
            case .compose: ComposeView()
            case .performance: PerformanceView()
            case .scenes: ScenesView()
            }
        }
        .background(c.ground.ignoresSafeArea())
        .overlay(alignment: .bottom) {
            if let m = app.message {
                Text(m).font(Typeface.text(15)).foregroundStyle(c.ground)
                    .padding(.horizontal, 18).frame(minHeight: 44).background(c.ink)
                    .padding(.bottom, 28)
                    .transition(.opacity)
                    .task(id: m) { try? await Task.sleep(for: .seconds(3)); if app.message == m { app.message = nil } }
            }
        }
        .animation(.easeOut(duration: 0.2), value: app.message)
    }
}

private struct TopBar: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue
    @AppStorage("shell") private var shell = Shell.classic.rawValue

    var body: some View {
        HStack(alignment: .center, spacing: 0) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text("numerus").font(Typeface.text(22, .semibold)).foregroundStyle(c.ink)
                if !ink { Text("composition instrument").font(Typeface.text(13)).foregroundStyle(c.quiet) }
            }
            Spacer()
            HStack(spacing: 28) {
                ForEach(AppModel.Page.allCases, id: \.self) { p in
                    let on = app.page == p
                    Button { app.page = p } label: {
                        Text(p.rawValue).font(Typeface.text(16, on ? .medium : .regular)).foregroundStyle(on ? c.ink : c.quiet)
                            .frame(minHeight: 44)
                            .overlay(alignment: .bottom) { Rectangle().fill(on ? (ink ? c.ink : c.accent) : Color.clear).frame(height: ink ? 1.5 : 2).offset(y: -4) }
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(on ? .isSelected : [])
                }
            }
            Spacer()
            HStack(spacing: 8) {
                if let seq = app.sequencer { MidiMenu(seq: seq) }
                Menu {
                    Picker("Appearance", selection: $appearance) {
                        ForEach(Appearance.allCases) { Text($0.name).tag($0.rawValue) }
                    }
                    Picker("Compose shell", selection: $shell) {
                        ForEach(Shell.allCases) { Text($0.name).tag($0.rawValue) }
                    }
                } label: {
                    Text("Settings").font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.horizontal, 10).frame(minHeight: 44)
                }
            }
        }
        .padding(.horizontal, 36)
        .frame(height: 60)
    }
}

/// Where the notes go: the app's own virtual source always, and any destinations chosen here.
///
/// It watches only the settings it shows, never the whole sequencer: that changes thirty times a second while
/// playing, and a menu rebuilt under the finger loses its taps.
struct MidiMenu: View {
    let seq: Sequencer
    @Environment(\.palette) private var c
    @State private var destinations: [MidiEndpointInfo] = []
    @State private var selected: Set<MIDIUniqueID> = []
    @State private var preview = false
    @State private var instrument = 1
    @State private var clock = false
    @State private var follow = false
    @State private var monitor = MidiIO.Monitor.device

    var body: some View {
        Menu {
            Text("Always: the virtual source “Numerus”")
            if destinations.isEmpty { Text("No MIDI destinations") }
            ForEach(destinations) { d in
                Button {
                    if seq.selectedDestinations.contains(d.id) { seq.selectedDestinations.remove(d.id) } else { seq.selectedDestinations.insert(d.id) }
                } label: {
                    Label(d.name, systemImage: selected.contains(d.id) ? "checkmark" : "")
                }
            }
            Toggle("Preview sound", isOn: Binding(get: { preview }, set: { seq.previewSound = $0 }))
            Picker("Preview sound", selection: Binding(get: { instrument }, set: { seq.previewInstrument = $0; seq.previewSound = true })) {
                ForEach(Array(PreviewSynth.instruments.enumerated()), id: \.offset) { i, n in Text(n).tag(i) }
            }
            .pickerStyle(.inline)
            Picker("Hear what you play", selection: Binding(get: { monitor }, set: { seq.inputMonitor = $0 })) {
                ForEach(MidiIO.Monitor.allCases, id: \.self) { Text($0.name).tag($0) }
            }
            .pickerStyle(.inline)
            Toggle("Send MIDI clock", isOn: Binding(get: { clock }, set: { seq.sendsClock = $0 }))
            Toggle("Follow MIDI clock in", isOn: Binding(get: { follow }, set: { seq.followsClock = $0 }))
            Button("Refresh") { seq.refreshDestinations() }
        } label: {
            Text(selected.isEmpty ? "MIDI out" : "MIDI out · \(selected.count)")
                .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.horizontal, 10).frame(minHeight: 44)
        }
        .onReceive(seq.$destinations) { destinations = $0 }
        .onReceive(seq.$selectedDestinations) { selected = $0 }
        .onReceive(seq.$previewSound) { preview = $0 }
        .onReceive(seq.$previewInstrument) { instrument = $0 }
        .onReceive(seq.$sendsClock) { clock = $0 }
        .onReceive(seq.$followsClock) { follow = $0 }
        .onReceive(seq.$inputMonitor) { monitor = $0 }
    }
}

/// A menu rebuilt only when `key` changes. Views that show the playhead redraw thirty times a second; a plain
/// Menu inside one is rebuilt with them, and an open menu then stalls and loses taps. Apply `.equatable()`.
/// What the menu shows must follow from `key`; its actions may read anything (bindings, the sequencer) when tapped.
struct StableMenu<Content: View, MenuLabel: View>: View, Equatable {
    let key: AnyHashable
    let content: () -> Content
    let label: () -> MenuLabel
    private let scheme: ColorScheme
    init(key: AnyHashable = 0, @ViewBuilder content: @escaping () -> Content, @ViewBuilder label: @escaping () -> MenuLabel) {
        self.key = key; self.content = content; self.label = label; self.scheme = Self.currentScheme
    }
    static func == (a: Self, b: Self) -> Bool { a.key == b.key && a.scheme == b.scheme }
    /// The appearance chosen in Settings (the palette the labels were drawn with follows it).
    private static var currentScheme: ColorScheme { UserDefaults.standard.string(forKey: "appearance") == Appearance.dark.rawValue ? .dark : .light }
    var body: some View { Menu(content: content, label: label) }
}
