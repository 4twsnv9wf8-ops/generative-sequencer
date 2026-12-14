import Foundation
import GenSeqKit

/// The Compose ensemble (docs/ENSEMBLE.md): the melody and up to seven players, each with its own technique,
/// source, MIDI channel and register. The ensemble is written as a scene; a change is handed to the engine at the
/// next bar line, and players that did not change play straight on.
enum Technique: Int, CaseIterable, Codable {
    case melody, tvoice, counter, canon, phase, harmony, process, second, ostinato, coincide, satie, markov, pulse, chords, drift

    var name: String { ["Melody", "T-voice", "Counter-line", "Canon", "Phase", "Harmonize", "Process", "Second melody", "Ostinato", "Coincidence", "Satie", "Markov", "Pulse", "Chords", "Drift"][rawValue] }
    var about: String {
        ["The line made on Line.",
         "Pärt: each note answered by a tone of the triad.",
         "A line against its source, by the rules of counterpoint.",
         "Its source again, later, at an interval of the key.",
         "Reich: a copy of its source drifts out of line and back.",
         "Its source in chords, three parts below it.",
         "Its source under a process: cells grow, or build up.",
         "A line of its own: a bass or a second melody.",
         "Frahm: a few notes in cycles that slowly develop.",
         "Sounds only where two players’ rhythms meet.",
         "Satie: its source as a motif, with silences between.",
         "Learns its source’s manner; plays a line of its own.",
         "Reich: a steady pulse in up to three breathing layers.",
         "Your chords, voice-led: the progression written on Line.",
         "Eno: notes, chords or your line that return, each at its own unequal period."][rawValue]
    }
    /// Players that play a phrase the app hands them (the others are made by the engine from their source).
    var holdsPhrase: Bool { self == .melody || self == .phase || self == .process || self == .second }
    /// Players whose material is their source's phrase, so the source must hold one.
    var needsPhraseSource: Bool { self == .phase || self == .process || self == .harmony || self == .satie }
    /// Players made from another player (the one they follow); the others play material of their own.
    var followsSource: Bool { ![.melody, .second, .ostinato, .coincide, .chords, .drift].contains(self) }
    /// Players silent until their source has a line (docs/STARTING_POINTS.md §6).
    var needsLine: Bool { needsPhraseSource || self == .tvoice || self == .counter || self == .canon }
    /// Added from "+" (the melody is always there).
    static let addable: [Technique] = [.chords, .ostinato, .pulse, .drift, .tvoice, .counter, .canon, .phase, .harmony, .process, .second, .coincide, .satie, .markov]
}

struct Player: Identifiable, Equatable, Codable {
    let id: Int                          // stable; 0 the melody
    var technique: Technique
    var name: String
    var source = 0                       // the player it follows
    var channel: Int                     // as it sounds (set live)
    let writtenChannel: Int              // as written in the scene, so the voice stays the same when it changes live
    var octave = 0                       // set live
    var gate: Int?                       // set live: the percent of each note's value that sounds (5 … 150); nil as written
    var muted = false
    var lane: Int?                       // its lane in ComposeModel.lanes, if it holds a phrase of its own
    // technique settings written in the scene
    var canonBeats = 2
    var canonOctave = -1                 // as made before intervals: whole octaves (kept for pieces saved so)
    var canonSteps: Int?                 // the interval from its source in scale steps (7 a seventh-note scale's octave); nil: canonOctave
    var canonInterval: Int { canonSteps ?? canonOctave * 7 }
    var tint = 0                         // 0 below, 1 above, 2 alternating
    var counterAbove = false
    var counterAll: Bool?                // written against everyone playing (nil: yes), else its source alone
    var againstAll: Bool { counterAll ?? true }
    var strictness = 1                   // 0 strict, 1 moderate, 2 free
    // Harmonize
    var harmony = ComposeModel.HarmonySettings()
    var reading: Phrase.Harmony?
    // Ostinato
    var ost = Ostinato()
    var ostSeed: UInt32 = 1
    var ostStage = 0
    var ostAuto = false
    var ostDirection = 1
    var ostRepeats = 4                   // rhythm cycles each stage plays
    var ostStagedAt = 0
    var ostStatus = ""
    var delayTime = 0                    // sixteenths between echoes (0: no delay)
    var delayRepeats = 2                 // echoes heard
    var delayMIDI = false                // the echoes written as notes (else: your own delay makes them)
    var pedalHeld = false                // a held pedal below, on its own voice
    var ostChords: Bool?                 // follows the Harmonize chords (nil: yes)
    var followsChords: Bool { ostChords ?? true }
    // Coincidence: its second source (the first is `source`), what it plays, and how near is a meeting
    var source2: Int?
    var coPitch: Int?                    // 0 the chord's root, below; 1 the higher note that met; 2 the lower
    var coNear: Bool?                    // within a thirty-second (else exactly together)
    var meetPitch: Int { coPitch ?? 0 }
    var near: Bool { coNear ?? false }
    static let meetPitches = ["Root, below", "Higher note", "Lower note"]
    // Satie: the manner (0 Gymnopédie, 1 Gnossienne, 2 Ogive) and how often a statement is developed
    var satieManner: Int?
    var satieDevelops: Int?              // 0 never, 1 sometimes, 2 often (nil: as the manner has it)
    var manner: Int { satieManner ?? 0 }
    var develops: Int { satieDevelops ?? [1, 2, 0][min(2, max(0, manner))] }
    static let manners = ["Gymnopédie", "Gnossienne", "Ogive"]
    static let developings = ["Never", "Sometimes", "Often"]
    // Markov: what it learns from, how far back it looks, how often it writes afresh, how often it strays
    var mkKeys: Bool?                    // learns from the keyboard, not its source
    var mkOrder: Int?                    // 1 or 2 notes back
    var mkChange: Int?                   // 0 loops, 1 slowly, 2 always new
    var mkNovelty: Int?                  // 0 never, 1 a little, 2 often
    var fromKeys: Bool { mkKeys ?? false }
    var order: Int { mkOrder ?? 2 }
    var change: Int { mkChange ?? 1 }
    var novelty: Int { mkNovelty ?? 1 }
    // Pulse: its layers (one to three); none written means one, as first made
    var pulseLayers: [PulseLayer]?
    var layers: [PulseLayer] { pulseLayers ?? [PulseLayer()] }
    // Pulse: held through the piece (on unless switched off): it plays on, unchanged, through every section
    var pulseHeld: Bool?
    var heldThrough: Bool { (technique == .pulse || technique == .drift) && (pulseHeld ?? true) }
    // Drift: its elements (one to four), each returning at its own period (docs/DRIFT.md)
    var driftElements: [DriftElement]?
    var elements: [DriftElement] { driftElements ?? Drift.defaults }
    // Chords: how it voices the written progression (docs/STARTING_POINTS.md §10)
    var chVoices: Int?                   // 3 … 6 (nil: 4), the bass included
    var chSpacing: Int?                  // 0 close, 1 open, 2 spread
    var chCommon: Int?                   // common tones kept: 0 loosely, 1 (nil), 2 firmly
    var chStrike: Int?                   // 0 held (nil), 1 struck each bar, 2 each beat
    var chTurn: Int?                     // Another voicing: the same chords from another position (0 …)
    // Phase: its pace, kept with the player and given to the engine live (the scene is written the same either way)
    var phPace: Double?                  // bars a step: the glide's length, or the wait between steps (nil: 4)
    var phRest: Double?                  // gliding: bars it stays in place after each step (nil: 4)
    var phSteps: Bool?                   // moves by whole steps at once (nil: glides)
    var pace: Double { phPace ?? 4 }
    var rest: Double { phRest ?? 4 }
    var bySteps: Bool { phSteps ?? false }
    var chordVoices: Int { chVoices ?? 4 }
    var spacing: Int { chSpacing ?? 0 }
    var commonTones: Int { chCommon ?? 1 }
    var strike: Int { chStrike ?? 0 }
    static let spacings = ["Close", "Open", "Spread"]
    static let commons = ["Loosely", "Kept", "Firmly"]
    static let strikes = ["Held", "Each bar", "Each beat"]
    static let changes = ["Loops", "Slowly", "Always new"]
    static let novelties = ["Never", "A little", "Often"]

