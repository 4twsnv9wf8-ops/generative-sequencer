import SwiftUI
import Combine
import GenSeqKit

/// The ink shell's ensemble: an index, not tiles. Each player by name and channel, a mark for what it is doing
/// (filled: sounding; open: silent; a dash: muted) and a rule under the one chosen; the words say mute and solo too.
struct PlayerIndex: View {
    var columns = 4
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var adding = false

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Ensemble").font(Typeface.text(18, .semibold)).foregroundStyle(c.ink)
                .accessibilityHint("A filled mark: sounding. Open: silent. A dash: muted.")
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 18, alignment: .leading), count: columns), alignment: .leading, spacing: 6) {
                ForEach(model.players) { p in entry(p) }
            }
            if model.players.count > 1 && (!model.relations.isEmpty || model.players.contains { $0.id != 0 && $0.technique.followsSource }) {
                RelationMap().frame(width: min(760, CGFloat(model.players.count) * 140)).padding(.top, 4)
            }
            HStack {
                if model.players.count < ComposeModel.maxPlayers {
                    Button { adding = true } label: {
                        Text("+  Add player").font(Typeface.text(15)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Add a player")
                    .tourAnchor("addPlayer")
                    .popover(isPresented: $adding) { AddPanel(close: { adding = false }).environmentObject(seq).environmentObject(model).padding(20).frame(width: 720) }
                }
                Text("\(Pulse.voicesUsed(model.players)) of \(Pulse.voiceRoom) voices").font(Typeface.text(12)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("ensemble.voices")
                Spacer()
            }
            if let why = model.noRoom {
                Text(why).font(Typeface.text(14)).foregroundStyle(c.accent).accessibilityIdentifier("ensemble.noRoom")
            }
        }
    }

    enum Activity { case sounding, silent, muted }

    @ViewBuilder private func mark(_ a: Activity) -> some View {
        switch a {
        case .sounding: Circle().fill(c.ink).frame(width: 9, height: 9)
        case .silent: Circle().strokeBorder(c.ink, lineWidth: 1.2).frame(width: 9, height: 9)
        case .muted: Rectangle().fill(c.quiet).frame(width: 10, height: 1.5).frame(width: 10, height: 9)
        }
    }

    private func entry(_ p: Player) -> some View {
        let on = model.selected == p.id || (p.id == 0 && model.selected == nil)
        let sounding = model.voices(p, seq).contains { seq.state.voices.indices.contains($0) && !seq.state.voices[$0].notes.isEmpty }
        let a: Activity = !model.audible(p) ? .muted : sounding ? .sounding : .silent
        let waiting = model.isEntering(p.id)
        let detail = waiting ? "coming in" : model.waitsForLine(p) ? "waits for a line" : String(format: "ch %02d", p.channel) + (model.solo == p.id ? " · solo" : p.muted ? " · muted" : "")
        return HStack(spacing: 0) {
            select(p, on: on, a: a, detail: detail, waiting: waiting)
            toggle("M", p.muted, p.muted ? "Unmute \(p.name)" : "Mute \(p.name)", "mute.\(p.name)") { model.live(p.id, seq) { $0.muted.toggle() } }
            toggle("S", model.solo == p.id, model.solo == p.id ? "End the solo" : "Solo \(p.name)", "solo.\(p.name)") { model.toggleSolo(p.id, seq) }
        }
    }

    /// Mute or solo, beside each player's name: at once, without opening it.
    private func toggle(_ letter: String, _ on: Bool, _ label: String, _ id: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(letter).font(Typeface.text(14, on ? .semibold : .regular))
                .foregroundStyle(on ? c.ground : c.quiet)
                .frame(width: 26, height: 26)
                .background(on ? c.ink : Color.clear, in: RoundedRectangle(cornerRadius: 4))
                .overlay(RoundedRectangle(cornerRadius: 4).strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                .frame(width: 36, height: 44)
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(label)
        .accessibilityIdentifier(id)
        .accessibilityAddTraits(on ? .isSelected : [])
    }

    private func select(_ p: Player, on: Bool, a: Activity, detail: String, waiting: Bool) -> some View {
        Button { model.selected = p.id == 0 ? nil : (model.selected == p.id ? nil : p.id) } label: {
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 9) {
                    mark(a)
                    Text(p.name).font(Typeface.text(16, on ? .semibold : .regular)).foregroundStyle(a == .muted ? c.quiet : c.ink).lineLimit(1)
                }
                HStack(spacing: 8) {
                    Text(detail).font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1)
                    if !waiting, let m = model.motion(p, seq) { MotionMark(motion: m, size: 11) }
                }
                .padding(.leading, 18)
            }
            .padding(.vertical, 6)
            .frame(maxWidth: .infinity, minHeight: 56, alignment: .leading)
            .overlay(alignment: .bottomLeading) { Rectangle().fill(on ? c.ink : Color.clear).frame(width: 78, height: 2).padding(.leading, 18) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(p.name)
        .accessibilityValue(a == .muted ? "muted" : a == .sounding ? "sounding" : "silent")
        .accessibilityIdentifier("player.\(p.name)")
        .accessibilityAddTraits(on ? .isSelected : [])
    }
}

/// A technique's drawing from the manual (tools/guide/app_art.py writes them to techniques.json from the manual's
/// own ink), drawn in the palette: ink, the quieter grey and, where the drawing marks a meeting, vermilion.
struct TechniqueArt: View {
    let technique: Technique
    @Environment(\.palette) private var c

    private struct Drawing: Decodable {
        struct Fill: Decodable { let role: String; let shapes: [[Double]] }
        struct Sign: Decodable { let x, y, size: Double; let role, text: String }
        let w, h: Double
        let paths: [Fill]
        let signs: [Sign]
    }
    private static let all: [Drawing] = {
        guard let u = Bundle.main.url(forResource: "techniques", withExtension: "json"), let d = try? Data(contentsOf: u) else { return [] }
        return (try? JSONDecoder().decode([Drawing].self, from: d)) ?? []
    }()

    var body: some View {
        Canvas { g, size in
            guard Self.all.indices.contains(technique.rawValue) else { return }
            let d = Self.all[technique.rawValue]
            let k = min(size.width / d.w, size.height / d.h)
            g.translateBy(x: (size.width - d.w * k) / 2, y: (size.height - d.h * k) / 2)
            g.scaleBy(x: k, y: k)
            func color(_ r: String) -> Color { r == "accent" ? c.accent : r == "quiet" ? c.quiet : c.ink }
            for f in d.paths {
                var p = Path()
                for s in f.shapes where s.count >= 2 {
                    p.move(to: CGPoint(x: s[0], y: s[1]))
                    var i = 2
                    while i + 1 < s.count { p.addLine(to: CGPoint(x: s[i], y: s[i + 1])); i += 2 }
                    p.closeSubpath()
                }
                g.fill(p, with: .color(color(f.role)))
            }
            for t in d.signs {                                          // Bravura signs (an em is four staff spaces)
                guard let code = t.text.unicodeScalars.first.map({ UInt16(truncatingIfNeeded: $0.value) }) else { continue }
                let (glyph, advance) = Bravura.shared.glyph(code)
                let em = t.size / 4
                var tr = CGAffineTransform(translationX: t.x - advance * em / 2, y: t.y).scaledBy(x: em, y: em)
                if let placed = glyph.copy(using: &tr) { g.fill(Path(placed), with: .color(color(t.role))) }
            }
        }
        .accessibilityHidden(true)
    }
}

/// "+": a player to add, or a line-up to begin from.
struct AddPanel: View {
    let close: () -> Void
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Add a player").font(Typeface.title(22)).foregroundStyle(c.ink)
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 20, alignment: .leading), count: 2), alignment: .leading, spacing: 4) {
                ForEach(Technique.addable.filter { t in t != .pulse && t != .drift || model.players.filter { $0.technique == t }.count < 4 }, id: \.self) { t in
                    tile(t) { model.add(t, seq); close() }
                }
            }
            Text("Or a line-up (the melody stays)").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.top, 6)
            ForEach(LineUp.all) { u in
                row(u.id, u.about) { model.lineUp(u, seq); close() }
            }
        }
    }

    /// A technique: its drawing, its name, and what it does in a line.
    private func tile(_ t: Technique, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            HStack(alignment: .center, spacing: 12) {
                TechniqueArt(technique: t).frame(width: 60, height: 42)
                VStack(alignment: .leading, spacing: 1) {
                    Text(t.name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink)
                    Text(t.about).font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(2).fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 0)
            }
            .padding(.vertical, 5)
            .frame(minHeight: 52)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(t.name)
        .accessibilityIdentifier("add.\(t.name)")
    }

    private func row(_ name: String, _ about: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text(name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
                Text(about).font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                Spacer(minLength: 0)
            }
            .padding(.vertical, 4)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("add.\(name)")
    }
}

