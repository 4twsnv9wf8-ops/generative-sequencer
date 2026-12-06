import SwiftUI
import GenSeqKit

/// Your pieces: what you have saved, to open again, rename or delete. (The built-in scenes remain as the
/// starting material Compose is made from; they are no longer browsed here.)
struct ScenesView: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c

    @State private var renaming: Preset?
    @State private var newName = ""
    @State private var deleting: Preset?

    private var mine: [Preset] { app.presets.filter(\.mine) }

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 0) {
                HStack(alignment: .firstTextBaseline) {
                    Text("Your scenes").font(Typeface.title(38)).foregroundStyle(c.ink)
                    Spacer()
                    Text("\(mine.count) scene\(mine.count == 1 ? "" : "s")").font(Typeface.text(14)).foregroundStyle(c.quiet)
                }
                .padding(.bottom, 14)
                if mine.isEmpty {
                    Text("Save a piece from the Performance page (Save…) to find it here.")
                        .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.vertical, 20)
                }
                ForEach(mine) { p in row(p) }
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
