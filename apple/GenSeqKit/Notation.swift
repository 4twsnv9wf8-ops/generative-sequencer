import Foundation
import GenSeqCore

/// A phrase written as notation (core notation.hpp): measures, values, ties, beams and spelled pitches.
/// A reading of the phrase, never its storage: times stay in ticks, and finer values can come later.
public struct Staff: Equatable, Sendable {
    public enum Value: Int, Sendable { case whole = 0, half, quarter, eighth, sixteenth, thirtySecond, sixtyFourth }
    public struct Event: Equatable, Sendable {
        public var at: Int, dur: Int
        public var rest: Bool, wholeRest: Bool
        public var value: Value, dots: Int
        public var tieStart: Bool, tieEnd: Bool
        public var letter: Int, octave: Int, alter: Int
        public var accidental: Int?              // shown: −2 … 2 (0 a natural)
        public var midi: Int, beam: Int?, source: Int?, measure: Int, vel: Int
        /// How many beams (or flags) the value has.
        public var beams: Int { max(0, value.rawValue - 2) }
        /// Diatonic steps from C4.
        public var step: Int { octave * 7 + letter - 28 }
    }
    public struct Measure: Equatable, Sendable {
        public var start: Int, length: Int, num: Int, den: Int, showTime: Bool
    }
    public var bass: Bool
    public var fifths: Int
    public var measures: [Measure]
    public var events: [Event]
    public var length: Int { measures.last.map { $0.start + $0.length } ?? 0 }

    public init?(_ p: Phrase, tonic: Int, scale: Int, registerBase: Int) {
        var c = p.c
        var ev = [gs_nevent](repeating: gs_nevent(), count: 1024)
        var ms = [gs_nmeasure](repeating: gs_nmeasure(), count: 128)
        var info = gs_ninfo()
        let n = Int(gs_notate(&c, Int32(tonic), Int32(scale), Int32(registerBase), &ev, Int32(ev.count), &ms, Int32(ms.count), &info))
        guard n >= 0 else { return nil }
        bass = info.clef == 1
        fifths = Int(info.fifths)
        measures = ms.prefix(Int(info.measures)).map { Measure(start: Int($0.start), length: Int($0.length), num: Int($0.num), den: Int($0.den), showTime: $0.show_time != 0) }
        events = ev.prefix(n).map { e in
            Event(at: Int(e.at), dur: Int(e.dur), rest: e.rest != 0, wholeRest: e.whole_rest != 0,
                  value: Value(rawValue: Int(e.type)) ?? .quarter, dots: Int(e.dots), tieStart: e.tie_start != 0, tieEnd: e.tie_end != 0,
                  letter: Int(e.letter), octave: Int(e.octave), alter: Int(e.alter), accidental: e.accidental == 99 ? nil : Int(e.accidental),
                  midi: Int(e.midi), beam: e.beam < 0 ? nil : Int(e.beam), source: e.source < 0 ? nil : Int(e.source), measure: Int(e.measure), vel: Int(e.vel))
        }
    }
}

/// Several phrases written together, as MusicXML or a standard MIDI file. Each repeats to the longest.
public enum Score {
    public struct Part {
        public var phrase: Phrase, registerBase: Int, name: String, channel: Int
        public init(phrase: Phrase, registerBase: Int, name: String, channel: Int) {
            self.phrase = phrase; self.registerBase = registerBase; self.name = name; self.channel = channel
        }
    }

    private static func withParts<R>(_ parts: [Part], _ body: (UnsafePointer<UnsafePointer<gs_phrase>?>, UnsafePointer<Int32>, UnsafePointer<UnsafePointer<CChar>?>, UnsafePointer<Int32>) -> R) -> R {
        let phrases = UnsafeMutablePointer<gs_phrase>.allocate(capacity: max(1, parts.count))
        for (i, p) in parts.enumerated() { (phrases + i).initialize(to: p.phrase.c) }
        let names = parts.map { strdup($0.name) }
        defer {
            phrases.deinitialize(count: parts.count); phrases.deallocate()
            for n in names { free(n) }
        }
        let ptrs: [UnsafePointer<gs_phrase>?] = (0..<parts.count).map { UnsafePointer(phrases + $0) }
        let regs = parts.map { Int32($0.registerBase) }, chans = parts.map { Int32($0.channel) }
        let cnames: [UnsafePointer<CChar>?] = names.map { $0.map { UnsafePointer($0) } }
        return ptrs.withUnsafeBufferPointer { pp in
            regs.withUnsafeBufferPointer { rp in
                cnames.withUnsafeBufferPointer { np in
                    chans.withUnsafeBufferPointer { cp in body(pp.baseAddress!, rp.baseAddress!, np.baseAddress!, cp.baseAddress!) }
                }
            }
        }
    }

