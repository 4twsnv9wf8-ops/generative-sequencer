import SwiftUI
import GenSeqKit

/// Line's third surface (docs/STARTING_POINTS.md §4, §10): the chords of the piece, written. A row of chords, each with
/// its length; the one chosen opens below. The musician says as much or as little as they want about each chord (its
/// shape, inversion, bass); voice leading decides the rest. Every change is heard from the next bar line.
struct ChordsSurface: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var chosen: Int?
    @State private var starting = false

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            if showsOwner { owner }
            if let p = model.chords, !p.isEmpty {
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(alignment: .bottom, spacing: 0) {
                        ForEach(Array(p.enumerated()), id: \.element.id) { i, ch in card(i, ch) }
                        Button { model.addChord("1", after: chosen, seq); chosen = (chosen ?? p.count - 1) + 1 } label: {
                            Text("+").font(Typeface.title(28)).foregroundStyle(c.quiet).frame(width: 56, height: 96).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain).accessibilityLabel("Add a chord").accessibilityIdentifier("chords.add")
                    }
                }
                heard
                if let i = chosen, p.indices.contains(i) { editor(i, p[i]) }
                HStack(spacing: 22) {
                    word("Undo", "chords.undo", enabled: !model.progressionUndo.isEmpty) { model.undoChords(seq); chosen = nil }
                    word("Begin again from…", "chords.again") { starting.toggle() }
                    Spacer()
                }
                if starting { startingList }
            } else if model.chordsOwner == .keyOnly {
                HStack(spacing: 22) {
                    word("Undo", "chords.undo", enabled: !model.progressionUndo.isEmpty) { model.undoChords(seq); chosen = nil }
                    Spacer()
                }
            } else {
                Text("No chords written. Begin from one of these, then change any chord, its length, its inversion or its bass.")
                    .font(Typeface.text(16)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
                startingList
            }
        }
        .onChange(of: model.chords?.count) { _, n in if let i = chosen, i >= (n ?? 0) { chosen = nil } }
        .onChange(of: model.chordsOwner) { _, _ in chosen = nil; starting = false }
    }

    /// Whose chords are heard and edited (docs/SECTION_HARMONY.md): shown once there is anything to choose between.
    private var showsOwner: Bool {
        model.progression != nil || model.ownChords != nil || !model.arrangements.isEmpty || !model.form.isEmpty
    }

    /// Whose chords: the piece's (its reference harmony, shared), what plays has of its own, or none. What an edit
    /// changes is said in full, in ink, under the choice.
    private var owner: some View {
        let o = model.chordsOwner
        return VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 6) {
                Chip(text: "The piece’s chords", on: o == .piece) { model.usePieceChords(seq) }
                    .accessibilityIdentifier("chords.owner.piece")
                Chip(text: "Own chords here", on: o == .own) { model.useOwnChords(seq) }
                    .accessibilityIdentifier("chords.owner.own")
                Chip(text: "No chords here", on: o == .keyOnly) { model.useKeyOnly(seq) }
                    .accessibilityIdentifier("chords.owner.none")
            }
            Text(ownerNote(o)).font(Typeface.text(15, o == .piece ? .semibold : .regular)).foregroundStyle(c.ink)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("chords.owner.note")
        }
    }

    private func ownerNote(_ o: ComposeModel.ChordsOwner) -> String {
        let here = model.playsFrom.map { "“\($0)”" } ?? "what plays now"
        let keep = "Keep as an arrangement… on Arrange, or Take what plays now on Form, keeps them."
        switch o {
        case .piece:
            let t = model.takingPieceChords
            let names = (t.sections + t.arrangements.filter { !t.sections.contains($0) }).map { "“\($0)”" }
            return "You are editing the piece’s chords, its reference harmony. An edit is heard in every section and arrangement that takes them"
                + (names.isEmpty ? "." : ": \(names.joined(separator: ", ")).")
        case .own:
            return "Own chords for \(here). The piece’s chords are untouched. \(keep)"
        case .keyOnly:
            return "No written chords for \(here): the key alone. The piece’s chords are untouched. \(keep)"
        }
    }

    /// One chord: its name, large, and its length; what was said of its voicing under it, quietly.
    private func card(_ i: Int, _ ch: ChordSpan) -> some View {
        let on = chosen == i
        let scale = seq.state.scale
        return Button { chosen = on ? nil : i } label: {
            VStack(alignment: .leading, spacing: 4) {
                Text(ChordNames.label(ch, scale: scale)).font(Typeface.title(30)).foregroundStyle(c.ink).lineLimit(1)
                Text(ChordNames.length(ch.length(unit: model.beatUnit), model.beatsPerBar, unit: model.beatUnit)).font(Typeface.text(13)).foregroundStyle(c.quiet)
                Text(ChordNames.voicing(ch, scale: scale)).font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1)
            }
            .padding(.horizontal, 14).padding(.vertical, 10)
            .frame(minWidth: max(88, CGFloat(min(ch.quarters, 16)) * 22), minHeight: 96, alignment: .leading)
            .overlay(alignment: .leading) { Rectangle().fill(c.rule).frame(width: 1) }
            .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 2).padding(.horizontal, 14) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Chord \(i + 1): \(ChordNames.label(ch, scale: scale)), \(ChordNames.length(ch.length(unit: model.beatUnit), model.beatsPerBar, unit: model.beatUnit))"
                            + (ch.inversion == nil && ch.bass == nil ? "" : ", " + ChordNames.voicing(ch, scale: scale)))
        .accessibilityIdentifier("chords.chord.\(i)")
        .accessibilityAddTraits(on ? .isSelected : [])
    }

    /// Who voices the chords: written chords no player sounds are said to be silent, with the way to hear them.
    @ViewBuilder private var heard: some View {
        let voicing = model.players.filter { $0.technique == .chords }
        if voicing.isEmpty {
            HStack(spacing: 14) {
                Text("Not heard: no player voices them.").font(Typeface.text(14)).foregroundStyle(c.quiet)
                Button { model.add(.chords, seq) } label: {
                    Text("Add a Chords player").font(Typeface.text(14, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("chords.addPlayer")
            }
        } else {
            Text("Voiced by \(voicing.map(\.name).joined(separator: ", ")); followed by every player that follows the harmony.")
                .font(Typeface.text(14)).foregroundStyle(c.quiet).accessibilityIdentifier("chords.heard")
        }
    }

    /// The chosen chord: what it is, how long, and how it asks to be voiced.
    private func editor(_ i: Int, _ ch: ChordSpan) -> some View {
        let scale = seq.state.scale
        let degrees = Chords.diatonic(scale: scale)
        return VStack(alignment: .leading, spacing: 14) {
            Labelled(fixed: false, "Chord") {
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 4) {
                        ForEach(degrees, id: \.symbol) { d in
                            Chip(text: d.label, on: ch.symbol == d.symbol) { model.editChord(i, seq) { $0.symbol = d.symbol } }
                        }
                        Rectangle().fill(c.rule).frame(width: 1, height: 28).padding(.horizontal, 6)
                        ForEach(Chords.borrowed, id: \.symbol) { d in
                            Chip(text: d.label, on: ch.symbol == d.symbol) { model.editChord(i, seq) { $0.symbol = d.symbol } }
                        }
                    }
                }
            }
            HStack(alignment: .top, spacing: 24) {
                Labelled("Shape") {
                    ForEach(ChordSpan.shapes.indices, id: \.self) { k in
                        Chip(text: ChordSpan.shapes[k].1, on: ch.shape == ChordSpan.shapes[k].0) { model.editChord(i, seq) { $0.shape = ChordSpan.shapes[k].0 } }
                    }
                }
                Labelled("Length") {
                    let u = model.beatUnit, n = ch.length(unit: u), bar = model.beatsPerBar
                    StepControl(value: ChordNames.length(n, bar, unit: u), lower: "Shorter", higher: "Longer", id: "chords.length",
                                down: n > 1, up: n < 16 * bar) { d in
                        let step = n % bar == 0 && !(d < 0 && n == bar) ? bar : 1
                        model.editChord(i, seq) { $0.setLength(n + d * step, unit: u) }
                    }
                }
            }
            HStack(alignment: .top, spacing: 24) {
                Labelled("Inversion") {
                    Chip(text: "Let it choose", on: ch.inversion == nil) { model.editChord(i, seq) { $0.inversion = nil } }
                    ForEach(ChordSpan.inversions.indices, id: \.self) { k in
                        if k < 3 || ch.shape == "seventh" || ch.symbol.hasSuffix("7") {
                            Chip(text: ChordSpan.inversions[k], on: ch.inversion == k) { model.editChord(i, seq) { $0.inversion = k } }
                                .accessibilityIdentifier("chords.inversion.\(k)")
                        }
                    }
                }
            }
            Labelled(fixed: false, "Bass") {
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 4) {
                        Chip(text: "The chord’s", on: ch.bass == nil) { model.editChord(i, seq) { $0.bass = nil } }
                        ForEach(0..<degrees.count, id: \.self) { d in
                            Chip(text: ChordNames.degree(d, scale: scale), on: ch.bass == d) { model.editChord(i, seq) { $0.bass = d } }
                                .accessibilityIdentifier("chords.bass.\(d)")
                        }
                    }
                }
            }
            HStack(spacing: 22) {
                word("← Earlier", "chords.earlier", enabled: i > 0) { model.moveChord(i, by: -1, seq); chosen = i - 1 }
                word("Later →", "chords.later", enabled: i + 1 < (model.chords?.count ?? 0)) { model.moveChord(i, by: 1, seq); chosen = i + 1 }
                word("Remove", "chords.remove") { model.removeChord(i, seq); chosen = nil }
                Spacer()
            }
        }
        .padding(.top, 4)
    }

    private var startingList: some View {
        VStack(alignment: .leading, spacing: 2) {
            ForEach(ComposeModel.startingProgressions, id: \.name) { s in
                Button { model.startChords(s, seq); starting = false; chosen = nil } label: {
                    HStack(alignment: .firstTextBaseline, spacing: 14) {
                        Text(s.name).font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(width: 130, alignment: .leading)
                        Text(s.about).font(Typeface.text(14)).foregroundStyle(c.quiet)
                        Spacer(minLength: 0)
                    }
                    .frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("chords.start.\(s.name)")
            }
        }
    }

    private func word(_ s: String, _ id: String, enabled: Bool = true, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(s).font(Typeface.text(15, .medium)).foregroundStyle(enabled ? c.ink : c.quiet).frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain).disabled(!enabled).accessibilityIdentifier(id)
    }
}

