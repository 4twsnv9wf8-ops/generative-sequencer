import Foundation
import GenSeqCore

/// A phrase: a short line on a sixteenth-note grid that a voice plays exactly (docs/DIRECTION.md).
/// Degrees are scale degrees from the voice's tonic; `at`, `len`, `length` and `bar` are in ticks (`tpq` to the quarter).
public struct Phrase: Equatable, Codable, Sendable {
    public struct Note: Equatable, Codable, Sendable {
        public var degree: Int, alter: Int, at: Int, len: Int, vel: Int, gate: Int
        public init(degree: Int, alter: Int = 0, at: Int, len: Int, vel: Int = 80, gate: Int = 900) {
            self.degree = degree; self.alter = alter; self.at = at; self.len = len; self.vel = vel; self.gate = gate
        }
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
    public static let tpq = Int(GS_PHRASE_TPQ)
    public var length = 4 * Phrase.tpq, bar = 4 * Phrase.tpq
    /// The meter's unit: 4 (quarters) or 8 (eighths, grouped in threes: 6/8 is not 3/4).
    public var unit = 4
    public var kind = Kind.motif, character = Character.contemplative
    public var shape: UInt32 = 0, surface: UInt32 = 0
    public var bars: Int { max(1, (length + bar - 1) / max(1, bar)) }
    public var isEmpty: Bool { notes.isEmpty }