    public static func musicXML(_ parts: [Part], tonic: Int, scale: Int, bpm: Double) -> String {
        guard !parts.isEmpty else { return "" }
        return withParts(parts) { p, r, n, _ in
            let size = Int(gs_score_musicxml(p, r, n, Int32(parts.count), Int32(tonic), Int32(scale), bpm, nil, 0))
            var buf = [CChar](repeating: 0, count: size + 1)
            gs_score_musicxml(p, r, n, Int32(parts.count), Int32(tonic), Int32(scale), bpm, &buf, Int32(buf.count))
            return String(cString: buf)
        }
    }

    /// A recorded performance (a MIDI file from the recorder) as a score: a part a voice. nil if it holds no notes.
    public static func musicXML(recording smf: Data, tonic: Int, scale: Int, beatsPerBar: Int, beatUnit: Int = 4) -> String? {
        let bytes = [UInt8](smf)
        var parts: Int32 = 0
        let size = Int(gs_score_recording_musicxml(bytes, Int32(bytes.count), Int32(tonic), Int32(scale), Int32(beatsPerBar), Int32(beatUnit), nil, 0, &parts))
        guard size > 0 else { return nil }
        var buf = [CChar](repeating: 0, count: size + 1)
        gs_score_recording_musicxml(bytes, Int32(bytes.count), Int32(tonic), Int32(scale), Int32(beatsPerBar), Int32(beatUnit), &buf, Int32(buf.count), &parts)
        return String(cString: buf)
    }

    public static func midiFile(_ parts: [Part], tonic: Int, scale: Int, bpm: Double) -> Data {
        guard !parts.isEmpty else { return Data() }
        return withParts(parts) { p, r, n, c in
            let size = Int(gs_score_midi(p, r, n, c, Int32(parts.count), Int32(tonic), Int32(scale), bpm, nil, 0))
            var buf = [UInt8](repeating: 0, count: size)
            gs_score_midi(p, r, n, c, Int32(parts.count), Int32(tonic), Int32(scale), bpm, &buf, Int32(buf.count))
            return Data(buf)
        }
    }

    /// The full score (docs/FORM.md, "The full score"): each section's tape (what the engine was given for it,
    /// `Sequencer.tape`) played offline from its start for its bars, every part on its channel, as one MusicXML file.
    /// `parts`: a name for each MIDI channel heard (1–16). A failure carries the engine's reason.
    public static func fullScore(sections: [(name: String, tape: String, bars: Int)], parts: [(channel: Int, name: String)]) -> Result<String, SceneError> {
        render(sections, parts, gs_render_score)
    }
    /// The same score laid out, to be drawn (the score view on Form).
    public static func fullScoreLayout(sections: [(name: String, tape: String, bars: Int)], parts: [(channel: Int, name: String)]) -> Result<FullScore, SceneError> {
        switch render(sections, parts, gs_render_score_layout) {
        case .failure(let e): return .failure(e)
        case .success(let json):
            guard let s = FullScore(json: json) else { return .failure(SceneError(message: "the score did not read")) }
            return .success(s)
        }
    }
    private typealias Renderer = (UnsafePointer<UnsafePointer<CChar>?>?, UnsafePointer<UnsafePointer<CChar>?>?, UnsafePointer<Int32>?, Int32,
                                  UnsafePointer<Int32>?, UnsafePointer<UnsafePointer<CChar>?>?, Int32, UnsafeMutablePointer<CChar>?, Int32) -> UnsafeMutablePointer<CChar>?
    private static func render(_ sections: [(name: String, tape: String, bars: Int)], _ parts: [(channel: Int, name: String)], _ f: Renderer) -> Result<String, SceneError> {
        let tapes = sections.map { strdup($0.tape) }, names = sections.map { strdup($0.name) }, pnames = parts.map { strdup($0.name) }
        defer { (tapes + names + pnames).forEach { free($0) } }
        let bars = sections.map { Int32($0.bars) }, chans = parts.map { Int32($0.channel) }
        let t: [UnsafePointer<CChar>?] = tapes.map { $0.map { UnsafePointer($0) } }
        let n: [UnsafePointer<CChar>?] = names.map { $0.map { UnsafePointer($0) } }
        let p: [UnsafePointer<CChar>?] = pnames.map { $0.map { UnsafePointer($0) } }
        var err = [CChar](repeating: 0, count: 512)
        guard let out = f(t, n, bars, Int32(sections.count), chans, p, Int32(parts.count), &err, Int32(err.count)) else {
            return .failure(SceneError(message: String(cString: err)))
        }
        defer { gs_free(out) }
        return .success(String(cString: out))
    }
}

