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
    @State private var showScore = false            // the score on Form, in place of the sections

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
                    if !model.form.isEmpty {
                        HStack(spacing: 6) {
                            Chip(text: "Sections", on: !showScore) { showScore = false }
                                .accessibilityIdentifier("form.view.sections")
                            Chip(text: "Score", on: showScore) { showScore = true; model.refreshScore(seq) }
                                .accessibilityIdentifier("form.view.score")
                            Spacer()
                        }
                        .padding(.top, 10)
                    }
                    if showScore && !model.form.isEmpty {
                        scoreView.padding(.top, 10)
                    } else {
                        ForEach(Array(model.form.enumerated()), id: \.element.id) { i, s in
                            row(i, s)
                            Rectangle().fill(c.rule).frame(height: 1)
                        }
                        adding.padding(.top, 22)
                    }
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

    /// The score on Form (docs/FORM.md, "The score on Form"): brought up to date whenever the form is stopped.
    private var scoreView: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(seq.state.playing && !model.scoreCurrent ? "Stop to bring it up to date"
                 : (!model.scoreNote.isEmpty ? model.scoreNote : "Tap a bar to play the form from its section"))
                .font(Typeface.text(13)).foregroundStyle(c.quiet)
                .accessibilityIdentifier("form.score.state")
            if let s = model.score {
                FormScore(score: s, playing: seq.state.playing ? model.sectionPlaying : nil) { model.playForm(from: $0, seq) }
                    .opacity(model.scoreCurrent ? 1 : 0.45)
            }
        }
        .onAppear { model.refreshScore(seq) }
        .onChange(of: model.form) { _, _ in model.refreshScore(seq) }
        .onChange(of: seq.state.playing) { _, p in if !p { model.refreshScore(seq) } }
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
                    if model.after(i) != nil {
                        WayMark(bars: s.transition, way: s.transition > 0 ? model.way(i) : nil)
                            .frame(width: 220, height: 36).padding(.vertical, 4)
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
                word("Enter its territory", id: "form.territory.\(i)") { if let m = model.enterTerritory(i, seq) { app.message = m } }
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

// MARK: - The score on Form

/// Where everything of the score on Form sits: systems of whole measures across the width, each with every part's
/// staves, and in each measure one column a moment, shared by every staff, so what sounds together lines up.
struct ScoreLayout {
    static let sp: CGFloat = 6                                   // a staff space
    static let nameWidth: CGFloat = 92
    struct System {
        var measures: Range<Int>
        var x: [Int: CGFloat] = [:]                              // a moment (tick) → its column
        var measureX: [CGFloat] = []                             // each measure's left edge, and the last one's right
        var contentLeft: CGFloat = 0                             // after the clefs and signatures
        var height: CGFloat = 0
        var staffTops: [[CGFloat]] = []                          // part → staff → its top line

        func measure(at x: CGFloat) -> Int? {
            for (k, m) in measures.enumerated() where k + 1 < measureX.count && x < measureX[k + 1] { return m }
            return measures.isEmpty ? nil : measures.upperBound - 1
        }
    }

    /// The systems for this width.
    static func systems(_ s: FullScore, width: CGFloat) -> [System] {
        guard !s.measures.isEmpty, width > nameWidth + 120 else { return [] }
        let sp = Self.sp
        // the staves, top to bottom: room above for the rehearsal mark and tempo, a gap within a grand staff and between parts
        var tops: [[CGFloat]] = []
        var y = sp * 10
        for p in s.parts {
            var t: [CGFloat] = []
            for k in p.staves.indices { t.append(y); y += sp * 4 + (k + 1 < p.staves.count ? sp * 8 : 0) }
            tops.append(t)
            y += sp * 10
        }
        let height = y - sp * 3
        // each measure's moments: where any staff begins something
        var onsets = [[Int]](repeating: [], count: s.measures.count)
        var accidentals = Set<Int>(), dotted = Set<Int>()
        for p in s.parts {
            for st in p.staves {
                for e in st.events where e.measure < s.measures.count {
                    onsets[e.measure].append(e.at)
                    if e.notes.contains(where: { $0.accidental != nil }) { accidentals.insert(e.at) }
                    if e.dots > 0 { dotted.insert(e.at) }
                }
            }
        }
        for m in s.measures.indices {
            onsets[m].append(s.measures[m].start)
            onsets[m] = Array(Set(onsets[m])).sorted()
        }
        func columns(_ m: Int) -> [CGFloat] {
            let ms = s.measures[m], os = onsets[m]
            return os.indices.map { i in
                let next = i + 1 < os.count ? os[i + 1] : ms.start + ms.length
                let q = Double(next - os[i]) / Double(Phrase.tpq)
                return sp * (1.7 + 2.4 * CGFloat(q.squareRoot())) + (accidentals.contains(os[i]) ? sp * 1.3 : 0) + (dotted.contains(os[i]) ? sp * 0.6 : 0)
            }
        }
        func keyWidth(_ fifths: Int) -> CGFloat { CGFloat(abs(fifths)) * sp * 1.1 + (fifths == 0 ? 0 : sp * 0.6) }
        func header(_ m: Int) -> CGFloat {                       // clef, key, and the time if it is new here
            nameWidth + sp * 4 + keyWidth(s.measures[m].fifths) + (s.measures[m].timeNew ? sp * 3 : 0)
        }
        func inner(_ m: Int, first: Bool) -> CGFloat {           // a change of time or key within the system
            let ms = s.measures[m]
            guard !first else { return 0 }
            let keyRoom = ms.keyNew ? keyWidth(ms.fifths == 0 ? (m > 0 ? s.measures[m - 1].fifths : 0) : ms.fifths) + sp : 0
            return (ms.timeNew ? sp * 3 : 0) + keyRoom
        }
        let natural = s.measures.indices.map { m in sp * 1.4 + columns(m).reduce(0, +) + sp * 0.6 }
        var out: [System] = []
        var m = 0
        while m < s.measures.count {
            let avail = width - header(m) - sp
            var used: CGFloat = 0, end = m
            while end < s.measures.count {
                let w = natural[end] + inner(end, first: end == m)
                if end > m && used + w > avail { break }
                used += w; end += 1
            }
            var sys = System(measures: m..<end)
            sys.height = height
            sys.staffTops = tops
            sys.contentLeft = header(m)
            var scale = max(0.5, avail / max(1, used))
            if end == s.measures.count && scale > 1.4 { scale = 1 }   // the last system, not stretched far
            var x = sys.contentLeft
            for k in m..<end {
                sys.measureX.append(x)
                x += inner(k, first: k == m)
                let cs = columns(k)
                x += sp * 1.4 * scale
                for (i, o) in onsets[k].enumerated() { sys.x[o] = x; x += cs[i] * scale }
                x += sp * 0.6 * scale
            }
            sys.measureX.append(x)
            out.append(sys)
            m = end
        }
        return out
    }
}

/// The score on Form (docs/FORM.md, "The score on Form"): every part through every section, as the engine plays each
/// from its start, drawn system by system. Read only; a bar tapped plays the form from the start of its section.
struct FormScore: View {
    let score: FullScore
    var playing: Int?
    var play: (Int) -> Void
    @State private var width: CGFloat = 0

    var body: some View {
        let systems = width > 0 ? ScoreLayout.systems(score, width: width) : []
        VStack(alignment: .leading, spacing: 0) {
            ForEach(systems.indices, id: \.self) { i in
                let sys = systems[i]
                ScoreSystemView(score: score, system: sys, playing: playing, last: i == systems.count - 1)
                    .frame(height: sys.height)
                    .contentShape(Rectangle())
                    .gesture(SpatialTapGesture().onEnded { t in
                        if let m = sys.measure(at: t.location.x) { play(score.measures[m].section) }
                    })
                    .accessibilityElement()
                    .accessibilityLabel(describe(sys))
                    .accessibilityHint("Plays the form from the start of the first section in these bars")
                    .accessibilityAddTraits(.isButton)
                    .accessibilityAction { play(score.measures[sys.measures.lowerBound].section) }
                    .accessibilityIdentifier("score.system.\(i)")
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(GeometryReader { g in
            Color.clear.onAppear { width = g.size.width }.onChange(of: g.size.width) { _, w in width = w }
        })
    }

    private func describe(_ sys: ScoreLayout.System) -> String {
        let a = sys.measures.lowerBound, b = sys.measures.upperBound - 1
        let names = Array(Set(sys.measures.map { score.measures[$0].section })).sorted().map { score.sections[$0].name }
        return "Bars \(a + 1) to \(b + 1), \(names.joined(separator: ", ")): \(score.parts.map(\.name).joined(separator: ", "))"
    }
}

/// One system of the score: clefs, signatures, every staff's notes, bar lines, rehearsal marks and tempo.
struct ScoreSystemView: View {
    let score: FullScore
    let system: ScoreLayout.System
    var playing: Int?
    var last = false
    @Environment(\.palette) private var c

    var body: some View {
        Canvas { ctx, size in
            guard Bravura.shared.available else { return }
            draw(&ctx, size)
        }
    }

    private struct Heads { var stemX: CGFloat; var tipSide: CGFloat; var base: CGFloat; var at: [Int: (x: CGFloat, y: CGFloat)] }

    private func draw(_ ctx: inout GraphicsContext, _ size: CGSize) {
        let sp = ScoreLayout.sp, s = score, sys = system
        let ink = GraphicsContext.Shading.color(c.ink), quiet = GraphicsContext.Shading.color(c.quiet)
        let lineW = max(0.7, sp * 0.12), stemW = max(0.9, sp * 0.13)
        let head = Bravura.shared.glyph(G.black).1 * sp
        func glyph(_ code: UInt16, _ x: CGFloat, _ y: CGFloat) {
            let (p, _) = Bravura.shared.glyph(code)
            ctx.fill(Path(p).applying(CGAffineTransform(a: sp, b: 0, c: 0, d: sp, tx: x, ty: y)), with: ink)
        }
        func width(_ code: UInt16) -> CGFloat { Bravura.shared.glyph(code).1 * sp }
        func line(_ a: CGPoint, _ b: CGPoint, _ w: CGFloat, _ shade: GraphicsContext.Shading? = nil) {
            var p = Path(); p.move(to: a); p.addLine(to: b)
            ctx.stroke(p, with: shade ?? ink, lineWidth: w)
        }
        let first = sys.measures.lowerBound
        let right = sys.measureX.last ?? size.width
        let left = ScoreLayout.nameWidth
        let allTop = sys.staffTops.first?.first ?? 0, allBottom = (sys.staffTops.last?.last ?? 0) + 4 * sp

        // the system's left edge, and the bar number
        line(CGPoint(x: left, y: allTop), CGPoint(x: left, y: allBottom), max(1, sp * 0.18))
        ctx.draw(Text("\(first + 1)").font(Typeface.number(10)).foregroundStyle(c.quiet), at: CGPoint(x: left, y: allTop - sp * 1.2), anchor: .bottomLeading)

        let sharps = [8, 5, 9, 6, 3, 7, 4], flats = [4, 7, 3, 6, 2, 5, 1]
        func key(_ fifths: Int, _ x0: CGFloat, _ top: CGFloat, bass: Bool, natural: Bool = false) -> CGFloat {
            var x = x0
            for i in 0..<min(7, abs(fifths)) {
                let p = (fifths > 0 ? sharps : flats)[i] - (bass ? 2 : 0)
                let g = natural ? G.natural : (fifths > 0 ? G.sharp : G.flat)
                glyph(g, x, top + CGFloat(8 - p) * sp / 2)
                x += width(g) + sp * 0.15
            }
            return x
        }
        func time(_ m: FullScore.Measure, _ x0: CGFloat, _ top: CGFloat) {
            for (n, pos) in [(m.num, 6), (m.den, 2)] {
                var x = x0
                for d in String(n).compactMap({ $0.wholeNumberValue }) { glyph(G.digit(d), x, top + CGFloat(8 - pos) * sp / 2); x += width(G.digit(d)) }
            }
        }
        func tie(_ x0: CGFloat, _ x1: CGFloat, _ yy: CGFloat, above: Bool) {
            guard x1 > x0 else { return }
            let ya = yy + (above ? -sp * 0.6 : sp * 0.6)
            let bend = (above ? -1 : 1) * min(sp * 0.9, max(sp * 0.5, (x1 - x0) * 0.1))
            var p = Path()
            let mid = (x0 + x1) / 2
            p.move(to: CGPoint(x: x0, y: ya))
            p.addQuadCurve(to: CGPoint(x: x1, y: ya), control: CGPoint(x: mid, y: ya + bend))
            p.addQuadCurve(to: CGPoint(x: x0, y: ya), control: CGPoint(x: mid, y: ya + bend * 0.7))
            ctx.fill(p, with: ink)
        }

        for (pi, part) in s.parts.enumerated() where pi < sys.staffTops.count {
            let tops = sys.staffTops[pi]
            guard let pTop = tops.first, let lastTop = tops.last else { continue }
            let pBottom = lastTop + 4 * sp
            // the name, beside its staves
            let name = part.name.count > 15 ? String(part.name.prefix(14)) + "…" : part.name
            ctx.draw(Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet), at: CGPoint(x: 0, y: (pTop + pBottom) / 2), anchor: .leading)
            // bar lines through the part's staves; a final bar line at the end of the piece
            for (k, x) in sys.measureX.enumerated() where k > 0 {
                let end = last && k == sys.measureX.count - 1
                line(CGPoint(x: x, y: pTop), CGPoint(x: x, y: pBottom), end ? sp * 0.5 : max(0.9, sp * 0.15))
                if end { line(CGPoint(x: x - sp * 0.8, y: pTop), CGPoint(x: x - sp * 0.8, y: pBottom), max(0.9, sp * 0.15)) }
            }
            for (si, st) in part.staves.enumerated() where si < tops.count {
                drawStaff(st, top: tops[si])
            }
        }

        func drawStaff(_ st: (bass: Bool, events: [FullScore.Event]), top: CGFloat) {
            func y(_ pos: Int) -> CGFloat { top + CGFloat(8 - pos) * sp / 2 }
            func posOf(_ n: FullScore.Note) -> Int { n.step - (st.bass ? -10 : 2) }
            for i in 0..<5 { line(CGPoint(x: left, y: top + CGFloat(i) * sp), CGPoint(x: right, y: top + CGFloat(i) * sp), lineW, quiet) }
            // clef, key and time at the start
            var x = left + sp * 0.6
            glyph(st.bass ? G.fClef : G.gClef, x, y(st.bass ? 6 : 2))
            x += width(st.bass ? G.fClef : G.gClef) + sp * 0.6
            x = key(s.measures[first].fifths, x, top, bass: st.bass) + sp * 0.6
            if s.measures[first].timeNew { time(s.measures[first], x, top) }
            // a change of key or time within the system
            for m in sys.measures where m != first {
                let ms = s.measures[m]
                var xx = sys.measureX[m - first] + sp * 0.5
                if ms.keyNew {
                    xx = ms.fifths == 0 ? key(s.measures[m - 1].fifths, xx, top, bass: st.bass, natural: true) : key(ms.fifths, xx, top, bass: st.bass)
                    xx += sp * 0.6
                }
                if ms.timeNew { time(ms, xx, top) }
            }

            let evs = st.events
            let shown = evs.indices.filter { sys.measures.contains(evs[$0].measure) }
            guard let lo = shown.first, let hi = shown.last else { return }
            // stem directions: a beam's notes share one
            func stemUp(_ ps: [Int]) -> Bool { (ps.max { abs($0 - 4) < abs($1 - 4) } ?? 4) < 4 }
            var up = [Int: Bool]()
            var k = lo
            while k <= hi {
                if let b = evs[k].beam {
                    var j = k
                    while j + 1 <= hi, evs[j + 1].beam == b { j += 1 }
                    let u = stemUp((k...j).flatMap { evs[$0].notes.map(posOf) })
                    for i in k...j { up[i] = u }
                    k = j + 1
                } else { up[k] = stemUp(evs[k].notes.map(posOf)); k += 1 }
            }
            // heads, accidentals, ledger lines, dots, staccato; rests
            var heads = [Int: Heads]()
            for i in lo...hi {
                let ev = evs[i]
                let mx = ev.measure - first
                let x0 = sys.x[ev.at] ?? sys.measureX[mx]
                if ev.wholeRest || (ev.rest && ev.dur == s.measures[ev.measure].length) {
                    let a = sys.measureX[mx], b = sys.measureX[mx + 1]
                    glyph(G.rest(.whole), (a + b) / 2 - width(G.rest(.whole)) / 2, y(6))
                    continue
                }
                if ev.rest {
                    glyph(G.rest(ev.value), x0, y(4))
                    for d in 0..<ev.dots { glyph(G.dot, x0 + width(G.rest(ev.value)) + sp * (0.3 + 0.5 * CGFloat(d)), y(5)) }
                    continue
                }
                guard !ev.notes.isEmpty else { continue }
                let u = up[i] ?? true
                let hx = x0 + (ev.notes.contains { $0.accidental != nil } ? sp * 1.3 : 0)
                let code = ev.value == .whole ? G.whole : ev.value == .half ? G.half : G.black
                let ps = ev.notes.map(posOf)
                // a second in a chord: one of its two heads on the other side of the stem
                var dx = [CGFloat](repeating: 0, count: ps.count)
                if u {
                    for j in ps.indices.dropFirst() where ps[j] - ps[j - 1] == 1 && dx[j - 1] == 0 { dx[j] = head }
                } else {
                    for j in ps.indices.reversed().dropFirst() where ps[j + 1] - ps[j] == 1 && dx[j + 1] == 0 { dx[j] = -head }
                }
                var at = [Int: (x: CGFloat, y: CGFloat)]()
                var accidentals = 0
                for j in ps.indices.reversed() {                        // top down, so the accidentals step left
                    let p = ps[j], n = ev.notes[j], nx = hx + dx[j]
                    if let a = n.accidental {
                        glyph(G.accidental(a), hx - sp * 1.2 - CGFloat(accidentals % 2) * sp * 1.1, y(p))
                        accidentals += 1
                    }
                    var lp = -2
                    while lp >= p { line(CGPoint(x: nx - sp * 0.4, y: y(lp)), CGPoint(x: nx + head + sp * 0.4, y: y(lp)), lineW * 1.2); lp -= 2 }
                    lp = 10
                    while lp <= p { line(CGPoint(x: nx - sp * 0.4, y: y(lp)), CGPoint(x: nx + head + sp * 0.4, y: y(lp)), lineW * 1.2); lp += 2 }
                    glyph(code, nx, y(p))
                    for d in 0..<ev.dots { glyph(G.dot, hx + head + max(0, dx.max() ?? 0) + sp * (0.35 + 0.5 * CGFloat(d)), y(p % 2 == 0 ? p + 1 : p)) }
                    at[n.midi] = (nx, y(p))
                }
                let low = y(ps.first!), high = y(ps.last!)
                if ev.notes.contains(where: \.staccato) {                 // the dot on the side away from the stem
                    let dy = u ? low + sp * 1.2 : high - sp * 1.2
                    ctx.fill(Path(ellipseIn: CGRect(x: hx + head / 2 - sp * 0.2, y: dy - sp * 0.2, width: sp * 0.4, height: sp * 0.4)), with: ink)
                }
                heads[i] = Heads(stemX: u ? hx + head - stemW / 2 : hx + stemW / 2, tipSide: u ? high : low, base: u ? low : high, at: at)
            }
            // stems, flags and beams
            var i = lo
            while i <= hi {
                let ev = evs[i]
                guard let h = heads[i], ev.value != .whole else { i += 1; continue }
                let u = up[i] ?? true
                if let b = ev.beam {
                    var j = i
                    while j + 1 <= hi, evs[j + 1].beam == b { j += 1 }
                    let idx = (i...j).filter { heads[$0] != nil }
                    if idx.count > 1 {
                        let xs = idx.map { heads[$0]!.stemX }, tips = idx.map { heads[$0]!.tipSide }
                        var slope = xs.last! != xs.first! ? (tips.last! - tips.first!) / (xs.last! - xs.first!) : 0
                        slope = max(-0.1, min(0.1, slope))
                        var y0 = u ? tips.first! - sp * 3.5 : tips.first! + sp * 3.5
                        for n in idx.indices {                              // every stem at least 2½ spaces
                            let by = y0 + slope * (xs[n] - xs[0])
                            if u, tips[n] - by < sp * 2.5 { y0 -= sp * 2.5 - (tips[n] - by) }
                            if !u, by - tips[n] < sp * 2.5 { y0 += sp * 2.5 - (by - tips[n]) }
                        }
                        func beamY(_ xx: CGFloat, _ level: Int) -> CGFloat { y0 + slope * (xx - xs[0]) + (u ? 1 : -1) * CGFloat(level) * sp * 0.75 }
                        for n in idx.indices { line(CGPoint(x: xs[n], y: heads[idx[n]]!.base), CGPoint(x: xs[n], y: beamY(xs[n], 0)), stemW) }
                        func beam(_ xa: CGFloat, _ xb: CGFloat, _ level: Int) {
                            var p = Path()
                            let a = beamY(xa, level), b = beamY(xb, level), t = u ? sp * 0.5 : -sp * 0.5
                            p.move(to: CGPoint(x: xa, y: a)); p.addLine(to: CGPoint(x: xb, y: b))
                            p.addLine(to: CGPoint(x: xb, y: b + t)); p.addLine(to: CGPoint(x: xa, y: a + t)); p.closeSubpath()
                            ctx.fill(p, with: ink)
                        }
                        beam(xs.first!, xs.last!, 0)
                        let levels = idx.map { evs[$0].beams }
                        for level in 1..<max(1, levels.max() ?? 1) {
                            var n = 0
                            while n < idx.count {
                                guard levels[n] > level else { n += 1; continue }
                                var l = n
                                while l + 1 < idx.count, levels[l + 1] > level { l += 1 }
                                if l > n { beam(xs[n], xs[l], level) }
                                else if n + 1 < idx.count { beam(xs[n], xs[n] + sp, level) }
                                else { beam(xs[n] - sp, xs[n], level) }
                                n = l + 1
                            }
                        }
                        i = j + 1
                        continue
                    }
                }
                let tip = u ? h.tipSide - sp * 3.5 : h.tipSide + sp * 3.5
                line(CGPoint(x: h.stemX, y: h.base), CGPoint(x: h.stemX, y: tip), stemW)
                if ev.beams > 0 { glyph(G.flag(min(ev.beams, 4), up: u), h.stemX - stemW / 2, tip) }
                i += 1
            }
            // ties: to the same pitch in the next event, or on to the system's end; and in from its start
            for i in lo...hi {
                guard let h = heads[i] else { continue }
                let ns = evs[i].notes
                for (j, n) in ns.enumerated() {
                    guard let a = h.at[n.midi] else { continue }
                    let above = ns.count > 1 ? j >= ns.count / 2 : posOf(n) >= 4   // a chord's ties: the upper half over, the lower under
                    if n.tieStart {
                        if i < hi, let b = heads[i + 1]?.at[n.midi] { tie(a.x + head * 0.8, b.x + head * 0.2, a.y, above: above) }
                        else if i == hi { tie(a.x + head * 0.8, right - sp * 0.3, a.y, above: above) }
                    }
                    if n.tieEnd && i == lo && i > 0 { tie(sys.contentLeft - sp * 0.5, a.x + head * 0.2, a.y, above: above) }
                }
            }
        }

        // rehearsal marks and tempo, above the top staff; the section playing marked in ink
        for m in sys.measures where s.measures[m].first {
            let ms = s.measures[m]
            guard s.sections.indices.contains(ms.section) else { continue }
            let x = sys.measureX[m - first] + (m == first ? 0 : sp * 0.4)
            let on = playing == ms.section
            let text = ctx.resolve(Text(s.sections[ms.section].name).font(Typeface.text(13, .semibold)).foregroundStyle(on ? c.ground : c.ink))
            let w = text.measure(in: CGSize(width: 300, height: 40)).width
            let box = CGRect(x: x, y: allTop - sp * 8.2, width: w + sp * 1.6, height: sp * 3.4)
            if on { ctx.fill(Path(box), with: ink) } else { ctx.stroke(Path(box), with: ink, lineWidth: 1) }
            ctx.draw(text, at: CGPoint(x: box.midX, y: box.midY), anchor: .center)
            let bpm = Int(s.sections[ms.section].bpm.rounded())
            let before = m == 0 ? nil : Int(s.sections[s.measures[m - 1].section].bpm.rounded())
            if before != bpm {
                let tx = box.maxX + sp * 1.2
                glyph(0xE1D5, tx, box.maxY - sp * 0.6)                       // a quarter, as a metronome mark has it
                ctx.draw(Text("= \(bpm)").font(Typeface.text(13)).foregroundStyle(c.ink), at: CGPoint(x: tx + sp * 1.6, y: box.maxY - sp * 0.4), anchor: .bottomLeading)
            }
        }
    }
}

/// How one section goes into the next, drawn: three players of this one above, three of the next interleaved,
/// over time. A cut is a bar line; over bars, a span as wide as the bars, where this one thins and the next grows
/// (crossfade), the next comes in a player at a time (accumulate), this one leaves a player at a time (dissolve),
/// or all rests over a held fifth (suspend).
struct WayMark: View {
    let bars: Int
    let way: ComposeModel.Way?
    @Environment(\.palette) private var c

    var body: some View {
        Canvas { g, size in
            let w = size.width, mid = w * 0.42
            let span = bars == 0 ? 0 : w * (0.2 + 0.1 * log2(CGFloat(min(max(bars, 1), 8))))
            let z0 = mid - span / 2, z1 = mid + span / 2
            let a: [CGFloat] = [4, 10, 16], b: [CGFloat] = [21, 27, 33]
            func line(_ x0: CGFloat, _ x1: CGFloat, _ y: CGFloat, _ col: Color, _ lw: CGFloat = 1.4) {
                guard x1 > x0 else { return }
                var p = Path(); p.move(to: CGPoint(x: x0, y: y)); p.addLine(to: CGPoint(x: x1, y: y))
                g.stroke(p, with: .color(col), lineWidth: lw)
            }
            func taper(_ x0: CGFloat, _ x1: CGFloat, _ y: CGFloat, _ col: Color, growing: Bool) {
                let n = 10
                for k in 0..<n {
                    let f = (CGFloat(k) + 0.5) / CGFloat(n), lw = 1.4 * (growing ? f : 1 - f) + 0.2
                    line(x0 + (x1 - x0) * CGFloat(k) / CGFloat(n), x0 + (x1 - x0) * CGFloat(k + 1) / CGFloat(n), y, col, lw)
                }
            }
            switch way {
            case nil:
                for y in a { line(0, mid, y, c.ink) }
                for y in b { line(mid, w, y, c.quiet) }
                var bar = Path(); bar.move(to: CGPoint(x: mid, y: 1)); bar.addLine(to: CGPoint(x: mid, y: 34))
                g.stroke(bar, with: .color(c.ink), lineWidth: 1)
            case .crossfade?:
                for y in a { line(0, z0, y, c.ink); taper(z0, z1, y, c.ink, growing: false) }
                for y in b { taper(z0, z1, y, c.quiet, growing: true); line(z1, w, y, c.quiet) }
            case .accumulate?:
                for y in a { line(0, z1, y, c.ink) }
                for (k, y) in b.enumerated() { line(z0 + span * CGFloat(k) / 3, w, y, c.quiet) }
            case .dissolve?:
                for (k, y) in a.enumerated() { line(0, z0 + span * CGFloat(3 - k) / 3, y, c.ink) }
                for y in b { line(z1, w, y, c.quiet) }
            case .suspend?:
                for y in a { line(0, z0, y, c.ink) }
                line(z0, z1, 18.5, c.ink, 1.4)
                for y in b { line(z1, w, y, c.quiet) }
                let (fp, fw) = Bravura.shared.glyph(0xE4C0)
                let em: CGFloat = 16
                g.fill(Path(fp).applying(CGAffineTransform(a: em / 4, b: 0, c: 0, d: em / 4, tx: (z0 + z1) / 2 - fw * em / 8, ty: 12)), with: .color(c.ink))
            }
        }
        .accessibilityHidden(true)
    }
}