/// One player, open: what it follows, its channel and octave, mute and solo, and its technique's own controls.
struct PlayerPanel: View {
    @AppStorage("composeSurface") private var surface = "controls"
    @Environment(\.inkShell) private var ink
    @State private var focused = false
    let id: Int
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let delays = [1, 2, 3, 4, 6, 8]

    var body: some View {
        if let p = model.player(id) {
            VStack(alignment: .leading, spacing: 16) {
                HStack(alignment: .center, spacing: 14) {
                    TechniqueArt(technique: p.technique).frame(width: 64, height: 45)
                    Text(p.name).font(Typeface.title(26)).foregroundStyle(c.ink)
                    Text(p.technique.about).font(Typeface.text(14)).foregroundStyle(c.quiet).lineLimit(1)
                    Spacer()
                    if id != 0 {
                        Button { model.remove(id, seq) } label: {
                            Label("Remove", systemImage: "xmark").font(Typeface.text(ink ? 15 : 13)).foregroundStyle(c.quiet)
                                .padding(.horizontal, 10).frame(minHeight: ink ? 44 : 36)
                                .modifier(Boxed())
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel("Remove \(p.name)")
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    let srcs = model.sources(for: p)
                    if p.technique.followsSource && !srcs.isEmpty {
                        Labelled("Follows") {
                            ForEach(srcs) { s in Chip(text: s.name, on: p.source == s.id) { model.set(id, seq) { $0.source = s.id } } }
                        }
                    }
                    Labelled("Channel") {
                        stepper("\(p.channel)", "channel", p.channel > 1, p.channel < 16) { d in model.live(id, seq) { $0.channel += d } }
                    }
                    Labelled("Octave") {
                        stepper(p.octave == 0 ? "0" : String(format: "%+d", p.octave), "octave", p.octave > -3, p.octave < 3) { d in model.live(id, seq) { $0.octave += d } }
                    }
                    Labelled("Gate") {
                        GateBar(value: p.gate, name: p.name, width: 180) { g in model.live(id, seq) { $0.gate = g } }
                    }
                }
                if model.waitsForLine(p) { itsLine }
                technique(p)
                if model.players.count > 1 { ListensTo(id: id) }
            }
        }
    }

    @ViewBuilder private func technique(_ p: Player) -> some View {
        switch p.technique {
        case .tvoice:
            Labelled("Its tones") {
                ForEach(0..<3, id: \.self) { k in
                    Chip(text: ["Below", "Above", "Alternating"][k], on: p.tint == k) { model.set(id, seq) { $0.tint = k } }
                }
            }
        case .counter:
            HStack(alignment: .top, spacing: 24) {
                Labelled("Position") {
                    Chip(text: "Below", on: !p.counterAbove) { model.set(id, seq) { $0.counterAbove = false } }
                    Chip(text: "Above", on: p.counterAbove) { model.set(id, seq) { $0.counterAbove = true } }
                }
                Labelled("Rules") {
                    ForEach(Player.strictnesses.indices, id: \.self) { k in
                        Chip(text: Player.strictnesses[k], on: p.strictness == k) { model.set(id, seq) { $0.strictness = k } }
                    }
                }
                Labelled("Against") {
                    Chip(text: "Its source", on: !p.againstAll) { model.set(id, seq) { $0.counterAll = false } }
                    Chip(text: "Everyone", on: p.againstAll) { model.set(id, seq) { $0.counterAll = true } }
                }
            }
        case .canon:
            let size = Sequencer.scaleSteps(seq.state.scale).count
            CanonMark(phrase: model.plays(p.source), beats: p.canonBeats, steps: p.canonInterval)
                .frame(width: 280, height: 64)
                .accessibilityLabel("Its source, and the canon \(p.canonBeats) beats later, \(Player.intervalName(p.canonInterval, size)) \(p.canonInterval < 0 ? "below" : p.canonInterval > 0 ? "above" : "")")
            HStack(alignment: .top, spacing: 24) {
                Labelled("Later by") {
                    ForEach(Self.delays, id: \.self) { b in
                        Chip(text: b % 4 == 0 ? "\(b / 4) bar\(b == 4 ? "" : "s")" : "\(b) beat\(b == 1 ? "" : "s")", on: p.canonBeats == b) { model.set(id, seq) { $0.canonBeats = b } }
                    }
                }
                Labelled("Interval from its source") {
                    let st = p.canonInterval
                    VStack(alignment: .center, spacing: 0) {
                        StepControl(value: Player.intervalName(st, size), lower: "Interval down", higher: "Interval up", id: "canon.interval",
                                    down: st > -Player.canonReach, up: st < Player.canonReach) { d in
                            model.set(id, seq) { $0.canonSteps = $0.canonInterval + d }
                        }
                        Text(st < 0 ? "below" : st > 0 ? "above" : "the same notes").font(Typeface.text(12)).foregroundStyle(c.quiet)
                            .accessibilityIdentifier("canon.direction")
                    }
                }
            }
        case .phase:
            if let v = model.voices(p, seq).first {
                VStack(alignment: .leading, spacing: 14) {
                    PhaseRing(voice: v, phrase: model.plays(p.source))
                    if ink {
                        Button { focused = true } label: {
                            Text("Open the phase space  →").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("phase.open")
                        .fullScreenCover(isPresented: $focused) {
                            PhaseSpace(voice: v, phrase: model.plays(p.source), source: model.player(p.source)?.name ?? "Melody") { focused = false }
                                .environmentObject(seq).environmentObject(model)
                                .environment(\.palette, Palette.inkDark).environment(\.inkShell, true)
                        }
                    }
                    PhasePanel(voice: v)                                     // directed on Performance
                }
            }
        case .harmony:
            HarmonyPanel(id: id)
        case .process:
            if let l = p.lane {
                VStack(alignment: .leading, spacing: 18) {
                    GrowthField(index: l)
                    LaneView(index: l, title: "What it plays", copy: true)
                }
            }
        case .second:
            if let l = p.lane {
                VStack(alignment: .leading, spacing: 14) {
                    HStack(spacing: 12) {
                        Button { model.lineLane = l; app.page = .line } label: {
                            Text("Its line →").font(Typeface.text(14, .medium)).foregroundStyle(c.ink).frame(minHeight: 40).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain).accessibilityIdentifier("arrange.toLine.\(id)")
                    }
                    ProcessRow(index: l)
                    if model.lanes.indices.contains(l), model.lanes[l].process.kind != .none { GrowthField(index: l) }
                }
            }
        case .ostinato:
            OstinatoPanel(id: id)
        case .drift:
            DriftPanel(id: id)
        case .pulse:
            PulsePanel(id: id)
        case .chords:
            ChordsPanel(id: id)
        case .satie:
            VStack(alignment: .leading, spacing: 10) {
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Manner") {
                        ForEach(Player.manners.indices, id: \.self) { k in
                            Chip(text: Player.manners[k], on: p.manner == k) { model.set(id, seq) { $0.satieManner = k; $0.satieDevelops = nil } }
                        }
                    }
                    Labelled("Develops") {
                        ForEach(Player.developings.indices, id: \.self) { k in
                            Chip(text: Player.developings[k], on: p.develops == k) { model.set(id, seq) { $0.satieDevelops = k } }
                        }
                    }
                }
                Text(model.written(p.source) == nil ? "No line yet: a motif of its own."
                     : ["Half as fast, long silences, a few ornaments.",
                        "In pairs, the second varied; short silences.",
                        "Restated, scored anew each time."][min(2, max(0, p.manner))])
                    .font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("satie.about")
            }
        case .markov:
            VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .top, spacing: 24) {
                Labelled("Learns from") {
                    Chip(text: "Its source", on: !p.fromKeys) { model.set(id, seq) { $0.mkKeys = false } }
                    Chip(text: "The keyboard", on: p.fromKeys) { model.set(id, seq) { $0.mkKeys = true } }
                }
                Labelled("Looks back") {
                    Chip(text: "One note", on: p.order == 1) { model.set(id, seq) { $0.mkOrder = 1 } }
                    Chip(text: "Two notes", on: p.order == 2) { model.set(id, seq) { $0.mkOrder = 2 } }
                }
                Labelled("Its line") {
                    ForEach(Player.changes.indices, id: \.self) { k in
                        Chip(text: Player.changes[k], on: p.change == k) { model.set(id, seq) { $0.mkChange = k } }
                    }
                }
                Labelled("Strays") {
                    ForEach(Player.novelties.indices, id: \.self) { k in
                        Chip(text: Player.novelties[k], on: p.novelty == k) { model.set(id, seq) { $0.mkNovelty = k } }
                    }
                }
            }
            Text(heardText(p))
                .font(Typeface.text(14)).foregroundStyle(c.quiet)
                .accessibilityIdentifier("markov.heard")
            }
        case .coincide:
            CoincidencePanel(id: id)
        case .melody:
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 12) {
                    Button { model.lineLane = 0; app.page = .line } label: {
                        Text("Line →").font(Typeface.text(14, .medium)).foregroundStyle(c.ink).frame(minHeight: 40)
                    }
                    .buttonStyle(.plain).accessibilityIdentifier("arrange.toLine")
                }
                ProcessRow(index: 0)
                if model.lanes.indices.contains(0), model.lanes[0].process.kind != .none { GrowthField(index: 0) }
            }
        }
    }

    /// A player that needs a line, and its source has none: the ways it can have one (docs/STARTING_POINTS.md §6).
    /// Until one is chosen it is silent; deriving is asked for here, never done unasked.
    private var itsLine: some View {
        HStack(alignment: .firstTextBaseline, spacing: 16) {
            Text("Its line:").font(Typeface.text(15, .medium)).foregroundStyle(c.ink)
            if model.hasChords {
                Button { model.deriveFromChords(seq) } label: {
                    Text("Derived from Chords").font(Typeface.text(15)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("itsLine.derive")
            }
            Button { model.lineLane = 0; surface = "controls"; app.page = .line } label: {
                Text("Write one on Line →").font(Typeface.text(15)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain).accessibilityIdentifier("itsLine.write")
            Text("Silent until it has one.").font(Typeface.text(13)).foregroundStyle(c.quiet)
            Spacer(minLength: 0)
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("itsLine")
    }

    /// What a Markov player has learned by listening: kept when its settings change, the piece is written again,
    /// or it stops and plays again; only new material to learn from starts it over.
    private func heardText(_ p: Player) -> String {
        let s = seq.state.voices
        let n = model.voices(p, seq).first.flatMap { s.indices.contains($0) ? s[$0].markovHeard : nil } ?? 0
        let from = p.fromKeys ? "the keyboard" : "its source"
        return n == 0 ? "Has heard nothing yet from \(from)."
                      : "Has heard \(n) note\(n == 1 ? "" : "s") from \(from)."
    }
    private func stepper(_ value: String, _ what: String, _ down: Bool, _ up: Bool, _ f: @escaping (Int) -> Void) -> some View {
        StepControl(value: value, lower: "Lower \(what)", higher: "Higher \(what)", id: "player.\(what)", down: down, up: up, f: f)
    }
}

/// Harmonize: the style of the reading, its texture and pace, another reading, and the chords as numerals.
struct HarmonyPanel: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let h = model.player(id)?.harmony ?? ComposeModel.HarmonySettings()
        VStack(alignment: .leading, spacing: 12) {
            Text(model.chordNames(id, seq)).font(Typeface.text(22)).foregroundStyle(c.ink)
                .accessibilityIdentifier("harmony.chords")
            // it reads the melody and makes chords of its own: with written chords here, said, so two harmonies are not an accident
            Text(model.hasChords
                 ? "Its own chords, read from the melody: it does not follow the chords written on Line. With them here, two harmonies sound together: these, and the written chords that the Chords player voices and an Ostinato follows."
                 : "Its own chords, read from the melody. No chords are written here: an Ostinato that follows the chords follows these.")
                .font(Typeface.text(14)).foregroundStyle(model.hasChords ? c.ink : c.quiet).fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("harmony.reads")
            HStack(alignment: .top, spacing: 24) {
                Labelled("Style") {
                    ForEach(ComposeModel.HarmonySettings.styles.indices, id: \.self) { i in
                        Chip(text: ComposeModel.HarmonySettings.styles[i], on: h.style == i) { model.setHarmony(id, seq) { $0.style = i } }
                    }
                }
                Labelled("Texture") {
                    Chip(text: "Held", on: h.texture == 0) { model.setHarmony(id, seq) { $0.texture = 0 } }
                    Chip(text: "Pulsed", on: h.texture == 1) { model.setHarmony(id, seq) { $0.texture = 1 } }
                }
                Labelled("A chord every") {
                    Chip(text: "Bar", on: !h.halfBar) { model.setHarmony(id, seq) { $0.halfBar = false } }
                    Chip(text: "Half bar", on: h.halfBar) { model.setHarmony(id, seq) { $0.halfBar = true } }
                }
                Spacer()
                Button { model.anotherReading(id, seq) } label: {
                    VStack(spacing: 3) {
                        Image(systemName: "arrow.triangle.2.circlepath").font(.system(size: 16))
                        Text("Another reading").font(Typeface.text(12))
                    }
                    .foregroundStyle(c.ink).frame(width: 120, height: 56)
                    .modifier(Boxed())
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Another reading")
            }
        }
    }
}

/// A Pulse player's layers (docs/PULSE.md): each its division of the beat, figure, pitches, accents and breath.
/// A change is written at the next bar line, where every layer's grid meets the bar's.
struct PulsePanel: View {
    let id: Int
    @State private var layer = 0
    @State private var more = false              // the refinements: voicing, register, accents, the breath's detail, held
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        if let p = model.player(id) {
            let ls = p.layers
            let k = min(layer, ls.count - 1)
            let l = ls[k]
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 6) {
                    ForEach(ls.indices, id: \.self) { i in
                        Chip(text: "Layer \(i + 1)", on: i == k) { layer = i }
                    }
                    if ls.count < Pulse.maxLayers && Pulse.voicesUsed(model.players) < Pulse.voiceRoom {
                        Chip(text: "Add a layer", on: false) {
                            set { var x = $0.layers; var n = x[x.count - 1]; n.division = (n.division + 1) % 6; n.octave = min(2, n.octave + 1); x.append(n); $0.pulseLayers = x }
                            layer = ls.count
                        }
                    }
                    if ls.count > 1 {
                        Chip(text: "Remove layer \(k + 1)", on: false) { set { var x = $0.layers; x.remove(at: k); $0.pulseLayers = x }; layer = max(0, k - 1) }
                    }
                }
                .fixedSize()
                Text(summary(ls)).font(Typeface.text(14)).foregroundStyle(c.quiet).accessibilityIdentifier("pulse.summary")
                RingsEntry(layers: ls, beats: seq.state.barQuarters) { model.pulseRings(id) }
                row("Division") {
                    ForEach(Pulse.divisions.indices, id: \.self) { i in
                        Chip(text: Pulse.divisions[i].name, on: l.division == i) { edit(k) { $0.division = i } }
                    }
                }
                row("Figure") {
                    ForEach(Pulse.figures.indices, id: \.self) { i in
                        DrawnChip(name: Pulse.figures[i].name, on: l.figure == i) { edit(k) { $0.figure = i } } draw: { FigureMark(cells: Pulse.figures[i].cells, on: l.figure == i) }
                    }
                }
                row("Plays") {
                    ForEach(Pulse.pitchSources.indices, id: \.self) { i in
                        Chip(text: Pulse.pitchSources[i], on: l.pitches == i) { edit(k) { $0.pitches = i } }
                            .accessibilityIdentifier("pulse.plays.\(i)")
                    }
                }
                if l.pitches == 0 {
                    row("Which note") {
                        ForEach(0...7, id: \.self) { d in
                            Chip(text: degreeName(d), on: (l.tone ?? 0) == d) { edit(k) { $0.tone = d } }
                                .accessibilityIdentifier("pulse.tone.\(d)")
                        }
                    }
                }
                if l.pitches == 2 {
                    row("Which chord tone") {
                        ForEach(Pulse.chordTones.indices, id: \.self) { i in
                            Chip(text: Pulse.chordTones[i], on: (l.chordTone ?? 0) == i) { edit(k) { $0.chordTone = i } }
                                .accessibilityIdentifier("pulse.chordtone.\(i)")
                        }
                    }
                }
                if l.pitches == 3 {
                    let own = Pulse.ownNotes(l)
                    row("Its notes, in turn (tap one to take it out)") {
                        ForEach(own.indices, id: \.self) { j in
                            Chip(text: degreeName(own[j]), on: true) {
                                edit(k) { var x = Pulse.ownNotes($0); if x.count > 1 { x.remove(at: j) }; $0.notes = x }
                            }
                            .accessibilityIdentifier("pulse.note.\(j)")
                        }
                        if own.count > 1 { Chip(text: "Clear", on: false) { edit(k) { $0.notes = [0] } }.accessibilityIdentifier("pulse.notes.clear") }
                    }
                    .accessibilityElement(children: .contain).accessibilityIdentifier("pulse.notes")
                    row("Add a note") {
                        ForEach(Array(Pulse.noteRange), id: \.self) { d in
                            Chip(text: degreeName(d), on: false) {
                                edit(k) { var x = Pulse.ownNotes($0); if x.count < Pulse.maxNotes { x.append(d) }; $0.notes = x }
                            }
                            .accessibilityIdentifier("pulse.add.\(d)")
                        }
                    }
                }
                row("Breath") {
                    ForEach(Pulse.breathShapes.indices, id: \.self) { i in
                        let on = l.drawn == nil && l.breath == i
                        DrawnChip(name: Pulse.breathShapes[i].name, on: on) { edit(k) { $0.breath = i; $0.drawn = nil } } draw: { BreathMark(points: Pulse.breathShapes[i].points, on: on) }
                    }
                    if let d = l.drawn { DrawnChip(name: "Drawn", on: true) {} draw: { BreathMark(points: d, on: true) } }
                }
                if ls.count > 1 {
                    row("Begins later by (pulses)") {
                        if k > 0, case let cells = Pulse.figures[min(Pulse.figures.count - 1, max(0, ls[0].figure))].cells, let off = Pulse.interlock(cells) {
                            let n = cells.count
                            // the Six Pianos texture: layer 1's figure, on its pulse, begun where it fills layer 1's rests
                            let on = l.division == ls[0].division && l.figure == ls[0].figure && l.offset == (ls[0].offset + off) % n
                            Chip(text: "Interlock with layer 1", on: on) {
                                edit(k) { $0.division = ls[0].division; $0.figure = ls[0].figure; $0.offset = (ls[0].offset + off) % n }
                            }
                        }
                        ForEach(0..<8, id: \.self) { n in
                            Chip(text: "\(n)", on: l.offset == n) { edit(k) { $0.offset = n } }
                        }
                    }
                }
                Chip(text: more ? "Less" : "More", on: false) { more.toggle() }.fixedSize().accessibilityIdentifier("pulse.more")
                if more {
                HStack(alignment: .top, spacing: 24) {
                    row("Voicing") {
                        ForEach(Pulse.voicings.indices, id: \.self) { i in
                            Chip(text: Pulse.voicings[i], on: l.voicing == i) { edit(k) { $0.voicing = i } }
                        }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    row("Register") {
                        ForEach(-2...2, id: \.self) { o in
                            Chip(text: o == 0 ? "Middle" : (o < 0 ? "\(-o) down" : "\(o) up"), on: l.octave == o) { edit(k) { $0.octave = o } }
                        }
                    }
                    row("Accent every") {
                        ForEach(Pulse.accents, id: \.self) { a in
                            Chip(text: a == 0 ? "None" : "\(a)", on: l.accent == a || (a == 0 && l.accent < 2)) { edit(k) { $0.accent = a } }
                        }
                    }
                }
                if l.drawn != nil || l.breath > 0 {
                    HStack(alignment: .top, spacing: 24) {
                        row("Breath length, in its pulses") {
                            ForEach(Pulse.breathLengths, id: \.self) { n in
                                Chip(text: "\(n)", on: l.breathPulses == n) { edit(k) { $0.breathPulses = n } }
                            }
                        }
                    }
                    HStack(alignment: .top, spacing: 24) {
                        row("Depth") {
                            ForEach(0..<3, id: \.self) { i in
                                Chip(text: ["Light", "Medium", "Deep"][i], on: l.depth == i) { edit(k) { $0.depth = i } }
                            }
                        }
                    }
                    row("It moves") {
                        ForEach(Pulse.destinations.indices, id: \.self) { i in
                            Chip(text: Pulse.destinations[i], on: l.destination == i) { edit(k) { $0.moves = i; $0.onGate = i == 1 } }
                        }
                    }
                }
                row("Through the piece") {
                    Chip(text: "Held", on: p.heldThrough) { set { $0.pulseHeld = true } }
                    Chip(text: "This arrangement only", on: !p.heldThrough) { set { $0.pulseHeld = false } }
                }
                }
            }
            .fullScreenCover(isPresented: Binding(get: { model.pulseOpen == id }, set: { if !$0 && model.pulseOpen == id { model.pulseBack(seq) } })) {
                PulseView().environmentObject(seq).environmentObject(model)
            }
        }
    }

    /// Each layer in words, and where two layers' pulses meet.
    private func summary(_ ls: [PulseLayer]) -> String {
        var s = ls.enumerated().map { (i, l) -> String in
            let d = Pulse.divisions[min(Pulse.divisions.count - 1, max(0, l.division))]
            let beats = Double(l.breathPulses * d.num * 4) / Double(d.den)
            let b = l.drawn == nil && l.breath == 0 ? "no breath" : "breathes over \(beats.rounded() == beats ? String(Int(beats)) : String(format: "%.1f", beats)) beats"
            return "\(ls.count > 1 ? "\(i + 1): " : "")\(d.perBeat) a beat, \(b)"
        }.joined(separator: " · ")
        if ls.count > 1 {
            let a = Pulse.divisions[ls[0].division], b = Pulse.divisions[ls[1].division]
            if a.den != b.den || a.num != b.num { s += " · \(a.perBeat) against \(b.perBeat)" }
        }
        return s
    }

    /// A scale degree as the musician reads it: its number in the scale (an arrow for the octave below or above)
    /// and its note in the key now.
    private func degreeName(_ d: Int) -> String {
        let steps = Sequencer.scaleSteps(seq.state.scale)
        let n = max(1, steps.count)
        let i = ((d % n) + n) % n, oct = d < 0 ? "↓" : (d >= n ? "↑" : "")
        let pc = seq.state.tonic + (steps.isEmpty ? 0 : steps[i])
        return "\(i + 1)\(oct) \(ComposeModel.noteName(pc))"
    }
    private func edit(_ k: Int, _ f: @escaping (inout PulseLayer) -> Void) {
        set { var x = $0.layers; guard x.indices.contains(k) else { return }; f(&x[k]); $0.pulseLayers = x }
    }
    private func set(_ f: (inout Player) -> Void) { model.set(id, seq, f) }
    private func row<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            RowLabel(name: name)
            ScrollView(.horizontal, showsIndicators: false) { HStack(spacing: 6) { content() } }
        }
    }
}

