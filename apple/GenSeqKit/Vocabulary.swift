import Foundation
import GenSeqCore

/// Personal vocabulary (docs/ENSEMBLE.md §6): the profile of the phrases a person keeps, and how near a phrase is to
/// it. The generator's candidates are ranked by it; nothing is ruled out.
public struct Vocabulary: Sendable {
    let c: gs_profile
    public var phrases: Int { Int(c.phrases) }

    public init(_ phrases: [Phrase]) {
        var cs = phrases.map(\.c)
        var out = gs_profile()
        gs_profile_build(&cs, Int32(cs.count), &out)
        c = out
    }
    /// 0 alike; larger, less alike. 0 when nothing is kept.
    public func distance(_ p: Phrase) -> Float {
        var prof = c, x = p.c
        return gs_profile_distance(&prof, &x)
    }
    /// The nearest of the candidates.
    public func nearest(_ candidates: [Phrase]) -> Phrase? {
        candidates.min { distance($0) < distance($1) }
    }

    // What the profile says, in words.
    private func shares<T>(_ t: T, _ n: Int) -> [Float] { withUnsafeBytes(of: t) { Array($0.bindMemory(to: Float.self).prefix(n)) } }
    public var steps: String {
        let iv = shares(c.intervals, 15)
        let step = iv[6] + iv[8]                                    // a degree down or up
        let same = iv[7], leap = 1 - step - same
        return "\(Int((step * 100).rounded()))% steps, \(Int((leap * 100).rounded()))% leaps, \(Int((same * 100).rounded()))% repeated notes"
    }
    public var rhythm: String {
        let l = shares(c.lengths, 6)
        let names = ["sixteenths", "eighths", "dotted eighths", "quarters", "dotted quarters", "longer notes"]
        let top = l.indices.sorted { l[$0] > l[$1] }.prefix(2)
        return top.map { "\(names[$0]) \(Int((l[$0] * 100).rounded()))%" }.joined(separator: ", ")
            + ", \(String(format: "%.1f", c.density)) notes a bar, \(Int((c.silence * 100).rounded()))% silence"
    }
    public var register: String { "a span of \(String(format: "%.0f", c.range)) degrees, centred on degree \(String(format: "%.0f", c.centre))" }
    public var endings: String {
        let e = shares(c.endings, 7)
        let names = ["the tonic", "the second", "the third", "the fourth", "the fifth", "the sixth", "the seventh"]
        let top = e.indices.max { e[$0] < e[$1] } ?? 0
        return "mostly on \(names[top]) (\(Int((e[top] * 100).rounded()))%), \(Int((c.end_long * 100).rounded()))% on a long note"
    }
    public var repeats: String { "\(Int((c.repeats * 100).rounded()))% of bars repeat an earlier bar's rhythm" }
}
