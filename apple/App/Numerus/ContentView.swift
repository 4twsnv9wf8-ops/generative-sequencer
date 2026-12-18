import SwiftUI
import GenSeqKit
import CoreMIDI

/// The window: the wordmark, the stages in order, the transport, the library, Save… and Settings (MIDI, appearance);
/// then the page.
struct RootView: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var outer
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue

    /// Every page is drawn in ink (docs/UNIFIED.md): the light or the inverted palette, sans type, no boxes.
    private var ink: Bool { true }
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
            case .line: ComposeView(stage: .line)
            case .arrange: ComposeView(stage: .arrange)
            case .form: FormView()
            case .perform: PerformanceView()
            case .library: ScenesView()
            }
        }
        .background(c.ground.ignoresSafeArea())
        .background(ComposeDriver())
        .overlay(alignment: .bottom) {
            if let m = app.message {
                Text(m).font(Typeface.text(15)).foregroundStyle(c.ground)
                    .padding(.horizontal, 18).frame(minHeight: 44).background(c.ink)
                    .padding(.bottom, 28)
                    .transition(.opacity)
                    .accessibilityIdentifier("app.message")
                    .onTapGesture { app.message = nil }
                    // what was not saved stays until read (tapped away, or 20 s); the rest goes after 3 s
                    .task(id: m) { try? await Task.sleep(for: .seconds(m.hasPrefix("Not ") ? 20 : 3)); if app.message == m { app.message = nil } }
            }
        }
        .animation(.easeOut(duration: 0.2), value: app.message)
        .overlayPreferenceValue(TourAnchors.self) { a in TourOverlay(anchors: a) }
        .fullScreenCover(isPresented: $app.welcoming) {
            if let seq = app.sequencer {
                WelcomeView(seq: seq).environmentObject(app).environmentObject(compose).environment(\.palette, c)
            }
        }
    }
}

private struct TopBar: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink

    var body: some View {
        HStack(alignment: .center, spacing: 0) {
            Text("numerus").font(Typeface.text(22, .semibold)).foregroundStyle(c.ink).fixedSize()
            Spacer(minLength: 16)
            // the stages, in order and numbered: 1 Line, 2 Arrange, 3 Form, 4 Perform
            HStack(spacing: 22) {
                ForEach(AppModel.Page.stages, id: \.self) { p in tab(p) }
            }
            .fixedSize()
            Spacer(minLength: 16)
            HStack(spacing: 4) {
                if let seq = app.sequencer { Transport(seq: seq) }
                Rectangle().fill(c.rule).frame(width: 1, height: 28)
                tab(.library)
                if let seq = app.sequencer { SavePiece(seq: seq) }
                if let seq = app.sequencer { MidiMenu(seq: seq) }
            }
            .fixedSize()
        }
        .padding(.horizontal, 36)
        .frame(height: 60)
    }

    private func tab(_ p: AppModel.Page) -> some View {
        let on = app.page == p
        return Button { app.page = p } label: {
            HStack(alignment: .firstTextBaseline, spacing: 5) {
                if let n = p.number { Text("\(n)").font(Typeface.number(13)).foregroundStyle(on ? c.ink : c.quiet) }
                Text(p.rawValue).font(Typeface.text(16, on ? .medium : .regular)).foregroundStyle(on ? c.ink : c.quiet)
            }
            .frame(minHeight: 44)
            .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).offset(y: -4) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(p.rawValue)
        .accessibilityAddTraits(on ? .isSelected : [])
        .tourAnchor(p == .library ? "library" : "tab.\(p.rawValue)")
    }
}

/// Play and stop, and where the music is: on every page, since the piece plays under all of them.
private struct Transport: View {
    @ObservedObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c
    @Environment(\.fitScale) private var fitScale

    var body: some View {
        HStack(spacing: 10) {
            controls
            summary
        }
    }