    /// The ostinato as it plays now: at its stage of development, with the delay counted in.
    var ostinatoNow: Ostinato {
        var o = ostStage == 0 ? ost : ost.developed(seed: ostSeed, stage: ostStage).0
        o.delaySteps = delayTime
        o.delayRepeats = delayTime > 0 ? delayRepeats : 0
        return o
    }

    static let strictnesses = ["Strict", "Moderate", "Free"]
    static let canonReach = 14                                       // two octaves, either way, in a seven-note scale
    /// An interval of `steps` scale steps by name, in a scale of `size` notes: unison, 2nd … 7th, octave, 9th … 14th,
    /// 2 octaves. In a scale of another size a step is not a named interval, so it is counted: "3 steps".
    static func intervalName(_ steps: Int, _ size: Int) -> String {
        let n = abs(steps)
        if n == 0 { return "unison" }
        guard size == 7 else { return n % size == 0 ? (n == size ? "octave" : "\(n / size) octaves") : "\(n) step\(n == 1 ? "" : "s")" }
        switch n {
        case 7: return "octave"
        case 14: return "2 octaves"
        default:
            let k = n + 1
            return "\(k)" + (k == 2 ? "nd" : k == 3 ? "rd" : "th")
        }
    }

    /// Kept between launches: everything but the harmony's reading, which is made again from the melody.
    private enum CodingKeys: String, CodingKey {
        case id, technique, name, source, channel, writtenChannel, octave, gate, muted, lane, canonBeats, canonOctave, canonSteps, tint,
             counterAbove, counterAll, strictness, harmony, ost, ostSeed, ostStage, ostAuto, ostDirection, ostRepeats, delayTime,
             delayRepeats, delayMIDI, pedalHeld, ostChords, source2, coPitch, coNear, satieManner, satieDevelops, mkKeys,
             mkOrder, mkChange, mkNovelty, pulseLayers, pulseHeld, driftElements, chVoices, chSpacing, chCommon, chStrike, chTurn,
             phPace, phRest, phSteps
    }

    /// The ids of its voices in the scene; the first is the one others follow.
    var voiceIds: [String] {
        switch technique {
        case .melody: return ["phrase"]
        case .harmony: return ["p\(id)u", "p\(id)m", "p\(id)b"]
        case .ostinato: return ["p\(id)"] + (delayMIDI && delayTime > 0 ? ["p\(id)e"] : []) + (pedalHeld ? ["p\(id)p"] : [])
        case .pulse: return layers.indices.map { Pulse.voiceId(id, $0) }
        case .drift: return elements.indices.map { Drift.voiceId(id, $0) }
        default: return ["p\(id)"]
        }
    }
}

/// What an arrangement (and so its sections) has in place of the piece's chords (docs/SECTION_HARMONY.md). Nil, where
/// this is held, means the piece's chords: every piece, arrangement, section and passage made before reads so.
enum OwnChords: Codable, Equatable {
    case own([ChordSpan])      // its own progression, in its own key: a replacement, or a copy of the piece's changed
    case keyOnly               // no written chords: the key alone
}

/// One chord of the progression written on Line (docs/STARTING_POINTS.md §4, §10): the chord, as the engine reads it
/// ("1" … "7" the scale's own, "bVII", "V7" …), its length, and, if the musician says, its shape, inversion and
/// bass; what is not said, voice leading decides. Numerals are relative to the key, so a key move moves them.
/// A meter: a count of quarters (2/4 … 9/4) or of eighths (5/8, 6/8, 7/8, 9/8, 12/8). Eighths are grouped in threes,
/// the last group or two of two (7/8 is 3 + 2 + 2), so 6/8 is two beats where 3/4 is three.
struct Meter: Hashable, Codable, Sendable {
    var count: Int
    var unit: Int
    static let common = Meter(count: 4, unit: 4)
    static let quarters = Array(2...9).map { Meter(count: $0, unit: 4) }
    static let eighths = [5, 6, 7, 9, 12].map { Meter(count: $0, unit: 8) }
    static let all = quarters + eighths
    /// The bar in quarter notes (7/8: 3.5), in sixteenths (7/8: 14) and in phrase ticks.
    var quarters: Double { Double(count) * 4 / Double(unit) }
    var sixteenths: Int { count * 16 / unit }
    var ticks: Int { count * Phrase.tpq * 4 / unit }
    /// One of the meter's units in phrase ticks: a quarter or an eighth.
    var unitTicks: Int { Phrase.tpq * 4 / unit }
    var label: String { "\(count)/\(unit)" }
    /// For VoiceOver: "5 beats in a bar", "6 eighths in a bar".
    static func spoken(_ m: Meter) -> String { m.unit == 8 ? "\(m.count) eighths in a bar" : "\(m.count) beats in a bar" }
    /// The nearest meter offered (an unknown unit read as quarters).
    static func of(_ count: Int, _ unit: Int) -> Meter {
        let u = unit == 8 ? 8 : 4
        let list = u == 8 ? eighths : quarters
        return list.min { abs($0.count - count) < abs($1.count - count) } ?? common
    }
}

struct ChordSpan: Codable, Equatable, Identifiable, Hashable {
    var id = UUID()
    var symbol: String
    var beats: Int                       // in quarters
    var eighths: Int? = nil              // in eighths, where written in a meter of eighths (it wins over beats)
    var shape: String?                   // "seventh", "sus2", "sus4", "add9", "six" (nil: as the symbol has it)
    var inversion: Int?                  // 0 root position, 1 first, 2 second, 3 third (nil: let it choose)
    var bass: Int?                       // a bass note other than the chord's: a scale degree, 0 the tonic
    static let shapes: [(String?, String)] = [(nil, "Triad"), ("seventh", "7"), ("sus2", "sus2"), ("sus4", "sus4"), ("add9", "add9"), ("six", "6")]
    static let inversions = ["Root", "First", "Second", "Third"]

