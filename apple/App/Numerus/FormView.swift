import SwiftUI
import Combine
import GenSeqKit

/// Form, the third stage: saved arrangements in order as sections, each with its length and its way into the next.
struct FormView: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var renaming: Int?
    @State private var newName = ""
    @State private var shared: [URL] = []           // the full score, to share
    @State private var scoreNote = ""

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                StageHeading(page: .form)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18)
                if model.arrangements.isEmpty {
                    VStack(alignment: .leading, spacing: 10) {
                        Text("This piece has no arrangement yet. A section is made from one.")
                            .font(Typeface.text(17)).foregroundStyle(c.ink)
                            .accessibilityIdentifier("form.needs")
                        Text("Set the players on Arrange, then Keep as an arrangement… Keep each arrangement the piece moves through.")
                            .font(Typeface.text(15)).foregroundStyle(c.quiet)
                        word("Arrange →", id: "form.toArrange") { app.page = .arrange }
                    }
                    .padding(.top, 22)
                } else {
                    if model.form.isEmpty {
                        Text("No sections yet. Add the first from one of the piece’s arrangements.")
                            .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.top, 22)
                    }
                    ForEach(Array(model.form.enumerated()), id: \.element.id) { i, s in
                        row(i, s)
                        Rectangle().fill(c.rule).frame(height: 1)
                    }
                    adding.padding(.top, 22)
                    if !model.form.isEmpty {
                        HStack(spacing: 6) {
                            Text("After the last section").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.trailing, 8)
                            Chip(text: "Stay on it", on: model.formEnd == .stay) { model.formEnd = .stay }
                            Chip(text: "Again from the first", on: model.formEnd == .again) { model.formEnd = .again }
                            Spacer()
                            word("Play it on Perform →", id: "form.toPerform") { app.page = .perform }
                        }
                        .padding(.top, 18)
                        HStack(alignment: .firstTextBaseline, spacing: 14) {
                            word("Full score", id: "form.score", quiet: seq.state.playing) {
                                switch model.fullScore(seq) {
                                case .success(let u): scoreNote = ""; shared = [u]
                                case .failure(let e): scoreNote = e.message
                                }
                            }
                            .disabled(seq.state.playing)
                            Text(seq.state.playing ? "Stop to write it" : (scoreNote.isEmpty ? "every part through every section, as MusicXML" : scoreNote))
                                .font(Typeface.text(13)).foregroundStyle(c.quiet)
                                .accessibilityIdentifier("form.score.note")
                            Spacer()
                        }
                        .padding(.top, 6)
                    }
                }
            }
            .padding(.horizontal, 48).padding(.top, 22).padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .sheet(isPresented: Binding(get: { !shared.isEmpty }, set: { if !$0 { shared = [] } })) {
            ShareSheet(items: shared).ignoresSafeArea()
        }
        .fullScreenCover(isPresented: Binding(get: { model.territoryOpen != nil }, set: { if !$0 && model.territoryOpen != nil { model.territoryBack(seq) } })) {
            TerritoryView().environmentObject(seq).environmentObject(model)
        }
        .ask(Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } }), palette: c) {
            Ask(title: "Rename the section", field: $newName,
                choices: [.init(label: "Rename") { if let i = renaming { model.renameSection(i, newName) } }])
        }
    }

    private var adding: some View {
        HStack(spacing: 6) {
            Text("Add a section from").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.trailing, 8)
            ForEach(model.arrangements) { p in
                Button { model.addSection(from: p) } label: {
                    Text("+ \(p.name)").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).padding(.horizontal, 8).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Add a section from \(p.name)")
                .accessibilityIdentifier("form.add.\(p.name)")
            }
            Spacer()
        }
    }

    private func row(_ i: Int, _ s: ComposeModel.Section) -> some View {
        let playing = model.sectionPlaying == i
        return VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("\(i + 1)").font(Typeface.number(17)).foregroundStyle(c.quiet)
                Button { newName = s.name; renaming = i } label: {
                    Text(s.name).font(Typeface.title(24)).foregroundStyle(c.ink)
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Section \(i + 1): \(s.name)")
                .accessibilityHint("Rename it")
                .accessibilityIdentifier("form.section.\(i)")
                if playing { Text("playing").font(Typeface.text(13, .medium)).foregroundStyle(c.ink) }
                Text(s.summary).font(Typeface.text(14)).foregroundStyle(c.quiet)
                if let w = model.chordsWords(s.saved.chords) {
                    Text(w).font(Typeface.text(14)).foregroundStyle(c.quiet).accessibilityIdentifier("form.chords.\(i)")
                }
                Text("from \(s.from)").font(Typeface.text(13)).foregroundStyle(c.quiet)
                Spacer()
                word("Earlier", id: "form.earlier.\(i)", quiet: true) { model.moveSection(i, by: -1) }.disabled(i == 0)
                word("Later", id: "form.later.\(i)", quiet: true) { model.moveSection(i, by: 1) }.disabled(i == model.form.count - 1)
                word("Remove", id: "form.remove.\(i)", quiet: true) { model.removeSection(i, seq) }
            }
            HStack(alignment: .center, spacing: 22) {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Length").font(Typeface.text(12)).foregroundStyle(c.quiet)
                    HStack(spacing: 4) {
                        step("minus", "Fewer bars in \(s.name)", s.bars > 1) { model.setSectionBars(i, s.bars - (s.bars > 8 ? 4 : 1)) }
                        Text(s.bars == 0 ? "until moved on" : "\(s.bars) bar\(s.bars == 1 ? "" : "s")").font(Typeface.number(17)).foregroundStyle(c.ink)
                            .frame(minWidth: 70).accessibilityIdentifier("form.bars.\(i)")
                        step("plus", "More bars in \(s.name)", true) { model.setSectionBars(i, s.bars == 0 ? 8 : s.bars + (s.bars >= 8 ? 4 : 1)) }
                        Chip(text: "Until moved on", on: s.bars == 0) { model.setSectionBars(i, s.bars == 0 ? 8 : 0) }
                    }
                }
                VStack(alignment: .leading, spacing: 4) {
                    Text("Into the next").font(Typeface.text(12)).foregroundStyle(c.quiet)
                    HStack(spacing: 4) {
                        if model.after(i) == nil {
                            Text("The end").font(Typeface.text(15)).foregroundStyle(c.quiet).frame(minHeight: 44)
                        } else {
                            ForEach(ComposeModel.transitions, id: \.self) { b in
                                Chip(text: b == 0 ? "Cut" : "Over \(b) bar\(b == 1 ? "" : "s")", on: s.transition == b) { model.setTransition(i, b) }
                                    .accessibilityIdentifier("form.into.\(i).\(b)")
                            }
                        }
                    }
                    if model.after(i) != nil && s.transition > 0 {
                        HStack(spacing: 4) {
                            ForEach(ComposeModel.Way.allCases, id: \.self) { w in
                                if !(w == .crossfade && model.cutOnly(i)) {
                                    Chip(text: w.name, on: (s.way ?? .crossfade) == w) { model.setWay(i, w) }
                                        .accessibilityIdentifier("form.way.\(i).\(w.rawValue)")
                                }
                            }
                        }
                        Text(model.way(i).map { "\($0.name): \($0.meaning)" } ?? "A cut at the bar line (the meter changes; a crossfade needs the same meter)")
                            .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                            .accessibilityIdentifier("form.way.\(i).meaning")
                    }
                }
                Spacer()
            }
            HStack(spacing: 18) {
                if model.source(of: s) != nil {
                    word("Take again from \(s.from)", id: "form.again.\(i)", quiet: true) { model.takeAgain(i) }
                }
                word("Enter its territory", id: "form.territory.\(i)") { model.enterTerritory(i, seq) }
                DepartureGlyph(territory: s.territory)
                word("Hear it in context", id: "form.context.\(i)", quiet: true) { model.hearInContext(i, seq) }
                word("Take what plays now", id: "form.now.\(i)", quiet: true) { model.takeNow(i) }
                Spacer()
            }
        }
        .padding(.vertical, 16)
    }

    private func step(_ icon: String, _ label: String, _ enabled: Bool, _ f: @escaping () -> Void) -> some View {
        Button(action: f) { Image(systemName: icon).frame(width: 40, height: 44).contentShape(Rectangle()) }
            .buttonStyle(.plain).foregroundStyle(c.quiet).disabled(!enabled).accessibilityLabel(label)
    }
    private func word(_ text: String, id: String, quiet: Bool = false, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(text).font(Typeface.text(15, quiet ? .regular : .medium)).foregroundStyle(quiet ? c.quiet : c.ink)
                .frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
    }
}

