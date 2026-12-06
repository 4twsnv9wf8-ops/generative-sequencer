import Foundation
import GenSeqCore

/// Harmonic motion (docs/ENSEMBLE.md §5): where the key goes next. A key is a tonic and its pitch classes above it
/// (bit n: n semitones). The core decides; this is the Swift face of it.
public struct KeyMove: Equatable, Sendable {
    public enum Kind: Int, Sendable { case stay, transpose, reinterpret, home }
    public var kind: Kind
    public var tonic: Int
    public var pcs: UInt16
    public var level: Int                 // 0 the same, 1 near, 2 middle, 3 far
    public var what: String               // "up a fifth", "the same notes, another tonic" …
}

public enum KeyMotion {
    public struct Settings: Equatable, Codable, Sendable {
        public var distance = 0           // 0 near, 1 middle, 2 far
        public var pull = 50              // 0–100: drawn home, the more the longer away; 100 always back
        public var ambiguity = 0          // 0–100: pivots that keep most notes rather than clear arrivals
        public var rehear = 0             // 0–100: how often a move reinterprets rather than transposes
        public init() {}
    }
    public enum Op: Int32 { case next = 0, transpose = 1, reinterpret = 2 }

    public static func move(_ op: Op, home: (tonic: Int, pcs: UInt16), now: (tonic: Int, pcs: UInt16), away: Int,
                            melody: UInt16, _ s: Settings, seed: UInt64) -> KeyMove? {
        var m = gs_key_move()
        guard gs_key_move_op(op.rawValue, Int32(home.tonic), home.pcs, Int32(now.tonic), now.pcs, Int32(away), melody,
                             Int32(s.distance), Int32(s.pull), Int32(s.ambiguity), Int32(s.rehear), seed, &m) == 1 else { return nil }
        let what = withUnsafeBytes(of: m.what) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        return KeyMove(kind: KeyMove.Kind(rawValue: Int(m.kind)) ?? .stay, tonic: Int(m.tonic), pcs: m.pcs, level: Int(m.level), what: what)
    }
    /// A scale's pitch classes above its tonic.
    public static func pcs(_ scale: Int) -> UInt16 { gs_scale_pcs(Int32(scale)) }
}

extension Phrase {
    /// The pitch classes (bit n: pitch class n) the phrase sounds in a key.
    public func pitchClasses(tonic: Int, pcs: UInt16) -> UInt16 {
        var p = c
        return gs_phrase_pitch_classes(&p, Int32(tonic), pcs)
    }
    /// The same pitches written in another key, for a voice at `registerBase`.
    public func reinterpreted(registerBase: Int, from: (tonic: Int, pcs: UInt16), to: (tonic: Int, pcs: UInt16)) -> Phrase {
        var p = c
        gs_phrase_reinterpret(&p, Int32(registerBase), Int32(from.tonic), from.pcs, Int32(to.tonic), to.pcs)
        var out = Phrase(p)
        out.kind = kind; out.character = character; out.shape = shape; out.surface = surface
        return out
    }
}
