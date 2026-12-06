import Foundation
import GenSeqKit

/// The Compose ensemble (docs/ENSEMBLE.md): the melody and up to seven players, each with its own technique,
/// source, MIDI channel and register. The ensemble is written as a scene; a change is handed to the engine at the
/// next bar line, and players that did not change play straight on.
enum Technique: Int, CaseIterable, Codable {
    case melody, tvoice, counter, canon, phase, harmony, process, second

    var name: String { ["Melody", "T-voice", "Counter-line", "Canon", "Phase", "Harmonize", "Process", "Second melody"][rawValue] }
    var about: String {
        ["The phrase you make, adopt and develop.",
         "Pärt’s tintinnabuli: each note answered by the nearest tone of the triad, below or above it.",
         "A line against its source, by the rules of counterpoint.",
         "Its source again, later and in another octave.",
         "Reich’s phasing: its source against a copy that drifts out of line, step by step, and back.",
         "Its source in chords: three parts below it. The melody stays as it is.",
         "Its source again, under a process of its own: Glass’s growing cells, Reich’s building up.",
         "A phrase of its own: a bass line or an ostinato."][rawValue]
    }
    /// Players that play a phrase the app hands them (the others are made by the engine from their source).
    var holdsPhrase: Bool { self == .melody || self == .phase || self == .process || self == .second }
    /// Players whose material is their source's phrase, so the source must hold one.
    var needsPhraseSource: Bool { self == .phase || self == .process || self == .harmony }
    /// Added from "+" (the melody is always there).
    static let addable: [Technique] = [.tvoice, .counter, .canon, .phase, .harmony, .process, .second]
}

struct Player: Identifiable, Equatable {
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
    var strictness = 1                   // 0 strict, 1 moderate, 2 free
    // Harmonize
    var harmony = ComposeModel.HarmonySettings()
    var reading: Phrase.Harmony?

    static let strictnesses = ["Strict", "Moderate", "Free"]

    /// The ids of its voices in the scene; the first is the one others follow.
    var voiceIds: [String] {
        switch technique {
        case .melody: return ["phrase"]
        case .harmony: return ["p\(id)u", "p\(id)m", "p\(id)b"]
        default: return ["p\(id)"]
        }
    }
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

    static func json(_ players: [Player]) -> String {
        var voices = fixed
        for p in players where p.technique != .melody { voices += self.voices(p, players) }
        let scene: [String: Any] = ["schemaVersion": 1, "name": "Compose", "seed": "0x5eed0100", "tempo": 80,
                                    "tonic": "A", "scale": "aeolian", "voices": voices]
        guard let d = try? JSONSerialization.data(withJSONObject: scene, options: [.sortedKeys]) else { return "{}" }
        return String(decoding: d, as: UTF8.self)
    }

    private static func steps(_ id: String, _ name: String, _ ch: Int, _ reg: String, _ range: [String], degree: Int = 0) -> [String: Any] {
        ["id": id, "name": name, "engine": "steps", "port": 0, "channel": ch, "step": "1/16", "register": reg, "range": range,
         "pattern": ["pitch": [degree], "rhythm": "x..............."]]
    }

    private static func voices(_ p: Player, _ all: [Player]) -> [[String: Any]] {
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
                     "counterpoint": ["source": src, "position": p.counterAbove ? "above" : "below",
                                      "strictness": ["strict", "moderate", "free"][p.strictness], "velocity": 0.85]]]
        case .canon:
            return [["id": "p\(p.id)", "name": p.name, "engine": "canon", "port": 0, "channel": ch, "range": ["A1", "A6"],
                     "canon": ["source": src, "delay": "\(p.canonBeats) beats", "octave": p.canonOctave]]]
        case .phase:
            var v = steps("p\(p.id)", p.name, ch, "A4", ["A2", "A6"])
            v["phasing"] = ["mode": "continuous", "manual": true, "curve": "smooth", "transition": "4 bars", "hold": "4 bars", "after": "continue"]
            return [v]
        case .process: return [steps("p\(p.id)", p.name, ch, "A5", ["A3", "A7"])]
        case .second: return [steps("p\(p.id)", p.name, ch, "A3", ["A1", "A5"], degree: -7)]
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