/// On Perform: the sections in order, the one playing marked, the one asked for in vermilion until it lands.
/// Tap a section to go to it at the next bar line; Next section; From the first.
struct SectionStrip: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline, spacing: 18) {
                Text("Sections").font(Typeface.text(17, .medium)).foregroundStyle(c.ink)
                Text(where_).font(Typeface.text(14)).foregroundStyle(model.sectionGoing != nil ? c.accent : c.quiet)
                    .accessibilityIdentifier("sections.where")
                Spacer()
                Button { model.playForm(seq) } label: {
                    Text("From the first").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("sections.first")
                Button { model.nextSection(seq) } label: {
                    Text("Next section →").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("sections.next")
                .disabled(model.sectionPlaying.map { model.after($0) == nil } ?? false)
            }
            HStack(spacing: 18) {
                ForEach(Array(model.form.enumerated()), id: \.element.id) { i, s in
                    let on = model.sectionPlaying == i, going = model.sectionGoing == i
                    Button { model.goToSection(i, seq) } label: {
                        Text(s.name).font(Typeface.text(16, on ? .semibold : .regular))
                            .foregroundStyle(going ? c.accent : (on ? c.ink : c.quiet))
                            .frame(minHeight: 44)
                            .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : (going ? c.accent : .clear)).frame(height: 1.5).offset(y: -4) }
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("sections.\(i)")
                    .accessibilityAddTraits(on ? .isSelected : [])
                    .accessibilityValue(on ? "playing" : (going ? "next, at the bar line" : ""))
                }
                Spacer()
                Button { app.page = .form } label: {
                    Text("Set on Form").font(Typeface.text(13)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
            }
        }
    }

