import Foundation

/// A scene file in the app bundle's presets folder.
struct Preset: Identifiable, Hashable {
    let id: String          // the path inside the presets folder
    let url: URL
    let name: String
    let group: String       // the folder: "Presets", "Satie", "Variants"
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
            let folder = rel.split(separator: "/").dropLast().last.map(String.init)
            out.append(Preset(id: rel, url: url, name: displayName(url) ?? url.deletingPathExtension().lastPathComponent,
                              group: folder.map { $0.prefix(1).uppercased() + $0.dropFirst() } ?? "Presets"))
        }
        return out.sorted { ($0.group, $0.name) < ($1.group, $1.name) }
    }

    /// The scene's "name", read without parsing the whole file (scenes may hold comments).
    private static func displayName(_ url: URL) -> String? {
        guard let text = try? String(contentsOf: url, encoding: .utf8),
              let r = text.range(of: #""name"\s*:\s*"([^"]+)""#, options: .regularExpression) else { return nil }
        let m = text[r]
        guard let q = m.dropLast().lastIndex(of: "\"") else { return nil }
        return String(m[m.index(after: q)..<m.index(before: m.endIndex)])
    }
}
