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
        if rel.contains("/") { let folder = String(rel.split(separator: "/").first!); if !tags.contains(folder.lowercased()) { tags.append(folder.lowercased()) } }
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
    func removeTag(_ tag: String, from id: String) {
        userTags[id]?.removeAll { $0 == tag }
        if userTags[id]?.isEmpty == true { userTags[id] = nil }
        store.set(userTags, forKey: "userTags")
    }
}