    private var where_: String {
        if let g = model.sectionGoing, model.form.indices.contains(g) {
            let to = model.form[g].name
            switch model.transit {
            case let w? where w.way == .dissolve:
                return w.queue.isEmpty ? "To \(to): dissolving, at the bar line" : "To \(to): dissolving, \(w.queue.count) still to leave"
            case let w? where w.way == .suspend:
                return w.arrived ? "To \(to): suspended, \(max(1, w.wait)) bar\(w.wait == 1 ? "" : "s")" : "To \(to): suspended from the bar line"
            default: return "To \(to) at the bar line"
            }
        }
        guard let k = model.sectionPlaying, model.form.indices.contains(k) else { return "Not in the form: the arrangement as set" }
        let s = model.form[k]
        let bar = max(1, model.sectionBar + 1)
        let at = s.bars == 0 ? "\(s.name): bar \(bar), until moved on" : "\(s.name): bar \(min(bar, s.bars)) of \(s.bars)"
        if let w = model.transit, w.way == .accumulate, !w.queue.isEmpty { return at + ", accumulating: \(w.queue.count) still to come in" }
        return at
    }
}

/// Whether a player drifts (changes by itself), moves (goes where it was sent) or holds (stays as it is until it
/// is moved): a mark and a word, ink when it changes, quiet when it holds (docs/UNIFIED.md, "Drifting and holding").
struct MotionMark: View {
    let motion: ComposeModel.Motion
    var size: CGFloat = 12
    @Environment(\.palette) private var c

