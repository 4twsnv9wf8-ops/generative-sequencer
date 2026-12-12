import SwiftUI
import PDFKit
import GenSeqKit

/// The library: saved pieces, to open again (on Line), rename or delete, and kept passages. Not a stage.
/// (The built-in scenes are not browsed here.)
struct ScenesView: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c

    @State private var newName = ""
    @State private var renamingPiece: ComposeModel.Piece?
    @State private var deletingPiece: ComposeModel.Piece?
    @State private var starting = false
    @State private var newMeter = Meter.common
    @State private var renamingPassage: ComposeModel.Passage?
    @State private var notingPassage: ComposeModel.Passage?

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 0) {
                StageHeading(page: .library)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18).padding(.bottom, 22)
                QuickStart(open: compose.pieces.isEmpty).padding(.bottom, 8)
                ManualRow().padding(.bottom, 40)
                heading("Your pieces", "\(compose.pieces.count) piece\(compose.pieces.count == 1 ? "" : "s")", big: true)
                HStack(alignment: .firstTextBaseline) {
                    Text(compose.pieces.isEmpty ? "Save the piece (Save…, at the top) to find it here."
                         : "Tap a piece to open it on Line, with its arrangements and form. Hold it to rename or delete it.")
                        .font(Typeface.text(15)).foregroundStyle(c.quiet)
                    Spacer()
                    Button { starting = true } label: {
                        Text("New piece").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("library.new")
                }
                .padding(.bottom, 10)
                ForEach(compose.pieces) { p in pieceRow(p) }
                heading("Passages", "\(compose.passages.count) kept", big: false).padding(.top, 48)
                Text(compose.passages.isEmpty
                     ? "Keep this passage, on Perform while it plays, keeps the music from the next bar line with everything it was then: open it here to hear it go on exactly as it went on."
                     : "Tap a passage to open it on Perform; Play goes on from its bar as it was kept. Hold it to rename it, write notes or delete it. (The files are in Files, On My iPad, Numerus, Passages.)")
                    .font(Typeface.text(15)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true).padding(.bottom, 10)
                ForEach(compose.passages) { k in passageRow(k) }
            }
            .padding(.horizontal, 48).padding(.vertical, 28)
        }
        .scrollIndicators(.hidden)
        .ask(Binding(get: { renamingPiece != nil }, set: { if !$0 { renamingPiece = nil } }), palette: c) {
            Ask(title: "Rename", field: $newName,
                choices: [.init(label: "Rename") { if let p = renamingPiece, let m = compose.renamePiece(p, to: newName) { app.message = m }; renamingPiece = nil }],
                cancel: { renamingPiece = nil })
        }
        .ask(Binding(get: { renamingPassage != nil }, set: { if !$0 { renamingPassage = nil } }), palette: c) {
            Ask(title: "Rename", field: $newName,
                choices: [.init(label: "Rename") { if let k = renamingPassage, let m = compose.renamePassage(k, newName) { app.message = m }; renamingPassage = nil }],
                cancel: { renamingPassage = nil })
        }
        .ask(Binding(get: { notingPassage != nil }, set: { if !$0 { notingPassage = nil } }), palette: c) {
            Ask(title: "Notes", message: "What you hear in it (docs/LISTENING.md has the questions).", field: $newName,
                choices: [.init(label: "Keep") { if let k = notingPassage, let m = compose.notePassage(k, newName) { app.message = m }; notingPassage = nil }],
                cancel: { notingPassage = nil })
        }
        .ask($starting, palette: c) {
            Ask(title: "Start a new piece?",
                message: (compose.piece.map { "“\($0)” stays in the Library as it was last saved; what changed since is not kept unless you save it first." }
                          ?? "What plays now is not in the Library: it is not kept unless you save it first.")
                    + " Begin it from a line (the melody alone), from chords (a progression to change, voiced), or from a pulse; in A aeolian at 80, in the meter chosen here.",
                choices: [.init(label: "From a line") { compose.newPiece(app, meter: newMeter) },
                          .init(label: "From chords") { compose.newPiece(app, from: .chords, meter: newMeter) },
                          .init(label: "From a pulse") { compose.newPiece(app, from: .pulse, meter: newMeter) }],
                extra: AnyView(MeterChoice(meter: $newMeter)))
        }
        .ask(Binding(get: { deletingPiece != nil }, set: { if !$0 { deletingPiece = nil } }), palette: c) {
            Ask(title: "Delete “\(deletingPiece?.name ?? "")”?", message: "The piece is removed from this iPad. What plays now stays as it is.",
                choices: [.init(label: "Delete", destructive: true) { if let p = deletingPiece { compose.deletePiece(p) }; deletingPiece = nil }],
                cancel: { deletingPiece = nil })
        }
    }

    private func heading(_ title: String, _ count: String, big: Bool) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(title).font(Typeface.title(big ? 38 : 26)).foregroundStyle(c.ink)
            Spacer()
            Text(count).font(Typeface.text(14)).foregroundStyle(c.quiet)
        }
        .padding(.bottom, 14)
    }

    /// What a piece holds besides what plays: its arrangements and sections, and when it was saved.
    private func holds(_ p: ComposeModel.Piece) -> String {
        let a = p.saved.arrangements?.count ?? 0, s = p.saved.form?.count ?? 0
        let when = p.date.formatted(.dateTime.day().month(.abbreviated).hour().minute())
        return [a > 0 ? "\(a) arrangement\(a == 1 ? "" : "s")" : nil, s > 0 ? "\(s) section\(s == 1 ? "" : "s")" : nil, "saved \(when)"]
            .compactMap { $0 }.joined(separator: "  ·  ")
    }

    /// A saved piece: tap to open it, on Line.
    private func pieceRow(_ p: ComposeModel.Piece) -> some View {
        let current = compose.piece == p.name
        return Button { compose.open(p, app) } label: {
            HStack(spacing: 14) {
                Circle().fill(current ? c.ink : Color.clear).overlay(Circle().strokeBorder(c.ink, lineWidth: 1.2)).frame(width: 9, height: 9)
                VStack(alignment: .leading, spacing: 2) {
                    Text(p.name).font(Typeface.title(22)).foregroundStyle(c.ink).lineLimit(1)
                    Text(holds(p)).font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(1)
                }
                Spacer()
                if current { Text("Open now").font(Typeface.text(13, .medium)).foregroundStyle(c.ink) }
                Text("\(p.players) player\(p.players == 1 ? "" : "s")").font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 90, alignment: .trailing)
                Text(p.key).font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 130, alignment: .trailing)
                Text("\(p.tempo) bpm").font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 70, alignment: .trailing)
            }
            .frame(minHeight: 64)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("piece.\(p.name)")
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
        .contextMenu {
            Button { newName = p.name; renamingPiece = p } label: { Label("Rename…", systemImage: "pencil") }
            Button(role: .destructive) { deletingPiece = p } label: { Label("Delete…", systemImage: "trash") }
        }
    }

    /// A passage kept: tap to open it on Perform, at its bar.
    private func passageRow(_ k: ComposeModel.Passage) -> some View {
        Button { compose.openPassage(k, app) } label: {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(k.name).font(Typeface.title(20)).foregroundStyle(c.ink).lineLimit(1)
                    Text(k.notes.isEmpty ? k.date.formatted(.dateTime.day().month(.abbreviated).hour().minute()) : k.notes)
                        .font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(2)
                }
                Spacer()
                Text("from bar \(k.bar + 1)").font(Typeface.text(14)).foregroundStyle(c.quiet)
                Text("\(Int(k.tempo.rounded())) bpm").font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 70, alignment: .trailing)
                Text("seed \(k.seed)").font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 130, alignment: .trailing)
            }
            .frame(minHeight: 60)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("passage.\(k.name)")
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
        .contextMenu {
            Button { newName = k.name; renamingPassage = k } label: { Label("Rename…", systemImage: "pencil") }
            Button { newName = k.notes; notingPassage = k } label: { Label("Notes…", systemImage: "text.alignleft") }
            Button(role: .destructive) { compose.deletePassage(k) } label: { Label("Delete", systemImage: "trash") }
        }
    }
}

