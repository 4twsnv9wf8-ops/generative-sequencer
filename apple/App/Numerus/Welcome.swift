import SwiftUI
import GenSeqKit
import CoreMIDI

// MARK: Welcome

/// The first time Numerus opens: a few choices for the first piece (where it sounds, the key, the tempo, the meter,
/// the character of the first line, what it begins from), then the piece, with a short tour if wanted. Each choice
/// can be changed later where it lives; nothing here is asked again.
struct WelcomeView: View {
    let seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c

    @State private var preview = true
    @State private var destinations: [MidiEndpointInfo] = []
    @State private var chosen: Set<MIDIUniqueID> = []
    @State private var tonic = 9                                   // A
    @State private var mode = "aeolian"
    @State private var tempo = 80
    @State private var meter = Meter.common
    @State private var character = Phrase.Character.contemplative
    @State private var start = ComposeModel.Start.line

    static let modes: [(key: String, name: String)] = [("ionian", "Major"), ("aeolian", "Minor"), ("dorian", "Dorian"),
                                                       ("lydian", "Lydian"), ("mixolydian", "Mixolydian"), ("phrygian", "Phrygian")]
    private static let tonics = [0, 2, 4, 5, 7, 9, 11, 1, 3, 6, 8, 10]       // the naturals first, then the rest

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                Text("numerus").font(Typeface.text(22, .semibold)).foregroundStyle(c.ink)
                Text("Your first piece").font(Typeface.title(40)).foregroundStyle(c.ink).padding(.top, 36)
                Text("A few choices to begin with. Every one of them can be changed later, while the music plays.")
                    .font(Typeface.text(17)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true).padding(.top, 10)

                section("Where it sounds", "The notes always go out on the virtual MIDI port “Numerus”, for synth apps on this iPad.") {
                    FlowRow {
                        Chip(text: "This iPad’s own sound", on: preview, height: 36) { preview.toggle() }
                            .accessibilityIdentifier("welcome.preview")
                        ForEach(destinations) { d in
                            Chip(text: d.name, on: chosen.contains(d.id), height: 36) {
                                if chosen.contains(d.id) { chosen.remove(d.id) } else { chosen.insert(d.id) }
                            }
                        }
                    }
                    if destinations.isEmpty {
                        Text("No synths connected yet. Connect one by USB, Bluetooth or the network, then choose it in Settings.")
                            .font(Typeface.text(14)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                    }
                }

                section("Key", "\(ComposeModel.noteName(tonic)) \(Self.modes.first { $0.key == mode }?.name.lowercased() ?? mode)") {
                    FlowRow {
                        ForEach(Self.tonics, id: \.self) { t in
                            Chip(text: ComposeModel.noteName(t), on: tonic == t, height: 36) { tonic = t }
                                .accessibilityIdentifier("welcome.tonic.\(ComposeModel.noteName(t))")
                        }
                    }
                    FlowRow {
                        ForEach(Self.modes.filter { ComposeModel.scaleIndex($0.key) != nil }, id: \.key) { m in
                            Chip(text: m.name, on: mode == m.key, height: 36) { mode = m.key }
                                .accessibilityIdentifier("welcome.mode.\(m.name)")
                        }
                    }
                }

                section("Tempo", nil) {
                    HStack(spacing: 18) {
                        step("−", "Slower") { tempo = max(40, tempo - 4) }
                        Text("\(tempo) bpm").font(Typeface.number(22)).foregroundStyle(c.ink).frame(minWidth: 110)
                            .accessibilityIdentifier("welcome.tempo")
                        step("+", "Faster") { tempo = min(200, tempo + 4) }
                        Text(Self.pace(tempo)).font(Typeface.text(15)).foregroundStyle(c.quiet)
                    }
                }

                MeterChoice(meter: $meter).padding(.top, 30)

                section("The first line", "How the melody Numerus writes for you begins.") {
                    FlowRow {
                        ForEach(Phrase.Character.allCases, id: \.self) { ch in
                            Chip(text: ch.name, on: character == ch, height: 36) { character = ch }
                                .accessibilityIdentifier("welcome.character.\(ch.name)")
                        }
                    }
                }

                section("Begin from", Self.about(start)) {
                    FlowRow {
                        ForEach(ComposeModel.Start.allCases, id: \.self) { s in
                            Chip(text: Self.name(s), on: start == s, height: 36) { start = s }
                                .accessibilityIdentifier("welcome.start.\(s.rawValue)")
                        }
                    }
                }

                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 36)
                HStack(spacing: 28) {
                    Button { begin(tour: true) } label: {
                        Text("Begin, with a short tour").font(Typeface.text(18, .semibold)).foregroundStyle(c.accent)
                            .frame(minHeight: 48).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("welcome.tour")
                    Button { begin(tour: false) } label: {
                        Text("Begin").font(Typeface.text(18, .medium)).foregroundStyle(c.ink)
                            .frame(minHeight: 48).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("welcome.begin")
                    Spacer()
                }
                .padding(.top, 14)
                Text("The tour can be taken again from Settings, and the manual is there too.")
                    .font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.top, 6)
            }
            .padding(.horizontal, 56).padding(.vertical, 44)
            .frame(maxWidth: 820, alignment: .leading)
            .frame(maxWidth: .infinity)
        }
        .background(c.ground.ignoresSafeArea())
        .environment(\.inkShell, true)
        .accessibilityIdentifier("welcome")
        .onReceive(seq.$destinations) { destinations = $0 }
        .onAppear { preview = seq.previewSound; chosen = seq.selectedDestinations }
    }

    private func begin(tour: Bool) {
        seq.previewSound = preview
        seq.selectedDestinations = chosen
        compose.newPiece(app, from: start, meter: meter, tonic: tonic, scale: mode, tempo: Double(tempo), character: character)
        UserDefaults.standard.set(true, forKey: AppModel.welcomedKey)
        app.welcoming = false
        if tour { app.beginTour() }
    }

    private func section<Content: View>(_ name: String, _ note: String?, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text(name.uppercased()).font(Typeface.text(10)).tracking(2.2).foregroundStyle(c.quiet)
                if let note { Text(note).font(Typeface.text(14)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true) }
            }
            content()
        }
        .padding(.top, 30)
    }

    private func step(_ s: String, _ label: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(s).font(Typeface.text(24)).foregroundStyle(c.ink).frame(width: 44, height: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .buttonRepeatBehavior(.enabled)
        .accessibilityLabel(label)
    }

    static func pace(_ bpm: Int) -> String {
        switch bpm {
        case ..<60: return "very slow"
        case ..<76: return "slow"
        case ..<100: return "walking"
        case ..<126: return "moving"
        case ..<160: return "quick"
        default: return "very quick"
        }
    }
    static func name(_ s: ComposeModel.Start) -> String {
        switch s { case .line: "A line"; case .chords: "Chords"; case .pulse: "A pulse" }
    }
    static func about(_ s: ComposeModel.Start) -> String {
        switch s {
        case .line: "A melody, written for you at once, to shape by hand."
        case .chords: "Four chords to change, voiced by a Chords player."
        case .pulse: "A pulse in layers, its notes chosen on Arrange."
        }
    }
}