    /// The scene's progression item: the chord, its length in beats, and what the musician said about it.
    init(symbol: String, beats: Int, shape: String? = nil, inversion: Int? = nil, bass: Int? = nil) {
        self.symbol = symbol; self.beats = beats; self.shape = shape; self.inversion = inversion; self.bass = bass
    }
    /// A chord `n` of the meter's units long (quarters, or eighths).
    init(symbol: String, length n: Int, unit: Int, bass: Int? = nil) {
        self.init(symbol: symbol, beats: 1, bass: bass)
        setLength(n, unit: unit)
    }
    /// Its length in the meter's units: quarters, or eighths in 6/8 and the like.
    func length(unit: Int) -> Int {
        if unit == 8 { return max(1, eighths ?? beats * 2) }
        return max(1, eighths.map { ($0 + 1) / 2 } ?? beats)
    }
    mutating func setLength(_ n: Int, unit: Int) {
        if unit == 8 { eighths = max(1, n); beats = max(1, (n + 1) / 2) } else { beats = max(1, n); eighths = nil }
    }
    /// Its length in quarter notes.
    var quarters: Double { eighths.map { Double(max(1, $0)) / 2 } ?? Double(max(1, beats)) }
    func item() -> [String: Any] {
        let length = eighths.map { String(format: "%.1f", Double(max(1, $0)) / 2) } ?? "\(max(1, beats))"
        var o: [String: Any] = ["chord": symbol, "duration": "\(length) beats"]
        if let shape { o["type"] = shape }
        if let inversion { o["inversion"] = inversion }
        if let bass { o["bass"] = bass + 1 }
        return o
    }
}

/// One player listening to another, one way only (docs/ENSEMBLE.md, "Relationships"). The listener responds to
/// the other's notes: it makes room (thins out, or softens where it has no rhythm of its own to thin) or swells
/// (plays louder) while the other plays, a little or much. Written as an envelope the other's notes trigger, routed
/// to the listener: neither player's own writing changes, so neither is played afresh.
struct Relation: Codable, Equatable, Hashable {
    enum Kind: Int, Codable, CaseIterable {
        case makesRoom, swells
        var name: String { ["Makes room", "Swells"][rawValue] }
        func phrase(_ other: String) -> String { ["makes room for \(other)", "swells with \(other)"][rawValue] }
    }
    var listener: Int                    // the player that responds
    var to: Int                          // the player it listens to
    var kind: Kind
    var much = false
    static let max = 12                  // the engine's envelopes are sixteen
}

enum EnsembleScene {
    /// The scene's voices before the players: the melody, the keyboard and the take (indices 0, 1, 2 always).
    static let fixed: [[String: Any]] = [
        ["id": "phrase", "name": "Melody", "engine": "steps", "port": 0, "channel": 1, "step": "1/16",
         "register": "A4", "range": ["A2", "A6"], "pattern": ["pitch": [0], "rhythm": "x..............."]],
        ["id": "keys", "name": "Keyboard", "engine": "live", "port": 7, "channel": 1, "live": ["range": ["C0", "C8"]]],
        ["id": "take", "name": "Take", "engine": "steps", "port": 0, "channel": 16, "step": "1/16", "muted": true,
         "register": "A4", "range": ["C0", "C8"], "pattern": ["pitch": [0], "rhythm": "."]],
    ]