/// The way into the rings: a drawing of them as they are there (a ring for each layer, a turn a bar, a mark for each
/// pulse and a dot where the figure rests), named in bold, with what is done there. In ink: nothing here intervenes.
struct RingsEntry: View {
    let layers: [PulseLayer]
    let beats: Double                    // a bar in quarter notes
    let action: () -> Void
    @Environment(\.palette) private var c
    var body: some View {
        Button(action: action) {
            HStack(spacing: 14) {
                Canvas { g, size in
                    let ctr = CGPoint(x: size.width / 2, y: size.height / 2)
                    let outer = min(size.width, size.height) / 2 - 2
                    let n = max(1, layers.count)
                    for (k, l) in layers.enumerated() {
                        let r = outer * (n == 1 ? 0.72 : 0.42 + 0.58 * CGFloat(k) / CGFloat(n - 1))
                        g.stroke(Path(ellipseIn: CGRect(x: ctr.x - r, y: ctr.y - r, width: 2 * r, height: 2 * r)),
                                 with: .color(c.ink), lineWidth: k == n - 1 ? 2 : 1.4)
                        let cells = Pulse.figures[min(Pulse.figures.count - 1, max(0, l.figure))].cells
                        let d = Pulse.divisions[min(Pulse.divisions.count - 1, max(0, l.division))]
                        let count = min(32, max(1, Int((max(1, beats) / 4 * Double(d.den) / Double(d.num)).rounded())))
                        for i in 0..<count {
                            let a = 2 * Double.pi * Double(i) / Double(count) - Double.pi / 2
                            let p = CGPoint(x: ctr.x + r * cos(a), y: ctr.y + r * sin(a))
                            if cells[i % cells.count] == 1 {
                                var m = Path()
                                m.move(to: CGPoint(x: p.x - 4.5 * cos(a), y: p.y - 4.5 * sin(a)))
                                m.addLine(to: CGPoint(x: p.x + 4.5 * cos(a), y: p.y + 4.5 * sin(a)))
                                g.stroke(m, with: .color(c.ink), lineWidth: 1.6)
                            } else {
                                g.fill(Path(ellipseIn: CGRect(x: p.x - 2, y: p.y - 2, width: 4, height: 4)), with: .color(c.ink))
                            }
                        }
                    }
                }
                .frame(width: 64, height: 64)
                VStack(alignment: .leading, spacing: 3) {
                    Text("The rings").font(Typeface.text(18, .bold)).foregroundStyle(c.ink)
                    Text("Draw each layer’s breath; tap a ring for another division.")
                        .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                }
                Text("→").font(Typeface.text(24)).foregroundStyle(c.ink)
            }
            .padding(.vertical, 10).padding(.horizontal, 12)
            .overlay(Rectangle().strokeBorder(c.ink, lineWidth: 1.5))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("The rings")
        .accessibilityAddTraits(.isButton)
        .frame(maxWidth: 460, alignment: .leading)
    }
}

/// An option shown as a drawing of what it is: its name said to VoiceOver, a rule under it when chosen, as a chip.
struct DrawnChip<Mark: View>: View {
    let name: String
    let on: Bool
    let action: () -> Void
    let draw: () -> Mark
    @Environment(\.palette) private var c
    var body: some View {
        Button(action: action) {
            draw().frame(width: 52, height: 22)
                .padding(.horizontal, 9).frame(minHeight: 44)
                .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).padding(.horizontal, 9).offset(y: -6) }
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityAddTraits(on ? .isSelected : [])
    }
}

