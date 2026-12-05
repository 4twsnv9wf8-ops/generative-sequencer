import Foundation
import GenSeqCore

/// A phrase: a short line on a sixteenth-note grid that a voice plays exactly (docs/DIRECTION.md).
/// Degrees are scale degrees from the voice's tonic; `at` and `len` are in sixteenths.
public struct Phrase: Equatable, Codable, Sendable {
    public struct Note: Equatable, Codable, Sendable {
        public var degree: Int, alter: Int, at: Int, len: Int, vel: Int, gate: Int
    }
    public enum Kind: Int, CaseIterable, Codable, Sendable {
        case motif = 0, ostinato, bass
        public var name: String { ["Motif", "Ostinato", "Bass line"][rawValue] }
    }
    public enum Character: Int, CaseIterable, Codable, Sendable {
        case contemplative = 0, driving, sparse, tender
        public var name: String { ["Contemplative", "Driving", "Sparse", "Tender"][rawValue] }
    }
    public var notes: [Note] = []
    public var steps = 16, bar = 16
    public var kind = Kind.motif, character = Character.contemplative
    public var shape: UInt32 = 0, surface: UInt32 = 0
    public var bars: Int { max(1, steps / max(1, bar)) }
    public var isEmpty: Bool { notes.isEmpty }

    public static func generate(_ kind: Kind, _ ch: Character, bars: Int, beatsPerBar: Int,
                                shape: UInt32 = .random(in: 1...UInt32.max), surface: UInt32 = .random(in: 1...UInt32.max)) -> Phrase {
        var out = gs_phrase()
        gs_phrase_generate(Int32(kind.rawValue), Int32(ch.rawValue), Int32(bars), Int32(beatsPerBar), shape, surface, &out)
        return Phrase(out)
    }
    /// The same shape (rhythm, contour, plan), said another way.
    public func more(surface: UInt32 = .random(in: 1...UInt32.max)) -> Phrase {
        var i = c, out = gs_phrase()
        gs_phrase_more(&i, surface, &out)
        return Phrase(out)
    }
    /// One audible step of development, and its name; nil if nothing could change.
    public func developed(seed: UInt32 = .random(in: 1...UInt32.max)) -> (Phrase, String)? {
        var i = c, out = gs_phrase()
        let step = gs_phrase_develop(&i, seed, &out)
        guard step >= 0 else { return nil }
        return (Phrase(out), String(cString: gs_phrase_develop_name(step)))
    }
    public func simplified() -> Phrase? {
        var i = c, out = gs_phrase()
        return gs_phrase_simplify(&i, &out) == 1 ? Phrase(out) : nil
    }
    public func answered() -> Phrase {
        var i = c, out = gs_phrase()
        gs_phrase_answer(&i, &out)
        return Phrase(out)
    }

    public init() {}
    init(_ p: gs_phrase) {
        var p = p
        let n = Int(p.count)
        notes = withUnsafeBytes(of: &p.notes) { raw in
            let b = raw.bindMemory(to: gs_phrase_note.self)
            return (0..<min(n, b.count)).map { k in
                let x = b[k]
                return Note(degree: Int(x.degree), alter: Int(x.alter), at: Int(x.at), len: Int(x.len), vel: Int(x.vel), gate: Int(x.gate))
            }
        }
        steps = Int(p.steps); bar = Int(p.bar)
        kind = Kind(rawValue: Int(p.kind)) ?? .motif
        character = Character(rawValue: Int(p.character)) ?? .contemplative
        shape = p.shape; surface = p.surface
    }
    var c: gs_phrase {
        var p = gs_phrase()
        let n = min(notes.count, Int(GS_PHRASE_NOTES))
        p.count = UInt8(n)
        withUnsafeMutableBytes(of: &p.notes) { raw in
            let b = raw.bindMemory(to: gs_phrase_note.self)
            for k in 0..<n {
                let x = notes[k]
                b[k] = gs_phrase_note(degree: Int16(clamping: x.degree), alter: Int8(clamping: x.alter), at: UInt8(clamping: x.at),
                                      len: UInt8(clamping: x.len), vel: UInt8(clamping: x.vel), gate: UInt16(clamping: x.gate))
            }
        }
        p.steps = UInt8(clamping: steps); p.bar = UInt8(clamping: bar)
        p.kind = UInt8(kind.rawValue); p.character = UInt8(character.rawValue)
        p.shape = shape; p.surface = surface
        return p
    }
}
