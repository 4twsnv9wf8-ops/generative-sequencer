import Foundation
import GenSeqKit

/// The Compose ensemble (docs/ENSEMBLE.md): the melody and up to seven players, each with its own technique,
/// source, MIDI channel and register. The ensemble is written as a scene; a change is handed to the engine at the
/// next bar line, and players that did not change play straight on.
enum Technique: Int, CaseIterable, Codable {
    case melody, tvoice, counter, canon, phase, harmony, process, second, ostinato, coincide, satie, markov

    var name: String { ["Melody", "T-voice", "Counter-line", "Canon", "Phase", "Harmonize", "Process", "Second melody", "Ostinato", "Coincidence", "Satie", "Markov"][rawValue] }
    var about: String {
        ["The line made on Line, as written or through a process.",
         "Pärt’s tintinnabuli: each note answered by the nearest tone of the triad, below or above it.",
         "A line against its source, by the rules of counterpoint.",
         "Its source again, later and in another octave.",
         "Reich’s phasing: its source against a copy that drifts out of line, step by step, and back.",
         "Its source in chords: three parts below it. The melody stays as it is.",
         "Its source again, under a process of its own: Glass’s growing cells, Reich’s building up.",
         "A phrase of its own: a bass line or a line against the melody.",
         "Frahm: a few notes, a rhythm, accents and octaves, each a cycle of its own length; a pedal; room for the delay’s echoes. It develops slowly, one change at a time.",
         "Two players’ rhythms as cycles: it sounds only where they meet. Move a cycle and the meetings move.",
         "Satie: its source’s line as a motif, stated phrase by phrase with silence between, now and then developed, in the manner of a Gymnopédie, a Gnossienne or an Ogive.",
         "A line of its own in its source’s manner: it learns which note follows which, and how long they last, as its source plays."][rawValue]
    }
    /// Players that play a phrase the app hands them (the others are made by the engine from their source).
    var holdsPhrase: Bool { self == .melody || self == .phase || self == .process || self == .second }
    /// Players whose material is their source's phrase, so the source must hold one.
    var needsPhraseSource: Bool { self == .phase || self == .process || self == .harmony || self == .satie }
    /// Added from "+" (the melody is always there).
    static let addable: [Technique] = [.ostinato, .tvoice, .counter, .canon, .phase, .harmony, .process, .second, .coincide, .satie, .markov]
}

struct Player: Identifiable, Equatable, Codable {
    let id: Int                          // stable; 0 the melody
    var technique: Technique
    var name: String
    var source = 0                       // the player it follows
    var channel: Int                     // as it sounds (set live)
    let writtenChannel: Int              // as written in the scene, so the voice stays the same when it changes live
    var octave = 0                       // set live
    var muted = false
    var lane: Int?                       // its lane in ComposeModel.lanes, if it holds a phrase of its own
    // technique settings written in the scene
    var canonBeats = 2
    var canonOctave = -1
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

    /// Kept between launches: everything but the harmony's reading, which is made again from the melody.
    private enum CodingKeys: String, CodingKey {
        case id, technique, name, source, channel, writtenChannel, octave, muted, lane, canonBeats, canonOctave, tint,
             counterAbove, counterAll, strictness, harmony, ost, ostSeed, ostStage, ostAuto, ostDirection, ostRepeats, delayTime,
             delayRepeats, delayMIDI, pedalHeld, ostChords, source2, coPitch, coNear, satieManner, satieDevelops, mkKeys,
             mkOrder, mkChange, mkNovelty
    }

    /// The ids of its voices in the scene; the first is the one others follow.
    var voiceIds: [String] {
        switch technique {
        case .melody: return ["phrase"]
        case .harmony: return ["p\(id)u", "p\(id)m", "p\(id)b"]
        case .ostinato: return ["p\(id)"] + (delayMIDI && delayTime > 0 ? ["p\(id)e"] : []) + (pedalHeld ? ["p\(id)p"] : [])
        default: return ["p\(id)"]
        }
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

    static func json(_ players: [Player], beats: Int = 4, tonic: Int = 9, scale: String = "aeolian", lines: [Int: Phrase] = [:],
                     relations: [Relation] = [], automation: [[String: Any]] = [], extra: [[String: Any]] = []) -> String {
        var voices = fixed
        let others = against(players)
        for p in players where p.technique != .melody { voices += self.voices(p, players, others[p.id] ?? [], line: lines[p.id]) }
        voices += extra
        let silent = Set(players.filter(\.muted).flatMap(\.voiceIds))       // muted from the first note, not once set live
        for i in voices.indices {
            if let id = voices[i]["id"] as? String, silent.contains(id) { voices[i]["muted"] = true }
        }
        var scene: [String: Any] = ["schemaVersion": 1, "name": "Compose", "seed": "0x5eed0100", "tempo": 80,
                                    "tonic": ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][((tonic % 12) + 12) % 12], "scale": scale, "beatsPerBar": beats, "voices": voices]
        // an external delay the ostinatos are played through: the engine predicts its echoes
        let sent = players.filter { $0.technique == .ostinato && $0.delayTime > 0 && !$0.delayMIDI }
        if let d = sent.first {
            scene["delay"] = ["time": "\(d.delayTime)/16", "feedback": 0.45, "level": 0.65, "voices": sent.map { "p\($0.id)" }]
        }
        if let m = modulation(relations, players, written: Set(voices.compactMap { $0["id"] as? String })) { scene["modulation"] = m }
        if !automation.isEmpty { scene["automation"] = automation }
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

    private static func voices(_ p: Player, _ all: [Player], _ others: [String] = [], line: Phrase? = nil) -> [[String: Any]] {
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
            return [["id": "p\(p.id)", "name": p.name, "engine": "canon", "port": 0, "channel": ch, "range": ["A1", "A6"],
                     "canon": ["source": src, "delay": "\(p.canonBeats) beats", "octave": p.canonOctave]]]
        case .phase:
            var v = steps("p\(p.id)", p.name, ch, "A4", ["A2", "A6"])
            v["phasing"] = ["mode": "continuous", "manual": true, "curve": "smooth", "transition": "4 bars", "hold": "4 bars", "after": "continue"]
            return [v]
        case .process: return [steps("p\(p.id)", p.name, ch, "A5", ["A3", "A7"])]
        case .ostinato:
            var v = [steps("p\(p.id)", p.name, ch, "A3", ["A0", "A6"])]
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