/// A figure as it sounds: a stroke for each note, a dot for each rest, twice round if short.
struct FigureMark: View {
    let cells: [Int]
    let on: Bool
    @Environment(\.palette) private var c
    var body: some View {
        Canvas { g, size in
            let n = max(1, cells.count), reps = max(1, Int((8.0 / Double(n)).rounded(.up)))
            let total = n * reps, w = size.width / CGFloat(total)
            let ink = on ? c.ink : c.quiet
            for i in 0..<total {
                let x = w * (CGFloat(i) + 0.5)
                if cells[i % n] == 1 {
                    var m = Path(); m.move(to: CGPoint(x: x, y: 3)); m.addLine(to: CGPoint(x: x, y: size.height - 3))
                    g.stroke(m, with: .color(ink), lineWidth: on ? 1.8 : 1.3)
                } else {
                    g.fill(Path(ellipseIn: CGRect(x: x - 1.6, y: size.height / 2 - 1.6, width: 3.2, height: 3.2)), with: .color(ink))
                }
            }
        }
    }
}

/// A breath's shape once through: its points joined, round to where it began; a flat rule for none.
struct BreathMark: View {
    let points: [[Double]]
    let on: Bool
    @Environment(\.palette) private var c
    var body: some View {
        Canvas { g, size in
            let ink = on ? c.ink : c.quiet
            let pts = points.filter { $0.count >= 2 }.sorted { $0[0] < $1[0] }
            func y(_ v: Double) -> CGFloat { size.height / 2 - CGFloat(max(-1, min(1, v))) * (size.height / 2 - 2) }
            var p = Path()
            if pts.isEmpty {
                p.move(to: CGPoint(x: 0, y: size.height / 2)); p.addLine(to: CGPoint(x: size.width, y: size.height / 2))
                g.stroke(p, with: .color(ink), style: StrokeStyle(lineWidth: 1, dash: [2, 3]))
                return
            }
            // the value at 0 is where the last point leads round to the first
            let first = pts[0], last = pts[pts.count - 1]
            let gap = 1 - last[0] + first[0]
            let v0 = gap > 0 ? last[1] + (first[1] - last[1]) * (1 - last[0]) / gap : first[1]
            p.move(to: CGPoint(x: 0, y: y(v0)))
            for q in pts { p.addLine(to: CGPoint(x: CGFloat(q[0]) * size.width, y: y(q[1]))) }
            p.addLine(to: CGPoint(x: size.width, y: y(v0)))
            g.stroke(p, with: .color(ink), style: StrokeStyle(lineWidth: on ? 1.8 : 1.3, lineCap: .round, lineJoin: .round))
        }
    }
}

