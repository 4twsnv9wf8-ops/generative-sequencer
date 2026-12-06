import Foundation
import GenSeqCore

/// The ostinato (docs/ENSEMBLE.md §4): a few notes, a rhythm, accents and octaves, each a cycle of its own length;
/// a pedal every k-th note; syncopation; room left for an external delay's echoes. Pure values; the core does the work.
public struct Ostinato: Equatable, Codable, Sendable {
    public var vocab: [Int] = [0, 2, 4]            // scale degrees
    public var order: [Int] = []                   // the pitch cycle, as indices into vocab (empty: in order)
    public var steps = 16, pulses = 7, rotation = 0
    public var syncopation = 0                     // per mille
    public var accents: [Int] = [1, 0, 0, 0, 0]    // per note
    public var octaves: [Int] = []                 // per note of the line
    public var pedal = 0, pedalEvery = 0
    public var delaySteps = 0, delayRepeats = 0
    public var velLow = 72, velHigh = 104, gate = 450
    public var drawn = 0                           // a rhythm drawn by hand: bit i a note on sixteenth i (0: Euclidean)
    public var avoidEchoes = true                  // the line moves off a second or seventh with an echo still sounding
    public init() {}

    private enum Keys: String, CodingKey {
        case vocab, order, steps, pulses, rotation, syncopation, accents, octaves, pedal, pedalEvery, delaySteps, delayRepeats,
             velLow, velHigh, gate, drawn, avoidEchoes
    }
    /// Ostinatos kept before a setting existed are read with its default.
    public init(from d: Decoder) throws {
        let k = try d.container(keyedBy: Keys.self)
        func get<T: Decodable>(_ key: Keys, _ fallback: T) throws -> T { try k.decodeIfPresent(T.self, forKey: key) ?? fallback }
        vocab = try get(.vocab, vocab); order = try get(.order, order)
        steps = try get(.steps, steps); pulses = try get(.pulses, pulses); rotation = try get(.rotation, rotation)
        syncopation = try get(.syncopation, syncopation); accents = try get(.accents, accents); octaves = try get(.octaves, octaves)
        pedal = try get(.pedal, pedal); pedalEvery = try get(.pedalEvery, pedalEvery)
        delaySteps = try get(.delaySteps, delaySteps); delayRepeats = try get(.delayRepeats, delayRepeats)
        velLow = try get(.velLow, velLow); velHigh = try get(.velHigh, velHigh); gate = try get(.gate, gate)
        drawn = try get(.drawn, drawn); avoidEchoes = try get(.avoidEchoes, avoidEchoes)
    }
    public func encode(to e: Encoder) throws {
        var k = e.container(keyedBy: Keys.self)
        try k.encode(vocab, forKey: .vocab); try k.encode(order, forKey: .order)
        try k.encode(steps, forKey: .steps); try k.encode(pulses, forKey: .pulses); try k.encode(rotation, forKey: .rotation)
        try k.encode(syncopation, forKey: .syncopation); try k.encode(accents, forKey: .accents); try k.encode(octaves, forKey: .octaves)
        try k.encode(pedal, forKey: .pedal); try k.encode(pedalEvery, forKey: .pedalEvery)
        try k.encode(delaySteps, forKey: .delaySteps); try k.encode(delayRepeats, forKey: .delayRepeats)
        try k.encode(velLow, forKey: .velLow); try k.encode(velHigh, forKey: .velHigh); try k.encode(gate, forKey: .gate)
        try k.encode(drawn, forKey: .drawn); try k.encode(avoidEchoes, forKey: .avoidEchoes)
    }

    /// The rhythm with one sixteenth turned on or off. What plays (turned, syncopated) becomes the drawn rhythm
    /// first, so the change is to what is heard.
    public mutating func toggle(step i: Int) {
        let n = max(2, min(32, steps))
        guard i >= 0, i < n else { return }
        var bits = 0
        for (k, on) in onsets.enumerated() where on { bits |= 1 << k }
        bits ^= 1 << i
        if bits & ((1 << n) - 1) == 0 { return }               // never silent
        drawn = bits; rotation = 0; syncopation = 0
    }