/// Chips that wrap onto the next row when the width runs out.
struct FlowRow: Layout {
    var spacing: CGFloat = 4
    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        let w = proposal.width ?? .infinity
        var x: CGFloat = 0, y: CGFloat = 0, row: CGFloat = 0, widest: CGFloat = 0
        for s in subviews {
            let d = s.sizeThatFits(.unspecified)
            if x > 0 && x + d.width > w { y += row + spacing; x = 0; row = 0 }
            x += d.width + spacing; row = max(row, d.height); widest = max(widest, x - spacing)
        }
        return CGSize(width: min(w, widest), height: y + row)
    }
    func placeSubviews(in b: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        var x = b.minX, y = b.minY, row: CGFloat = 0
        for s in subviews {
            let d = s.sizeThatFits(.unspecified)
            if x > b.minX && x + d.width > b.maxX { y += row + spacing; x = b.minX; row = 0 }
            s.place(at: CGPoint(x: x, y: y), proposal: ProposedViewSize(d))
            x += d.width + spacing; row = max(row, d.height)
        }
    }
}

// MARK: Tour

/// One stop of the tour: the page it is on, what it points at, and what it says.
struct TourStop {
    let page: AppModel.Page
    let anchor: String
    let title: String
    let text: String

    static let all: [TourStop] = [
        TourStop(page: .line, anchor: "play", title: "Press Play",
                 text: "Everything you hear grows from one line. Start it and leave it playing: what you change comes in at the next bar line, so the music never stops."),
        TourStop(page: .line, anchor: "score", title: "This is your line",
                 text: "Drag a note up or down. Draw through the space for a new shape. Tap an empty place for a note, or three times in time for a rhythm. Tap a note to choose it."),
        TourStop(page: .line, anchor: "rail", title: "Develop it",
                 text: "Generate a new line, or develop, simplify, answer, augment or diminish this one. Undo goes back a step. Home goes back to the line as it began."),
        TourStop(page: .line, anchor: "note", title: "One note at a time",
                 text: "With a note chosen: accent it, move it an octave, or rest it. A rested note stays drawn hollow, to bring back when you want it."),
        TourStop(page: .arrange, anchor: "addPlayer", title: "Invite the players",
                 text: "Add a player: a canon, a T-voice, a phase voice that drifts out of step, an ostinato, a pulse, a Drift. Each plays from your line. Mute or solo any of them as it plays."),
        TourStop(page: .form, anchor: "stage", title: "Give it a form",
                 text: "Keep what plays on Arrange as an arrangement, and it can become a section here. Put sections in order, each with its own length and key, and say how each turns into the next."),
        TourStop(page: .perform, anchor: "direction", title: "Steer it live",
                 text: "Change the key or the chord at the bar line. Drag along Direction to make the players busier or calmer, freer or closer together, and record what you do."),
        TourStop(page: .line, anchor: "settings", title: "Where the notes go",
                 text: "Choose your synths here, the preview sound, and MIDI clock. The manual is here, and this tour, whenever you want it again."),
        TourStop(page: .library, anchor: "library", title: "Keep what you make",
                 text: "Save… keeps the piece. The Library holds your pieces, six examples to listen to and take apart, and a quick start for a piece that changes key."),
    ]
}