/// A canon at a glance: two bars of its source as strokes, and the copy below or above it, later by the delay and
/// moved by the octave, quieter. Without a line yet, a plain figure stands for it.
struct CanonMark: View {
    let phrase: Phrase?
    let beats: Int
    let steps: Int                                                               // the copy's interval, in scale steps
    @Environment(\.palette) private var c
    var body: some View {
        Canvas { g, size in
            let tpq = Double(Phrase.tpq)
            let window = 8.0 + Double(beats)                                     // in beats
            var notes: [(at: Double, len: Double, deg: Int)] = (phrase?.notes ?? [])
                .filter { Double($0.at) / tpq < 8 }.map { (Double($0.at) / tpq, Double($0.len) / tpq, $0.degree) }
            if notes.isEmpty { notes = [(0, 1, 0), (1, 1, 2), (2, 1, 4), (3, 1, 2), (4, 2, 0)] }
            let copy = notes.map { (at: $0.at + Double(beats), len: $0.len, deg: $0.deg + steps) }
            let all = (notes + copy).map(\.deg)
            let lo = Double(all.min() ?? 0) - 1, hi = Double(all.max() ?? 0) + 1
            func x(_ b: Double) -> CGFloat { CGFloat(b / window) * size.width }
            func y(_ d: Int) -> CGFloat { size.height - CGFloat((Double(d) - lo) / max(1, hi - lo)) * size.height }
            for (set, col, w) in [(notes, c.ink, 2.0), (copy, c.quiet, 2.0)] {
                for n in set where n.at < window {
                    var m = Path(); m.move(to: CGPoint(x: x(n.at), y: y(n.deg)))
                    m.addLine(to: CGPoint(x: max(x(n.at) + 2, x(min(window, n.at + n.len)) - 1.5), y: y(n.deg)))
                    g.stroke(m, with: .color(col), lineWidth: w)
                }
            }
            var start = Path(); start.move(to: CGPoint(x: x(Double(beats)), y: 0)); start.addLine(to: CGPoint(x: x(Double(beats)), y: size.height))
            g.stroke(start, with: .color(c.rule), style: StrokeStyle(lineWidth: 1, dash: [2, 3]))
        }
        .accessibilityElement()
    }
}

struct OstinatoPanel: View {
    let id: Int
    @State private var more = false              // the refinements: accents, octaves, the echoes' detail, the chords
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    private static let vocabs: [(String, [Int])] = [("Root and fifth", [0, 4]), ("Triad", [0, 2, 4]), ("Seventh", [0, 2, 4, 6]),
                                                    ("Suspended", [0, 3, 4]), ("Five notes", [0, 1, 2, 4, 5])]
    private static let accents: [(String, [Int])] = [("None", []), ("3", [1, 0, 0]), ("4", [1, 0, 0, 0]), ("5", [1, 0, 0, 0, 0]), ("7", [1, 0, 0, 0, 0, 0, 0])]
    private static let octaves: [(String, [Int])] = [("None", []), ("Up every 3rd", [0, 0, 1]), ("Down every 4th", [0, 0, 0, -1]), ("Rocking", [0, 1])]
    private static let delays: [(String, Int)] = [("Off", 0), ("⅛", 2), ("⅛.", 3), ("¼", 4), ("¼.", 6)]
    private static let repeats = [1, 2, 3, 4, 6, 8]