    var c: gs_ostinato {
        var o = gs_ostinato()
        Self.fill(&o.vocab, vocab.prefix(8).map { Int8(clamping: $0) }); o.vocab_count = Int32(min(vocab.count, 8))
        Self.fill(&o.order, order.prefix(16).map { UInt8(clamping: $0) }); o.order_count = Int32(min(order.count, 16))
        o.steps = Int32(steps); o.pulses = Int32(pulses); o.rotation = Int32(rotation); o.syncopation = Int32(syncopation)
        Self.fill(&o.accents, accents.prefix(16).map { UInt8(clamping: $0) }); o.accent_count = Int32(min(accents.count, 16))
        Self.fill(&o.octaves, octaves.prefix(8).map { Int8(clamping: $0) }); o.octave_count = Int32(min(octaves.count, 8))
        o.pedal = Int32(pedal); o.pedal_every = Int32(pedalEvery)
        o.delay_steps = Int32(delaySteps); o.delay_repeats = Int32(delayRepeats)
        o.vel_low = Int32(velLow); o.vel_high = Int32(velHigh); o.gate = Int32(gate)
        o.drawn = UInt32(truncatingIfNeeded: drawn); o.avoid_echoes = avoidEchoes ? 1 : 0
        o.chord_voice = -1
        return o
    }
    init(_ o: gs_ostinato) {
        var o = o
        vocab = Self.read(&o.vocab, Int8.self, Int(o.vocab_count)).map(Int.init)
        order = Self.read(&o.order, UInt8.self, Int(o.order_count)).map(Int.init)
        steps = Int(o.steps); pulses = Int(o.pulses); rotation = Int(o.rotation); syncopation = Int(o.syncopation)
        accents = Self.read(&o.accents, UInt8.self, Int(o.accent_count)).map(Int.init)
        octaves = Self.read(&o.octaves, Int8.self, Int(o.octave_count)).map(Int.init)
        pedal = Int(o.pedal); pedalEvery = Int(o.pedal_every)
        delaySteps = Int(o.delay_steps); delayRepeats = Int(o.delay_repeats)
        velLow = Int(o.vel_low); velHigh = Int(o.vel_high); gate = Int(o.gate)
        drawn = Int(o.drawn); avoidEchoes = o.avoid_echoes != 0
    }
    private static func fill<T, E>(_ tuple: inout T, _ values: [E]) {
        withUnsafeMutableBytes(of: &tuple) { raw in
            let b = raw.bindMemory(to: E.self)
            for (i, v) in values.prefix(b.count).enumerated() { b[i] = v }
        }
    }
    private static func read<T, E>(_ tuple: inout T, _: E.Type, _ n: Int) -> [E] {
        withUnsafeBytes(of: &tuple) { raw in Array(raw.bindMemory(to: E.self).prefix(max(0, n))) }
    }

    /// Sixteenths until notes, rhythm, accents and octaves line up again.
    public var period: Int { var o = c; return Int(gs_ostinato_period(&o)) }
    /// One rhythm cycle: true where a note sounds.
    public var onsets: [Bool] {
        var o = c
        var on = [UInt8](repeating: 0, count: 32)
        _ = gs_ostinato_onsets(&o, &on)
        return on.prefix(max(2, min(32, steps))).map { $0 != 0 }
    }
    /// The first `steps` sixteenths as a phrase, for drawing and the score.
    public func phrase(steps n: Int, bar: Int, scaleSize: Int) -> Phrase {
        var o = c, out = gs_phrase()
        gs_ostinato_phrase(&o, Int32(n), Int32(bar), Int32(scaleSize), &out)
        return Phrase(out)
    }
    /// After `stage` changes drawn from `seed`, and the last change's name.
    public func developed(seed: UInt32, stage: Int) -> (Ostinato, String) {
        var i = c, out = gs_ostinato()
        var what = [CChar](repeating: 0, count: 64)
        gs_ostinato_develop(&i, seed, Int32(stage), &out, &what, Int32(what.count))
        return (Ostinato(out), String(cString: what))
    }
}