    static func json(_ players: [Player], meter: Meter = .common, tonic: Int = 9, scale: String = "aeolian", lines: [Int: Phrase] = [:],
                     relations: [Relation] = [], automation: [[String: Any]] = [], extra: [[String: Any]] = [],
                     progression: [ChordSpan]? = nil) -> String {
        let timeline = !(progression ?? []).isEmpty
        var voices = fixed
        let others = against(players)
        // phrases are in seven degrees; the scene's players read the key's own, so in a scale of another size each
        // note goes as the melody plays it: at the scale's nearest note (docs/SCALES.md)
        var lines = lines
        if let i = ComposeModel.scaleIndex(scale), Sequencer.scaleSteps(i).count != 7 {
            for (k, ph) in lines {
                var q = ph
                for j in q.notes.indices { q.notes[j].degree = Sequencer.phraseDegree(q.notes[j].degree, in: i) }
                lines[k] = q
            }
        }
        for p in players where p.technique != .melody { voices += self.voices(p, players, others[p.id] ?? [], line: lines[p.id], timeline: timeline, bar: meter.ticks) }
        voices += extra
        let silent = Set(players.filter(\.muted).flatMap(\.voiceIds))       // muted from the first note, not once set live
        for i in voices.indices {
            if let id = voices[i]["id"] as? String, silent.contains(id) { voices[i]["muted"] = true }
        }
        var scene: [String: Any] = ["schemaVersion": 1, "name": "Compose", "seed": "0x5eed0100", "tempo": 80,
                                    "tonic": ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][((tonic % 12) + 12) % 12], "scale": scale, "beatsPerBar": meter.count, "voices": voices]
        if meter.unit == 8 { scene["beatUnit"] = 8 }
        // an external delay the ostinatos are played through: the engine predicts its echoes
        let sent = players.filter { $0.technique == .ostinato && $0.delayTime > 0 && !$0.delayMIDI }
        if let d = sent.first {
            scene["delay"] = ["time": "\(d.delayTime)/16", "feedback": 0.45, "level": 0.65, "voices": sent.map { "p\($0.id)" }]
        }
        var mod = modulation(relations, players, written: Set(voices.compactMap { $0["id"] as? String })) ?? ["sources": [Any](), "routes": [Any]()]
        var cc: [Any] = []
        for p in players where p.technique == .pulse {
            let b = Pulse.breaths(p)
            mod["sources"] = (mod["sources"] as? [Any] ?? []) + b.sources
            mod["routes"] = (mod["routes"] as? [Any] ?? []) + b.routes
            cc += b.cc
        }
        if !((mod["routes"] as? [Any]) ?? []).isEmpty || !cc.isEmpty { scene["modulation"] = mod }
        if !cc.isEmpty { scene["cc"] = cc }
        if !automation.isEmpty { scene["automation"] = automation }
        // the chords written on Line: the scene's harmonic timeline (no block without them, as before)
        if let progression, timeline { scene["harmony"] = ["mode": "progression", "progression": progression.map { $0.item() }] }
        guard let d = try? JSONSerialization.data(withJSONObject: scene, options: [.sortedKeys]) else { return "{}" }
        return String(decoding: d, as: UTF8.self)
    }

    /// Players whose rhythm the engine draws step by step, so a density can thin it; the others follow their
    /// sources' notes, and make room by playing softer.
    static func thins(_ t: Technique) -> Bool { [.melody, .phase, .process, .second, .ostinato, .satie, .markov].contains(t) }

    /// The relations as modulation: one envelope for each player listened to, triggered by its notes; a route from it
    /// to each of the listener's voices. Only voices written in the scene are named.
    static func modulation(_ relations: [Relation], _ players: [Player], written: Set<String>) -> [String: Any]? {
        var sources: [[String: Any]] = [], routes: [[String: Any]] = []
        var env: [Int: String] = [:]
        for r in relations.prefix(Relation.max) {
            guard let a = players.first(where: { $0.id == r.to }), let b = players.first(where: { $0.id == r.listener }),
                  let trig = a.voiceIds.first, written.contains(trig) else { continue }
            let targets = b.voiceIds.filter { written.contains($0) }
            guard !targets.isEmpty else { continue }
            let src = env[a.id] ?? {
                let id = "l\(a.id)"
                sources.append(["id": id, "shape": "envelope", "trigger": trig, "on": "notes", "attack": "0", "hold": "1/8", "decay": "1/2"])
                env[a.id] = id
                return id
            }()
            for v in targets {
                switch r.kind {
                case .makesRoom where thins(b.technique):
                    routes.append(["from": src, "to": "density", "voice": v, "depth": r.much ? -0.45 : -0.25])
                case .makesRoom:
                    routes.append(["from": src, "to": "velocity", "voice": v, "depth": r.much ? -0.45 : -0.25])
                case .swells:
                    routes.append(["from": src, "to": "velocity", "voice": v, "depth": r.much ? 0.3 : 0.15])
                }
            }
        }
        return routes.isEmpty ? nil : ["sources": sources, "routes": routes]
    }

    private static func steps(_ id: String, _ name: String, _ ch: Int, _ reg: String, _ range: [String], degree: Int = 0) -> [String: Any] {
        ["id": id, "name": name, "engine": "steps", "port": 0, "channel": ch, "step": "1/16", "register": reg, "range": range,
         "pattern": ["pitch": [degree], "rhythm": "x..............."]]
    }

    /// The lines each counter-line is written against besides its source: up to three other players, a second
    /// melody, the harmony (its bass below, its top above) and an ostinato first; never one that already sounds
    /// after it, which would make the scene go round in a circle.
    static func against(_ players: [Player]) -> [Int: [String]] {
        var after: [Int: Set<Int>] = [:]                                      // player → the players it sounds after
        for p in players where [.tvoice, .counter, .canon].contains(p.technique) { after[p.id, default: []].insert(p.source) }
        for p in players where p.technique == .coincide {
            after[p.id, default: []].insert(p.source)
            if let b = p.source2 { after[p.id, default: []].insert(b) }
        }
        func reaches(_ a: Int, _ b: Int) -> Bool {
            var seen: Set<Int> = [], todo = [a]
            while let x = todo.popLast() {
                if x == b { return true }
                if seen.insert(x).inserted { todo += after[x] ?? [] }
            }
            return false
        }
        let rank: [Technique: Int] = [.second: 0, .harmony: 1, .ostinato: 2, .melody: 3, .counter: 4, .tvoice: 5, .canon: 6,
                                      .process: 7, .phase: 8]
        let order = players.sorted { (rank[$0.technique] ?? 9, $0.id) < (rank[$1.technique] ?? 9, $1.id) }
        var out: [Int: [String]] = [:]
        for p in players where p.technique == .counter && p.againstAll {
            var ids: [String] = []
            for q in order where q.id != p.id && q.id != p.source && ids.count < 3 && !reaches(q.id, p.id) {
                ids.append(q.technique == .harmony ? (p.counterAbove ? "p\(q.id)u" : "p\(q.id)b") : q.voiceIds[0])
                after[p.id, default: []].insert(q.id)
            }
            out[p.id] = ids
        }
        return out
    }

    /// A phrase as a motif: its notes (the highest where several begin together) and rests, in sixteenths, times
    /// `stretch`; at most 48 events, none longer than 64 sixteenths.
    static func motif(_ ph: Phrase, stretch: Int) -> (notes: [Any], durations: [Int])? {
        let six = max(1, Phrase.tpq / 4)
        var byStart: [Int: Phrase.Note] = [:]
        for n in ph.notes where n.at >= 0 && n.at < ph.length {
            if let o = byStart[n.at], o.degree >= n.degree { continue }
            byStart[n.at] = n
        }
        let starts = byStart.keys.sorted()
        guard !starts.isEmpty else { return nil }
        var notes: [Any] = [], durs: [Int] = []
        func put(_ x: Any, _ ticks: Int) {
            let d = Int((Double(ticks) / Double(six)).rounded()) * stretch
            guard d > 0, notes.count < 48 else { return }
            notes.append(x); durs.append(min(64, d))
        }
        if starts[0] > 0 { put(NSNull(), starts[0]) }
        for (k, at) in starts.enumerated() {
            let n = byStart[at]!
            let next = k + 1 < starts.count ? starts[k + 1] : ph.length
            let sound = min(n.len, next - at)
            if sound * 2 >= next - at { put(n.degree, next - at) }          // a note, held to the next
            else { put(n.degree, sound); put(NSNull(), next - at - sound) }
        }
        guard notes.contains(where: { !($0 is NSNull) }) else { return nil }
        return (notes, durs)
    }

    /// A Satie player, in its manner: its source's line as a motif (or, with none yet, one of its own).
    private static func satie(_ p: Player, _ ch: Int, _ line: Phrase?) -> [String: Any] {
        let m = min(2, max(0, p.manner))
        let stretch = [2, 1, 2][m]
        var mo: [String: Any] = ["develop": [0.0, 0.5, 0.9][min(2, max(0, p.develops))], "drift": 0.0, "transpose": 2]
        if let line, let x = motif(line, stretch: stretch) { mo["notes"] = x.notes; mo["durations"] = x.durations }
        else { mo["generate"] = 6; mo["finalHold"] = 8 }
        var v: [String: Any] = ["id": "p\(p.id)", "name": p.name, "engine": "motif", "port": 0, "channel": ch, "step": "1/16",
                                "gate": 0.97, "chordFollow": "key"]
        switch m {
        case 0:   // Gymnopédie: slow, long silences, light development, a few ornaments
            mo["form"] = "A A' A A'"
            mo["weights"] = ["transposition": 3, "extension": 1, "ornamentation": 2, "fragmentation": 1]
            mo["silence"] = [12, 24]
            v["register"] = "A4"; v["range"] = ["E4", "A5"]; v["velocity"] = [50, 66]
            v["ornament"] = ["mode": "ornamental", "rate": 0.12, "length": "1/16"]
            v["humanize"] = ["timing": 10, "drift": 0.6, "velocity": 5]
        case 1:   // Gnossienne: in pairs, short silences, modal ornaments
            mo["form"] = "A A A' A'"
            mo["weights"] = ["transposition": 2, "extension": 2, "fragmentation": 1, "ornamentation": 3, "diminution": 1, "augmentation": 1]
            mo["silence"] = [2, 8]
            v["register"] = "A4"; v["range"] = ["E4", "A5"]; v["velocity"] = [48, 64]
            v["ornament"] = ["mode": "modal", "rate": 0.3, "length": "1/16", "resolution": "phrase"]
            v["humanize"] = ["timing": 8, "drift": 0.5, "velocity": 4]
        default:  // Ogive: the line restated, each time scored differently: octaves, full chords, thin, full
            mo["form"] = "A"
            mo["weights"] = ["transposition": 1, "augmentation": 1, "reharmonization": 2]
            mo["silence"] = [4, 8]
            mo["textures"] = [["chord": [0, -7], "velocity": 42], ["chord": [0, -2, -4, -7, -9, -14], "velocity": 94],
                              ["chord": [0, -4, -7], "velocity": 30], ["chord": [0, -2, -4, -7, -9, -14], "velocity": 94]]
            v["register"] = "A4"; v["range"] = ["A3", "A5"]; v["velocity"] = [60, 72]
        }
        v["motif"] = mo
        return v
    }

    private static func voices(_ p: Player, _ all: [Player], _ others: [String] = [], line: Phrase? = nil, timeline: Bool = false, bar: Int = 4 * Phrase.tpq) -> [[String: Any]] {
        let src = all.first { $0.id == p.source }?.voiceIds.first ?? "phrase"
        let ch = p.writtenChannel
        switch p.technique {
        case .melody: return []
        case .tvoice:
            let pos = [[-1], [1], [-1, 1]][p.tint]
            return [["id": "p\(p.id)", "name": p.name, "engine": "tintinnabuli", "port": 0, "channel": ch,
                     "register": "A3", "range": ["E3", "A5"],
                     "tintinnabuli": ["source": src, "positions": pos, "duration": "source", "velocity": 0.8]]]
        case .counter:
            return [["id": "p\(p.id)", "name": p.name, "engine": "counterpoint", "port": 0, "channel": ch, "step": "1/4",
                     "register": p.counterAbove ? "A4" : "A3", "range": p.counterAbove ? ["E4", "A5"] : ["C3", "E4"], "velocity": [62, 62],
                     "counterpoint": ["source": src, "sources": others, "position": p.counterAbove ? "above" : "below",
                                      "strictness": ["strict", "moderate", "free"][p.strictness], "velocity": 0.85]]]
        case .canon:
            var cn: [String: Any] = ["source": src, "delay": "\(p.canonBeats) beats"]
            if let st = p.canonSteps { cn["interval"] = st } else { cn["octave"] = p.canonOctave }   // in the key's own steps
            return [["id": "p\(p.id)", "name": p.name, "engine": "canon", "port": 0, "channel": ch, "range": ["A1", "A6"], "canon": cn]]
        case .phase:
            var v = steps("p\(p.id)", p.name, ch, "A4", ["A2", "A6"])
            v["phasing"] = ["mode": "continuous", "manual": true, "curve": "smooth", "transition": "4 bars", "hold": "4 bars", "after": "continue"]
            return [v]
        case .process: return [steps("p\(p.id)", p.name, ch, "A5", ["A3", "A7"])]
        case .ostinato:
            var v = [steps("p\(p.id)", p.name, ch, "A3", ["A0", "A6"])]
            if timeline && p.followsChords { v[0]["chordFollow"] = "root" }   // the written chords: its notes move with each root
            if p.delayMIDI && p.delayTime > 0 {
                v.append(["id": "p\(p.id)e", "name": p.name + ": echoes", "engine": "echo", "port": 0, "channel": ch, "range": ["A0", "A6"],
                          "echo": ["source": "p\(p.id)", "time": "\(p.delayTime)/16", "repeats": p.delayRepeats, "feedback": 0.6]])
            }
            if p.pedalHeld {
                v.append(["id": "p\(p.id)p", "name": p.name + ": pedal", "engine": "drone", "port": 0, "channel": ch,
                          "register": "A1", "range": ["E1", "D2"], "velocity": [58, 58], "drone": ["mode": "bass"]])
            }
            return v
        case .second: return [steps("p\(p.id)", p.name, ch, "A3", ["A1", "A5"], degree: -7)]
        case .satie: return [satie(p, ch, line)]
        case .pulse: return p.layers.indices.map { Pulse.voice(p, $0, ch, line: line) }
        case .drift: return p.elements.indices.map { Drift.voice(p, $0, ch, line: line, bar: bar) }
        case .chords:
            // the timeline's chords voiced with voice leading; Another voicing moves the range it starts from
            let shift = [0, 4, -3, 7, -5][((p.chTurn ?? 0) % 5 + 5) % 5]
            let low = 48 + shift, high = 76 + shift
            var cs: [String: Any] = ["voices": p.chordVoices, "chord": "harmony", "bass": "root",
                                     "spacing": ["close", "open", "spread"][min(2, max(0, p.spacing))],
                                     "commonTones": [0.3, 0.8, 1.0][min(2, max(0, p.commonTones))]]
            if p.strike == 1 { cs["retriggerBars"] = 1 }
            if p.strike == 2 { cs["parts"] = Array(repeating: "x", count: p.chordVoices) }
            let name = { (m: Int) in ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][m % 12] + "\(m / 12 - 1)" }
            cs["bassRange"] = [name(low - 16), name(low + 2)]
            return [["id": "p\(p.id)", "name": p.name, "engine": "chords", "port": 0, "channel": ch, "step": "1/4",
                     "register": "C4", "range": [name(low), name(high)], "velocity": [52, 64], "chords": cs]]
        case .markov:
            var mk: [String: Any] = ["order": p.order, "rhythmOrder": 1, "change": [0.0, 0.25, 1.0][min(2, max(0, p.change))],
                                     "novelty": [0.0, 0.08, 0.25][min(2, max(0, p.novelty))], "length": 16,
                                     "from": p.fromKeys ? "keys" : src, "listen": true]
            if p.change == 0 { mk["length"] = 8 }
            // its source's line as written, learned before it starts, so it plays in that manner from the first bar
            // (then it goes on learning from what its source sounds); in eighths, its own step
            if let line, let x = motif(line, stretch: 1) {
                mk["learn"] = [["notes": x.notes, "durations": x.durations.map { max(1, min(8, ($0 + 1) / 2)) }]]
            }
            return [["id": "p\(p.id)", "name": p.name, "engine": "markov", "port": 0, "channel": ch, "step": "1/8",
                     "register": "A4", "range": ["E3", "A5"], "velocity": [56, 72], "markov": mk]]
        case .coincide:
            // written only when it has two different players to listen to
            guard let b = p.source2, b != p.source, all.contains(where: { $0.id == p.source }),
                  let bv = all.first(where: { $0.id == b })?.voiceIds.first else { return [] }
            let root = p.meetPitch == 0
            var co: [String: Any] = ["sources": [src, bv], "pitch": ["root", "higher", "lower"][p.meetPitch], "length": "1/8"]
            if p.near { co["tolerance"] = "1/32" }
            return [["id": "p\(p.id)", "name": p.name, "engine": "coincide", "port": 0, "channel": ch, "step": "1/16",
                     "register": root ? "A2" : "A4", "range": root ? ["E1", "E3"] : ["A2", "A6"], "coincide": co]]
        case .harmony:
            return [steps("p\(p.id)u", p.name + ": upper", ch, "A4", ["C3", "A5"], degree: -2),
                    steps("p\(p.id)m", p.name + ": middle", ch, "A4", ["G2", "E5"], degree: -5),
                    steps("p\(p.id)b", p.name + ": bass", ch, "A4", ["A1", "C4"], degree: -14)]
        }
    }
}