    /// Whether anything drifts, at a glance from every page: how many players change by themselves, or that all
    /// hold. Tapping it goes to Perform, where each is directed.
    @ViewBuilder private var summary: some View {
        let ms = compose.motions(seq)
        if !ms.isEmpty {
            let d = ms.filter { $0.1 != .holding }
            Button { app.page = .perform } label: {
                MotionMark(motion: d.isEmpty ? .holding : .drifting, size: 13)
                    .overlay(alignment: .topTrailing) {
                        if d.count > 0 && ms.count > 1 {
                            Text("\(d.count)/\(ms.count)").font(Typeface.number(10)).foregroundStyle(c.quiet).offset(x: 4, y: -12)
                        }
                    }
                    .padding(.trailing, 10).frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityLabel(d.isEmpty ? "Every process holding" : d.map(\.0.name).joined(separator: ", ") + (d.count == 1 ? " drifting" : " drifting") + "; on Perform")
            .accessibilityIdentifier("motion.summary")
        }
    }

    private var controls: some View {
        let s = seq.state
        let touch = (44 / min(1, max(0.5, fitScale))).rounded(.up)
        return HStack(spacing: 12) {
            Button { s.playing ? seq.stop() : seq.play() } label: {
                ZStack {
                    Rectangle().fill(c.ink)
                    Image(systemName: s.playing ? "stop.fill" : "play.fill").font(.system(size: 14)).foregroundStyle(c.ground)
                }
                .frame(width: 44, height: 44)
                .frame(width: touch, height: touch)              // the square as drawn; the touch 44 on the glass
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .padding((44 - touch) / 2)                           // laid out as the square, so the bar keeps its spacing
            .accessibilityLabel(s.playing ? "Stop" : "Play")
            .tourAnchor("play")
            Text(String(format: "%d : %d", s.bar + 1, Int(s.beat * Double(s.beatUnit) / 4) + 1)).font(Typeface.number(17)).monospacedDigit().foregroundStyle(c.ink)
                .frame(minWidth: 58, alignment: .leading)
                .accessibilityLabel("Bar \(s.bar + 1), \(s.beatUnit == 8 ? "eighth" : "beat") \(Int(s.beat * Double(s.beatUnit) / 4) + 1)")
                .accessibilityIdentifier("transport.position")
        }
    }
}

/// Save the piece: the players, their lines and settings, the key and its motion, the tempo and the meter.
private struct SavePiece: View {
    let seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var asking = false
    @State private var name = ""

    var body: some View {
        Button { name = model.piece ?? "Piece \(model.pieces.count + 1)"; asking = true } label: {
            Text("Save…").font(Typeface.text(15)).foregroundStyle(c.ink).padding(.horizontal, 6).frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Save the piece")
        .ask($asking, palette: c) {
            Ask(title: "Save the piece",
                message: "What plays now (the players, their lines and settings, the key and its motion, the tempo and the meter), the arrangements kept on Arrange, and the sections on Form. Open it again from the Library.",
                field: $name,
                choices: model.piece.map { old in
                    [.init(label: "Replace “\(old)”") { app.message = model.savePiece(old, seq) ?? "Saved “\(old)”" },
                     .init(label: "Save as a new piece") {
                         let n = name == old ? "\(old) 2" : name
                         app.message = model.savePiece(n, seq) ?? "Saved “\(n)”" }]
                } ?? [.init(label: "Save") { app.message = model.savePiece(name, seq) ?? "Saved “\(name)”" }],
                suggest: { PieceName.any(besides: Set(model.pieces.map(\.name)).union([name])) })
        }
    }
}

/// A name chosen at random for a piece: one word, or two or three in a few shapes ("Slow Harbour", "Salt and
/// Ember", "Lanterns of the North"). Never one of the pieces already kept, nor the name in the field.
enum PieceName {
    static let adjectives = [
        "Slow", "Quiet", "Distant", "Pale", "Low", "Late", "Early", "Still", "Bright", "Hollow", "Open", "Small", "Long",
        "Faint", "Warm", "Cold", "Blue", "Grey", "Golden", "Silver", "Wandering", "Patient", "Folded", "Unfinished",
        "Endless", "Gentle", "Restless", "Hidden", "Northern", "Southern", "Winter", "Summer", "Second", "Last", "First",
        "Lucid", "Tidal", "Woven", "Turning", "Falling", "Rising", "Drifting", "Paper", "Glass", "Iron", "Velvet",
    ]
    static let nouns = [
        "Harbour", "Lantern", "Ember", "Orchard", "Tide", "Meadow", "River", "Window", "Garden", "Bell", "Field", "Shore",
        "Mirror", "Lighthouse", "Thread", "Circle", "Pulse", "Echo", "Hours", "Rain", "Snow", "Moth", "Heron", "Salt",
        "Stone", "Cloud", "Morning", "Evening", "Night", "Weather", "Machine", "Clock", "Room", "Staircase", "Island",
        "Signal", "Lullaby", "Hymn", "Canon", "Ground", "Chorale", "Fugue", "Song", "Letter", "Map", "Compass", "Ladder",
        "Forest", "Valley", "Harvest", "Ash", "Glow", "Spiral", "Mill", "Wheel", "Kite", "Feather", "Ribbon", "Lamp",
    ]
    static let plurals = ["Lanterns", "Bells", "Songs", "Letters", "Gardens", "Windows", "Rivers", "Islands", "Mirrors",
                          "Herons", "Moths", "Clocks", "Rooms", "Ladders", "Kites", "Feathers", "Signals", "Hymns"]
    static let places = ["the North", "the Sea", "the Hours", "Morning", "the Valley", "Glass", "Distance", "the Garden",
                         "Small Things", "Rain", "the River", "Light", "Stone", "the Mill", "Snow", "Return"]

    static func one<G: RandomNumberGenerator>(using g: inout G) -> String {
        let a = adjectives.randomElement(using: &g)!, n = nouns.randomElement(using: &g)!
        var m = nouns.randomElement(using: &g)!
        while m == n { m = nouns.randomElement(using: &g)! }
        switch Int.random(in: 0..<10, using: &g) {
        case 0, 1: return n                                                  // Harbour
        case 2, 3, 4: return "\(a) \(n)"                                     // Slow Harbour
        case 5, 6: return "\(n) and \(m)"                                    // Salt and Ember
        case 7: return "\(plurals.randomElement(using: &g)!) of \(places.randomElement(using: &g)!)"   // Lanterns of the North
        case 8: return "The \(a) \(n)"                                       // The Hollow Bell
        default: return "\(a) \(n), \(m)"                                    // Still Water, Heron
        }
    }

    static func any(besides taken: Set<String>) -> String {
        var g = SystemRandomNumberGenerator()
        for _ in 0..<50 {
            let n = one(using: &g)
            if !taken.contains(n) { return n }
        }
        return one(using: &g)
    }
}

/// The top of every page: which stage it is, what it is for, what it needs and what it hands on, and the way on.
struct StageHeading: View {
    let page: AppModel.Page
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                if let n = page.number { Text("\(n)").font(Typeface.number(20)).foregroundStyle(c.quiet) }
                Text(page.rawValue).font(Typeface.title(30)).foregroundStyle(c.ink)
                Text(page.purpose).font(Typeface.text(16)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("stage.purpose")
                    .tourAnchor("stage")
                Spacer()
                if let next = page.next {
                    Button { app.page = next } label: {
                        Text("\(next.rawValue) →").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Next: \(next.rawValue)")
                    .accessibilityIdentifier("stage.next")
                }
            }
        }
    }
}


/// Settings, in the top bar: where the notes go (the app's own virtual source always, and any destinations chosen
/// here), the preview sound, what a keyboard plays into, MIDI clock, the appearance, and the manual.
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
    @State private var showInput = false
    @State private var showManual = false
    @State private var showLink = false
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue
    @EnvironmentObject var app: AppModel

    var body: some View {
        Menu {
            Section("MIDI out") {
                Text("Always: the virtual source “Numerus”")
                if destinations.isEmpty { Text("No MIDI destinations") }
                ForEach(destinations) { d in
                    Button {
                        if seq.selectedDestinations.contains(d.id) { seq.selectedDestinations.remove(d.id) } else { seq.selectedDestinations.insert(d.id) }
                    } label: {
                        Label(d.name, systemImage: selected.contains(d.id) ? "checkmark" : "")
                    }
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
            Button("MIDI in…") { showInput = true }
            Button("Refresh") { seq.refreshDestinations() }
            // Ableton Link: its name in full and its state, as a settings list shows it (Ableton's UI guidelines);
            // Ableton's own pane opens from it
            Button { DispatchQueue.main.async { showLink = true } } label: {   // once the menu has gone
                Label("Ableton Link", systemImage: "dot.radiowaves.left.and.right")
                Text(app.linkLeads ? "Enabled" : "Disabled")
            }
            .accessibilityIdentifier("abletonLink")
            Picker("Appearance", selection: $appearance) {
                ForEach(Appearance.allCases) { Text($0.name).tag($0.rawValue) }
            }
            Button("Manual") { showManual = true }
            Button("Tour") { app.beginTour() }
        } label: {
            Text(selected.isEmpty ? "Settings" : "Settings · MIDI \(selected.count)")
                .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.horizontal, 10).frame(minHeight: 44)
        }
        .tourAnchor("settings")
        .onReceive(seq.$destinations) { destinations = $0 }
        .onReceive(seq.$selectedDestinations) { selected = $0 }
        .onReceive(seq.$previewSound) { preview = $0 }
        .onReceive(seq.$previewInstrument) { instrument = $0 }
        .onReceive(seq.$sendsClock) { clock = $0 }
        .onReceive(seq.$followsClock) { follow = $0 }
        .onReceive(seq.$inputMonitor) { monitor = $0 }
        .sheet(isPresented: $showInput) { MidiInputView(seq: seq) }
        .sheet(isPresented: $showLink) { LinkSettingsSheet().environmentObject(app).environment(\.palette, c) }
        .fullScreenCover(isPresented: $showManual) { ManualView { showManual = false }.environment(\.palette, c) }
    }
}

/// What has come in over MIDI, live: the sources listened to, and the clock, Start, Stop and notes from each, with
/// how long ago. Where a DAW's clock does not start Numerus, this shows where the connection stops.
struct MidiInputView: View {
    let seq: Sequencer
    @Environment(\.dismiss) private var dismiss
    @Environment(\.palette) private var c

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.5)) { _ in
            let x = seq.midi.inputSeen(), now = HostClock.nowNs
            let sources = seq.midi.sourceNames()
            VStack(alignment: .leading, spacing: 14) {
                HStack {
                    Text("MIDI in").font(Typeface.title(22)).foregroundStyle(c.ink)
                    Spacer()
                    Button("Done") { dismiss() }.font(Typeface.text(15)).foregroundStyle(c.ink)
                }
                line("Follow MIDI clock in", seq.followsClock ? "on" : "off: clock, Start and Stop are not followed (Settings)")
                line("Listening to", sources.isEmpty ? "no MIDI sources" : sources.joined(separator: ", "))
                line("Clock", x.clocks == 0 ? "none yet" : "\(x.clocks) ticks, the last \(ago(x.lastClock, now)) from \(x.clockFrom)" +
                     (seq.state.clockFollowing ? " · following, \(Int(seq.state.bpm.rounded())) bpm" : ""))
                line("Start, Continue, Stop", x.starts + x.continues + x.stops == 0 ? "none yet" :
                     "\(x.starts) Start, \(x.continues) Continue, \(x.stops) Stop; the last \(ago(max(x.lastStart, x.lastStop), now)) from \(x.startFrom)")
                line("Song Position", "\(x.positions)")
                line("Notes and controllers", x.notes == 0 ? "none yet" : "\(x.notes), the last \(ago(x.lastNote, now)) from \(x.noteFrom)")
                Text("For a DAW's clock to start and stop Numerus: Follow MIDI clock in on, and in the DAW, sync (clock) sent to the port that reaches the iPad. In Ableton: Settings → Link, Tempo & MIDI, the Output row of that port, Sync on; MIDI Clock Type Song.")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                Spacer()
            }
            .padding(28)
        }
        .accessibilityIdentifier("midi.in")
    }
    private func ago(_ ns: UInt64, _ now: UInt64) -> String {
        guard ns > 0 else { return "never" }
        let s = now > ns ? Double(now - ns) / 1e9 : 0
        return s < 1 ? "just now" : (s < 120 ? "\(Int(s)) s ago" : "\(Int(s / 60)) min ago")
    }
    private func line(_ name: String, _ value: String) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            RowLabel(name: name)
            Text(value).font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
        }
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