    var body: some View {
        if let p = model.player(id) {
            let o = p.ost
            let echoes = model.ostinatoEchoes(p, seq)
            VStack(alignment: .leading, spacing: 14) {
                PhraseRoll(phrase: model.ostinatoPhrase(p, seq), playhead: nil, echoes: echoes).frame(height: 90)
                    .modifier(Boxed())
                    .accessibilityIdentifier("ostinato.roll")
                    .accessibilityValue("\(echoes.count) echoes")
                VStack(alignment: .leading, spacing: 6) {
                    HStack {
                        RowLabel(name: o.drawn != 0 ? "Rhythm, as drawn" : "Rhythm")
                            .accessibilityHint("Tap a sixteenth to draw your own")
                        Spacer()
                        if o.drawn != 0 { Chip(text: "Spread evenly", on: false) { set { $0.ost.drawn = 0 } } }
                    }
                    let on = o.onsets
                    HStack(spacing: 2) {
                        ForEach(on.indices, id: \.self) { i in
                            Button { set { $0.ost.toggle(step: i) } } label: {
                                Rectangle().fill(on[i] ? c.ink : c.surface)
                                    .overlay(Rectangle().strokeBorder(i % 4 == 0 ? c.ink.opacity(0.5) : c.rule, lineWidth: 1))
                                    .frame(height: 30).contentShape(Rectangle())
                            }
                            .buttonStyle(.plain)
                            .accessibilityLabel("Sixteenth \(i + 1)")
                            .accessibilityValue(on[i] ? "note" : "rest")
                            .accessibilityIdentifier("ostinato.step.\(i)")
                        }
                    }
                }
                HStack(alignment: .firstTextBaseline, spacing: 14) {
                    let period = p.ostinatoNow.period
                    let bars = Double(period) / (seq.state.barQuarters * 4)
                    Text("Comes round every \(bars == bars.rounded() ? "\(Int(bars))" : String(format: "%.1f", bars)) bar\(bars == 1 ? "" : "s")")
                        .font(Typeface.text(14)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("ostinato.period")
                    Spacer()
                    Text(p.ostStatus).font(Typeface.text(13)).foregroundStyle(c.quiet)
                        .accessibilityIdentifier("ostinato.status")
                }
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Notes") {
                        ForEach(Self.vocabs, id: \.0) { v in
                            Chip(text: v.0, on: o.vocab == v.1) { set { $0.ost.vocab = v.1; $0.ost.order = [] } }
                        }
                    }
                    Labelled("Order") {
                        Chip(text: "Up", on: o.order.isEmpty) { set { $0.ost.order = [] } }
                        Chip(text: "Up and down", on: !o.order.isEmpty && o.order == Self.upDown(o.vocab.count)) { set { $0.ost.order = Self.upDown($0.ost.vocab.count) } }
                        Chip(text: "Leaping", on: !o.order.isEmpty && o.order == Self.leaping(o.vocab.count)) { set { $0.ost.order = Self.leaping($0.ost.vocab.count) } }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Notes in the rhythm") {
                        let shown = o.onsets.filter { $0 }.count          // as drawn, or as spread: what − and + start from
                        stepper("\(shown)", "notes", shown > 2, shown < o.steps - 1) { d in
                            set { if $0.ost.drawn != 0 { $0.ost.pulses = $0.ost.onsets.filter { $0 }.count }; $0.ost.drawn = 0; $0.ost.pulses += d }
                        }
                    }
                    Labelled("Sixteenths in it") {
                        stepper("\(o.steps)", "sixteenths", o.steps > 5, o.steps < 32) { d in set { $0.ost.steps += d; $0.ost.pulses = min($0.ost.pulses, $0.ost.steps - 1) } }
                    }
                    Labelled(" ") { Chip(text: "Turn", on: false) { set { $0.ost.rotation = ($0.ost.rotation + 1) % max(1, $0.ost.steps) } } }
                    Labelled("Syncopation") {
                        ForEach([("None", 0), ("Some", 350), ("Much", 700)], id: \.0) { s in
                            Chip(text: s.0, on: o.syncopation == s.1) { set { $0.ost.syncopation = s.1 } }
                        }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Pedal") {
                        ForEach([("None", 0), ("Every 2nd", 2), ("Every 3rd", 3), ("Every 4th", 4)], id: \.0) { k in
                            Chip(text: k.0, on: o.pedalEvery == k.1) { set { $0.ost.pedalEvery = k.1 } }
                        }
                        Chip(text: "Held below", on: p.pedalHeld) { set { $0.pedalHeld.toggle() } }
                    }
                    Labelled("Delay") {
                        ForEach(Self.delays, id: \.0) { d in Chip(text: d.0, on: p.delayTime == d.1) { set { $0.delayTime = d.1 } } }
                    }
                }
                Chip(text: more ? "Less" : "More", on: false) { more.toggle() }.fixedSize().accessibilityIdentifier("ostinato.more")
                if more {
                HStack(alignment: .top, spacing: 24) {
                    Labelled("An accent every") {
                        ForEach(Self.accents, id: \.0) { a in Chip(text: a.0, on: o.accents == a.1) { set { $0.ost.accents = a.1 } } }
                    }
                    Labelled("Octaves") {
                        ForEach(Self.octaves, id: \.0) { a in Chip(text: a.0, on: o.octaves == a.1) { set { $0.ost.octaves = a.1 } } }
                    }
                }
                if p.delayTime > 0 {
                HStack(alignment: .top, spacing: 24) {
                        Labelled("Echoes heard") {
                            stepper("\(p.delayRepeats)", "echoes", p.delayRepeats > 1, p.delayRepeats < 4) { d in set { $0.delayRepeats += d } }
                        }
                        Labelled("Echoes from") {
                            Chip(text: "Your delay", on: !p.delayMIDI) { set { $0.delayMIDI = false } }
                            Chip(text: "MIDI", on: p.delayMIDI) { set { $0.delayMIDI = true } }
                        }
                }
                }
                let harmonized = model.players.contains(where: { $0.technique == .harmony })
                if p.delayTime > 0 || harmonized {
                    HStack(alignment: .top, spacing: 24) {
                        if p.delayTime > 0 {
                            Labelled("A note against an echo") {
                                Chip(text: "Step aside", on: o.avoidEchoes) { set { $0.ost.avoidEchoes = true } }
                                Chip(text: "Clash", on: !o.avoidEchoes) { set { $0.ost.avoidEchoes = false } }
                            }
                        }
                        if harmonized {
                            Labelled("With the Harmonize chords") {
                                Chip(text: "Follow them", on: p.followsChords) { set { $0.ostChords = true } }
                                Chip(text: "Stay in the key", on: !p.followsChords) { set { $0.ostChords = false } }
                            }
                        }
                    }
                }
                }
                HStack(spacing: 8) {
                    act("Another way", "shuffle") { model.ostAnother(id, seq) }
                    Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                    VStack(alignment: .leading, spacing: 2) {
                        RowLabel(name: "Each stage plays")
                        let i = Self.repeats.firstIndex(of: p.ostRepeats) ?? 3
                        stepper("\(p.ostRepeats)×", "stage repeats", i > 0, i < Self.repeats.count - 1) { d in
                            model.live(id, seq) { $0.ostRepeats = Self.repeats[min(max(i + d, 0), Self.repeats.count - 1)] }
                        }
                    }
                }
            }
        }
    }

    private func set(_ f: (inout Player) -> Void) { model.setOst(id, seq, f) }
    static func upDown(_ n: Int) -> [Int] { n < 3 ? Array(0..<n) : Array(0..<n) + Array((1..<(n - 1)).reversed()) }
    static func leaping(_ n: Int) -> [Int] {
        var out: [Int] = [], lo = 0, hi = n - 1
        while lo <= hi { out.append(lo); if lo != hi { out.append(hi) }; lo += 1; hi -= 1 }
        return out
    }
    private func stepper(_ value: String, _ what: String, _ down: Bool, _ up: Bool, _ f: @escaping (Int) -> Void) -> some View {
        StepControl(value: value, lower: "Fewer \(what)", higher: "More \(what)", id: "ostinato.\(what)", size: 36, down: down, up: up, f: f)
    }
    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        BoxedAction(name: name, icon: icon, id: "ostinato.\(name)", f: f)
    }
}