    var body: some View {
        let ink = motion == .holding ? c.quiet : c.ink
        HStack(spacing: 5) {
            glyph.stroke(ink, style: StrokeStyle(lineWidth: 1.4, lineCap: .round, lineJoin: .round))
                .frame(width: size * 1.3, height: size * 0.8)
            Text(motion.rawValue).font(Typeface.text(size, motion == .holding ? .regular : .medium))
        }
        .foregroundStyle(ink)
        .fixedSize()
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(motion.rawValue)
    }

    /// Drifting, a wave that goes on; moving, a line to an arrival; holding, two bars.
    private var glyph: some Shape {
        let m = motion
        return GlyphShape { r in
            var p = Path()
            switch m {
            case .drifting:
                p.move(to: CGPoint(x: r.minX, y: r.midY))
                p.addCurve(to: CGPoint(x: r.midX, y: r.midY), control1: CGPoint(x: r.minX + r.width * 0.15, y: r.minY - r.height * 0.3),
                           control2: CGPoint(x: r.midX - r.width * 0.15, y: r.minY - r.height * 0.3))
                p.addCurve(to: CGPoint(x: r.maxX, y: r.midY), control1: CGPoint(x: r.midX + r.width * 0.15, y: r.maxY + r.height * 0.3),
                           control2: CGPoint(x: r.maxX - r.width * 0.15, y: r.maxY + r.height * 0.3))
            case .moving:
                p.move(to: CGPoint(x: r.minX, y: r.midY)); p.addLine(to: CGPoint(x: r.maxX, y: r.midY))
                p.move(to: CGPoint(x: r.maxX - r.height * 0.45, y: r.minY)); p.addLine(to: CGPoint(x: r.maxX, y: r.midY))
                p.addLine(to: CGPoint(x: r.maxX - r.height * 0.45, y: r.maxY))
            case .holding:
                p.move(to: CGPoint(x: r.midX - r.width * 0.15, y: r.minY)); p.addLine(to: CGPoint(x: r.midX - r.width * 0.15, y: r.maxY))
                p.move(to: CGPoint(x: r.midX + r.width * 0.15, y: r.minY)); p.addLine(to: CGPoint(x: r.midX + r.width * 0.15, y: r.maxY))
            }
            return p
        }
    }
}

struct GlyphShape: Shape {
    let draw: (CGRect) -> Path
    func path(in rect: CGRect) -> Path { draw(rect) }
}