/// On the Library, under the quick start: the whole manual, opened in place.
struct ManualRow: View {
    @Environment(\.palette) private var c
    @State private var open = false

    var body: some View {
        Button { open = true } label: {
            HStack(alignment: .firstTextBaseline) {
                Text("Manual").font(Typeface.title(26)).foregroundStyle(c.ink)
                Text("every stage and control, in \(ManualView.pages) pages").font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.leading, 10)
                Spacer()
                Text("Read").font(Typeface.text(15, .medium)).foregroundStyle(c.ink)
            }
            .frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Manual")
        .accessibilityIdentifier("manual.open")
        .fullScreenCover(isPresented: $open) { ManualView { open = false }.environment(\.palette, c) }
    }
}

/// The manual, bundled with the app (docs/guide/manual.pdf, built by tools/guide/build.py), read in place: the
/// pages scroll, a pinch zooms; Share sends the PDF on (to Files, Books, Mail).
struct ManualView: View {
    let close: () -> Void
    @Environment(\.palette) private var c

    static var url: URL? { Bundle.main.url(forResource: "manual", withExtension: "pdf") }
    static let pages: Int = url.flatMap { PDFDocument(url: $0) }?.pageCount ?? 0     // read once

    var body: some View {
        VStack(spacing: 0) {
            SheetBar(title: "Numerus Manual", trailing: [.init(label: "Done", strong: true, run: close)])
                .overlay(alignment: .leading) {
                    if let u = Self.url {
                        ShareLink(item: u) {
                            Text("Share").font(Typeface.text(16, .medium)).foregroundStyle(c.quiet)
                                .padding(.horizontal, 12).frame(minHeight: 44).contentShape(Rectangle())
                        }
                        .padding(.leading, 12).padding(.bottom, 1)
                        .accessibilityIdentifier("manual.share")
                    }
                }
            if let u = Self.url, let doc = PDFDocument(url: u) {
                PDFPages(document: doc).accessibilityIdentifier("manual.pages")
            } else {
                Text("The manual is missing from this copy of Numerus.").font(Typeface.text(16)).foregroundStyle(c.quiet)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .background(c.ground.ignoresSafeArea())
    }
}

private struct PDFPages: UIViewRepresentable {
    let document: PDFDocument
    func makeUIView(context: Context) -> PDFView {
        let v = PDFView()
        v.document = document
        v.displayMode = .singlePageContinuous
        v.displayDirection = .vertical
        v.autoScales = true
        v.backgroundColor = .clear
        return v
    }
    func updateUIView(_ v: PDFView, context: Context) {}
}

/// On the Library: a short guide to one piece from start to finish, with a change of harmony. Open while the
/// Library has no pieces; a tap opens or closes it.
struct QuickStart: View {
    @Environment(\.palette) private var c
    @State private var shown: Bool

    init(open: Bool) { _shown = State(initialValue: open) }

    private static let steps: [(String, String)] = [
        ("Begin from chords",
         "Library → New piece → From chords. Press Play: four chords sound, voiced by a Chords player."),
        ("Write the chords",
         "Line → Chords. Tap a chord to change it, its length, inversion or bass; + adds one after it. These chords are the piece's: every section plays them, in its own key, unless it has chords of its own (step 5)."),
        ("Add players",
         "Arrange → + Add player: an Ostinato (it follows the chords' roots), a Pulse, a T-voice. The T-voice needs a line: under Its line, tap Derived from Chords."),
        ("Keep it as A",
         "Arrange → Keep as an arrangement… and name it A. An arrangement is who plays, and how: a part to build sections from."),
        ("Change the harmony for B",
         "Perform → the key → choose another (say C Major). Back on Arrange, take a player out or add one, then Keep as an arrangement… as B. The same chords now sound in the new key. Or give B chords of its own: Line → Chords → Own chords here, change them, then Keep."),
        ("Lay out the form",
         "Form → Add a section from: + A, + B, + A. Give each a Length and say how it goes Into the next (a cut, or over a few bars). Score shows the whole piece written out."),
        ("Play it",
         "Perform → From the first. Drag along Direction to move how the players play; Keep this passage keeps a stretch you like."),
        ("Save",
         "Save… at the top. The piece comes back here with its chords, arrangements and form. If it cannot be written, it says Not saved, and nothing saved before is lost."),
    ]

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Button { shown.toggle() } label: {
                HStack(alignment: .firstTextBaseline) {
                    Text("Quick start").font(Typeface.title(26)).foregroundStyle(c.ink)
                    Text("a piece that changes key, in eight steps").font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.leading, 10)
                    Spacer()
                    Text(shown ? "Close" : "Open").font(Typeface.text(15, .medium)).foregroundStyle(c.ink)
                }
                .frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("quickstart")
            if shown {
                VStack(alignment: .leading, spacing: 14) {
                    ForEach(Array(Self.steps.enumerated()), id: \.offset) { i, s in
                        HStack(alignment: .firstTextBaseline, spacing: 14) {
                            Text("\(i + 1)").font(Typeface.number(17)).foregroundStyle(c.quiet).frame(width: 22, alignment: .trailing)
                            VStack(alignment: .leading, spacing: 3) {
                                Text(s.0).font(Typeface.text(16, .semibold)).foregroundStyle(c.ink)
                                Text(s.1).font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
                            }
                        }
                        .accessibilityElement(children: .combine)
                    }
                }
                .padding(.top, 12)
                .accessibilityIdentifier("quickstart.steps")
            }
        }
    }
}

/// The meter a new piece begins in: quarters (2/4 … 9/4) or eighths (5/8 … 12/8). It can be changed on Perform.
struct MeterChoice: View {
    @Binding var meter: Meter
    @Environment(\.palette) private var c
    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("METER").font(Typeface.text(10)).tracking(2.2).foregroundStyle(c.quiet)
            row(Meter.quarters)
            row(Meter.eighths)
        }
    }
    private func row(_ ms: [Meter]) -> some View {
        HStack(spacing: 6) {
            ForEach(ms, id: \.self) { m in
                Chip(text: m.label, on: meter == m, height: 36) { meter = m }
                    .accessibilityLabel("\(m.count) \(m.unit == 8 ? "eighths" : "quarters") in a bar")
                    .accessibilityAddTraits(meter == m ? .isSelected : [])
                    .accessibilityIdentifier("new.meter.\(m.count)-\(m.unit)")
            }
        }
    }
}