/// What the vocabulary has learned from the kept phrases, in words; and starting again.
struct VocabularyPanel: View {
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let v = model.vocab
        VStack(alignment: .leading, spacing: 12) {
            Text("Your vocabulary").font(Typeface.title(24)).foregroundStyle(c.ink)
            Text("Learned from the phrases kept in the library, and, at half the weight, from melodies you let play twice round. Blend and Mine make several candidates (phrases, an ostinato's changes, a build-up's order) and keep the one nearest these; nothing is ruled out.")
                .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            if v.phrases == 0 {
                Text("Nothing kept yet. Keep phrases you like, or let them play; after about ten it knows your way of writing.")
                    .font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("vocabulary.summary")
            } else {
                let k = model.vocabularyKept.count, l = model.vocabularyLived.count
                Text("From \(k) kept phrase\(k == 1 ? "" : "s") and \(l) you let play\(k * 2 + l < 20 ? " (it means more after about ten kept)" : "")")
                    .font(Typeface.text(15, .medium)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("vocabulary.summary")
                row("Motion", v.steps)
                row("Rhythm", v.rhythm)
                row("Register", v.register)
                row("Endings", v.endings)
                row("Repetition", v.repeats)
            }
            Button { model.startVocabularyAgain() } label: {
                Text("Start learning again").font(Typeface.text(14)).foregroundStyle(c.ink)
                    .padding(.horizontal, 10).frame(minHeight: 40)
                    .modifier(Boxed())
                    .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            Text("Phrases kept from now on; the library itself stays as it is.")
                .font(Typeface.text(12)).foregroundStyle(c.quiet)
        }
    }
    private func row(_ name: String, _ text: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            Text(text).font(Typeface.text(14)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
        }
    }
}

// MARK: Interference (docs/INTERFERENCE.md)

/// A coincidence player, open: the two players it listens to, what it plays where they meet, and their rhythms
/// drawn as cycles, with the points where they coincide. A cycle that can move (a phasing copy, an ostinato) is
/// dragged sideways, or moved a sixteenth at a time; the meetings move with it.
struct CoincidencePanel: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        if let p = model.player(id) {
            let others = model.players.filter { $0.id != id && $0.technique != .coincide }
            VStack(alignment: .leading, spacing: 18) {
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Listens to") {
                        ForEach(others) { s in
                            Chip(text: s.name, on: p.source == s.id) {
                                model.set(id, seq) { q in if q.source2 == s.id { q.source2 = q.source }; q.source = s.id }
                            }
                        }
                    }
                    Labelled("and") {
                        ForEach(others) { s in
                            Chip(text: s.name, on: p.source2 == s.id) {
                                model.set(id, seq) { q in if q.source == s.id { q.source = q.source2 ?? 0 }; q.source2 = s.id }
                            }
                        }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Where they meet it plays") {
                        ForEach(Player.meetPitches.indices, id: \.self) { k in
                            Chip(text: Player.meetPitches[k], on: p.meetPitch == k) { model.set(id, seq) { $0.coPitch = k } }
                        }
                    }
                    Labelled("They meet") {
                        Chip(text: "Together", on: !p.near) { model.set(id, seq) { $0.coNear = false } }
                        Chip(text: "Within a 32nd", on: p.near) { model.set(id, seq) { $0.coNear = true } }
                    }
                }
                if let b = p.source2, b != p.source, model.player(b) != nil {
                    InterferenceField(id: id)
                } else {
                    Text(others.count < 2 ? "Add a second player to listen to: a phasing copy or an ostinato can be moved against the melody."
                                          : "Choose two different players.")
                        .font(Typeface.text(14)).foregroundStyle(c.quiet)
                        .accessibilityIdentifier("interference.summary")
                }
            }
        }
    }
}

/// Two cycles and where they meet: A and B as rows of onsets over the span in which they line up again (at most
/// four bars), bar lines faint, each meeting a vertical line through both rows and a mark on the third row, which
/// is what the coincidence player sounds. Every mark is an onset that is heard.
struct InterferenceField: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var dragRow: Int?             // 0 A, 1 B, −1 a drag that moves nothing
    @State private var dragDX: CGFloat = 0

    struct Row { let id: Int; let name: String; let cycle: (onsets: [Double], length: Int)?; let movable: Bool }
    struct Layout {
        let span: Int                            // sixteenths drawn
        let period: Int?                         // sixteenths until both cycles line up again
        let a: [Double], b: [Double]             // onsets within the span
        let meetings: [Double]
    }

    static func lcm(_ a: Int, _ b: Int) -> Int {
        func gcd(_ x: Int, _ y: Int) -> Int { y == 0 ? x : gcd(y, x % y) }
        return a / max(1, gcd(a, b)) * b
    }
    /// The onsets of each cycle over the span, each moved later by its shift; the meetings within the tolerance.
    static func layout(_ ra: (onsets: [Double], length: Int)?, _ rb: (onsets: [Double], length: Int)?,
                       shift: (Int, Int), near: Bool) -> Layout {
        let la = ra?.length, lb = rb?.length
        let period = la.flatMap { a in lb.map { lcm(a, $0) } }
        let span = min(64, period ?? max(la ?? 16, lb ?? 16, 16))
        func spread(_ r: (onsets: [Double], length: Int)?, _ s: Int) -> [Double] {
            guard let r, r.length > 0 else { return [] }
            let l = Double(r.length)
            var out: [Double] = []
            for k in 0..<Int((Double(span) / l).rounded(.up)) {
                for x in r.onsets {
                    var m = (x + Double(s)).truncatingRemainder(dividingBy: l)
                    if m < 0 { m += l }
                    let t = m + Double(k) * l
                    if t < Double(span) - 1e-9 { out.append(t) }
                }
            }
            return out.sorted()
        }
        let a = spread(ra, shift.0), b = spread(rb, shift.1)
        let tol = near ? 0.5 : 0.01
        var used = Set<Int>(), meet: [Double] = []
        for x in a {
            if let j = b.indices.first(where: { !used.contains($0) && abs(b[$0] - x) <= tol }) {
                used.insert(j)
                meet.append(max(x, b[j]))
            }
        }
        return Layout(span: span, period: period, a: a, b: b, meetings: meet)
    }
    static func span(_ s: Int) -> String {
        if s % 16 == 0 { let b = s / 16; return b == 1 ? "every bar" : "every \(b) bars" }
        return "every \(s) sixteenths"
    }
    static func summary(_ l: Layout, near: Bool) -> String {
        guard let period = l.period else { return "One of them makes its rhythm as it plays: their meetings are heard, not drawn." }
        let n = l.meetings.count
        if n == 0 { return near ? "They never come within a thirty-second of each other here." : "They never meet here." }
        let times = n == 1 ? "once" : n == 2 ? "twice" : "\(n) times"
        return period > l.span ? "They meet \(times) in the first four bars, and line up again \(span(period))."
                               : "They meet \(times), \(span(period))."
    }

    var body: some View {
        if let p = model.player(id), let b = p.source2 {
            let rows = [Row(id: p.source, name: model.player(p.source)?.name ?? "Melody", cycle: model.rhythm(p.source, seq), movable: model.canShift(p.source)),
                        Row(id: b, name: model.player(b)?.name ?? "", cycle: model.rhythm(b, seq), movable: model.canShift(b))]
            let base = Self.layout(rows[0].cycle, rows[1].cycle, shift: (0, 0), near: p.near)   // once a body; again only while dragged
            GeometryReader { geo in
                let w = geo.size.width
                let unit = w / CGFloat(max(1, base.span))
                let n = dragRow.map { $0 >= 0 ? Int((dragDX / unit).rounded()) : 0 } ?? 0
                let l = n == 0 ? base : Self.layout(rows[0].cycle, rows[1].cycle, shift: (dragRow == 0 ? n : 0, dragRow == 1 ? n : 0), near: p.near)
                let ys: [CGFloat] = [44, 116, 188]
                Canvas { g, size in draw(g, size, l, rows, ys, p, n) }
                    .contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: 6)
                        .onChanged { v in
                            if dragRow == nil {
                                let r = abs(v.startLocation.y - ys[0]) < abs(v.startLocation.y - ys[1]) ? 0 : 1
                                dragRow = rows[r].movable && abs(v.translation.width) >= abs(v.translation.height) ? r : -1
                            }
                            if (dragRow ?? -1) >= 0 { dragDX = v.translation.width }
                        }
                        .onEnded { _ in
                            if let r = dragRow, r >= 0, n != 0 { model.shift(rows[r].id, by: n, seq) }
                            dragRow = nil; dragDX = 0
                        })
                    .accessibilityElement()
                    .accessibilityLabel("Interference: \(rows[0].name) and \(rows[1].name) as cycles, and where they meet")
                    .accessibilityValue(Self.summary(l, near: p.near))
                    .accessibilityIdentifier("interference.field")
            }
            .frame(height: 214)
            let l = base
            HStack(alignment: .firstTextBaseline, spacing: 18) {
                Text(Self.summary(l, near: p.near)).font(Typeface.text(15)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("interference.summary")
                Spacer()
                if let r = rows.last(where: \.movable) {
                    Text("Move \(r.name)").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    move("Earlier", "interference.earlier") { model.shift(r.id, by: -1, seq) }
                    move("Later", "interference.later") { model.shift(r.id, by: 1, seq) }
                }
            }
        }
    }

    private func move(_ name: String, _ ident: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minWidth: 44, minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(ident)
    }

    private func draw(_ g: GraphicsContext, _ size: CGSize, _ l: Layout, _ rows: [Row], _ ys: [CGFloat], _ p: Player, _ n: Int) {
        let left: CGFloat = 8, right = size.width - 8
        func x(_ t: Double) -> CGFloat { left + CGFloat(t / Double(max(1, l.span))) * (right - left) }
        // bar lines, faint
        for s in stride(from: 0, through: l.span, by: 16) {
            var bar = Path(); bar.move(to: CGPoint(x: x(Double(s)), y: ys[0] - 12)); bar.addLine(to: CGPoint(x: x(Double(s)), y: ys[2] + 8))
            g.stroke(bar, with: .color(c.rule), style: StrokeStyle(lineWidth: 1, dash: [2, 4]))
        }
        // the rows
        for (k, y) in ys.enumerated() {
            var line = Path(); line.move(to: CGPoint(x: left, y: y)); line.addLine(to: CGPoint(x: right, y: y))
            g.stroke(line, with: .color(c.rule), lineWidth: 1)
            let caption: Text
            if k < 2 {
                let r = rows[k]
                var t = Text("\(k == 0 ? "A" : "B") / \(r.name.uppercased())").foregroundColor(c.quiet)
                if let cy = r.cycle { t = t + Text("  ·  \(Set(cy.onsets.map { Int($0.rounded()) }).count) NOTES IN \(cy.length) SIXTEENTHS").foregroundColor(c.quiet) }
                else { t = t + Text("  ·  MADE AS IT PLAYS").foregroundColor(c.quiet) }
                if r.movable { t = t + Text(dragRow == k && n != 0 ? String(format: "  ·  %+d", n) : "  ·  DRAG").foregroundColor(dragRow == k && n != 0 ? c.accent : c.quiet) }
                caption = t
            } else {
                caption = Text("\(p.name.uppercased()) / POINTS OF COINCIDENCE").foregroundColor(c.accent)
            }
            g.draw(caption.font(Typeface.text(11)).tracking(1.4), at: CGPoint(x: left, y: y - 26), anchor: .leading)
        }
        // the meetings: a line through every row, a ring on B, a mark on the third row
        for m in l.meetings {                                 // broken where the captions are
            var v = Path()
            for (a, b) in [(ys[0] - 12, ys[1] - 36), (ys[1] - 16, ys[2] - 36), (ys[2] - 16, ys[2] + 12)] {
                v.move(to: CGPoint(x: x(m), y: a)); v.addLine(to: CGPoint(x: x(m), y: b))
            }
            g.stroke(v, with: .color(c.accent), lineWidth: 1.2)
        }
        func dot(_ t: Double, _ y: CGFloat, _ r: CGFloat, _ col: Color) {
            g.fill(Path(ellipseIn: CGRect(x: x(t) - r, y: y - r, width: 2 * r, height: 2 * r)), with: .color(col))
        }
        for t in l.a { dot(t, ys[0], 6, c.ink) }
        for t in l.b { dot(t, ys[1], 6, c.ink) }
        for m in l.meetings {
            let r: CGFloat = 11
            g.stroke(Path(ellipseIn: CGRect(x: x(m) - r, y: ys[1] - r, width: 2 * r, height: 2 * r)), with: .color(c.accent), lineWidth: 1.2)
            dot(m, ys[2], 4.5, c.ink)
        }
    }
}