/// On Arrange: the piece's arrangements. Keep what plays as one (a name; the same name replaces it); tap one to
/// play it in place of what plays (at the next bar line); hold one to rename it, replace it with what plays, or
/// remove it. Form makes sections from them; Save… keeps them with the piece.
struct ArrangementsRow: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var keeping = false
    @State private var holding: ComposeModel.Arrangement?
    @State private var name = ""

    var body: some View {
        HStack(alignment: .center, spacing: 16) {
            Text("Arrangements").font(Typeface.text(13)).foregroundStyle(c.quiet)
            if model.arrangements.isEmpty {
                Text("none kept yet").font(Typeface.text(15)).foregroundStyle(c.quiet)
            }
            ForEach(model.arrangements) { a in
                let on = model.arrangement == a.name
                Text(a.name).font(Typeface.text(15, on ? .semibold : .regular)).foregroundStyle(c.ink)
                    .frame(minHeight: 44)
                    .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).offset(y: -8) }
                    .contentShape(Rectangle())
                    .onTapGesture { model.openArrangement(a, seq); app.message = seq.state.playing ? "“\(a.name)” at the next bar line" : "“\(a.name)”" }
                    .onLongPressGesture(minimumDuration: 0.6) { name = a.name; holding = a }
                    .accessibilityElement()
                    .accessibilityLabel(a.name)
                    .accessibilityHint("Plays it in place of what plays. Hold to rename, replace or remove it.")
                    .accessibilityAddTraits(.isButton)
                    .accessibilityAddTraits(on ? .isSelected : [])
                    .accessibilityAction(named: "Rename, replace or remove") { name = a.name; holding = a }
                    .accessibilityIdentifier("arrangement.\(a.name)")
                // the same choices as holding it, in sight: rename, replace or remove, without playing it
                Button { name = a.name; holding = a } label: {
                    Text("⋯").font(Typeface.text(17)).foregroundStyle(c.quiet)
                        .frame(minWidth: 28, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .padding(.leading, -12)
                .accessibilityLabel("Rename, replace or remove \(a.name)")
                .accessibilityIdentifier("arrangement.more.\(a.name)")
            }
            Spacer()
            Button { name = model.nextArrangementName; keeping = true } label: {
                Text("Keep as an arrangement…").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("arrangement.keep")
        }
        .ask($keeping, palette: c) {
            Ask(title: "Keep as an arrangement",
                message: "What plays now: the players, their lines and settings, the key and its motion, the tempo and the meter. Form makes sections from the piece’s arrangements. An arrangement of the same name is replaced.",
                field: $name,
                choices: [.init(label: "Keep") {
                    let n = name.trimmingCharacters(in: .whitespaces)
                    guard !n.isEmpty else { app.message = "Nothing kept: an arrangement needs a name"; return }
                    let replaced = model.keepArrangement(n)
                    app.message = replaced ? "“\(n)” replaced with what plays" : "Kept “\(n)”"
                }])
        }
        .ask(Binding(get: { holding != nil }, set: { if !$0 { holding = nil } }), palette: c) {
            Ask(title: holding?.name ?? "", message: "\(holding?.players ?? 0) player\(holding?.players == 1 ? "" : "s")\(holding.flatMap { model.chordsWords($0.saved.chords) }.map { ", \($0)" } ?? ""). Rename it, replace it with what plays now, or remove it from the piece (its sections on Form stay as they are).",
                field: $name,
                choices: [.init(label: "Rename") {
                              guard let a = holding else { return }
                              let n = name.trimmingCharacters(in: .whitespaces)
                              if !model.renameArrangement(a.id, n) {
                                  app.message = n.isEmpty ? "Not renamed: an arrangement needs a name" : "Not renamed: there is already one called “\(n)”"
                              }
                          },
                          .init(label: "Replace with what plays") { if let a = holding { _ = model.keepArrangement(a.name); app.message = "“\(a.name)” replaced with what plays" } },
                          .init(label: "Remove", destructive: true) { if let a = holding { model.removeArrangement(a.id) } }])
        }
    }
}

/// Whom a player listens to, and how (docs/ENSEMBLE.md, "Relationships"): one row for each other player. One way
/// only: choosing here turns round a relation the other way.
struct ListensTo: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Rectangle().fill(c.rule).frame(height: 1).padding(.bottom, 6)
            HStack(alignment: .firstTextBaseline) {
                Text("Listens to").font(Typeface.text(18, .semibold)).foregroundStyle(c.ink)
                    .accessibilityHint("While the other plays, this one makes room (plays less, or softer) or swells. One way: the other does not answer.")
            }
            ForEach(model.players.filter { $0.id != id }) { o in row(o) }
        }
    }

    private func row(_ o: Player) -> some View {
        let r = model.relation(id, o.id)
        let back = model.relation(o.id, id)
        return HStack(spacing: 6) {
            Text(o.name).font(Typeface.text(15)).foregroundStyle(c.ink).frame(width: 150, alignment: .leading).lineLimit(1)
            Chip(text: "Not", on: r == nil) { model.setRelation(id, o.id, nil, much: false, seq) }
                .accessibilityIdentifier("relation.\(id).\(o.id).none")
            ForEach(Relation.Kind.allCases, id: \.self) { k in
                Chip(text: k.name, on: r?.kind == k) { model.setRelation(id, o.id, k, much: r?.much ?? false, seq) }
                    .accessibilityIdentifier("relation.\(id).\(o.id).\(k.rawValue)")
            }
            if let r {
                Rectangle().fill(c.rule).frame(width: 1, height: 22).padding(.horizontal, 8)
                Chip(text: "A little", on: !r.much) { model.setRelation(id, o.id, r.kind, much: false, seq) }
                    .accessibilityIdentifier("relation.\(id).\(o.id).little")
                Chip(text: "Much", on: r.much) { model.setRelation(id, o.id, r.kind, much: true, seq) }
                    .accessibilityIdentifier("relation.\(id).\(o.id).much")
            } else if let back {
                Text("\(o.name) \(back.kind.phrase("this one"))")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).padding(.leading, 8)
            }
            Spacer(minLength: 0)
        }
    }
}