/// The Chords player, on Arrange: how it voices the chords written on Line.
struct ChordsPanel: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @AppStorage("composeSurface") private var surface = "controls"
    @Environment(\.palette) private var c

    var body: some View {
        if let p = model.player(id) {
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 14) {
                    Text(model.hasChords ? "Voices the \(model.chords?.count ?? 0) chords \(model.chordsOwner == .own ? "of its own here" : "written on Line")." : "No chords here: it is silent.")
                        .font(Typeface.text(14)).foregroundStyle(c.quiet).accessibilityIdentifier("chords.about")
                    Button { surface = "chords"; app.page = .line } label: {
                        Text(model.hasChords ? "The chords →" : "Write them on Line →").font(Typeface.text(14, .medium)).foregroundStyle(c.ink)
                            .frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain).accessibilityIdentifier("chords.toLine")
                }
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Voices") {
                        StepControl(value: "\(p.chordVoices)", lower: "Fewer voices", higher: "More voices", id: "chords.voices",
                                    down: p.chordVoices > 3, up: p.chordVoices < 6) { d in model.set(id, seq) { $0.chVoices = p.chordVoices + d } }
                    }
                    Labelled("Spacing") {
                        ForEach(Player.spacings.indices, id: \.self) { k in
                            Chip(text: Player.spacings[k], on: p.spacing == k) { model.set(id, seq) { $0.chSpacing = k } }
                        }
                    }
                    Labelled("Common tones") {
                        ForEach(Player.commons.indices, id: \.self) { k in
                            Chip(text: Player.commons[k], on: p.commonTones == k) { model.set(id, seq) { $0.chCommon = k } }
                        }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    Labelled("Struck") {
                        ForEach(Player.strikes.indices, id: \.self) { k in
                            Chip(text: Player.strikes[k], on: p.strike == k) { model.set(id, seq) { $0.chStrike = k } }
                        }
                    }
                    Labelled("Voicing") {
                        Chip(text: "Another voicing", on: false) { model.set(id, seq) { $0.chTurn = (p.chTurn ?? 0) + 1 } }
                            .accessibilityIdentifier("chords.another")
                    }
                }
            }
        }
    }
}