/// A Pulse player's layer (docs/PULSE.md): its division of the beat, its figure, what it plays, its accents and its
/// breath. Each layer is one steady voice; its breath a drawn modulation source on that voice alone.
struct PulseLayer: Codable, Equatable {
    var division = 0                     // Pulse.divisions
    var figure = 0                       // Pulse.figures
    var pitches = 0                      // 0 one tone, 1 its source's line, 2 the harmony, 3 its own notes
    var tone: Int?                       // one tone: the scale degree it plays (0 the tonic; nil: the tonic)
    var chordTone: Int?                  // the harmony: 0 the chord's root, 1 its third, 2 its fifth (nil: root)
    var notes: [Int]?                    // its own notes: a cycle of scale degrees, one to each pulse that sounds
    var voicing = 0                      // 0 one note, 1 with its fifth, 2 a triad
    var octave = 0                       // −2 … 2 from the layer's register
    var accent = 4                       // an accent every n of its pulses (0: none)
    var breath = 1                       // Pulse.breathShapes (0: none)
    var breathPulses = 32                // the breath's length, in its own pulses
    var depth = 1                        // 0 light, 1 medium, 2 deep
    var onGate = false                   // the breath lengthens and shortens the notes, else it swells and fades them
    var offset = 0                       // its figure begun this many pulses later (interlock)
    var drawn: [[Double]]?               // a breath drawn by hand: [[at, value], …], in place of the shape
    var moves: Int?                      // where the breath goes (Pulse.destinations); none written: as onGate says
    var destination: Int { moves ?? (onGate ? 1 : 0) }
}

