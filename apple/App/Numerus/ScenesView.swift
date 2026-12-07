import SwiftUI
import GenSeqKit

/// The library: saved pieces, to open again (on Line), rename or delete. Not a stage. Scenes saved from the old
/// Performance header are listed only when a scene was asked for at launch (`--scene`, tests and development).
/// (The built-in scenes are not browsed here.)
struct ScenesView: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c

    @State private var renaming: Preset?
    @State private var newName = ""
    @State private var deleting: Preset?
    @State private var renamingPiece: ComposeModel.Piece?
    @State private var deletingPiece: ComposeModel.Piece?
    @State private var starting = false
    @State private var renamingPassage: ComposeModel.Passage?
    @State private var notingPassage: ComposeModel.Passage?

    private var mine: [Preset] { app.presets.filter(\.mine) }

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 0) {
                StageHeading(page: .library)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18).padding(.bottom, 22)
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
                if PerformanceView.launchedScene {
                    heading("Your scenes", "\(mine.count) scene\(mine.count == 1 ? "" : "s")", big: false).padding(.top, 48)
                    if mine.isEmpty {
                        Text("Save a scene from Perform (Save…) to find it here.")
                            .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.vertical, 20)
                    }
                    ForEach(mine) { p in row(p) }
                }
            }
            .padding(.horizontal, 48).padding(.vertical, 28)
        }
        .scrollIndicators(.hidden)
        .ask(Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } }), palette: c) {
            Ask(title: "Rename", field: $newName,
                choices: [.init(label: "Rename") { if let p = renaming { app.rename(p, to: newName) }; renaming = nil }],
                cancel: { renaming = nil })
        }
        .ask(Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } }), palette: c) {
            Ask(title: "Delete “\(deleting?.title ?? "")”?", message: "Your scene is removed from this iPad.",
                choices: [.init(label: "Delete", destructive: true) { if let p = deleting { app.delete(p) }; deleting = nil }],
                cancel: { deleting = nil })
        }
        .ask(Binding(get: { renamingPiece != nil }, set: { if !$0 { renamingPiece = nil } }), palette: c) {
            Ask(title: "Rename", field: $newName,
                choices: [.init(label: "Rename") { if let p = renamingPiece { compose.renamePiece(p, to: newName) }; renamingPiece = nil }],
                cancel: { renamingPiece = nil })
        }
        .ask(Binding(get: { renamingPassage != nil }, set: { if !$0 { renamingPassage = nil } }), palette: c) {
            Ask(title: "Rename", field: $newName,
                choices: [.init(label: "Rename") { if let k = renamingPassage { compose.renamePassage(k, newName) }; renamingPassage = nil }],
                cancel: { renamingPassage = nil })
        }
        .ask(Binding(get: { notingPassage != nil }, set: { if !$0 { notingPassage = nil } }), palette: c) {
            Ask(title: "Notes", message: "What you hear in it (docs/LISTENING.md has the questions).", field: $newName,
                choices: [.init(label: "Keep") { if let k = notingPassage { compose.notePassage(k, newName) }; notingPassage = nil }],
                cancel: { notingPassage = nil })
        }
        .ask($starting, palette: c) {
            Ask(title: "Start a new piece?",
                message: (compose.piece.map { "“\($0)” stays in the Library as it was last saved; what changed since is not kept unless you save it first." }
                          ?? "What plays now is not in the Library: it is not kept unless you save it first.")
                    + " The new piece begins with a melody and a T-voice, in A aeolian at 80.",
                choices: [.init(label: "New piece") { compose.newPiece(app) }])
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

    private func row(_ p: Preset) -> some View {
        let playing = app.currentID == p.id
        return Button { app.open(p) } label: {
            HStack(spacing: 14) {
                Circle().fill(playing ? c.ink : Color.clear).overlay(Circle().strokeBorder(c.ink, lineWidth: 1.2)).frame(width: 9, height: 9)
                Text(p.title).font(Typeface.title(22)).foregroundStyle(c.ink).lineLimit(1)
                Spacer()
                if playing { Text("Playing").font(Typeface.text(13, .medium)).foregroundStyle(c.accent) }
                Text(p.key).font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 130, alignment: .trailing)
                Text(p.tempo.map { "\($0)" } ?? "").font(Typeface.number(15)).foregroundStyle(c.ink).frame(width: 44, alignment: .trailing)
            }
            .frame(minHeight: 64)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
        .contextMenu {
            Button { newName = p.title; renaming = p } label: { Label("Rename…", systemImage: "pencil") }
            Button(role: .destructive) { deleting = p } label: { Label("Delete…", systemImage: "trash") }
        }
    }
}