    public static func generate(_ kind: Kind, _ ch: Character, bars: Int, beatsPerBar: Int, unit: Int = 4,
                                shape: UInt32 = .random(in: 1...UInt32.max), surface: UInt32 = .random(in: 1...UInt32.max)) -> Phrase {
        var out = gs_phrase()
        gs_phrase_generate(Int32(kind.rawValue), Int32(ch.rawValue), Int32(bars), Int32(beatsPerBar), Int32(unit), shape, surface, &out)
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
    /// A contour traced over the span [from, to) in ticks (heights 0 … 1 spread evenly across it): the notes there
    /// keep their times and follow the curve. Nil if nothing would change.
    public func contour(from: Int, to: Int, curve: [Float], seed: UInt32) -> Phrase? {
        guard !curve.isEmpty else { return nil }
        var i = c, out = gs_phrase()
        let ok = curve.withUnsafeBufferPointer { gs_phrase_contour(&i, Int32(from), Int32(to), $0.baseAddress, Int32($0.count), seed, &out) }
        return ok == 1 ? Phrase(out) : nil
    }
    /// A rhythm tapped over the span: a note at each tap (ticks, velocity), the span's pitches spread over them.
    public func rhythm(from: Int, to: Int, taps: [(at: Int, vel: Int)], seed: UInt32) -> Phrase? {
        guard !taps.isEmpty else { return nil }
        var i = c, out = gs_phrase()
        let at = taps.map { Int32($0.at) }, vel = taps.map { UInt8(clamping: $0.vel) }
        let ok = at.withUnsafeBufferPointer { a in vel.withUnsafeBufferPointer { v in
            gs_phrase_rhythm(&i, Int32(from), Int32(to), a.baseAddress, v.baseAddress, Int32(a.count), seed, &out) } }
        return ok == 1 ? Phrase(out) : nil
    }

    public func answered() -> Phrase {
        var i = c, out = gs_phrase()
        gs_phrase_answer(&i, &out)
        return Phrase(out)
    }

    // docs/TERRITORY.md: in time and rhythm. Each nil when nothing would change.
    public enum Step: Int32 { case sequence = 0, ornament, turnedEnding, fragment, newEnding, octave, rhythm }
    /// One named step of development.
    public func developed(_ step: Step, seed: UInt32) -> Phrase? {
        var i = c, out = gs_phrase()
        return gs_phrase_develop_step(&i, step.rawValue, seed, &out) == 1 ? Phrase(out) : nil
    }
    /// Augmentation (num/den above 1) or diminution (below 1), 1/4 … 4; a restated diminution keeps the length.
    public func scaled(_ num: Int, _ den: Int, restate: Bool = false) -> Phrase? {
        var i = c, out = gs_phrase()
        return gs_phrase_scale(&i, Int32(num), Int32(den), restate ? 1 : 0, &out) == 1 ? Phrase(out) : nil
    }
    /// Notes on a beat anticipated by an eighth, half of them.
    public func syncopated(seed: UInt32) -> Phrase? {
        var i = c, out = gs_phrase()
        return gs_phrase_syncopate(&i, seed, &out) == 1 ? Phrase(out) : nil
    }
    /// The line moved later within its own length, wrapping round.
    public func displaced(by ticks: Int) -> Phrase? {
        var i = c, out = gs_phrase()
        return gs_phrase_displace(&i, Int32(ticks), &out) == 1 ? Phrase(out) : nil
    }

    /// Glass's cells: level 0 as written, above it cells repeated, below it cells shortened.
    public var cellsRange: ClosedRange<Int> {
        var i = c, lo: Int32 = 0, hi: Int32 = 0
        gs_phrase_cells_range(&i, &lo, &hi)
        return Int(lo)...Int(max(lo, hi))
    }
    public func cells(_ level: Int) -> Phrase? {
        var i = c, out = gs_phrase()
        return gs_phrase_cells(&i, Int32(level), &out) == 1 ? Phrase(out) : nil
    }
    /// Per cell: times it sounds (level ≥ 0) or notes it keeps (level < 0).
    public func cellsShape(_ level: Int) -> [Int] {
        var i = c
        var out = [UInt8](repeating: 0, count: 64)
        let n = Int(gs_phrase_cells_shape(&i, Int32(level), &out, 64))
        return out.prefix(min(n, 64)).map(Int.init)
    }
    /// Reich's construction: `count` of the notes sound, the rest are rests; `seed` gives another order.
    public func built(_ count: Int, seed: UInt32) -> Phrase {
        var i = c, out = gs_phrase()
        gs_phrase_build(&i, Int32(count), seed, &out)
        return Phrase(out)
    }

    /// A reading of this melody in chords: three phrases below it and the chords, one per slot.
    public struct Harmony: Equatable, Sendable {
        public var upper: Phrase, middle: Phrase, bass: Phrase
        public var chords: [(root: Int, quality: Int, seventh: Bool)]
        public var slotLen: Int
        public static func == (a: Harmony, b: Harmony) -> Bool {
            a.upper == b.upper && a.middle == b.middle && a.bass == b.bass && a.slotLen == b.slotLen &&
                a.chords.map(\.root) == b.chords.map(\.root) && a.chords.map(\.seventh) == b.chords.map(\.seventh)
        }
    }
    /// style 0 plain, 1 modal, 2 rich, 3 pedal; texture 0 held, 1 pulsed; seed 0 the plainest reading.
    /// veiled: no tonic confirmed at either end, and seconds in place of the chords' thirds.
    public func harmonized(scale: Int, style: Int, texture: Int, slotLen: Int, seed: UInt32, veiled: Bool = false) -> Harmony? {
        var m = c, u = gs_phrase(), mi = gs_phrase(), b = gs_phrase(), info = gs_harmony_info()
        guard gs_phrase_harmonize(&m, Int32(scale), Int32(style | (veiled ? 16 : 0)), Int32(texture), Int32(slotLen), seed, &u, &mi, &b, &info) == 1 else { return nil }
        let n = Int(info.slots)
        let roots = withUnsafeBytes(of: info.root) { Array($0.bindMemory(to: Int8.self).prefix(n)) }
        let qs = withUnsafeBytes(of: info.quality) { Array($0.bindMemory(to: UInt8.self).prefix(n)) }
        let ss = withUnsafeBytes(of: info.seventh) { Array($0.bindMemory(to: UInt8.self).prefix(n)) }
        return Harmony(upper: Phrase(u), middle: Phrase(mi), bass: Phrase(b),
                       chords: (0..<n).map { (Int(roots[$0]), Int(qs[$0]), ss[$0] != 0) }, slotLen: Int(info.slot_len))
    }

    public init() {}

    private enum Keys: String, CodingKey { case notes, length, bar, unit, kind, character, shape, surface, steps }
    /// Phrases kept before times were in ticks counted sixteenths (`steps`); they are read and scaled.
    public init(from d: Decoder) throws {
        let k = try d.container(keyedBy: Keys.self)
        notes = try k.decode([Note].self, forKey: .notes)
        kind = try k.decode(Kind.self, forKey: .kind)
        character = try k.decode(Character.self, forKey: .character)
        shape = try k.decode(UInt32.self, forKey: .shape)
        surface = try k.decode(UInt32.self, forKey: .surface)
        unit = (try k.decodeIfPresent(Int.self, forKey: .unit)) == 8 ? 8 : 4
        if let l = try k.decodeIfPresent(Int.self, forKey: .length) {
            length = l
            bar = try k.decode(Int.self, forKey: .bar)
        } else {
            let s = Phrase.tpq / 4
            length = try k.decode(Int.self, forKey: .steps) * s
            bar = try k.decode(Int.self, forKey: .bar) * s
            notes = notes.map { var n = $0; n.at *= s; n.len *= s; return n }
        }
    }
    public func encode(to e: Encoder) throws {
        var k = e.container(keyedBy: Keys.self)
        try k.encode(notes, forKey: .notes); try k.encode(length, forKey: .length); try k.encode(bar, forKey: .bar)
        try k.encode(kind, forKey: .kind); try k.encode(character, forKey: .character)
        try k.encode(shape, forKey: .shape); try k.encode(surface, forKey: .surface)
        if unit == 8 { try k.encode(unit, forKey: .unit) }
    }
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
        length = Int(p.length); bar = Int(p.bar); unit = p.unit == 8 ? 8 : 4
        kind = Kind(rawValue: Int(p.kind)) ?? .motif
        character = Character(rawValue: Int(p.character)) ?? .contemplative
        shape = p.shape; surface = p.surface
    }
    var c: gs_phrase {
        var p = gs_phrase()
        let n = min(notes.count, Int(GS_PHRASE_NOTES))
        p.count = UInt16(n)
        withUnsafeMutableBytes(of: &p.notes) { raw in
            let b = raw.bindMemory(to: gs_phrase_note.self)
            for k in 0..<n {
                let x = notes[k]
                b[k] = gs_phrase_note(degree: Int16(clamping: x.degree), alter: Int8(clamping: x.alter), vel: UInt8(clamping: x.vel),
                                      gate: UInt16(clamping: x.gate), at: Int32(clamping: x.at), len: Int32(clamping: x.len))
            }
        }
        p.length = Int32(clamping: length); p.bar = Int32(clamping: bar); p.unit = UInt8(unit == 8 ? 8 : 4)
        p.kind = UInt8(kind.rawValue); p.character = UInt8(character.rawValue)
        p.shape = shape; p.surface = surface
        return p
    }
}
