import SwiftUI
import GenSeqKit

/// The scenes: by tag, favourites, what was played recently, and the musician's own tags.
struct ScenesView: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var library: SceneLibrary
    @Environment(\.palette) private var c

    enum Filter: Hashable { case all, favourites, recent, tag(String), userTag(String) }
    @State private var filter = Filter.all
    @State private var search = ""
    @State private var newTagFor: Preset?
    @State private var newTag = ""
    @State private var renaming: Preset?
    @State private var newName = ""
    @State private var deleting: Preset?
    @State private var creating = false

    private var builtInTags: [String] {
        var seen: [String: Int] = [:]
        for p in app.presets { for t in p.tags where t != "mine" { seen[t, default: 0] += 1 } }
        return seen.keys.sorted()
    }

    private var shown: [Preset] {
        var list: [Preset]
        switch filter {
        case .all: list = app.presets
        case .favourites: list = app.presets.filter { library.isFavourite($0.id) }
        case .recent: list = library.recent.compactMap { id in app.presets.first { $0.id == id } }
        case .tag(let t): list = app.presets.filter { $0.tags.contains(t) }
        case .userTag(let t): list = app.presets.filter { library.tags($0.id).contains(t) }
        }
        let q = search.trimmingCharacters(in: .whitespaces).lowercased()
        if !q.isEmpty {
            list = list.filter { p in
                p.title.lowercased().contains(q) || p.tags.contains { $0.contains(q) } || library.tags(p.id).contains { $0.lowercased().contains(q) }
            }
        }
        return list
    }

    var body: some View {
        HStack(spacing: 0) {
            sidebar.frame(width: 260)
            Rectangle().fill(c.rule).frame(width: 1)
            list
        }
        .alert("New tag", isPresented: Binding(get: { newTagFor != nil }, set: { if !$0 { newTagFor = nil } })) {
            TextField("Tag", text: $newTag).textInputAutocapitalization(.never)
            Button("Add") { if let p = newTagFor { library.addTag(newTag, to: p.id) }; newTag = ""; newTagFor = nil }
            Button("Cancel", role: .cancel) { newTag = ""; newTagFor = nil }
        } message: { Text(newTagFor.map { "For \($0.title)" } ?? "") }
        .alert("Rename", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } })) {
            TextField("Name", text: $newName)
            Button("Rename") { if let p = renaming { app.rename(p, to: newName) }; renaming = nil }
            Button("Cancel", role: .cancel) { renaming = nil }
        }
        .confirmationDialog("Delete “\(deleting?.title ?? "")”?", isPresented: Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } }), titleVisibility: .visible) {
            Button("Delete", role: .destructive) { if let p = deleting { app.delete(p) }; deleting = nil }
        } message: { Text("Your scene is removed from this iPad.") }
        .sheet(isPresented: $creating) { NewSceneSheet().themed(c).pageSized() }
        .onAppear { if Screenshot.wants("new-scene") { creating = true } }
    }

    // MARK: Sidebar

    private var sidebar: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundStyle(c.quiet)
                    TextField("Search", text: $search).font(Typeface.text(16)).foregroundStyle(c.ink)
                        .textInputAutocapitalization(.never).autocorrectionDisabled()
                }
                .padding(.horizontal, 12).frame(height: 44)
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                .padding(.bottom, 18)
                item("All scenes", .all, count: app.presets.count)
                item("Favourites", .favourites, count: library.favourites.count)
                item("Recently played", .recent, count: library.recent.count)
                item("Your scenes", .tag("mine"), count: app.presets.filter(\.mine).count)
                heading("Tags")
                ForEach(builtInTags, id: \.self) { t in item(t, .tag(t), count: app.presets.filter { $0.tags.contains(t) }.count) }
                heading("Your tags")
                if library.allUserTags.isEmpty {
                    Text("Touch and hold a scene to tag it.").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.vertical, 6)
                }
                ForEach(library.allUserTags, id: \.self) { t in
                    item(t, .userTag(t), count: app.presets.filter { library.tags($0.id).contains(t) }.count, accent: true)
                }
            }
            .padding(24)
        }
        .scrollIndicators(.hidden)
    }

    private func heading(_ t: String) -> some View {
        Text(t).font(Typeface.text(13, .medium)).foregroundStyle(c.quiet).padding(.top, 22).padding(.bottom, 4)
    }

    private func item(_ name: String, _ f: Filter, count: Int, accent: Bool = false) -> some View {
        let on = filter == f
        return Button { filter = f } label: {
            HStack {
                Text(name).font(Typeface.text(16, on ? .medium : .regular)).foregroundStyle(accent ? c.accent : c.ink)
                Spacer()
                Text("\(count)").font(Typeface.number(13)).foregroundStyle(c.quiet)
            }
            .padding(.horizontal, 10).frame(minHeight: 44)
            .background(on ? c.faint : Color.clear)
            .overlay(alignment: .leading) { if on { Rectangle().fill(c.accent).frame(width: 2) } }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }

    // MARK: List

    private var list: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 0) {
                HStack(alignment: .firstTextBaseline) {
                    Text(title).font(Typeface.title(30)).foregroundStyle(c.ink)
                    Spacer()
                    Text("\(shown.count) scene\(shown.count == 1 ? "" : "s")").font(Typeface.text(14)).foregroundStyle(c.quiet)
                    Button("New scene") { creating = true }.buttonStyle(OutlineButtonStyle()).fixedSize().padding(.leading, 16)
                }
                .padding(.bottom, 14)
                if shown.isEmpty {
                    Text(filter == .favourites ? "Star a scene to keep it here." : "Nothing here yet.")
                        .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.vertical, 20)
                }
                ForEach(shown) { p in row(p) }
            }
            .padding(.horizontal, 36).padding(.vertical, 24)
        }
        .scrollIndicators(.hidden)
    }

    private var title: String {
        switch filter {
        case .all: "All scenes"; case .favourites: "Favourites"; case .recent: "Recently played"
        case .tag("mine"): "Your scenes"
        case .tag(let t), .userTag(let t): t.prefix(1).uppercased() + t.dropFirst()
        }
    }

    private func row(_ p: Preset) -> some View {
        let playing = app.currentID == p.id
        let mine = library.tags(p.id)
        return HStack(spacing: 14) {
            Button { library.toggleFavourite(p.id) } label: {
                Image(systemName: library.isFavourite(p.id) ? "star.fill" : "star")
                    .font(.system(size: 16)).foregroundStyle(library.isFavourite(p.id) ? c.accent : c.quiet)
                    .frame(width: 44, height: 44)
            }
            .buttonStyle(.plain)
            .accessibilityLabel(library.isFavourite(p.id) ? "Remove from favourites" : "Add to favourites")
            Button { app.open(p) } label: {
                HStack(spacing: 14) {
                    VStack(alignment: .leading, spacing: 3) {
                        Text(p.title).font(Typeface.title(20)).foregroundStyle(c.ink).lineLimit(1)
                        (Text(p.tags.joined(separator: " · ")).foregroundStyle(c.quiet)
                         + Text(mine.isEmpty ? "" : (p.tags.isEmpty ? "" : " · ") + mine.joined(separator: " · ")).foregroundStyle(c.accent))
                            .font(Typeface.text(13)).lineLimit(1)
                    }
                    Spacer()
                    if playing { Text("Playing").font(Typeface.text(13, .medium)).foregroundStyle(c.accent) }
                    Text(p.key).font(Typeface.text(14)).foregroundStyle(c.quiet).frame(width: 130, alignment: .trailing)
                    Text(p.tempo.map { "\($0)" } ?? "").font(Typeface.number(15)).foregroundStyle(c.ink).frame(width: 44, alignment: .trailing)
                }
                .frame(minHeight: 64)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
        }
        .background(playing ? c.faint : Color.clear)
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
        .contextMenu {
            if p.mine {
                Button { newName = p.title; renaming = p } label: { Label("Rename…", systemImage: "pencil") }
                Button(role: .destructive) { deleting = p } label: { Label("Delete…", systemImage: "trash") }
            }
            Button { newTagFor = p } label: { Label("Add a tag…", systemImage: "tag") }
            ForEach(library.allUserTags.filter { !mine.contains($0) }, id: \.self) { t in
                Button { library.addTag(t, to: p.id) } label: { Label("Tag “\(t)”", systemImage: "plus") }
            }
            ForEach(mine, id: \.self) { t in
                Button(role: .destructive) { library.removeTag(t, from: p.id) } label: { Label("Remove “\(t)”", systemImage: "minus") }
            }
        }
    }
}
