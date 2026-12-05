import Foundation
import SwiftUI

/// A scene file in the app bundle's presets folder.
struct Preset: Identifiable, Hashable {
    let id: String          // the path inside the presets folder
    let url: URL
    let name: String        // as the scene names itself, e.g. "Satie Mode: Gnossienne"
    let title: String       // as a work: "Gnossienne"
    let tags: [String]      // built in: from the name's prefix and the engines the scene uses
    let tempo: Int?
    let key: String         // "D dorian"
    var mine: Bool { id.hasPrefix(PresetLibrary.userPrefix) }
}

enum PresetLibrary {
    /// Every scene in the bundled presets folder (performances, which are not scenes, left out).
    static func bundled() -> [Preset] {
        guard let root = Bundle.main.url(forResource: "presets", withExtension: nil),
              let walker = FileManager.default.enumerator(at: root, includingPropertiesForKeys: nil) else { return [] }
        var out: [Preset] = []
        for case let url as URL in walker where url.pathExtension == "json" {
            let rel = url.path.replacingOccurrences(of: root.path + "/", with: "")
            if rel.hasPrefix("performances/") || rel.contains("/performances/") { continue }
            guard let text = try? String(contentsOf: url, encoding: .utf8) else { continue }
            out.append(preset(rel: rel, url: url, text: text))
        }
        return out.sorted { $0.title.localizedCompare($1.title) == .orderedAscending }
    }