enum Pulse {
    /// A Pulse player's id, the same in every section and arrangement, so its voices are the same voices
    /// everywhere and play on untouched across every change. Up to four Pulse players (docs/STARTING_POINTS.md
    /// D4), each with its own; the first is 60, as when there was one.
    static let reservedId = 60
    static let reservedIds = 60...63
    static let maxLayers = 3
    /// Voices a scene may hold for the players: the engine's sixteen, less the three of the ensemble's own and one
    /// kept for the drone a Suspend brings in.
    static let voiceRoom = 16 - 3 - 1
    static func voicesUsed(_ players: [Player]) -> Int { players.reduce(0) { $0 + $1.voiceIds.count } }
    struct Division { let name: String; let step: String; let num: Int; let den: Int; let perBeat: String }
    /// Each a whole-note fraction; 6,720 ticks a quarter divide exactly by all of them.
    static let divisions: [Division] = [
        Division(name: "Eighths", step: "1/8", num: 1, den: 8, perBeat: "2"),
        Division(name: "Triplet eighths", step: "1/12", num: 1, den: 12, perBeat: "3"),
        Division(name: "Sixteenths", step: "1/16", num: 1, den: 16, perBeat: "4"),
        Division(name: "Quintuplets", step: "1/20", num: 1, den: 20, perBeat: "5"),
        Division(name: "Sextuplets", step: "1/24", num: 1, den: 24, perBeat: "6"),
        Division(name: "Septuplets", step: "1/28", num: 1, den: 28, perBeat: "7"),
        Division(name: "Quarters", step: "1/4", num: 1, den: 4, perBeat: "1"),
        Division(name: "Dotted quarters", step: "3/8", num: 3, den: 8, perBeat: "⅔"),
        Division(name: "Halves", step: "1/2", num: 1, den: 2, perBeat: "½"),
    ]
    /// Figures on the pulse: 1 a note, 0 a rest, one pulse each.
    static let figures: [(name: String, cells: [Int])] = [
        ("Every pulse", [1]),
        ("Every other", [1, 0]),
        ("Two and a rest", [1, 1, 0]),
        ("Three, two, one", [1, 1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0]),
        ("Five in eight", [1, 1, 0, 1, 1, 0, 1, 0]),
    ]
    static let breathShapes: [(name: String, points: [[Double]])] = [
        ("None", []),
        ("Swell", [[0, -1], [0.5, 1]]),
        ("Rise, fall slowly", [[0, -1], [0.2, 1]]),
        ("Swell, then quiet", [[0, -1], [0.25, 1], [0.5, -1]]),
    ]
    static let breathLengths = [8, 12, 16, 24, 32, 48, 64, 96, 128]
    static let accents = [0, 2, 3, 4, 5, 6, 7, 8]
    static let pitchSources = ["One tone", "Its source’s line", "The harmony", "Its own notes"]
    static let chordTones = ["Root", "Third", "Fifth"]
    /// The degrees a layer's own notes may be chosen from: an octave below the tonic to an octave above.
    static let noteRange = -7...7
    static let maxNotes = 16
    /// A layer's own notes, as written or, if none, the tonic alone.
    static func ownNotes(_ l: PulseLayer) -> [Int] { (l.notes ?? []).isEmpty ? [0] : Array(l.notes!.prefix(maxNotes)) }
    static let voicings = ["One note", "With its fifth", "A triad"]

    static func voiceId(_ player: Int, _ layer: Int) -> String { layer == 0 ? "p\(player)" : "p\(player)l\(layer)" }
    static func breathId(_ player: Int, _ layer: Int) -> String { "b\(player)l\(layer)" }
    /// A length in a layer's pulses as a duration: n × its division.
    static func duration(_ pulses: Int, _ d: Division) -> String { "\(pulses * d.num)/\(d.den)" }

    static func voice(_ p: Player, _ k: Int, _ ch: Int, line: Phrase?) -> [String: Any] {
        let l = p.layers[k]
        let d = divisions[min(divisions.count - 1, max(0, l.division))]
        let stack = [[0], [0, 4], [0, 2, 4]][min(2, max(0, l.voicing))]
        func voiced(_ x: Int) -> Any { stack.count == 1 ? x as Any : stack.map { x + $0 } as Any }
        var color: [Any] = [voiced(0)]
        switch l.pitches {
        case 0: color = [voiced(l.tone ?? 0)]
        case 2: color = [voiced([0, 2, 4][min(2, max(0, l.chordTone ?? 0))])]
        case 3: color = ownNotes(l).map(voiced)
        default: break
        }
        if l.pitches == 1, let line, let m = EnsembleScene.motif(line, stretch: 1) {
            let degrees = m.notes.compactMap { $0 as? Int }
            if !degrees.isEmpty { color = degrees.prefix(32).map { x in stack.count == 1 ? x as Any : stack.map { x + $0 } as Any } }
        }
        let cells = figures[min(figures.count - 1, max(0, l.figure))].cells
        let talea: [Any] = cells.map { $0 == 1 ? 1 as Any : "r1" as Any }
        var iso: [String: Any] = ["color": color, "talea": talea]
        // begun n pulses later: the figure's last n pulses come first
        if !cells.isEmpty, l.offset % cells.count != 0 { iso["taleaRotation"] = cells.count - l.offset % cells.count }
        if l.accent > 1 { iso["accents"] = [100] + Array(repeating: 70, count: l.accent - 1) }
        let reg = ["A1", "A2", "A3", "A4", "A5"][min(4, max(0, 2 + l.octave))]
        return ["id": voiceId(p.id, k), "name": k == 0 ? p.name : "\(p.name): layer \(k + 1)", "engine": "isorhythm", "port": 0,
                "channel": ch, "step": d.step, "steady": true, "mono": stack.count == 1, "gate": 0.45,
                "register": reg, "range": ["A0", "C8"], "velocity": l.accent > 1 ? [70, 100] : [84, 84],
                "chordFollow": l.pitches == 2 ? "root" : "key", "isorhythm": iso]
    }

    /// Each layer's breath: a drawn source of its own length, routed to that layer's voice alone.
    /// Where a breath goes: on the notes (their loudness or length), or to the synth as a controller on the
    /// layer's own channel, so a sound can swell between and under its attacks.
    static let destinations = ["Loudness", "Length", "Expression (CC 11)", "Breath (CC 2)", "Volume (CC 7)", "Pressure"]
    static let controllers = [2: 11, 3: 2, 4: 7]
    /// The offset (1 … 7 pulses) at which a figure best fills its own rests: the fewest notes together, then the
    /// smallest. Nil for a figure without rests.
    static func interlock(_ cells: [Int]) -> Int? {
        let n = cells.count
        guard n > 1, cells.contains(0) else { return nil }
        return (1..<min(8, n)).min { a, b in
            let oa = (0..<n).filter { cells[$0] != 0 && cells[(($0 - a) % n + n) % n] != 0 }.count
            let ob = (0..<n).filter { cells[$0] != 0 && cells[(($0 - b) % n + n) % n] != 0 }.count
            return oa != ob ? oa < ob : a < b
        }
    }
    static func breaths(_ p: Player) -> (sources: [Any], routes: [Any], cc: [Any]) {
        var s: [Any] = [], r: [Any] = [], cc: [Any] = []
        for (k, l) in p.layers.enumerated() {
            let pts = l.drawn ?? breathShapes[min(breathShapes.count - 1, max(0, l.breath))].points
            guard !pts.isEmpty else { continue }
            let d = divisions[min(divisions.count - 1, max(0, l.division))]
            s.append(["id": breathId(p.id, k), "shape": "drawn", "period": duration(max(2, l.breathPulses), d), "points": pts])
            let deep = min(2, max(0, l.depth))
            switch l.destination {
            case 0, 1:
                r.append(["from": breathId(p.id, k), "to": l.destination == 1 ? "gate" : "velocity", "voice": voiceId(p.id, k),
                          "depth": l.destination == 1 ? [0.05, 0.1, 0.16][deep] : [0.12, 0.22, 0.32][deep]])
            default:                                                             // a controller, thinned to 30 a second
                let range = [[80, 120], [55, 124], [30, 127]][deep]
                var lane: [String: Any] = ["from": breathId(p.id, k), "voice": voiceId(p.id, k), "range": range, "rate": 30]
                if let n = controllers[l.destination] { lane["cc"] = n } else { lane["type"] = "pressure" }
                cc.append(lane)
            }
        }
        return (s, r, cc)
    }
}