/// The full score laid out (core notation.hpp, FullScore): measures through every section, and each part's staves
/// with chords, ties, beams and spelled pitches, aligned bar for bar. A reading for drawing; times in ticks.
public struct FullScore: Equatable, Sendable {
    public struct Section: Equatable, Sendable { public var name: String, bpm: Double }
    public struct Measure: Equatable, Sendable {
        public var start: Int, length: Int, num: Int, den: Int, fifths: Int, section: Int
        public var first: Bool, keyNew: Bool, timeNew: Bool
    }
    public struct Note: Equatable, Sendable {
        public var midi: Int, letter: Int, octave: Int, alter: Int
        public var accidental: Int?                 // shown: −2 … 2
        public var tieStart: Bool, tieEnd: Bool, staccato: Bool
        /// Diatonic steps from C4.
        public var step: Int { octave * 7 + letter - 28 }
    }
    public struct Event: Equatable, Sendable {
        public var at: Int, dur: Int, measure: Int
        public var value: Staff.Value, dots: Int
        public var rest: Bool, wholeRest: Bool
        public var beam: Int?
        public var notes: [Note]                    // low to high
        public var beams: Int { max(0, value.rawValue - 2) }
    }
    public struct Part: Equatable, Sendable {
        public var name: String
        public var staves: [(bass: Bool, events: [Event])]
        public static func == (a: Part, b: Part) -> Bool {
            a.name == b.name && a.staves.count == b.staves.count && zip(a.staves, b.staves).allSatisfy { $0.bass == $1.bass && $0.events == $1.events }
        }
    }
    public var sections: [Section]
    public var measures: [Measure]
    public var parts: [Part]

    init?(json: String) {
        guard let d = json.data(using: .utf8), let o = try? JSONSerialization.jsonObject(with: d) as? [String: Any],
              let ss = o["sections"] as? [[String: Any]], let ms = o["measures"] as? [[Int]], let ps = o["parts"] as? [[String: Any]] else { return nil }
        sections = ss.map { Section(name: $0["name"] as? String ?? "", bpm: ($0["bpm"] as? NSNumber)?.doubleValue ?? 80) }
        measures = ms.compactMap { m in
            m.count >= 9 ? Measure(start: m[0], length: m[1], num: m[2], den: m[3], fifths: m[4], section: m[5], first: m[6] != 0, keyNew: m[7] != 0, timeNew: m[8] != 0) : nil
        }
        parts = ps.map { p in
            let staves = (p["staves"] as? [[String: Any]] ?? []).map { st -> (bass: Bool, events: [Event]) in
                let evs = (st["events"] as? [[Any]] ?? []).compactMap { e -> Event? in
                    guard e.count >= 9 else { return nil }
                    let i = { (k: Int) in (e[k] as? NSNumber)?.intValue ?? 0 }
                    let notes = (e[8] as? [[Int]] ?? []).compactMap { n -> Note? in
                        n.count >= 8 ? Note(midi: n[0], letter: n[1], octave: n[2], alter: n[3], accidental: n[4] == 99 ? nil : n[4],
                                            tieStart: n[5] != 0, tieEnd: n[6] != 0, staccato: n[7] != 0) : nil
                    }
                    return Event(at: i(0), dur: i(1), measure: i(2), value: Staff.Value(rawValue: i(3)) ?? .quarter, dots: i(4),
                                 rest: i(5) != 0, wholeRest: i(6) != 0, beam: i(7) < 0 ? nil : i(7), notes: notes)
                }
                return ((st["bass"] as? NSNumber)?.intValue ?? 0 != 0, evs)
            }
            return Part(name: p["name"] as? String ?? "", staves: staves)
        }
    }
}