/// On Line, under the line: what the ensemble does with it over 64 bars, bar by bar.
struct WearView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("Over 64 bars").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Text("the line through its players, as the engine plays it from the start").font(Typeface.text(12)).foregroundStyle(c.quiet)
                Spacer()
                Button { model.tryWear(seq) } label: {
                    Text(model.wearing ? "Playing it through…" : (model.wear == nil ? "Play it through" : "Again"))
                        .font(Typeface.text(16, .medium)).foregroundStyle(model.wearing ? c.quiet : c.ink)
                        .frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .disabled(model.wearing)
                .accessibilityIdentifier("line.wear")
            }
            if let w = model.wear {
                strip(w)
                legend
                Text(w.summary).font(Typeface.text(16)).foregroundStyle(c.ink).accessibilityIdentifier("line.wear.summary")
                Text(Wear.describe(w.runs)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .fixedSize(horizontal: false, vertical: true).accessibilityIdentifier("line.wear.runs")
                ForEach(w.parts) { p in
                    HStack(alignment: .firstTextBaseline, spacing: 10) {
                        Text(p.name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(width: 150, alignment: .leading)
                        Text(p.words).font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
                    }
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("line.wear.part.\(p.id)")
                }
                if !w.range.isEmpty { Text(w.range).font(Typeface.text(14)).foregroundStyle(c.quiet) }
            }
        }
    }

    /// One mark per kind, in ink of different heights and weights (no colour carries a value).
    private func mark(_ k: Wear.Kind) -> some View {
        Group {
            switch k {
            case .new: Rectangle().fill(c.ink).frame(height: 18)
            case .transformation: Rectangle().fill(c.ink).frame(height: 11)
            case .recurrence: Rectangle().strokeBorder(c.ink, lineWidth: 1.2).frame(height: 11)
            case .repetition: Rectangle().fill(c.quiet).frame(height: 4)
            case .silence: Rectangle().fill(Color.clear).frame(height: 1)
            }
        }
    }
    private var legend: some View {
        HStack(spacing: 16) {
            ForEach(Wear.Kind.allCases, id: \.self) { k in
                HStack(spacing: 5) {
                    mark(k).frame(width: 7, height: 18, alignment: .bottom)
                    Text(k == .recurrence ? "returns" : k.word).font(Typeface.text(12)).foregroundStyle(c.quiet)
                }
            }
        }
    }
    private func strip(_ w: Wear) -> some View {
        HStack(alignment: .bottom, spacing: 2) {
            ForEach(0..<w.each.count, id: \.self) { b in mark(w.each[b].kind).frame(maxWidth: .infinity) }
        }
        .frame(height: 20, alignment: .bottom)
        .accessibilityElement()
        .accessibilityLabel("The \(w.bars) bars, each new, transformed, returning, repeating or silent")
        .accessibilityValue(w.summary)
        .accessibilityIdentifier("line.wear.strip")
    }
}