/// The ensemble's ties, drawn: above the names, a solid arc from the player followed to the one made from it;
/// below, a dashed arc from the player listened to, ending at the listener in a hairpin: closing (it makes room)
/// or opening (it swells). Heavier where it does so much.
struct RelationMap: View {
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let ps = model.players
        let follows = ps.filter { p in p.id != 0 && p.technique.followsSource && ps.contains { $0.id == p.source } }
        let listens = model.relations.filter { r in ps.contains { $0.id == r.listener } && ps.contains { $0.id == r.to } }
        let up: CGFloat = follows.isEmpty ? 6 : 34, down: CGFloat = listens.isEmpty ? 6 : 34
        let words = (follows.compactMap { p in model.player(p.source).map { "\(p.name) follows \($0.name)" } }
                     + ps.compactMap { p in model.relationText(p.id).map { "\(p.name) \($0)" } }).joined(separator: ". ")
        GeometryReader { geo in
            let w = geo.size.width / CGFloat(max(ps.count, 1)), base = up + 9
            let x = { (id: Int) -> CGFloat in CGFloat(ps.firstIndex { $0.id == id } ?? 0) * w + w / 2 }
            ZStack(alignment: .topLeading) {
                Canvas { g, _ in
                    for p in follows {
                        let a = x(p.source), b = x(p.id), h = min(up - 4, 10 + abs(b - a) * 0.12)
                        var path = Path(); path.move(to: CGPoint(x: a, y: base - 9))
                        path.addQuadCurve(to: CGPoint(x: b, y: base - 9), control: CGPoint(x: (a + b) / 2, y: base - 9 - 2 * h))
                        g.stroke(path, with: .color(c.ink), lineWidth: 1)
                        let s: CGFloat = b > a ? -1 : 1, tip = CGPoint(x: b, y: base - 9)
                        var head = Path(); head.move(to: CGPoint(x: tip.x + s * 4, y: tip.y - 6)); head.addLine(to: tip); head.addLine(to: CGPoint(x: tip.x + s * 6.5, y: tip.y - 2.5))
                        g.stroke(head, with: .color(c.ink), lineWidth: 1)
                    }
                    for r in listens {
                        let a = x(r.to), b = x(r.listener), h = min(down - 4, 10 + abs(b - a) * 0.12), y0 = base + 9
                        var path = Path(); path.move(to: CGPoint(x: a, y: y0))
                        path.addQuadCurve(to: CGPoint(x: b, y: y0), control: CGPoint(x: (a + b) / 2, y: y0 + 2 * h))
                        let lw: CGFloat = r.much ? 2 : 1
                        g.stroke(path, with: .color(c.ink), style: StrokeStyle(lineWidth: lw, dash: [3, 3]))
                        // the hairpin, beside the listener: closing to the right (makes room), opening (swells)
                        let hx = b + 7, hy = y0 + 7, len: CGFloat = 14, half: CGFloat = r.much ? 4.5 : 3.5
                        var pin = Path()
                        if r.kind == .makesRoom {
                            pin.move(to: CGPoint(x: hx, y: hy - half)); pin.addLine(to: CGPoint(x: hx + len, y: hy)); pin.addLine(to: CGPoint(x: hx, y: hy + half))
                        } else {
                            pin.move(to: CGPoint(x: hx + len, y: hy - half)); pin.addLine(to: CGPoint(x: hx, y: hy)); pin.addLine(to: CGPoint(x: hx + len, y: hy + half))
                        }
                        g.stroke(pin, with: .color(c.ink), lineWidth: lw)
                    }
                }
                ForEach(Array(ps.enumerated()), id: \.element.id) { i, p in
                    Text(p.name).font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1).minimumScaleFactor(0.7)
                        .frame(width: w - 4).position(x: CGFloat(i) * w + w / 2, y: base)
                }
            }
        }
        .frame(height: up + down + 18)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(words)
        .accessibilityIdentifier("relations.summary")
    }
}