/// How chords are named on the page: numerals in the key's own quality, the shape after, and the length in bars.
enum ChordNames {
    static func label(_ ch: ChordSpan, scale: Int) -> String {
        var base: String
        if let d = Int(ch.symbol) {
            let ds = Chords.diatonic(scale: scale)
            base = ds.indices.contains(d - 1) ? ds[d - 1].label : ch.symbol
        } else {
            base = Chords.borrowed.first { $0.symbol == ch.symbol }?.label ?? ch.symbol.replacingOccurrences(of: "b", with: "♭")
        }
        switch ch.shape {
        case "seventh"?: base += "⁷"
        case "six"?: base += "⁶"
        case let s?: base += s
        case nil: break
        }
        return base
    }
    static func degree(_ d: Int, scale: Int) -> String {
        let ds = Chords.diatonic(scale: scale)
        return ds.indices.contains(d) ? ds[d].label.uppercased().replacingOccurrences(of: "°", with: "").replacingOccurrences(of: "+", with: "") : "\(d + 1)"
    }
    static func length(_ beats: Int, _ bar: Int, unit: Int = 4) -> String {
        if bar > 0, beats % bar == 0 { let n = beats / bar; return "\(n) bar\(n == 1 ? "" : "s")" }
        if unit == 8 { return "\(beats) eighth\(beats == 1 ? "" : "s")" }
        return "\(beats) beat\(beats == 1 ? "" : "s")"
    }
    /// What was said of its voicing; "" when nothing was.
    static func voicing(_ ch: ChordSpan, scale: Int) -> String {
        var s: [String] = []
        if let k = ch.inversion, ChordSpan.inversions.indices.contains(k) { s.append(ChordSpan.inversions[k].lowercased() + (k == 0 ? " position" : " inv.")) }
        if let b = ch.bass { s.append("over " + degree(b, scale: scale)) }
        return s.isEmpty ? " " : s.joined(separator: ", ")
    }
}