    /// The musician's own scenes: JSON files in Documents/Scenes.
    static let userPrefix = "mine/"
    static var userFolder: URL {
        let d = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Scenes", isDirectory: true)
        try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        return d
    }
    static func user() -> [Preset] {
        let files = (try? FileManager.default.contentsOfDirectory(at: userFolder, includingPropertiesForKeys: nil)) ?? []
        return files.filter { $0.pathExtension == "json" }.compactMap { url in
            guard let text = try? String(contentsOf: url, encoding: .utf8) else { return nil }
            let p = preset(rel: userPrefix + url.lastPathComponent, url: url, text: text)
            return Preset(id: p.id, url: url, name: p.name, title: p.name, tags: ["mine"] + p.tags.filter { $0 != "mine" }, tempo: p.tempo, key: p.key)
        }
        .sorted { $0.title.localizedCompare($1.title) == .orderedAscending }
    }
    /// The App Group the plug-in shares: the app copies the musician's scenes there (Documents/Scenes stays
    /// theirs and the original; the copy is replaced to match it), and the plug-in lists them from it.
    static let appGroup = "group.studio.numerus"
    static var sharedFolder: URL? {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: appGroup)?.appendingPathComponent("Scenes", isDirectory: true)
    }
    /// The musician's scenes as the plug-in sees them: the copies in the App Group.
    static func shared() -> [Preset] {
        guard let dir = sharedFolder else { return [] }
        let files = (try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil)) ?? []
        return files.filter { $0.pathExtension == "json" }.compactMap { url in
            guard let text = try? String(contentsOf: url, encoding: .utf8) else { return nil }
            let p = preset(rel: userPrefix + url.lastPathComponent, url: url, text: text)
            return Preset(id: p.id, url: url, name: p.name, title: p.name, tags: ["mine"] + p.tags.filter { $0 != "mine" }, tempo: p.tempo, key: p.key)
        }
        .sorted { $0.title.localizedCompare($1.title) == .orderedAscending }
    }
    static func shareWithPlugIn() {
        guard let dst = sharedFolder else { return }
        let fm = FileManager.default
        try? fm.createDirectory(at: dst, withIntermediateDirectories: true)
        let mine = ((try? fm.contentsOfDirectory(at: userFolder, includingPropertiesForKeys: nil)) ?? []).filter { $0.pathExtension == "json" }
        let names = Set(mine.map(\.lastPathComponent))
        for old in (try? fm.contentsOfDirectory(at: dst, includingPropertiesForKeys: nil)) ?? [] where !names.contains(old.lastPathComponent) {
            try? fm.removeItem(at: old)
        }
        for f in mine {
            let to = dst.appendingPathComponent(f.lastPathComponent)
            if let a = try? Data(contentsOf: f), (try? Data(contentsOf: to)) != a { try? a.write(to: to, options: .atomic) }
        }
    }

    /// A file name for a new scene called `name` that is not taken.
    static func freshURL(for name: String) -> URL {
        let base = name.components(separatedBy: CharacterSet(charactersIn: "/\\:?*\"<>|")).joined(separator: "-").trimmingCharacters(in: .whitespaces)
        var url = userFolder.appendingPathComponent((base.isEmpty ? "Scene" : base) + ".json")
        var n = 2
        while FileManager.default.fileExists(atPath: url.path) { url = userFolder.appendingPathComponent("\(base) \(n).json"); n += 1 }
        return url
    }

    private static let prefixTags: [String: String] = [
        "Form": "form", "Satie Mode": "satie", "Markov": "markov", "Cellular": "cellular", "Automation": "automation"]
    private static let engineTags: [String: String] = [
        "turing": "turing", "euclidean": "euclidean", "tintinnabuli": "tintinnabuli", "counterpoint": "counterpoint",
        "markov": "markov", "cellular": "cellular", "canon": "canon", "motif": "motif", "live": "live input",
        "echo": "echo", "pendulum": "pendulum", "additive": "additive", "phase": "phasing", "ostinato": "ostinato"]

    private static func preset(rel: String, url: URL, text: String) -> Preset {
        let name = first(#""name"\s*:\s*"([^"]+)""#, in: text) ?? url.deletingPathExtension().lastPathComponent
        var title = name
        var tags: [String] = []
        if let colon = name.range(of: ": ") {
            let prefix = String(name[..<colon.lowerBound])
            if let t = prefixTags[prefix] { tags.append(t); title = String(name[colon.upperBound...]) }
        }
        for e in all(#""engine"\s*:\s*"(\w+)""#, in: text) { if let t = engineTags[e], !tags.contains(t) { tags.append(t) } }
        if rel.contains("/") && !rel.hasPrefix(userPrefix) { let folder = String(rel.split(separator: "/").first!); if !tags.contains(folder.lowercased()) { tags.append(folder.lowercased()) } }
        let tempo = first(#""tempo"\s*:\s*(\d+)"#, in: text).flatMap(Int.init)
        let tonic = first(#""tonic"\s*:\s*"([^"]+)""#, in: text) ?? ""
        let scale = (first(#""scale"\s*:\s*"([^"]+)""#, in: text) ?? "").replacingOccurrences(of: "-", with: " ")
        return Preset(id: rel, url: url, name: name, title: title, tags: tags, tempo: tempo, key: tonic.isEmpty ? "" : "\(tonic) \(scale)")
    }

    private static func first(_ pattern: String, in text: String) -> String? { all(pattern, in: text).first }
    private static func all(_ pattern: String, in text: String) -> [String] {
        guard let re = try? NSRegularExpression(pattern: pattern) else { return [] }
        return re.matches(in: text, range: NSRange(text.startIndex..., in: text)).compactMap { m in
            Range(m.range(at: 1), in: text).map { String(text[$0]) }
        }
    }
}

/// What the musician keeps about the scenes: favourites, what was played recently, and their own tags.
@MainActor
final class SceneLibrary: ObservableObject {
    @Published private(set) var favourites: Set<String>
    @Published private(set) var recent: [String]
    @Published private(set) var userTags: [String: [String]]   // preset id → tags

    private let store = UserDefaults.standard

    init() {
        favourites = Set(store.stringArray(forKey: "favourites") ?? [])
        recent = store.stringArray(forKey: "recent") ?? []
        userTags = (store.dictionary(forKey: "userTags") as? [String: [String]]) ?? [:]
    }

    func isFavourite(_ id: String) -> Bool { favourites.contains(id) }
    func toggleFavourite(_ id: String) {
        if favourites.contains(id) { favourites.remove(id) } else { favourites.insert(id) }
        store.set(Array(favourites), forKey: "favourites")
    }
    func played(_ id: String) {
        recent.removeAll { $0 == id }
        recent.insert(id, at: 0)
        if recent.count > 30 { recent.removeLast(recent.count - 30) }
        store.set(recent, forKey: "recent")
    }
    func tags(_ id: String) -> [String] { userTags[id] ?? [] }
    var allUserTags: [String] { Array(Set(userTags.values.flatMap { $0 })).sorted() }
    func addTag(_ tag: String, to id: String) {
        let t = tag.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !t.isEmpty, !(userTags[id] ?? []).contains(t) else { return }
        userTags[id, default: []].append(t)
        store.set(userTags, forKey: "userTags")
    }
    /// A scene saved from another keeps its tags and favourite.
    func carryOver(from old: String?, to new: String) {
        guard let old, old != new else { return }
        if favourites.contains(old) { favourites.insert(new); store.set(Array(favourites), forKey: "favourites") }
        if let t = userTags[old], userTags[new] == nil { userTags[new] = t; store.set(userTags, forKey: "userTags") }
    }
    func removeTag(_ tag: String, from id: String) {
        userTags[id]?.removeAll { $0 == tag }
        if userTags[id]?.isEmpty == true { userTags[id] = nil }
        store.set(userTags, forKey: "userTags")
    }
}
