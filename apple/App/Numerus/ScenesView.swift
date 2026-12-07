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

    private var mine: [Preset] { app.presets.filter(\.mine) }

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 0) {
                StageHeading(page: .library)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18).padding(.bottom, 22)
                heading("Your pieces", "\(compose.pieces.count) piece\(compose.pieces.count == 1 ? "" : "s")", big: true)
                if compose.pieces.isEmpty {
                    Text("Save the piece (Save…, at the top) to find it here.")
                        .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.vertical, 20)
                }
                ForEach(compose.pieces) { p in pieceRow(p) }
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

    /// A saved piece: tap to open it, on Line.
    private func pieceRow(_ p: ComposeModel.Piece) -> some View {
        let current = compose.piece == p.name
        return Button { compose.open(p, app) } label: {
            HStack(spacing: 14) {
                Circle().fill(current ? c.ink : Color.clear).overlay(Circle().strokeBorder(c.ink, lineWidth: 1.2)).frame(width: 9, height: 9)
                Text(p.name).font(Typeface.title(22)).foregroundStyle(c.ink).lineLimit(1)
                Spacer()
                if current { Text("Open now").font(Typeface.text(13, .medium)).foregroundStyle(c.ink) }
                Text("\(p.players) player\(p.players == 1 ? "" : "s")").font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 90, alignment: .trailing)
                Text(p.key).font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 130, alignment: .trailing)
                Text("\(p.tempo)").font(Typeface.number(15)).foregroundStyle(c.ink).frame(width: 44, alignment: .trailing)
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