/// One element of a Drift player (docs/DRIFT.md): what it sounds (a note, an interval or a chord, as scale degrees
/// sounded together; or the line from Line, whole or some of its bars), how often it returns (its period), how long
/// it sounds, and where in its period it sounds. Times are in steps of a 48th note, twelve to the beat, so they follow
/// the tempo and the ratios between periods never change.
struct DriftElement: Codable, Equatable {
    var notes: [Int] = [0]
    var period = 282
    var length = 48
    var offset = 0
    var octave = 0                       // −2 … 2 from A3
    var level = 1                        // 0 soft, 1 medium, 2 loud
    var follow = 0                       // 0 the key, 1 the chord's root, 2 neither: fixed
    var sounds: Int?                     // 0 (nil) its notes, 1 the line, 2 part of the line (bars `fromBar` … `toBar`)
    var fromBar: Int?                    // part of the line: its first bar and last, counted from 0
    var toBar: Int?
    var kind: Int { min(2, max(0, sounds ?? 0)) }
}

/// What a phrase element sounds: the line (or its bars) as a motif in 48th steps, as Canon and Satie take a phrase:
/// at each onset the highest note, held to the next unless it stops well short of it; at most 48 events.
struct DriftFragment: Equatable {
    struct Note: Equatable { var at: Int, len: Int, degree: Int }
    var notes: [Note]
    var events: [(degree: Int?, steps: Int)]
    var length: Int                      // steps, the span's own (its silence at the end included)
    static func == (a: Self, b: Self) -> Bool { a.notes == b.notes && a.length == b.length }
}

enum Drift {
    /// Ids kept for Drift players, as for Pulse: the same voices in every section, so a held Drift plays on.
    static let reservedIds = 1000...1003      // far above the ids players are given in turn
    static let maxElements = 4
    static let stepsPerBeat = 12
    static let minPeriod = 24                     // two beats
    static let maxPeriod = 12 * 256               // 256 beats
    static let maxEvents = 48                     // as Canon and Satie take a phrase
    static let soundsChoices = ["Notes", "The line", "Part of the line"]
    static let follows = ["The key", "The chord’s root", "Fixed"]
    static let levels = ["Soft", "Medium", "Loud"]
    /// Periods to choose from, in beats: unequal, so they seldom meet.
    static let periods: [Double] = [8, 11.5, 15.25, 17.75, 19.5, 23.5, 25.75, 29.25, 31.75, 37.5, 41.25, 53, 67.5]
    static let lengths: [Double] = [0.5, 1, 2, 3, 4, 6, 8, 12]
    static let defaults: [DriftElement] = [
        DriftElement(notes: [0], period: 282, length: 48, offset: 0, octave: 0),
        DriftElement(notes: [2], period: 351, length: 60, offset: 90, octave: 0),
        DriftElement(notes: [-7, -3], period: 381, length: 72, offset: 200, octave: 0),
    ]