/// Where the things the tour points at are, gathered from wherever they are drawn.
struct TourAnchors: PreferenceKey {
    static let defaultValue: [String: Anchor<CGRect>] = [:]
    static func reduce(value: inout [String: Anchor<CGRect>], nextValue: () -> [String: Anchor<CGRect>]) {
        value.merge(nextValue()) { $1 }
    }
}

extension View {
    /// Marks this view as something the tour can point at.
    func tourAnchor(_ id: String) -> some View {
        anchorPreference(key: TourAnchors.self, value: .bounds) { [id: $0] }
    }
}

/// The tour over the page: a fine vermilion outline round what it points at, and a card that says what it is,
/// with Back, Next and End. The page under it can be used as usual; only the card takes touches.
struct TourOverlay: View {
    let anchors: [String: Anchor<CGRect>]
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c

    var body: some View {
        GeometryReader { g in
            if let i = app.tourStep, TourStop.all.indices.contains(i) {
                let stop = TourStop.all[i]
                let target = anchors[stop.anchor].map { g[$0] }
                let visible = target.map { g.frame(in: .local).insetBy(dx: -4, dy: -4).contains(CGPoint(x: $0.midX, y: $0.midY)) } ?? false
                ZStack(alignment: .topLeading) {
                    if let r = target, visible {
                        RoundedRectangle(cornerRadius: 6)
                            .stroke(c.accent, lineWidth: 2)
                            .frame(width: r.width + 14, height: r.height + 14)
                            .position(x: r.midX, y: r.midY)
                            .allowsHitTesting(false)
                            .accessibilityHidden(true)
                    }
                    card(i, stop)
                        .frame(width: min(460, g.size.width - 48))
                        .position(x: g.size.width - min(460, g.size.width - 48) / 2 - 24,
                                  y: (visible && (target?.midY ?? 0) > g.size.height * 0.55) ? 150 : g.size.height - 140)
                }
                .animation(.easeOut(duration: 0.25), value: i)
            }
        }
    }

    private func card(_ i: Int, _ stop: TourStop) -> some View {
        let last = i == TourStop.all.count - 1
        return VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline) {
                Text(stop.title).font(Typeface.text(19, .semibold)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("tour.title")
                Spacer()
                Text("\(i + 1) of \(TourStop.all.count)").font(Typeface.number(13)).foregroundStyle(c.quiet)
            }
            Text(stop.text).font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
            HStack(spacing: 22) {
                word("End tour", "tour.end") { app.endTour() }
                Spacer()
                if i > 0 { word("Back", "tour.back") { app.goTour(i - 1) } }
                word(last ? "Done" : "Next", "tour.next", strong: true) { last ? app.endTour() : app.goTour(i + 1) }
            }
        }
        .padding(.horizontal, 20).padding(.vertical, 14)
        .background(c.ground)
        .overlay(Rectangle().strokeBorder(c.ink, lineWidth: 1))
        .shadow(color: .black.opacity(0.12), radius: 18, y: 6)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("tour")
    }

    private func word(_ s: String, _ id: String, strong: Bool = false, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(s).font(Typeface.text(16, strong ? .semibold : .regular)).foregroundStyle(strong ? c.accent : c.ink)
                .frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
    }
}
