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
    public init() {}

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