    static func voiceId(_ player: Int, _ k: Int) -> String { k == 0 ? "p\(player)" : "p\(player)d\(k)" }
    /// An element as it can play: a period in range, a length within it, an offset that keeps the sound in it. With
    /// a phrase of `phrase` steps, the length is the phrase's and the period at least a beat longer.
    static func valid(_ e: DriftElement, phrase: Int? = nil) -> DriftElement {
        var x = e
        x.period = min(maxPeriod, max(minPeriod, x.period))
        if let L = phrase {
            x.length = L
            if x.period <= L { x.period = longer(than: L) }
        } else {
            x.length = min(x.period - 1, min(4096, max(1, x.length)))
        }
        x.offset = min(x.period - x.length, max(0, x.offset))
        x.notes = Array(Set(x.notes.isEmpty ? [0] : x.notes)).sorted().prefix(8).map { $0 }
        return x
    }
    /// The shortest period to choose from that is longer than a phrase by a beat at least; past them all, the phrase
    /// and a quarter again, in whole beats.
    static func longer(than L: Int) -> Int {
        let steps = periods.map { Int(($0 * Double(stepsPerBeat)).rounded()) }
        return steps.first { $0 >= L + stepsPerBeat } ?? ((L + max(stepsPerBeat, L / 4)) + stepsPerBeat - 1) / stepsPerBeat * stepsPerBeat
    }
    /// The bars of a line (at least one).
    static func bars(_ line: Phrase?, bar: Int) -> Int {
        guard let line, line.length > 0 else { return 0 }
        let bar = max(1, bar)
        return (line.length + bar - 1) / bar
    }
    /// The bars a part of the line takes, in range for the line as it is.
    static func span(_ e: DriftElement, bars n: Int) -> ClosedRange<Int> {
        let a = min(max(0, e.fromBar ?? 0), max(0, n - 1))
        let b = min(max(a, e.toBar ?? a), max(0, n - 1))
        return a...b
    }
    /// What a phrase element sounds of the line: nil for an element of notes, and for one with nothing to sound
    /// (no line yet, or no note begins in its bars).
    static func fragment(_ e: DriftElement, line: Phrase?, bar: Int) -> DriftFragment? {
        guard e.kind > 0, let line, line.length > 0 else { return nil }
        let bar = max(1, bar)
        var start = 0, end = line.length
        if e.kind == 2 {
            let s = span(e, bars: bars(line, bar: bar))
            start = s.lowerBound * bar; end = min(line.length, (s.upperBound + 1) * bar)
        }
        var byStart: [Int: Phrase.Note] = [:]
        for n in line.notes where n.at >= start && n.at < end {
            if let o = byStart[n.at], o.degree >= n.degree { continue }
            byStart[n.at] = n
        }
        let starts = byStart.keys.sorted()
        guard !starts.isEmpty else { return nil }
        func step(_ t: Int) -> Int { Int((Double(t - start) * Double(stepsPerBeat) / Double(Phrase.tpq)).rounded()) }
        var events: [(degree: Int?, steps: Int)] = [], notes: [DriftFragment.Note] = []
        var at = 0
        func put(_ d: Int?, _ steps: Int) {
            guard steps > 0, events.count < maxEvents else { return }
            let s = min(4096, steps)
            if let d { notes.append(.init(at: at, len: s, degree: d)) }
            events.append((d, s)); at += s
        }
        put(nil, step(starts[0]))
        for (k, t) in starts.enumerated() {
            let n = byStart[t]!
            let next = k + 1 < starts.count ? starts[k + 1] : end
            let sound = min(n.len, next - t)
            if sound * 2 >= next - t { put(n.degree, step(next) - step(t)) }          // a note, held to the next
            else { put(n.degree, step(t + sound) - step(t)); put(nil, step(next) - step(t + sound)) }
        }
        guard !notes.isEmpty else { return nil }
        return DriftFragment(notes: notes, events: events, length: max(1, at))
    }
    /// An element as it plays with the line as it is: its times (a phrase element's length the phrase's, its period
    /// lengthened if the phrase would not fit), what it sounds of the line, and whether it is silent for want of one.
    struct Played {
        var e: DriftElement
        var fragment: DriftFragment?
        var silent: Bool                       // a phrase element with nothing to sound
        var lengthened: Bool                   // its period made longer than the one chosen, for the phrase to fit
        var span: ClosedRange<Int>? = nil      // part of the line: the bars it sounds, as the line is now
    }
    static func played(_ e: DriftElement, line: Phrase?, bar: Int) -> Played {
        let f = fragment(e, line: line, bar: bar)
        let x = valid(e, phrase: f?.length)
        return Played(e: x, fragment: f, silent: e.kind > 0 && f == nil,
                      lengthened: f != nil && x.period != min(maxPeriod, max(minPeriod, e.period)),
                      span: e.kind == 2 && bars(line, bar: bar) > 0 ? span(e, bars: bars(line, bar: bar)) : nil)
    }
    /// Its rhythm: silence until its place, the sound (a phrase element: the phrase's notes and rests), silence to
    /// the end of its period (rests in pieces the engine takes, at most 4096 steps each). Silent: all rest.
    static func talea(_ e: DriftElement, line: Phrase? = nil, bar: Int = 4 * Phrase.tpq) -> [Any] {
        let pl = played(e, line: line, bar: bar), x = pl.e
        func rest(_ n: Int) -> [Any] {
            var out: [Any] = [], left = n
            while left > 0 { let k = min(4096, left); out.append("r\(k)"); left -= k }
            return out
        }
        if pl.silent { return rest(x.period) }
        if let f = pl.fragment {
            return rest(x.offset) + f.events.map { $0.degree == nil ? "r\($0.steps)" as Any : $0.steps as Any } + rest(x.period - x.offset - f.length)
        }
        return rest(x.offset) + [x.length as Any] + rest(x.period - x.offset - x.length)
    }
    static func voice(_ p: Player, _ k: Int, _ ch: Int, line: Phrase? = nil, bar: Int = 4 * Phrase.tpq) -> [String: Any] {
        let pl = played(p.elements[k], line: line, bar: bar), e = pl.e
        let reg = ["A1", "A2", "A3", "A4", "A5"][min(4, max(0, 2 + e.octave))]
        let vel = [56, 76, 96][min(2, max(0, e.level))]
        let color: [Any]
        if let f = pl.fragment { color = f.notes.map { $0.degree as Any } }
        else { color = [e.notes.count == 1 ? e.notes[0] as Any : e.notes as Any] }
        return ["id": voiceId(p.id, k), "name": k == 0 ? p.name : "\(p.name): \(k + 1)", "engine": "isorhythm", "port": 0,
                "channel": ch, "step": "1/48", "steady": true, "mono": e.kind > 0 || e.notes.count == 1, "gate": 1.0,
                "register": reg, "range": ["A0", "C8"], "velocity": [vel, vel],
                "chordFollow": ["key", "root", "fixed"][min(2, max(0, e.follow))],
                "isorhythm": ["color": color, "talea": talea(p.elements[k], line: line, bar: bar)]]
    }
    /// Seconds for a number of steps at a tempo.
    static func seconds(_ steps: Int, bpm: Double) -> Double { Double(steps) / Double(stepsPerBeat) * 60 / max(1, bpm) }
    static func time(_ s: Double) -> String {
        if s >= 3600 { return String(format: "%.1f h", s / 3600) }
        if s >= 60 { let t = Int(s.rounded()); return String(format: "%d:%02d", t / 60, t % 60) }
        return s < 10 ? String(format: "%.1f s", s) : "\(Int(s.rounded())) s"
    }
    /// Steps until every element sounds as it began, all together again (nil: longer than four days at 80).
    static func together(_ es: [DriftElement]) -> Int? {
        func gcd(_ a: Int, _ b: Int) -> Int { b == 0 ? a : gcd(b, a % b) }
        var l = 1
        for e in es {
            let p = valid(e).period
            let (m, o) = (l / gcd(l, p)).multipliedReportingOverflow(by: p)
            if o || m > 12 * 80 * 60 * 24 * 4 { return nil }
            l = m
        }
        return l
    }
}

/// Line-ups to begin from: the players that join the melody.
struct LineUp: Identifiable {
    let id: String
    let about: String
    let players: [(Technique, (inout Player) -> Void)]

    static let all: [LineUp] = [
        LineUp(id: "Ostinato and bass", about: "Frahm: an ostinato, and below it a slower one on root and fifth with a held pedal.",
               players: [(.ostinato, { _ in }),
                         (.ostinato, { $0.ost.vocab = [0, 4]; $0.ost.pulses = 5; $0.ost.accents = [1, 0, 0]; $0.octave = -1; $0.pedalHeld = true })]),
        LineUp(id: "Through a delay", about: "An ostinato thinned to leave room for a dotted-eighth delay’s echoes (your delay), and a T-voice.",
               players: [(.ostinato, { $0.ost.pulses = 9; $0.delayTime = 3; $0.delayRepeats = 2 }), (.tvoice, { $0.tint = 1 })]),
        LineUp(id: "Interference", about: "Two ostinatos, sixteen and twelve sixteenths long, and a bass where their notes meet. Drag a cycle to move the meetings.",
               players: [(.ostinato, { $0.ost.steps = 16; $0.ost.pulses = 5 }),
                         (.ostinato, { $0.ost.steps = 12; $0.octave = 1 }),
                         (.coincide, { _ in })]),
        LineUp(id: "Phase pair", about: "The melody against itself, drifting (Reich).", players: [(.phase, { _ in })]),
        LineUp(id: "Canon trio", about: "Two canons: two beats later an octave below, a bar later an octave above.",
               players: [(.canon, { $0.canonBeats = 2; $0.canonOctave = -1 }), (.canon, { $0.canonBeats = 4; $0.canonOctave = 1 })]),
        LineUp(id: "Tintinnabuli", about: "A T-voice below and one above (Pärt).",
               players: [(.tvoice, { $0.tint = 0 }), (.tvoice, { $0.tint = 1 })]),
        LineUp(id: "Glass", about: "Copies of the melody in growing cells, above, and building up, below.",
               players: [(.process, { _ in }), (.process, { $0.octave = -2 })]),
        LineUp(id: "Chorale", about: "The melody harmonized in three parts, with a T-voice above.",
               players: [(.harmony, { _ in }), (.tvoice, { $0.tint = 1 })]),
        LineUp(id: "Counterpoint", about: "A counter-line below and a canon of it above.",
               players: [(.counter, { _ in }), (.canon, { $0.source = -1; $0.canonBeats = 4; $0.canonOctave = 2 })]),
    ]
}
