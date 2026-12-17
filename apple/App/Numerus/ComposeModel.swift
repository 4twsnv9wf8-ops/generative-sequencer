import SwiftUI
import Combine
import GenSeqKit

/// The prototype instrument (docs/DIRECTION.md §5): material made with one touch or taken from the keyboard,
/// adopted, repeated exactly, accompanied, and developed only when asked. Everything lands at the next bar line.
@MainActor
final class ComposeModel: ObservableObject {
    /// The scene's fixed voices (EnsembleScene): the melody, the keyboard and the take come first.
    enum V { static let phrase = 0, keys = 1, take = 2 }

    /// A process run on a voice's phrase, stage by stage (docs/DIRECTION.md §5.1).
    enum ProcessKind: Int, CaseIterable, Codable {
        case none, cells, build
        var name: String { ["As it is", "Grow cells", "Build up"][rawValue] }
        var about: String {
            ["The phrase as it is.",
             "Glass: the phrase in cells of a few notes. From one note in each, the cells grow back to the phrase, then repeat, one more time each stage, and turn back.",
             "Reich: the pattern built up in its own cycle, one note in place of a rest at a time, and taken away again."][rawValue]
        }
    }
    struct Process: Codable, Equatable {
        var kind = ProcessKind.none
        var level = 0
        var auto = false
        var direction = 1
        var repeats = 2                    // cycles each stage plays
        var turnBack = true                // at either end: back the other way, or stop
        var seed: UInt32 = 0               // Build up: the order the notes come in
        var stagedAt = 0                   // the voice's cycle count when the last stage was handed over
        var stage: Phrase?                 // what plays, when it is not the phrase as written
        private enum CodingKeys: String, CodingKey { case kind, level, auto, direction, repeats, turnBack, seed, stage }
        /// Equal when what is saved is equal (not the cycle count a stage was handed over at).
        static func == (a: Process, b: Process) -> Bool {
            a.kind == b.kind && a.level == b.level && a.auto == b.auto && a.direction == b.direction && a.repeats == b.repeats
                && a.turnBack == b.turnBack && a.seed == b.seed && a.stage == b.stage
        }

        func range(_ p: Phrase) -> ClosedRange<Int> {
            switch kind {
            case .none: return 0...0
            case .cells: return p.cellsRange
            case .build: return 1...max(1, p.notes.count)
            }
        }
        func apply(_ p: Phrase) -> Phrase {
            switch kind {
            case .none: return p
            case .cells: return p.cells(level) ?? p
            case .build: return p.built(level, seed: seed)
            }
        }
        func describe(_ p: Phrase) -> String {
            let r = range(p)
            switch kind {
            case .none: return ""
            case .build: return level >= r.upperBound ? "All \(r.upperBound) notes: the pattern built" : "\(level) of \(r.upperBound) notes"
            case .cells:
                if level == 0 { return "As written" }
                let shape = p.cellsShape(level).map(String.init).joined(separator: " · ")
                return level > 0 ? "Cells repeated \(shape)" : "Notes in each cell \(shape)"
            }
        }
    }

    struct Lane: Codable, Equatable {
        var player: Int                    // the player whose phrase this is
        var voice = -1                     // its voice in the scene now (−1: not there yet)
        var kind: Phrase.Kind
        var character = Phrase.Character.contemplative
        var bars = 2
        var phrase: Phrase?
        var history: [Phrase] = []
        var status = ""
        var process = Process()
        var changed: Set<Int> = []         // notes of what is shown that the last change brought
        var home: Phrase?                  // the line's first version: Home brings it back exactly
        private var restsKept: [Phrase.Note]?
        /// Notes rested by hand: out of the line, kept so that they can be brought back.
        var rests: [Phrase.Note] {
            get { restsKept ?? [] }
            set { restsKept = newValue.isEmpty ? nil : newValue }
        }
        /// What the voice plays: the phrase, or the stage of its process.
        var shown: Phrase? { process.kind == .none ? phrase : (process.stage ?? phrase) }
        private enum CodingKeys: String, CodingKey { case player, kind, character, bars, phrase, history, process, home, restsKept = "rests" }
        /// Equal when what is saved is equal (not the live voice, status or marks of change).
        static func == (a: Lane, b: Lane) -> Bool {
            a.player == b.player && a.kind == b.kind && a.character == b.character && a.bars == b.bars && a.phrase == b.phrase
                && a.history == b.history && a.process == b.process && a.home == b.home && a.rests == b.rests
        }
    }

    struct Kept: Codable, Identifiable, Equatable {
        var id = UUID()
        var phrase: Phrase
        var name: String
        var kept: Date? = nil
    }

    // --- personal vocabulary (docs/ENSEMBLE.md §6) ----------------------------------------------------------------
    /// Where new material leans: 0 the standard generator, 1 a blend, 2 toward the phrases kept in the library.
    @Published var vocabulary = UserDefaults.standard.integer(forKey: "composeVocabulary") {
        didSet { UserDefaults.standard.set(vocabulary, forKey: "composeVocabulary") }
    }
    /// Learning starts again from here: phrases kept before are left out of the profile.
    @Published var vocabularySince = UserDefaults.standard.object(forKey: "composeVocabularySince") as? Date {
        didSet { UserDefaults.standard.set(vocabularySince, forKey: "composeVocabularySince") }
    }
    static let vocabularyNames = ["Standard", "Blend", "Mine"]
    /// Melodies adopted and let play (two of their cycles, eight bars at least) without being replaced: they count
    /// too, at half the weight of phrases kept. The last 48 are remembered.
    @Published var lived: [Kept] = []
    private var livedBars: [Int: Int] = [:]                 // player → bars its phrase has played as it is
    static let livedMax = 48
    private func since(_ ks: [Kept]) -> [Phrase] {
        ks.filter { k in vocabularySince.map { (k.kept ?? .distantPast) >= $0 } ?? true }.map(\.phrase)
    }
    var vocabularyKept: [Phrase] { since(library) }
    var vocabularyLived: [Phrase] { since(lived) }
    /// Kept phrases count twice, phrases let play once.
    var vocabularyPhrases: [Phrase] { let k = vocabularyKept; return k + k + vocabularyLived }
    var vocab: Vocabulary { Vocabulary(vocabularyPhrases) }
    /// The profile of phrases of one kind, when there are enough of them; else of all.
    func vocab(for kind: Phrase.Kind) -> Vocabulary {
        let all = vocabularyPhrases, same = all.filter { $0.kind == kind }
        return Vocabulary(same.count >= 4 ? same : all)
    }
    private var leanCount: Int { [1, 4, 12][min(max(vocabulary, 0), 2)] }
    /// Several candidates, the one nearest the kept phrases: 1 (standard), 4 (blend) or 12 (mine). Biased, not bound.
    private func leaning<T>(_ phrase: (T) -> Phrase, _ make: () -> T?) -> (T, Bool)? {
        let n = leanCount
        let v = vocab
        guard n > 1, v.phrases > 0 else { return make().map { ($0, false) } }
        let cs = (0..<n).compactMap { _ in make() }
        guard let best = cs.min(by: { v.distance(phrase($0)) < v.distance(phrase($1)) }) else { return nil }
        return (best, true)
    }
    /// The same for a seed that a pattern develops from (an ostinato's changes, a build-up's order): of 1, 4 or 12
    /// seeds, the one whose stages lie nearest, on average, to the phrases of that kind.
    private func leaningSeed(_ kind: Phrase.Kind, _ stages: (UInt32) -> [Phrase]) -> (UInt32, Bool) {
        let first = UInt32.random(in: 1...UInt32.max)
        let v = vocab(for: kind)
        guard leanCount > 1, v.phrases > 0 else { return (first, false) }
        var best = first, bestD = Float.infinity
        for k in 0..<leanCount {
            let s = k == 0 ? first : UInt32.random(in: 1...UInt32.max)
            let ps = stages(s).filter { !$0.isEmpty }
            guard !ps.isEmpty else { continue }
            let d = ps.map(v.distance).reduce(0, +) / Float(ps.count)
            if d < bestD { bestD = d; best = s }
        }
        return (best, true)
    }
    /// A melody let play long enough joins what the vocabulary learns from.
    private func liveWith(_ p: Phrase) {
        guard p.notes.count >= 2, !library.contains(where: { $0.phrase == p }), !lived.contains(where: { $0.phrase == p }) else { return }
        lived.insert(Kept(phrase: p, name: "", kept: Date()), at: 0)
        if lived.count > Self.livedMax { lived.removeLast(lived.count - Self.livedMax) }
        if let d = try? JSONEncoder().encode(lived) { UserDefaults.standard.set(d, forKey: "composeLived") }
    }
    func startVocabularyAgain() { vocabularySince = Date() }
    /// Clear or veiled arrivals: the key's moves, new phrases' endings, and the harmony players' readings.
    func setAmbiguity(_ a: Int, _ seq: Sequencer) {
        keyMotion.ambiguity = a
        for p in players where p.technique == .harmony { reharmonize(p.id, seq, when: 2) }
    }

    /// The notes of `new` that were not in `old` (by place and pitch); none when nearly everything is new.
    static func changes(from old: Phrase?, to new: Phrase?) -> Set<Int> {
        guard let old, let new else { return [] }
        struct K: Hashable { let at: Int, degree: Int, alter: Int }
        let before = Set(old.notes.map { K(at: $0.at, degree: $0.degree, alter: $0.alter) })
        let fresh = Set(new.notes.indices.filter { !before.contains(K(at: new.notes[$0].at, degree: new.notes[$0].degree, alter: new.notes[$0].alter)) })
        return fresh.count * 10 > new.notes.count * 6 ? [] : fresh
    }
    private func showing(_ i: Int, _ change: () -> Void) {
        let before = lanes[i].shown
        change()
        lanes[i].changed = Self.changes(from: before, to: lanes[i].shown)
    }

    @Published var lanes = [Lane(player: 0, voice: V.phrase, kind: .motif)]
    @Published var library: [Kept] = []

    /// Harmonize: how a phrase is read in chords.
    struct HarmonySettings: Equatable, Codable {
        var style = 0                    // 0 plain, 1 modal, 2 rich, 3 pedal
        var texture = 0                  // 0 held, 1 pulsed
        var halfBar = false              // a chord every half bar (else every bar)
        var seed: UInt32 = 0             // 0 the plainest reading
        static let styles = ["Plain", "Modal", "Rich", "Pedal"]
    }

    // --- the ensemble -----------------------------------------------------------------------------------------
    static let maxPlayers = 8
    @Published var players: [Player] = [
        Player(id: 0, technique: .melody, name: "Melody", channel: 1, writtenChannel: 1, lane: 0),
        Player(id: 1, technique: .tvoice, name: "T-voice", channel: 2, writtenChannel: 2),
    ]
    @Published var selected: Int? = 1                 // the player whose panel is open
    @Published var lineLane = 0                       // whose line Line is working on (a lane)
    @Published var solo: Int?
    private var nextId = 2
    /// Players that have joined and wait for their source's pattern to come round before they take their phrase.
    private var entering: [Int: Int] = [:]            // player → bars waited

    func player(_ id: Int) -> Player? { players.first { $0.id == id } }
    func pi(_ id: Int) -> Int? { players.firstIndex { $0.id == id } }
    private func voice(_ id: String, _ seq: Sequencer) -> Int? { seq.voices.first { $0.id == id }?.index }
    func voices(_ p: Player, _ seq: Sequencer) -> [Int] { p.voiceIds.compactMap { voice($0, seq) } }
    func isEntering(_ id: Int) -> Bool { entering[id] != nil }

    /// What a player plays as a phrase: its own (or its process's stage), or for a phasing copy its source's.
    func plays(_ id: Int) -> Phrase? {
        guard let p = player(id) else { return nil }
        switch p.technique {
        case .melody, .second, .process: return p.lane.flatMap { lanes.indices.contains($0) ? lanes[$0].shown : nil }
        case .phase: return plays(p.source)
        default: return nil
        }
    }
    /// Whether a player changes by itself (drifting), is on its way somewhere it was sent (moving), or stays as it is
    /// until it is moved (holding). Nil for a player that plays what it is given and nothing more.
    enum Motion: String { case drifting, moving, holding }
    func motion(_ p: Player, _ seq: Sequencer) -> Motion? {
        switch p.technique {
        case .phase:
            guard let v = voices(p, seq).first, seq.state.voices.indices.contains(v) else { return nil }
            switch seq.state.voices[v].phaseState {
            case 2: return .drifting
            case 1, 3: return .moving
            default: return .holding
            }
        case .ostinato: return p.ostAuto ? .drifting : .holding
        case .satie: return p.develops > 0 ? .drifting : .holding
        case .markov: return p.change > 0 ? .drifting : .holding
        default:
            guard let l = p.lane, lanes.indices.contains(l), lanes[l].process.kind != .none else { return nil }
            return lanes[l].process.auto ? .drifting : .holding
        }
    }
    /// The players that drift, move or hold, in order.
    func motions(_ seq: Sequencer) -> [(Player, Motion)] { players.compactMap { p in motion(p, seq).map { (p, $0) } } }

    /// A player's line as written (before any process): what a Satie player takes as its motif.
    func written(_ id: Int) -> Phrase? {
        guard let p = player(id) else { return nil }
        switch p.technique {
        case .melody, .second, .process: return p.lane.flatMap { lanes.indices.contains($0) ? lanes[$0].phrase : nil }
        case .phase: return written(p.source)
        default: return nil
        }
    }
    /// The ensemble written as a scene: the players, the meter and key, and for each Satie player the line it
    /// takes as its motif.
    func ensembleJSON() -> String {
        var lines: [Int: Phrase] = [:]
        for p in players where p.technique == .satie || (p.technique == .markov && !p.fromKeys) { lines[p.id] = written(p.source) }
        for p in players where p.technique == .pulse && p.layers.contains(where: { $0.pitches == 1 }) { lines[p.id] = written(p.source) }
        for p in players where p.technique == .drift && p.elements.contains(where: { $0.kind > 0 }) { lines[p.id] = driftLine }
        if let b = bridge {                                                  // Suspend: a held drone in the next section's key
            let ch = players.first(where: { $0.technique == .melody })?.channel ?? 1
            let drone: [String: Any] = ["id": "bridge", "name": "Bridge", "engine": "drone", "port": 0, "channel": ch, "register": "A2",
                                        "range": ["E2", "E3"], "velocity": [52, 52], "drone": ["mode": "tonic-fifth", "retriggerBars": 2, "followHarmony": false]]
            return EnsembleScene.json(players, meter: meter, tonic: b.tonic, scale: b.scale, lines: lines, relations: relations,
                                      automation: direction.automation, extra: [drone], progression: chords)
        }
        return EnsembleScene.json(players, meter: meter, tonic: homeTonic, scale: homeScale, lines: lines, relations: relations,
                                  automation: direction.automation, progression: chords)
    }
    /// Who listens to whom (docs/ENSEMBLE.md, "Relationships"): one way only.
    @Published var relations: [Relation] = []
    /// The piece's chords (docs/STARTING_POINTS.md, docs/SECTION_HARMONY.md): its reference progression, written on
    /// Line. Nil: none written. What sounds is `chords`: these, unless what plays has chords of its own.
    @Published private(set) var progression: [ChordSpan]?
    /// What plays has, in place of the piece's chords, its own or none (nil: the piece's). Kept with an arrangement
    /// and so with its sections, as its key is.
    @Published private(set) var ownChords: OwnChords?
    /// Each chord edit and each choice of whose chords, to undo: the piece's chords and what plays had, before it.
    struct ChordsBefore: Equatable { var piece: [ChordSpan]?; var own: OwnChords? }
    private(set) var progressionUndo: [ChordsBefore] = []
    /// The chords that sound: the piece's, or what plays has of its own (none: the key alone).
    var chords: [ChordSpan]? {
        switch ownChords {
        case nil: progression
        case .own(let p)?: p.isEmpty ? nil : p
        case .keyOnly?: nil
        }
    }
    /// The direction axes and a recorded movement (Perform; docs/UNIFIED.md, "Direction").
    @Published var direction = Direction()
    @Published var directionRec: DirectionRecording?
    func relation(_ listener: Int, _ to: Int) -> Relation? { relations.first { $0.listener == listener && $0.to == to } }
    /// The listener responds to `to` as `kind` (nil: not at all). The other way round, if set, gives way to this.
    func setRelation(_ listener: Int, _ to: Int, _ kind: Relation.Kind?, much: Bool, _ seq: Sequencer) {
        guard listener != to else { return }
        relations.removeAll { ($0.listener == listener && $0.to == to) || ($0.listener == to && $0.to == listener) }
        if let kind, relations.count < Relation.max { relations.append(Relation(listener: listener, to: to, kind: kind, much: much)) }
        rebuild(seq)
    }
    /// What a player does in relation to the others, in words.
    func relationText(_ id: Int) -> String? {
        let mine = relations.filter { $0.listener == id }.compactMap { r in player(r.to).map { r.kind.phrase($0.name) + (r.much ? ", much" : "") } }
        return mine.isEmpty ? nil : mine.joined(separator: "; ")
    }
    /// The players a new one may follow: those before it, and for one that takes a phrase, those that play one.
    func sources(for p: Player) -> [Player] {
        let before = players.prefix { $0.id != p.id }
        return before.filter { !p.technique.needsPhraseSource || $0.technique.holdsPhrase }
    }

    /// Why the last player or layer asked for was not added (no room for its voices), shown under "+ Add player".
    @Published var noRoom: String?
    func add(_ t: Technique, _ seq: Sequencer, rebuild: Bool = true, _ configure: (inout Player) -> Void = { _ in }) {
        guard players.count < Self.maxPlayers else { return }
        // a Pulse or a Drift takes an id kept for it, so it is the same player in every section
        let kept: ClosedRange<Int>? = t == .pulse ? Pulse.reservedIds : t == .drift ? Drift.reservedIds : nil
        let free = kept.flatMap { r in r.first { id in !players.contains { $0.id == id } } }
        if kept != nil && free == nil { noRoom = "Four \(t.name) players at most."; return }
        let used = Set(players.map(\.channel))
        // a Pulse or a Drift takes its channel from the top, away from the channels arrangements give their players
        let ch = (kept != nil ? Array((1...15).reversed()) : Array(1...15)).first { !used.contains($0) } ?? 15
        let same = players.filter { $0.technique == t }.count
        let pid = free ?? nextId
        var p = Player(id: pid, technique: t, name: same == 0 ? t.name : "\(t.name) \(same + 1)", channel: ch, writtenChannel: ch)
        if same > 0 && t != .canon { p.octave = [0, 1, -1, 2, -2][same % 5] }   // not on top of the one already there
        if t == .tvoice && same == 1 { p.octave = 0; p.tint = 1 }
        configure(&p)
        let need = Pulse.voicesUsed(players + [p]) - Pulse.voicesUsed(players)
        guard Pulse.voicesUsed(players) + need <= Pulse.voiceRoom else {
            noRoom = "No room for \(p.name): it needs \(need) voice\(need == 1 ? "" : "s"), and \(max(0, Pulse.voiceRoom - Pulse.voicesUsed(players))) of \(Pulse.voiceRoom) are free."
            return
        }
        noRoom = nil
        if pid == nextId { nextId += 1; if Pulse.reservedIds.contains(nextId) { nextId = Pulse.reservedIds.upperBound + 1 } }
        if p.source < 0 { p.source = players.last?.id ?? 0 }                    // the line-up's previous player
        if !sources(for: p).contains(where: { $0.id == p.source }) { p.source = 0 }
        if t == .coincide && p.source2 == nil {                                  // the two players added last
            let last = players.filter { $0.technique != .coincide }.map(\.id).suffix(2)
            if last.count == 2 { p.source = last[last.startIndex]; p.source2 = last[last.endIndex - 1] }   // B the later, which moves
        }
        if t == .second || t == .process {
            var lane = Lane(player: p.id, voice: -1, kind: t == .second ? .bass : .motif)
            if t == .process {
                lane.process.kind = .cells
                lane.process.auto = true
            }
            lanes.append(lane)
            p.lane = lanes.count - 1
        }
        players.append(p)
        selected = p.id
        if t.holdsPhrase || t == .harmony || t == .ostinato { entering[p.id] = 0 }
        if t == .ostinato {
            let q = p
            p.ostSeed = leaningSeed(.ostinato) { s in self.ostStages(q, s, seq) }.0
            if same > 0 { p.ost.vocab = [0, 4]; p.ost.pulses = 5 }                 // a second one, plainer, below
        }
        if t == .second, let l = p.lane { generate(l, seq) }
        if rebuild { self.rebuild(seq) }
    }
    /// A line-up in place of the players that join the melody.
    func lineUp(_ u: LineUp, _ seq: Sequencer) {
        for p in players where p.id != 0 { removeNow(p.id) }
        for (t, f) in u.players {
            add(t, seq, rebuild: false, f)
            if t == .process, let l = players.last?.lane, players.filter({ $0.technique == .process }).count == 2 {
                lanes[l].process.kind = .build
                lanes[l].process.seed = .random(in: 1...UInt32.max)
            }
        }
        selected = players.dropFirst().first?.id
        rebuild(seq)
    }
    func remove(_ id: Int, _ seq: Sequencer) {
        guard id != 0 else { return }
        removeNow(id)
        rebuild(seq)
    }
    private func removeNow(_ id: Int) {
        guard let i = pi(id) else { return }
        let gone = players[i]
        players.remove(at: i)
        relations.removeAll { $0.listener == id || $0.to == id }
        entering[id] = nil
        if solo == id { solo = nil }
        if selected == id { selected = nil }
        if let l = gone.lane {
            lanes.remove(at: l)
            for k in players.indices { if let x = players[k].lane, x > l { players[k].lane = x - 1 } }
            if let t = trial { if t.lane == l { trial = nil } else if t.lane > l { trial?.lane = t.lane - 1 } }   // and every other lane index
            if lineLane == l { lineLane = 0 } else if lineLane > l { lineLane -= 1 }
        }
        for k in players.indices where players[k].source == id {               // who followed it follows what it followed
            players[k].source = gone.source
            if players[k].technique.needsPhraseSource { entering[players[k].id] = 0 }
        }
        for k in players.indices where players[k].source2 == id { players[k].source2 = gone.source }
    }
    /// A setting written in the scene: the player is written again, at the next bar line.
    func set(_ id: Int, _ seq: Sequencer, _ change: (inout Player) -> Void) {
        guard let i = pi(id) else { return }
        let before = players[i]
        change(&players[i])
        if players[i].source != before.source && players[i].technique.needsPhraseSource { entering[id] = 0 }
        rebuild(seq)
    }
    /// Live: its channel, octave, mute and solo, at once.
    func live(_ id: Int, _ seq: Sequencer, _ change: (inout Player) -> Void) {
        guard let i = pi(id) else { return }
        change(&players[i])
        applyLive(seq)
    }
    func toggleSolo(_ id: Int, _ seq: Sequencer) {
        solo = solo == id ? nil : id
        applyLive(seq)
    }
    func audible(_ p: Player) -> Bool { !p.muted && !heldOut.contains(p.id) && (solo == nil || solo == p.id) }

    private func applyLive(_ seq: Sequencer) {
        let s = seq.state.voices
        for p in players {
            for v in voices(p, seq) where s.indices.contains(v) {
                if s[v].channel != p.channel { seq.setVoice(v, .channel, Double(p.channel)) }
                if s[v].octave != p.octave { seq.setVoice(v, .octave, Double(p.octave)) }
                let gate = Double(p.gate ?? 0) / 100
                if abs(s[v].gate - gate) > 0.0005 { seq.setVoice(v, .gate, gate) }
                if s[v].muted == audible(p) { seq.setMuted(voice: v, !audible(p)) }
            }
            if p.technique == .phase, let v = voices(p, seq).first { phasePace(p, v, seq) }
        }
    }
    /// A Phase player's pace as kept with it, given to its voice each time what is live is set (a pace never set
    /// is left as the scene writes it; the scene is written the same either way, so a pace changed never restarts
    /// the voice). The engine takes the same pace again without interrupting anything. By steps: a step at once,
    /// then the pace's wait; gliding: each step over the pace, then the rest in place.
    private func phasePace(_ p: Player, _ v: Int, _ seq: Sequencer) {
        guard p.phPace != nil || p.phRest != nil || p.phSteps != nil else { return }
        let bpb = meter.quarters, q = { (bars: Double) in Int((bars * bpb * 96).rounded()) }
        seq.phase(v, .mode, p.bySteps ? 1 : 0)
        if p.bySteps { seq.phase(v, .holdTime, q(p.pace)) }
        else { seq.phase(v, .transition, q(p.pace)); seq.phase(v, .holdTime, q(p.rest)) }
    }
    /// A Phase player's pace, kept with it and heard at once.
    func setPhase(_ id: Int, _ seq: Sequencer, _ change: (inout Player) -> Void) {
        guard let i = pi(id) else { return }
        change(&players[i])
        if players[i].phPace == nil { players[i].phPace = players[i].pace }       // set once, all three are kept
        if players[i].phRest == nil { players[i].phRest = players[i].rest }
        if players[i].phSteps == nil { players[i].phSteps = players[i].bySteps }
        applyLive(seq)
    }

    /// The ensemble written as a scene and handed over: at the next bar line while playing, at once when stopped.
    /// An edit: the written chords go on from the chord they are at (D3), unless `harmonyFromStart` (a progression
    /// begun again on purpose starts at its first chord).
    func rebuild(_ seq: Sequencer, harmonyFromStart: Bool = false) {
        let json = ensembleJSON()
        guard json != seq.sceneJSON else { applyLive(seq); return }
        rebuilding = true
        defer { rebuilding = false; satieAgain = false }
        if seq.state.playing { _ = seq.replace(json: json, harmonyInPlace: !harmonyFromStart) }
        else { _ = seq.load(json: json, keeping: true); restore(seq) }
    }
    /// After a load: every voice is given what it plays again, and what was set live. On a section's arrival, the
    /// players going on as they were (`goingOn`) are not: they play on from where they are.
    func restore(_ seq: Sequencer) {
        if !seq.state.playing { goingOn = [] }                  // stopped (before an arrival came, say): a fresh load
        sync(seq)
        entering.removeAll()
        for i in lanes.indices where lanes[i].player == 0 || player(lanes[i].player)?.technique == .second {
            if !goingOn.contains(lanes[i].player), let p = lanes[i].shown, lanes[i].voice >= 0 { _ = seq.setPhrase(lanes[i].voice, p, when: 2) }
            propagate(lanes[i].player, seq, when: 2)
        }
        for p in players where p.technique == .ostinato && !goingOn.contains(p.id) { if let v = voices(p, seq).first { sendOst(p, v, seq, when: 2) } }
        applyLive(seq)
        goingOn = []
    }
    /// On a section's arrival: the players that go on through it as they were. Each is the same player with the same
    /// line (its process where it was; an ostinato, the same cycle), its voices written the same in both scenes, so the
    /// engine keeps them playing; one whose line is another's goes on only if that one does. In another meter none
    /// does: the engine starts afresh. Docs/SECTION_HARMONY.md §14.
    private var goingOn: Set<Int> = []
    private func playersGoingOn(_ oldPlayers: [Player], _ oldLanes: [Lane], before: String?, after: String) -> Set<Int> {
        func voices(_ json: String?) -> (beats: String, byId: [String: NSDictionary])? {
            guard let d = json?.data(using: .utf8), let o = try? JSONSerialization.jsonObject(with: d) as? [String: Any],
                  let vs = o["voices"] as? [[String: Any]] else { return nil }
            var m: [String: NSDictionary] = [:]
            for v in vs { if let id = v["id"] as? String { m[id] = v as NSDictionary } }
            return ("\((o["beatsPerBar"] as? Int) ?? 4)/\((o["beatUnit"] as? Int) ?? 4)", m)
        }
        guard let a = voices(before), let b = voices(after), a.beats == b.beats else { return [] }
        func laneOf(_ p: Player) -> Int? { p.lane ?? (p.id == 0 ? 0 : nil) }
        var going: Set<Int> = []
        for np in players {
            guard let op = oldPlayers.first(where: { $0.id == np.id }), op.technique == np.technique,
                  !np.voiceIds.isEmpty, op.voiceIds == np.voiceIds,
                  np.voiceIds.allSatisfy({ id in a.byId[id].map { x in b.byId[id].map { x == $0 } ?? false } ?? false }) else { continue }
            if let l = laneOf(np) {
                guard let ol = laneOf(op), oldLanes.indices.contains(ol), lanes.indices.contains(l),
                      oldLanes[ol].shown == lanes[l].shown, oldLanes[ol].process.kind == lanes[l].process.kind else { continue }
            }
            if np.technique == .ostinato && op.ostinatoNow != np.ostinatoNow { continue }
            if np.technique.needsPhraseSource && !going.contains(np.source) { continue }
            going.insert(np.id)
        }
        return going
    }
    /// The scene playing changed: each lane's voice by its new index, and what was set live set again.
    func sync(_ seq: Sequencer) {
        if meterChanged {                                                   // a new meter is a fresh engine: everything again
            meterChanged = false
            restore(seq)
            if let k = meterKey { seq.setKey(tonic: k.tonic, scale: k.scale, .now) }   // and the key it was in
            meterKey = nil
            if let t = sectionTempo { seq.setTempo(t); sectionTempo = nil }      // a section's own tempo, as it arrives
            if let g = sectionGoing { sectionPlaying = g; sectionGoing = nil }
            return
        }
        for i in lanes.indices {
            guard let p = player(lanes[i].player) else { continue }
            lanes[i].voice = voice(p.voiceIds[0], seq) ?? -1
        }
        if var w = transit, w.way == .suspend, !w.arrived {                 // the bridge has arrived: everything but it rests
            w.arrived = true
            transit = w
            heldOut = Set(players.filter { !$0.heldThrough }.map(\.id))   // a held Pulse plays on through it
        }
        applyLive(seq)
        refollow(seq)
        for (id, _) in entering {
            guard let p = player(id), p.technique == .ostinato, let v = voices(p, seq).first else { continue }
            entering[id] = nil
            sendOst(p, v, seq, when: 2)
            if let i = pi(id) { players[i].ostStatus = "In at the next bar line" }
        }
        for (id, _) in entering {
            guard let p = player(id), p.technique == .second, let l = p.lane, lanes[l].voice >= 0 else { continue }
            entering[id] = nil                                                // a phrase of its own: in at the next bar line
            if let ph = lanes[l].shown { _ = seq.setPhrase(lanes[l].voice, ph, when: 2) }
            lanes[l].status = "In at the next bar line"
        }
    }
    /// At each bar line: players waiting to come in take their phrase where their source's pattern comes round.
    func barTick(_ seq: Sequencer) {
        transitTick(seq)
        formTick(seq)
        directionTick(seq)
        if let k = chosen, seq.state.tonic % 12 == k.tonic, Self.scaleIndex(k.scale) == seq.state.scale { chosen = nil }
        keyTick(seq)
        guard seq.state.playing else { return }
        if let p = lanes.first?.phrase, lanes[0].process.kind == .none, entering[0] == nil {   // the melody, let play
            let n = (livedBars[0] ?? 0) + 1
            livedBars[0] = n
            if n == max(8, 2 * p.bars) { liveWith(p) }
        }
        for (id, waited) in entering {
            guard let p = player(id), let v = voices(p, seq).first, v >= 0 else { continue }
            guard let src = player(p.source), let sv = voices(src, seq).first else { continue }
            let aligned = comesRound(sv, seq)
            if !aligned && waited < 8 { entering[id] = waited + 1; continue }
            entering[id] = nil
            if !aligned, let l = src.lane, let ph = lanes[l].shown { _ = seq.setPhrase(sv, ph, when: 2) }   // together from the top
            enter(p, seq)
        }
    }
    /// The voice's pattern comes round at the next bar line.
    private func comesRound(_ v: Int, _ seq: Sequencer) -> Bool {
        guard seq.state.voices.indices.contains(v) else { return false }
        let vs = seq.state.voices[v]
        let perBar = max(1, Int((seq.state.barQuarters * 4).rounded()))
        guard vs.cycleLen > 0, vs.cycleLen % perBar == 0 else { return false }
        let at = ((vs.cyclePos - 1) % vs.cycleLen + vs.cycleLen) % vs.cycleLen
        let left = vs.cycleLen - at
        return left == perBar || left == perBar - 1
    }
    private func enter(_ p: Player, _ seq: Sequencer) {
        switch p.technique {
        case .phase:
            if let v = voices(p, seq).first, let ph = plays(p.source) { _ = seq.setPhrase(v, ph, when: 2) }
        case .process:
            guard let l = p.lane, let ph = plays(p.source) else { return }
            lanes[l].phrase = ph
            let r = lanes[l].process.range(ph)
            lanes[l].process.level = r.lowerBound
            if lanes[l].process.kind == .build { lanes[l].process.seed = buildSeed(l, ph).0 }   // its order, now the phrase is known
            showing(l) { stageNow(l, seq, when: 2) }
            lanes[l].status = "\(lanes[l].process.kind.name) · in at the next bar line"
            return
        case .harmony: reharmonize(p.id, seq, when: 2)
        case .ostinato:                     // taken here when the bar line came before the scene change was seen
            if let v = voices(p, seq).first { sendOst(p, v, seq, when: 2) }
            if let i = pi(p.id) { players[i].ostStatus = "In at the next bar line" }
        case .second:
            if let l = p.lane, lanes[l].voice >= 0, let ph = lanes[l].shown { _ = seq.setPhrase(lanes[l].voice, ph, when: 2) }
            if let l = p.lane { lanes[l].status = "In at the next bar line" }
        default: break
        }
        propagate(p.id, seq, when: 2)
    }
    /// What a player plays changed: those that take their phrase from it follow, landing with it.
    private func propagate(_ id: Int, _ seq: Sequencer, when: Int32) {
        for f in players where f.source == id && entering[f.id] == nil {
            if goingOn.contains(f.id) {                                   // a section arrived: it plays on, as do its own
                if f.technique == .phase { propagate(f.id, seq, when: when) }
                continue
            }
            switch f.technique {
            case .phase:
                if let v = voices(f, seq).first, let ph = plays(id) { _ = seq.setPhrase(v, ph, when: when, inPlace: inPlace) }
                propagate(f.id, seq, when: when)
            case .process:
                guard let l = f.lane, let ph = plays(id) else { continue }
                lanes[l].phrase = ph
                let r = lanes[l].process.range(ph)
                lanes[l].process.level = min(max(lanes[l].process.level, r.lowerBound), r.upperBound)
                showing(l) { stageNow(l, seq, when: when) }
            case .harmony: reharmonize(f.id, seq, when: when)
            case .satie: satieAgain = true            // its motif is the line as written: written again after this
            case .pulse where f.layers.contains { $0.pitches == 1 }: satieAgain = true   // a layer sounding the line, likewise
            default: break
            }
        }
        // a Drift sounding the line: written again; its elements whose phrase is unchanged are written the same, and
        // play on untouched
        if id == (players.first { $0.technique == .melody }?.id ?? 0),
           players.contains(where: { $0.technique == .drift && !goingOn.contains($0.id) && $0.elements.contains { $0.kind > 0 } }) {
            satieAgain = true
        }
        if satieAgain && !rebuilding {
            satieAgain = false
            rebuild(seq)
        }
    }
    private var satieAgain = false
    private var rebuilding = false

    private var ready = false

    // --- kept between launches --------------------------------------------------------------------------------
    /// The ensemble as it was left: its players and their settings, the phrases (with some of their history), the
    /// key's motion and the tempo. Written within two seconds of a change; read when the app starts.
    struct Saved: Codable, Equatable {
        var players: [Player]
        var lanes: [Lane]
        var nextId: Int
        var selected: Int?
        var keyMoves: Bool
        var keyRate: Int
        var keyMotion: KeyMotion.Settings
        var tempo: Double?
        var keyPedal: Int?
        var piece: String?               // the piece it was saved as or opened from
        var beats: Int?                  // beats in a bar (nil: 4)
        var unit: Int? = nil             // of quarters (nil, 4) or eighths (8)
        var tonic: Int?                  // the piece's key, as chosen (nil: A aeolian)
        var scale: String?
        var form: [Section]? = nil       // its sections, in order (Form)
        var formEnd: String? = nil
        var arrangements: [Arrangement]? = nil   // the piece's arrangements, kept on Arrange
        var relations: [Relation]? = nil  // who listens to whom (Arrange)
        var direction: Direction? = nil   // where the direction axes stand, and a movement recorded on Perform
        var progression: [ChordSpan]? = nil   // the piece's chords, written on Line (read when a piece or passage is opened)
        var chords: OwnChords? = nil          // what plays has in place of them (nil: the piece's), kept with an arrangement
    }
    /// The piece's key as chosen outright: it starts there when opened, and Home returns to it.
    @Published private(set) var homeTonic = 9
    @Published private(set) var homeScale = "aeolian"
    private var chosen: (tonic: Int, scale: String)?    // chosen and not yet arrived (it lands at the bar line)
    /// The piece's meter: `beatsPerBar` of `beatUnit` (quarters, 4, or eighths, 8). A change lands at the next bar
    /// line, the music from its start.
    @Published private(set) var beatsPerBar = 4
    @Published private(set) var beatUnit = 4
    var meter: Meter { Meter(count: beatsPerBar, unit: beatUnit) }
    private var meterChanged = false
    private var meterKey: (tonic: Int, scale: Int)?
    static let meters = 2...9
    /// A meter of quarters.
    func setMeter(_ n: Int, _ seq: Sequencer) { setMeter(Meter.of(n, 4), seq) }
    func setMeter(_ m: Meter, _ seq: Sequencer) {
        let m = Meter.of(m.count, m.unit)
        guard m != meter else { return }
        beatsPerBar = m.count
        beatUnit = m.unit
        meterChanged = seq.state.playing
        goingOn = []                                           // another meter: nothing goes on
        meterKey = (seq.state.tonic % 12, seq.state.scale)
        rebuild(seq)
    }
    static let savedKey = "composeEnsemble"
    private weak var seqRef: Sequencer?
    private var savedTempo: Double?
    private var saving: AnyCancellable?

    private func snapshot() -> Saved {
        var ls = lanes
        for i in ls.indices { ls[i].history = Array(ls[i].history.suffix(16)) }
        return Saved(players: players, lanes: ls, nextId: nextId, selected: selected, keyMoves: keyMoves, keyRate: keyRate,
                     keyMotion: keyMotion, tempo: seqRef?.state.bpm ?? savedTempo, keyPedal: keyPedal, piece: piece, beats: beatsPerBar, unit: beatUnit == 8 ? 8 : nil, tonic: homeTonic, scale: homeScale,
                     form: form, formEnd: formEnd.rawValue, arrangements: arrangements, relations: relations, direction: direction,
                     progression: progression, chords: ownChords)
    }
    /// The piece as last written: autosave runs at most every 2 s while anything published changes (the bar, the
    /// tick fields), but writes only when the piece itself has changed.
    private var lastSaved: Data?
    func saveNow() {
        guard let d = try? JSONEncoder().encode(snapshot()), d != lastSaved else { return }
        lastSaved = d
        UserDefaults.standard.set(d, forKey: Self.savedKey)
    }
    private func load() {
        guard let d = UserDefaults.standard.data(forKey: Self.savedKey), let s = try? JSONDecoder().decode(Saved.self, from: d) else { return }
        apply(s)
    }
    /// A passage's piece state, as it was when kept (its own form and arrangements included).
    fileprivate func applyPassage(_ s: Saved) {
        apply(s)
        meterChanged = false
        piece = s.piece
    }
    private func apply(_ s: Saved, keepForm: Bool = false) {
        guard s.players.first?.technique == .melody, !s.lanes.isEmpty, s.lanes[0].player == 0 else { return }
        if !keepForm {
            form = s.form ?? []
            formEnd = s.formEnd.flatMap(FormEnd.init(rawValue:)) ?? .stay
            sectionPlaying = nil; sectionGoing = nil
            arrangements = s.arrangements ?? []
            arrangement = nil
            direction = s.direction ?? Direction()        // the piece's; an arrangement or section leaves it as it is
            directionRec = nil
            // nothing of the piece before carries into this one: what was being tried, the key on its way or
            // moving, a transition under way, the last play-through, the territory, whose line Line shows
            trial = nil
            keyOpen = false; keyPending = nil; chosen = nil; keyAway = 0
            transit = nil; heldOut = []; bridge = nil
            wear = nil
            territoryOpen = nil; territoryEntry = nil; territoryUndo = []; loopSection = nil
            pulseOpen = nil; pulseEntry = nil; pulseUndo = []; pulseLands = [:]
            driftOpen = nil; driftEntry = nil; driftUndo = []; driftLands = [:]
            lineLane = 0
            livedBars = [:]
            lineChanging = []
            progression = s.progression                       // the piece's; a section or arrangement brought in keeps it
        }
        ownChords = s.chords                                  // what plays has of its own: an arrangement's, a section's
        progressionUndo = []
        piece = s.piece
        entering.removeAll()
        players = s.players
        lanes = s.lanes
        relations = (s.relations ?? []).filter { r in s.players.contains { $0.id == r.listener } && s.players.contains { $0.id == r.to } }
        nextId = max(s.nextId, (s.players.map(\.id).filter { !Pulse.reservedIds.contains($0) }.max() ?? 0) + 1)
        if Pulse.reservedIds.contains(nextId) { nextId = Pulse.reservedIds.upperBound + 1 }
        selected = s.selected
        keyMoves = s.keyMoves
        keyRate = s.keyRate
        keyMotion = s.keyMotion
        keyPedal = s.keyPedal ?? 0
        let m = Meter.of(s.beats ?? 4, s.unit ?? 4)
        beatsPerBar = m.count; beatUnit = m.unit
        homeTonic = s.tonic ?? 9
        homeScale = s.scale.flatMap { Self.scaleIndex($0) != nil ? $0 : nil } ?? "aeolian"
        savedTempo = s.tempo
        for i in lanes.indices where lanes[i].phrase != nil { lanes[i].status = "As you left it" }
    }

    // --- pieces: the ensemble saved under a name, to open again (listed on the Scenes page) --------------------
    struct Piece: Codable, Identifiable, Equatable {
        var id = UUID()
        var name: String
        var date: Date
        var key: String
        var tempo: Int
        var players: Int
        var saved: Saved
    }
    @Published var pieces: [Piece] = [] {
        didSet {
            #if !NUMERUS_PLUGIN
            if pieces != oldValue { Self.sharePiecesWithPlugIn() }
            #endif
        }
    }
    /// The plug-in's copies of the saved pieces, in the App Group (Pieces/): the app's own files stay the originals,
    /// and the copies are made to match them (each written only when it differs; one gone from the app goes).
    static var sharedPieceFolder: URL? {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: PresetLibrary.appGroup)?.appendingPathComponent("Pieces", isDirectory: true)
    }
    static func sharePiecesWithPlugIn() {
        guard let dst = sharedPieceFolder else { return }
        let fm = FileManager.default
        try? fm.createDirectory(at: dst, withIntermediateDirectories: true)
        let mine = ((try? fm.contentsOfDirectory(at: pieceFolder, includingPropertiesForKeys: nil)) ?? []).filter { $0.pathExtension == "json" }
        let names = Set(mine.map(\.lastPathComponent))
        for old in (try? fm.contentsOfDirectory(at: dst, includingPropertiesForKeys: nil)) ?? [] where !names.contains(old.lastPathComponent) {
            try? fm.removeItem(at: old)
        }
        for f in mine {
            let to = dst.appendingPathComponent(f.lastPathComponent)
            if let a = try? Data(contentsOf: f), (try? Data(contentsOf: to)) != a { try? a.write(to: to, options: .atomic) }
        }
    }
    /// The saved pieces as the plug-in sees them (the App Group's copies), newest first.
    static func sharedPieces() -> [Piece] {
        guard let dir = sharedPieceFolder else { return [] }
        let files = (try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil)) ?? []
        return files.filter { $0.pathExtension == "json" }
            .compactMap { try? JSONDecoder().decode(Piece.self, from: Data(contentsOf: $0)) }
            .sorted { $0.date > $1.date }
    }
    @Published var piece: String?                     // the piece this ensemble was saved as or opened from
    // the piece's arrangements (kept on Arrange; Form makes sections from them)
    @Published var arrangements: [Arrangement] = []
    @Published var arrangement: String?               // the arrangement last kept or opened (marked on Arrange)
    // the form (Form; played on Perform)
    @Published var form: [Section] = []
    @Published var formEnd = FormEnd.stay
    @Published var sectionPlaying: Int?               // the section playing (nil: the arrangement as set, outside the form)
    @Published var sectionGoing: Int?                 // asked for, landing at the next bar line
    @Published var sectionBar = 0                     // bars into the section playing
    @Published var transit: Transit?                  // a transition under way (Accumulate, Dissolve, Suspend)
    /// The territory open (docs/TERRITORY.md): its section, as the section was when entered (for Back), the places
    /// left (for Undo), the place last asked for and the one sounding. While it is open the section loops.
    @Published var territoryOpen: Int?
    // the Pulse surface (PulseView): the player whose rings are open, its layers as they were, each edit's undo,
    // and for a layer whose breath was drawn, the beat at which it lands
    @Published var pulseOpen: Int?
    var pulseEntry: [PulseLayer]?
    @Published var pulseUndo: [[PulseLayer]] = []
    var pulseLands: [Int: Double] = [:]
    @Published var driftOpen: Int?
    var driftEntry: [DriftElement]?
    @Published var driftUndo: [[DriftElement]] = []
    /// For an element changed while playing: the beat at which the change is written (the next bar line).
    @Published var driftLands: [Int: Double] = [:]
    var contextAsk = 0                   // the latest "Hear it in context", so an earlier one waiting to restart gives way
    var territoryEntry: Section?
    @Published var territoryUndo: [[Int]] = []
    @Published var territorySent: [Int] = [0, 0]
    @Published var territorySounding: [Int] = [0, 0]
    var loopSection: Int?
    /// Changes land on the beat, in place, while a territory is open; at the bar line otherwise.
    var auditioning: Bool { territoryOpen != nil }
    /// A change by hand (a note added, moved, accented, rested; Undo; Home): what plays goes on from where it is.
    private var handEdit = false
    /// Followers take a change where they are, not from their start: while auditioning, or after a change by hand.
    private var inPlace: Bool { auditioning || handEdit }
    @Published var heldOut: Set<Int> = []             // players a transition keeps silent for now
    @Published var wear: Wear? { didSet { if wear == nil { wearToken &+= 1 } } }   // how the line held up when last tried (Line)
    private var wearToken = 0                         // moves on when the line changes: a play-through under way is then of another
    private var lineChanging: Set<Int> = []           // players whose new line is on its way (sent, the bar line not yet reached)
    @Published var passages: [Passage] = ComposeModel.loadPassages()   // passages kept, newest first (Library)
    @Published var keeping = false
    @Published var passageStatus = ""
    @Published var wearing = false
    var bridge: (tonic: Int, scale: String)?          // Suspend: the held fifth, in the next section's key
    private var sectionTempo: Double?
    fileprivate func snapshotForSection() -> Saved { snapshot() }
    // Pieces are kept one file each, in Documents/Pieces (named by id): a piece saved writes only its own file.
    // Before, they were one blob in UserDefaults under "composePieces"; it is moved into files once and removed.
    private static let piecesKey = "composePieces"
    static var pieceFolder: URL {
        let u = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Pieces", isDirectory: true)
        try? FileManager.default.createDirectory(at: u, withIntermediateDirectories: true)
        return u
    }
    private static func pieceFile(_ id: UUID) -> URL { pieceFolder.appendingPathComponent("\(id.uuidString).json") }
    #if DEBUG
    /// `-failWrites`: every piece and passage written fails, as a full disk would (the failure paths, tested).
    static var failWrites = ProcessInfo.processInfo.arguments.contains("-failWrites")
    #endif
    /// Written whole or not at all (atomic: a file already there stays as it was if the write fails).
    private static func writeFile(_ d: Data, _ url: URL) throws {
        #if DEBUG
        if failWrites { throw CocoaError(.fileWriteOutOfSpace) }
        #endif
        try d.write(to: url, options: .atomic)
    }
    private static func writePiece(_ p: Piece) throws { try writeFile(JSONEncoder().encode(p), pieceFile(p.id)) }
    /// What a failed write says: the reason as the system gives it.
    private static func reason(_ e: Error) -> String { (e as NSError).localizedFailureReason ?? e.localizedDescription }
    private static func loadPieces() -> [Piece] {
        if let d = UserDefaults.standard.data(forKey: piecesKey), let old = try? JSONDecoder().decode([Piece].self, from: d) {
            if old.allSatisfy({ (try? writePiece($0)) != nil }) { UserDefaults.standard.removeObject(forKey: piecesKey) }
        }
        let files = (try? FileManager.default.contentsOfDirectory(at: pieceFolder, includingPropertiesForKeys: nil)) ?? []
        return files.filter { $0.pathExtension == "json" }
            .compactMap { try? JSONDecoder().decode(Piece.self, from: Data(contentsOf: $0)) }
            .sorted { $0.date > $1.date }
    }
    /// The ensemble as it is now, under a name: a piece of that name is replaced, else a new one is added. Nil when it
    /// is written; else what to tell the musician. The Library changes only once the file is written: if it is not,
    /// the piece saved before under that name (its file) is as it was, and what plays is untouched.
    func savePiece(_ name: String, _ seq: Sequencer) -> String? {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty else { return "Not saved: a piece needs a name" }
        let was = piece
        piece = n
        let s = seq.state
        var p = Piece(name: n, date: Date(), key: "\(Self.noteName(s.tonic)) \(Sequencer.scaleName(s.scale).lowercased())",
                      tempo: Int(s.bpm.rounded()), players: players.count, saved: snapshot())
        let i = pieces.firstIndex { $0.name == n }
        if let i { p.id = pieces[i].id }                                         // same file
        do { try Self.writePiece(p) } catch {
            piece = was
            return "Not saved: “\(n)” could not be written (\(Self.reason(error))). \(i == nil ? "Nothing was added to the Library" : "The copy saved before is unchanged"); the piece is still here to save again."
        }
        if let i { pieces.remove(at: i) }
        pieces.insert(p, at: 0)
        return nil
    }
    #if !NUMERUS_PLUGIN
    /// A piece opened: its players, phrases, key motion and tempo, played from the next load of the scene.
    func open(_ p: Piece, _ app: AppModel) {
        apply(p.saved)
        piece = p.name
        ready = false
        if app.page == .line || app.page == .arrange { prepare(app) }
        app.page = .line
    }
    #endif
    /// What a new piece is begun from (docs/STARTING_POINTS.md): a line, chords, or a pulse. Nothing of it is stored:
    /// a piece holds whatever material it has, and can become anything.
    enum Start: String, CaseIterable { case line, chords, pulse }
    /// A new, untitled piece in A aeolian at 80, 4/4; no arrangements, no sections. Saved pieces are untouched.
    /// From a line: the melody alone (a first line made at once). From chords: a progression to change, voiced by a
    /// Chords player, and the melody with no line (silent). From a pulse: a Pulse player, and the melody with no line.
    /// Nothing else joins: the musician adds the players.
    #if !NUMERUS_PLUGIN
    func newPiece(_ app: AppModel, from start: Start = .line, meter m: Meter = .common, tonic: Int = 9, scale: String = "aeolian",
                  tempo: Double = 80, character: Phrase.Character = .contemplative) {
        var second: Player?
        if start == .chords { second = Player(id: 1, technique: .chords, name: "Chords", channel: 2, writtenChannel: 2) }
        if start == .pulse {                                                  // its own notes, to be changed on Arrange
            var p = Player(id: Pulse.reservedId, technique: .pulse, name: "Pulse", channel: 15, writtenChannel: 15)
            var l = PulseLayer(); l.pitches = 3; l.notes = [0, 2, 4, 2]
            p.pulseLayers = [l]
            second = p
        }
        let melody = Player(id: 0, technique: .melody, name: "Melody", channel: 1, writtenChannel: 1, lane: 0)
        var lane = Lane(player: 0, voice: V.phrase, kind: .motif)
        lane.character = character
        var fresh = Saved(players: [melody] + (second.map { [$0] } ?? []),
                          lanes: [lane], nextId: 2, selected: second?.id ?? 0, keyMoves: false,
                          keyRate: 8, keyMotion: KeyMotion.Settings(), tempo: tempo, keyPedal: 0, piece: nil, beats: m.count, unit: m.unit == 8 ? 8 : nil,
                          tonic: ((tonic % 12) + 12) % 12, scale: Self.scaleIndex(scale) != nil ? scale : "aeolian")
        if start == .chords { fresh.progression = Self.startingProgressions[0].chords(m) }
        apply(fresh)
        piece = nil
        lineLane = 0
        ready = false
        app.page = start == .pulse ? .arrange : .line                       // a pulse's notes are chosen on Arrange
        prepare(app)
    }
    #endif
    // --- the chords written on Line ------------------------------------------------------------------------------
    var hasChords: Bool { !(chords ?? []).isEmpty }
    /// A progression to begin from (docs/STARTING_POINTS.md §4): degrees of the key, so they read in any key.
    struct Starting { let name: String; let about: String; let items: [(String, Int, Int?)]   // symbol, bars, bass
        func chords(_ m: Meter) -> [ChordSpan] { items.map { ChordSpan(symbol: $0.0, length: $0.1 * m.count, unit: m.unit, bass: $0.2) } }
    }
    static let startingProgressions: [Starting] = [
        Starting(name: "Tonal", about: "I, vi, IV, V: home, away, and back.", items: [("1", 2, nil), ("6", 2, nil), ("4", 2, nil), ("5", 2, nil)]),
        Starting(name: "Modal", about: "Two chords rocking: i and ♭VII in a minor key.", items: [("1", 2, nil), ("7", 2, nil)]),
        Starting(name: "Descending", about: "Down by step to the dominant.", items: [("1", 2, nil), ("7", 2, nil), ("6", 2, nil), ("V", 2, nil)]),
        Starting(name: "Over a pedal", about: "Chords changing over the tonic held below.", items: [("1", 2, 0), ("4", 2, 0), ("5", 2, 0), ("1", 2, 0)]),
        Starting(name: "Common tones", about: "Each chord keeps two notes of the last.", items: [("1", 2, nil), ("3", 2, nil), ("6", 2, nil), ("4", 2, nil)]),
        Starting(name: "One chord", about: "A single chord, held.", items: [("1", 4, nil)]),
    ]
    /// The chords as written, changed: heard from the next bar line (the players already playing carry on). What is
    /// changed is what sounds: the piece's chords while what plays takes them (every section that takes them
    /// changes too), else what plays has of its own. Undoable.
    func setChords(_ p: [ChordSpan]?, _ seq: Sequencer, fromStart: Bool = false) {
        let new = (p ?? []).isEmpty ? nil : p
        guard new != chords else { return }
        remember()
        switch ownChords {
        case nil: progression = new
        case .own?, .keyOnly?: ownChords = .own(new ?? [])                  // a progression begun here is its own
        }
        rebuild(seq, harmonyFromStart: fromStart)
    }
    private func remember() {
        progressionUndo.append(ChordsBefore(piece: progression, own: ownChords))
        if progressionUndo.count > 32 { progressionUndo.removeFirst() }
    }
    func undoChords(_ seq: Sequencer) {
        guard let last = progressionUndo.popLast() else { return }
        progression = last.piece
        ownChords = last.own
        rebuild(seq)
    }
    /// Whose chords what plays takes (docs/SECTION_HARMONY.md). Each is heard from the next bar line and undoable;
    /// none of them changes the piece's chords.
    enum ChordsOwner: Equatable { case piece, own, keyOnly }
    var chordsOwner: ChordsOwner {
        switch ownChords { case nil: .piece; case .own?: .own; case .keyOnly?: .keyOnly }
    }
    /// The piece's chords again: what plays takes them, and its own are left (Undo brings them back).
    func usePieceChords(_ seq: Sequencer) {
        guard ownChords != nil else { return }
        remember(); ownChords = nil; rebuild(seq)
    }
    /// Chords of its own for what plays, at once: a copy of those sounding, to change without touching the piece's.
    func useOwnChords(_ seq: Sequencer) {
        guard chordsOwner != .own else { return }
        remember(); ownChords = .own(chords ?? progression ?? []); rebuild(seq)
    }
    /// No written chords for what plays: the key alone.
    func useKeyOnly(_ seq: Sequencer) {
        guard chordsOwner != .keyOnly else { return }
        remember(); ownChords = .keyOnly; rebuild(seq)
    }
    /// The sections and arrangements that take the piece's chords (an edit of them is heard in each).
    var takingPieceChords: (sections: [String], arrangements: [String]) {
        (form.filter { $0.saved.chords == nil }.map(\.name), arrangements.filter { $0.saved.chords == nil }.map(\.name))
    }
    /// A section's or arrangement's chords, in words (nil: the piece has none and it has none of its own).
    func chordsWords(_ o: OwnChords?) -> String? {
        switch o {
        case nil: progression == nil ? nil : "the piece’s chords"
        case .own(let p)?: p.isEmpty ? "no chords" : "its own chords (\(p.count))"
        case .keyOnly?: "no chords"
        }
    }
    /// Where what plays came from, for saying whose own chords these are.
    var playsFrom: String? {
        if let k = sectionPlaying, form.indices.contains(k) { return form[k].name }
        return arrangement
    }
    func editChord(_ i: Int, _ seq: Sequencer, _ change: (inout ChordSpan) -> Void) {
        guard var p = chords, p.indices.contains(i) else { return }
        change(&p[i])
        p[i].setLength(min(max(1, p[i].length(unit: beatUnit)), 16 * beatsPerBar), unit: beatUnit)
        setChords(p, seq)
    }
    func addChord(_ symbol: String, after i: Int?, _ seq: Sequencer) {
        var p = chords ?? []
        let c = ChordSpan(symbol: symbol, length: 2 * beatsPerBar, unit: beatUnit)
        if let i, p.indices.contains(i) { p.insert(c, at: i + 1) } else { p.append(c) }
        setChords(p, seq)
    }
    func removeChord(_ i: Int, _ seq: Sequencer) {
        guard var p = chords, p.indices.contains(i) else { return }
        p.remove(at: i)
        setChords(p, seq)
    }
    func moveChord(_ i: Int, by d: Int, _ seq: Sequencer) {
        guard var p = chords, p.indices.contains(i), p.indices.contains(i + d) else { return }
        p.swapAt(i, i + d)
        setChords(p, seq)
    }
    /// A player that needs a line and whose source has none: it waits, silent.
    func waitsForLine(_ p: Player) -> Bool { p.technique.needsLine && plays(p.source) == nil && written(p.source) == nil }
    /// A line made from the chords written (docs/STARTING_POINTS.md §6), as the melody's: generated as on Line, then
    /// each note moved to the nearest tone (root, third or fifth, down on a tie) of the chord sounding under it.
    /// Chosen on request only; it replaces the melody's line, undoable as any new line is.
    func deriveFromChords(_ seq: Sequencer) {
        guard let prog = chords, !prog.isEmpty else { return }
        let m = meter, total = prog.reduce(0) { $0 + $1.length(unit: m.unit) }
        let bars = min(8, max(1, (total + m.count - 1) / m.count))
        var p = Phrase.generate(lanes[0].kind, lanes[0].character, bars: bars, beatsPerBar: m.count, unit: m.unit)
        for j in p.notes.indices {
            let beat = (p.notes[j].at / m.unitTicks) % total
            var acc = 0, root = 0
            for c in prog { if beat < acc + c.length(unit: m.unit) { root = Self.chordRoot(c.symbol); break }; acc += c.length(unit: m.unit) }
            let d = p.notes[j].degree
            for k in [0, -1, 1, -2, 2] where [0, 2, 4].contains(((d + k - root) % 7 + 7) % 7) { p.notes[j].degree = d + k; break }
            p.notes[j].alter = 0
        }
        lanes[0].bars = bars
        adoptNow(0, p, "Derived from Chords", seq, remember: true, fresh: true)
        lanes[0].status = "Derived from Chords"
    }
    /// The scale degree a written chord stands on (0 the tonic).
    static func chordRoot(_ s: String) -> Int {
        Int(s).map { $0 - 1 } ?? ["bII": 1, "bIII": 2, "iv": 3, "V": 4, "V7": 4, "bVI": 5, "bVII": 6][s] ?? 0
    }
    /// The chords written, and a Chords player to voice them if there is none (D1: what is written is heard).
    func startChords(_ s: Starting, _ seq: Sequencer) {
        setChords(s.chords(meter), seq, fromStart: true)        // begun again: from its first chord
        if !players.contains(where: { $0.technique == .chords }) { add(.chords, seq) }
    }

    /// Nil when renamed (its file written); else what to tell the musician, the piece as it was.
    func renamePiece(_ p: Piece, to name: String) -> String? {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, let i = pieces.firstIndex(where: { $0.id == p.id }) else { return nil }
        var q = pieces[i]
        q.name = n
        do { try Self.writePiece(q) } catch { return "Not renamed: “\(pieces[i].name)” could not be written (\(Self.reason(error))). It is unchanged." }
        if piece == pieces[i].name { piece = n }
        pieces[i] = q
        return nil
    }
    func deletePiece(_ p: Piece) {
        pieces.removeAll { $0.id == p.id }
        try? FileManager.default.removeItem(at: Self.pieceFile(p.id))
    }
    static func noteName(_ pc: Int) -> String { ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"][((pc % 12) + 12) % 12] }

    init() {
        #if !NUMERUS_PLUGIN                       // (the plug-in keeps nothing of its own: the host keeps the piece chosen)
        pieces = Self.loadPieces()
        if let d = UserDefaults.standard.data(forKey: "composeLibrary"), let k = try? JSONDecoder().decode([Kept].self, from: d) { library = k }
        if let d = UserDefaults.standard.data(forKey: "composeLived"), let k = try? JSONDecoder().decode([Kept].self, from: d) { lived = k }
        if !ProcessInfo.processInfo.arguments.contains("-freshEnsemble") { load() }
        saving = objectWillChange                                  // sent before the change: received after it
            .receive(on: RunLoop.main)
            .throttle(for: .seconds(2), scheduler: RunLoop.main, latest: true)
            .sink { [weak self] _ in self?.saveNow() }
        #endif
    }

    #if NUMERUS_PLUGIN
    /// The plug-in: a saved piece, ready for the host's transport. A piece with a form stands at its first section,
    /// and goes back there whenever the host stops.
    func begin(_ p: Piece, _ seq: Sequencer) {
        seqRef = seq
        apply(p.saved)
        piece = p.name
        ready = true
        let json = ensembleJSON()
        if seq.state.playing { _ = seq.replace(json: json) } else { _ = seq.load(json: json) }   // playing: in at the bar line
        restore(seq)
        applyDirection(seq)
        if let t = savedTempo { seq.setTempo(t); savedTempo = nil }
        if !form.isEmpty { goToSection(0, seq) }
    }
    /// The host stopped: what was arriving is let go, and a form starts again from its first section.
    func hostStopped(_ seq: Sequencer) {
        endTransit(seq)
        if !form.isEmpty { goToSection(0, seq) }
    }
    #else
    /// The Compose ensemble playing, with a phrase in the melody.
    func prepare(_ app: AppModel) {
        guard let seq = app.sequencer else { return }
        seqRef = seq
        if !(app.current?.id.hasSuffix("compose.json") ?? false) {
            guard let p = app.presets.first(where: { $0.id.hasSuffix("compose.json") }) else { return }
            app.open(p)
            ready = false
        }
        if !ready {                                                         // the scene (re)loaded: what was here plays again
            ready = true
            let was = seq.state.playing
            _ = seq.load(json: ensembleJSON())
            restore(seq)
            applyDirection(seq)
            if let t = savedTempo { seq.setTempo(t); savedTempo = nil }
            if was { seq.play() }
            if lanes[0].phrase == nil && progression == nil && chords == nil && !players.contains(where: { $0.technique == .pulse }) {   // a Line piece
                generate(0, seq)
                lanes[0].status = "A first phrase. Play, then shape it."
            }
        }
    }
    #endif

    // --- making and adopting material -------------------------------------------------------------------
    private func adopt(_ i: Int, _ p: Phrase, _ what: String, _ seq: Sequencer, remember: Bool = true, fresh: Bool = false) {
        showing(i) { adoptNow(i, p, what, seq, remember: remember, fresh: fresh) }
    }
    /// `fresh`: a new line (generated, taken, from the library): it becomes the line's Home.
    func adoptNow(_ i: Int, _ p: Phrase, _ what: String, _ seq: Sequencer, remember: Bool, fresh: Bool = false) {
        wear = nil                                                           // what was tried was another line
        if remember, let old = lanes[i].phrase { lanes[i].history.append(old); if lanes[i].history.count > 64 { lanes[i].history.removeFirst() } }
        if lanes[i].phrase != p { livedBars[lanes[i].player] = 0 }
        if fresh { lanes[i].home = p } else if lanes[i].home == nil { lanes[i].home = lanes[i].phrase ?? p }   // (a piece saved before Home: the line as it was)
        lanes[i].phrase = p
        // notes rested by hand stay to be brought back while their place is empty; new material leaves none
        if handEdit { lanes[i].rests.removeAll { r in p.notes.contains { $0.at == r.at } || r.at >= p.length } } else { lanes[i].rests = [] }
        var play = p
        if lanes[i].process.kind != .none {                                  // the process goes on with the new material
            let r = lanes[i].process.range(p)
            lanes[i].process.level = min(max(lanes[i].process.level, r.lowerBound), r.upperBound)
            play = lanes[i].process.apply(p)
            lanes[i].process.stage = play
            lanes[i].process.stagedAt = cycles(lanes[i].voice, seq)
        }
        if entering[lanes[i].player] != nil || lanes[i].voice < 0 { lanes[i].status = "\(what) · comes in at a bar line"; return }
        let ok = seq.setPhrase(lanes[i].voice, play, when: 2, inPlace: handEdit)
        if ok && seq.state.playing { lineChanging.insert(lanes[i].player) }
        propagate(lanes[i].player, seq, when: 2)
        lanes[i].status = ok ? (seq.state.playing ? "\(what) · at the next bar line" : what) : "Not taken: try again"
    }

    /// The line changed by hand (a note added, removed, moved, accented, rested): adopted at once, landing at the
    /// next bar line in place (the line goes on from where it is, not from its start), with the line before it kept
    /// for Undo. Only the line as written: not while a process plays a stage of it. `rest`: a note taken out to be
    /// brought back.
    func editLine(_ i: Int, _ what: String, _ seq: Sequencer, rest: Phrase.Note? = nil, _ change: (inout Phrase) -> Bool) {
        guard lanes.indices.contains(i), var p = lanes[i].phrase else { return }
        guard lanes[i].process.kind == .none else { lanes[i].status = "Editing works on the line as written: its process is set on Arrange"; return }
        guard change(&p) else { return }
        p.notes.sort { $0.at < $1.at }
        handEdit = true
        defer { handEdit = false }
        if let rest { lanes[i].rests.removeAll { $0.at == rest.at }; lanes[i].rests.append(rest) }
        adopt(i, p, what, seq)
    }
    /// A note rested by hand, back in its place.
    func bringBack(_ i: Int, _ r: Phrase.Note, _ seq: Sequencer) {
        guard lanes.indices.contains(i), lanes[i].rests.contains(r) else { return }
        editLine(i, "a note brought back", seq) { q in
            guard !q.notes.contains(where: { $0.at == r.at }) else { return false }
            for j in q.notes.indices where q.notes[j].at < r.at && q.notes[j].at + q.notes[j].len > r.at {
                q.notes[j].len = max(Phrase.tpq / 4, r.at - q.notes[j].at)
            }
            q.notes.append(r)
            return true
        }
    }
    /// Home: the line's first version again, exactly, taken in place; the other players go on as they are.
    func home(_ i: Int, _ seq: Sequencer) {
        guard lanes.indices.contains(i), let h = lanes[i].home else { return }
        guard h != lanes[i].phrase else { lanes[i].status = "At home: the line as it began"; return }
        guard lanes[i].process.kind == .none else { lanes[i].status = "Home works on the line as written: its process is set on Arrange"; return }
        if trial?.lane == i { trial = nil }
        handEdit = true
        defer { handEdit = false }
        lanes[i].rests = []
        adopt(i, h, "Home: the line as it began", seq)
    }

    func generate(_ i: Int, _ seq: Sequencer) {
        let l = lanes[i]
        guard let (made, leant) = leaning({ $0 }, { Phrase.generate(l.kind, l.character, bars: l.bars, beatsPerBar: max(2, beatsPerBar), unit: beatUnit) }) else { return }   // the piece's meter (the engine takes a new scene only once it plays)
        var p = made
        if keyOpen || keyMotion.ambiguity >= 50, let last = p.notes.indices.last, ((p.notes[last].degree % 7) + 7) % 7 == 0 { p.notes[last].degree += 1 }   // no home to close on (phrases are in seven degrees)
        adopt(i, p, "New \(l.kind.name.lowercased()), \(l.character.name.lowercased())" + (leant ? ", leaning to yours" : ""), seq, fresh: true)
    }
    func more(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return generate(i, seq) }
        if p.shape == 0 { return generate(i, seq) }                          // a recorded phrase has no shape to say again
        guard let (m, leant) = leaning({ $0 }, { p.more() }) else { return }
        adopt(i, m, "More like this" + (leant ? ", leaning to yours" : ""), seq)
    }
    func develop(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase, let ((d, name), leant) = leaning({ $0.0 }, { p.developed() }) else { return }
        adopt(i, d, "Developed: \(name.lowercased())" + (leant ? ", leaning to yours" : ""), seq)
    }
    func simplify(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        guard let s = p.simplified() else { lanes[i].status = "As simple as it can be"; return }
        adopt(i, s, "Simplified", seq)
    }
    func answer(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        adopt(i, p.answered(), "Question and answer", seq)
    }
    /// Augmentation: the line at half speed, twice as long (within eight bars).
    func augment(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        guard let a = p.scaled(2, 1) else { lanes[i].status = "It cannot grow longer"; return }
        adopt(i, a, "Augmented", seq)
    }
    /// Diminution: the line at twice the speed, stated twice, so that it keeps its length.
    func diminish(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        guard let d = p.scaled(1, 2, restate: true) else { lanes[i].status = "It cannot be quicker"; return }
        adopt(i, d, "Diminished, stated twice", seq)
    }
    /// Nothing waiting goes ahead: what plays goes on as it is.
    func hold(_ i: Int, _ seq: Sequencer) {
        let v = lanes[i].voice
        let waiting = seq.state.voices.indices.contains(v) && seq.state.voices[v].varPending
        if v >= 0 { seq.cancelPending(v) }
        lanes[i].process.auto = false
        if waiting {
            let id = lanes[i].player
            // a new line on its way: the one before it stays (a process's next stage alone leaves the line as written)
            if lineChanging.contains(id), let back = lanes[i].history.popLast() { lanes[i].phrase = back }
            if lanes[i].process.kind != .none, let now = seq.phrase(v) { lanes[i].process.stage = now }   // the stage sounding
            lineChanging.remove(id)
            propagate(id, seq, when: 2)                       // those following it: with what plays, not what was coming
        }
        lanes[i].status = "Holding: it plays on as it is"
    }
    func undo(_ i: Int, _ seq: Sequencer) {
        guard let back = lanes[i].history.popLast() else { lanes[i].status = "Nothing to undo"; return }
        if trial?.lane == i, lanes[i].history.count < trial?.history ?? 0 { trial = nil }
        handEdit = true                                                      // undone in place, as a change by hand is
        defer { handEdit = false }
        adopt(i, back, "Undone", seq, remember: false)
    }

    // --- touch: material tried, then kept or taken back (docs/TOUCH.md) ----------------------------------------
    struct Trial {
        var lane: Int
        var base: Phrase?                    // what played before the trying began
        var history: Int                     // the lane's undo history then
        var source: Phrase                   // what the last gesture worked on
        var what: String
        var make: (Phrase, UInt32) -> Phrase?
    }
    @Published var trial: Trial?
    /// A gesture's result, heard from the next bar line: tried, not kept yet. Another gesture works on what it hears.
    @discardableResult
    func tryOut(_ i: Int, _ what: String, _ seq: Sequencer, _ make: @escaping (Phrase, UInt32) -> Phrase?) -> Bool {
        guard lanes.indices.contains(i), let source = lanes[i].phrase else { return false }
        guard let p = make(source, .random(in: 1...UInt32.max)), p != source else {
            lanes[i].status = "\(what): nothing to change there"
            return false
        }
        if trial?.lane != i {
            keepTrial()
            trial = Trial(lane: i, base: source, history: lanes[i].history.count, source: source, what: what, make: make)
        } else {
            trial?.source = source; trial?.what = what; trial?.make = make
        }
        adopt(i, p, "Trying: \(what)", seq)
        return true
    }
    /// The same gesture, answered another way.
    func tryAgain(_ seq: Sequencer) {
        guard let t = trial, lanes.indices.contains(t.lane) else { return }
        for _ in 0..<8 {
            if let p = t.make(t.source, .random(in: 1...UInt32.max)), p != lanes[t.lane].phrase {
                adopt(t.lane, p, "Trying: \(t.what), another way", seq)
                return
            }
        }
        lanes[t.lane].status = "\(t.what): no other way"
    }
    func keepTrial() {
        guard let t = trial else { return }
        trial = nil
        if lanes.indices.contains(t.lane) { lanes[t.lane].status = "Kept: \(t.what)" }
    }
    /// Back to what played before the trying began; nothing tried stays in the undo history.
    func backFromTrial(_ seq: Sequencer) {
        guard let t = trial else { return }
        trial = nil
        guard lanes.indices.contains(t.lane), let base = t.base else { return }
        if lanes[t.lane].history.count > t.history { lanes[t.lane].history.removeLast(lanes[t.lane].history.count - t.history) }
        adopt(t.lane, base, "Back to before", seq, remember: false)
    }
    /// The lane's name, for choosing which phrase to play.
    func laneTitle(_ i: Int) -> String { i == 0 ? "Melody" : (player(lanes[i].player)?.name ?? "Lane \(i + 1)") }
    /// The lanes that are a player's own line, made on Line: the melody and each second melody. (A process
    /// player's lane is what it makes of its source, shown on Arrange.)
    var ownLines: [Int] { lanes.indices.filter { $0 == 0 || player(lanes[$0].player)?.technique == .second } }
    /// The line Line is working on now.
    var lineShown: Int { ownLines.contains(lineLane) ? lineLane : 0 }
    /// What was played on the keyboard in the last bars becomes the phrase.
    func take(_ i: Int, _ seq: Sequencer) async {
        guard seq.state.playing else { lanes[i].status = "Press Play, play on the keyboard, then Take"; return }
        let bars = lanes[i].bars, who = lanes[i].player
        seq.recordPattern(V.take, from: V.keys, bars: bars)
        try? await Task.sleep(for: .milliseconds(150))
        guard lanes.indices.contains(i), lanes[i].player == who else { return }   // its player was removed meanwhile
        guard var p = seq.phrase(V.take), !p.isEmpty else {
            lanes[i].status = "Nothing was played in the last \(bars == 1 ? "bar" : "\(bars) bars")"
            return
        }
        p.kind = lanes[i].kind; p.character = lanes[i].character; p.shape = 0; p.surface = 0
        if player(lanes[i].player)?.technique == .second { p.notes = p.notes.map { var n = $0; n.degree -= 7; return n } }   // it sits an octave lower
        adopt(i, p, "Taken from the keyboard", seq, fresh: true)
    }

    // --- processes ------------------------------------------------------------------------------------------
    private func cycles(_ v: Int, _ seq: Sequencer) -> Int {
        seq.state.voices.indices.contains(v) ? seq.state.voices[v].cycles : 0
    }
    /// The stage at the process's level goes to the voice, where its pattern next comes round.
    private func stage(_ i: Int, _ seq: Sequencer) {
        showing(i) { stageNow(i, seq, when: 3) }
    }
    private func stageNow(_ i: Int, _ seq: Sequencer, when: Int32) {
        guard let p = lanes[i].phrase else { return }
        lineChanging.remove(lanes[i].player)                 // what is on its way now is a stage of the line as written
        let s = lanes[i].process.apply(p)
        lanes[i].process.stage = s
        lanes[i].process.stagedAt = cycles(lanes[i].voice, seq)
        guard lanes[i].voice >= 0, entering[lanes[i].player] == nil else { return }
        _ = seq.setPhrase(lanes[i].voice, s, when: when, inPlace: inPlace)
        propagate(lanes[i].player, seq, when: when)
    }
    func setProcess(_ i: Int, _ k: ProcessKind, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        lanes[i].process.kind = k
        lanes[i].process.direction = 1
        lanes[i].process.seed = 0
        var leant = false
        if k == .build { (lanes[i].process.seed, leant) = buildSeed(i, p) }
        lanes[i].process.level = lanes[i].process.range(p).lowerBound        // from the least, growing
        lanes[i].process.auto = k != .none
        stage(i, seq)
        lanes[i].status = k == .none ? "As it is · when the pattern comes round"
            : "\(k.name) · it grows by itself; Hold to stay" + (leant ? " · leaning to yours" : "")
    }
    /// One stage on (or back), then it stays.
    func processStep(_ i: Int, _ d: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase, lanes[i].process.kind != .none else { return }
        let r = lanes[i].process.range(p)
        let l = lanes[i].process.level + d
        lanes[i].process.auto = false
        guard r.contains(l) else { lanes[i].status = d > 0 ? "As far as it goes" : "As little as it goes"; return }
        lanes[i].process.level = l
        stage(i, seq)
    }
    /// A process sent to a stage (by touch), where it then stays.
    func processTo(_ i: Int, _ level: Int, _ seq: Sequencer) {
        guard lanes.indices.contains(i), let p = lanes[i].phrase, lanes[i].process.kind != .none else { return }
        let r = lanes[i].process.range(p)
        lanes[i].process.auto = false
        let l = min(max(level, r.lowerBound), r.upperBound)
        guard l != lanes[i].process.level else { return }
        lanes[i].process.level = l
        stage(i, seq)
        lanes[i].status = "Stage \(l) · staying"
    }
    func processGo(_ i: Int, _ on: Bool) {
        lanes[i].process.auto = on
    }
    func processReverse(_ i: Int) { lanes[i].process.direction *= -1 }
    /// Back to the phrase as written (Grow cells) or whole (Build up), and it stays.
    func processReturn(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        lanes[i].process.auto = false
        lanes[i].process.level = lanes[i].process.kind == .cells ? 0 : lanes[i].process.range(p).upperBound
        stage(i, seq)
    }
    func processOrder(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        let (s, leant) = buildSeed(i, p)
        lanes[i].process.seed = s
        stage(i, seq)
        if leant { lanes[i].status = "Another order · leaning to yours" }
    }
    /// Called as the music moves: a process going by itself hands over its next stage during the last repeat
    /// of the one playing, so the change lands exactly where the pattern comes round.
    func tick(_ seq: Sequencer) {
        territoryHeard(seq)
        guard seq.state.playing else { return }
        for p in players where p.technique == .ostinato && p.ostAuto && entering[p.id] == nil {
            guard let v = voices(p, seq).first, seq.state.voices.indices.contains(v), let i = pi(p.id) else { continue }
            let vs = seq.state.voices[v]
            if vs.cycles < p.ostStagedAt { players[i].ostStagedAt = vs.cycles }
            guard !vs.varPending, vs.cycles >= players[i].ostStagedAt + p.ostRepeats else { continue }
            var s = p.ostStage + p.ostDirection
            if s < 0 || s > Self.ostStages { players[i].ostDirection *= -1; s = p.ostStage + players[i].ostDirection }
            ostStage(p.id, s, seq)
        }
        for i in lanes.indices where lanes[i].process.kind != .none && lanes[i].process.auto {
            guard let p = lanes[i].phrase, entering[lanes[i].player] == nil else { continue }
            let v = lanes[i].voice
            guard seq.state.voices.indices.contains(v) else { continue }
            let vs = seq.state.voices[v]
            if vs.cycles < lanes[i].process.stagedAt { lanes[i].process.stagedAt = vs.cycles }   // the count began again
            guard !vs.varPending, vs.cycles >= lanes[i].process.stagedAt + lanes[i].process.repeats else { continue }
            let r = lanes[i].process.range(p)
            var l = lanes[i].process.level + lanes[i].process.direction
            if !r.contains(l) {
                guard lanes[i].process.turnBack, r.count > 1 else { lanes[i].process.auto = false; continue }
                lanes[i].process.direction *= -1
                l = lanes[i].process.level + lanes[i].process.direction
            }
            lanes[i].process.level = l
            stage(i, seq)
        }
    }

    // --- the ostinato ---------------------------------------------------------------------------------------
    static let ostStages = 24
    /// The voice holding the chords an ostinato follows: the bass of the first Harmonize player playing (−1: none).
    func chordVoice(for p: Player, _ seq: Sequencer) -> Int {
        guard p.followsChords, !hasChords else { return -1 }        // written chords: it follows the timeline instead
        for q in players where q.technique == .harmony && q.reading != nil && entering[q.id] == nil {
            let vs = voices(q, seq)
            if vs.count == 3 { return vs[2] }
        }
        return -1
    }
    /// An ostinato to its voice, following the chords if there are chords to follow.
    @discardableResult
    func sendOst(_ p: Player, _ v: Int, _ seq: Sequencer, when: Int32) -> Bool {
        seq.setOstinato(v, p.ostinatoNow, when: when, following: chordVoice(for: p, seq))
    }
    /// Every ostinato told again which voice holds the chords (voices are numbered anew when the scene changes).
    func refollow(_ seq: Sequencer) {
        for p in players where p.technique == .ostinato && entering[p.id] == nil {
            if let v = voices(p, seq).first { seq.follow(v, chordsOf: chordVoice(for: p, seq)) }
        }
    }
    /// The echoes the delay makes of the notes drawn, for the roll: each repeat quieter.
    func ostinatoEchoes(_ p: Player, _ seq: Sequencer) -> [Phrase.Note] {
        guard p.delayTime > 0 else { return [] }
        let ph = ostinatoPhrase(p, seq)
        let d = p.delayTime * Phrase.tpq / 4
        var out: [Phrase.Note] = []
        let looped = p.ostinatoNow.period <= 32                // what is drawn comes round: echoes of its end come in at the start
        for n in ph.notes {
            for r in 1...max(1, p.delayRepeats) {
                for shift in looped ? [0, -ph.length] : [0] {
                    var e = n
                    e.at = n.at + r * d + shift
                    guard e.at >= 0, e.at < ph.length else { continue }
                    e.len = min(n.len, ph.length - e.at)
                    e.vel = Int(Double(n.vel) * pow(0.6, Double(r)))
                    out.append(e)
                }
            }
        }
        return out
    }
    /// A setting of the ostinato: heard from the next bar line. Echoes from MIDI and the held pedal are voices of
    /// their own, so those write the scene again.
    func setOst(_ id: Int, _ seq: Sequencer, _ change: (inout Player) -> Void) {
        guard let i = pi(id) else { return }
        let before = players[i]
        change(&players[i])
        let p = players[i]
        if p.voiceIds != before.voiceIds || (p.delayTime != before.delayTime && !p.delayMIDI) { rebuild(seq) }
        if entering[id] == nil, let v = voices(p, seq).first { sendOst(p, v, seq, when: 2) }
        players[i].ostStagedAt = cycles(voices(p, seq).first ?? -1, seq)
    }
    /// The development at a stage, landing where the rhythm comes round.
    private func ostStage(_ id: Int, _ stage: Int, _ seq: Sequencer) {
        guard let i = pi(id) else { return }
        let s = min(max(stage, 0), Self.ostStages)
        players[i].ostStage = s
        let what = s == 0 ? "as first written" : players[i].ost.developed(seed: players[i].ostSeed, stage: s).1
        players[i].ostStatus = "Stage \(s): \(what)"
        guard entering[id] == nil, let v = voices(players[i], seq).first else { return }
        players[i].ostStagedAt = cycles(v, seq)
        sendOst(players[i], v, seq, when: 3)
    }
    func ostGo(_ id: Int, _ on: Bool) { if let i = pi(id) { players[i].ostAuto = on } }
    func ostStep(_ id: Int, _ d: Int, _ seq: Sequencer) {
        guard let p = player(id) else { return }
        live(id, seq) { $0.ostAuto = false }
        ostStage(id, p.ostStage + d, seq)
    }
    func ostReverse(_ id: Int) { if let i = pi(id) { players[i].ostDirection *= -1 } }
    func ostReturn(_ id: Int, _ seq: Sequencer) { live(id, seq) { $0.ostAuto = false }; ostStage(id, 0, seq) }
    /// Another way to develop: a new seed, from where it was first written.
    func ostAnother(_ id: Int, _ seq: Sequencer) {
        guard let i = pi(id) else { return }
        let (s, leant) = leaningSeed(.ostinato) { s in ostStages(players[i], s, seq) }
        players[i].ostSeed = s
        ostStage(id, players[i].ostStage, seq)
        if leant { players[i].ostStatus += ", leaning to yours" }
    }
    /// What the first eight stages of development from a seed play: the candidates a seed is chosen by.
    private func ostStages(_ p: Player, _ seed: UInt32, _ seq: Sequencer) -> [Phrase] {
        (1...8).map { st in var q = p; q.ostSeed = seed; q.ostStage = st; return ostinatoPhrase(q, seq) }
    }
    /// The same for a build-up's order: up to eight of its stages.
    private func buildStages(_ i: Int, _ p: Phrase, _ seed: UInt32) -> [Phrase] {
        var pr = lanes[i].process
        pr.seed = seed
        let r = pr.range(p)
        let step = max(1, r.count / 8)
        return stride(from: r.lowerBound, through: r.upperBound, by: step).map { l in pr.level = l; return pr.apply(p) }
    }
    private func buildSeed(_ i: Int, _ p: Phrase) -> (UInt32, Bool) {
        leaningSeed(p.kind) { s in buildStages(i, p, s) }
    }
    /// What the ostinato plays, drawn: two bars, or one whole period if it is shorter.
    func ostinatoPhrase(_ p: Player, _ seq: Sequencer) -> Phrase {
        let o = p.ostinatoNow
        let bar = Int(seq.state.barQuarters * Double(Phrase.tpq))
        return o.phrase(steps: min(max(o.period, 1), 32), bar: bar, scaleSize: 7)
    }

    // --- Interference (docs/INTERFERENCE.md) -----------------------------------------------------------------
    /// A player's rhythm as a cycle: where its notes begin (in sixteenths from where its pattern begins) and the
    /// cycle's length. Nil where the rhythm is made as it plays (a counter-line, the harmony, a coincidence).
    func rhythm(_ id: Int, _ seq: Sequencer) -> (onsets: [Double], length: Int)? {
        guard let p = player(id) else { return nil }
        let six = Double(Phrase.tpq / 4)
        func of(_ ph: Phrase?) -> (onsets: [Double], length: Int)? {
            guard let ph, !ph.notes.isEmpty else { return nil }
            let len = max(1, Int((Double(ph.length) / six).rounded()))
            return (Array(Set(ph.notes.map { Double($0.at) / six })).sorted(), len)
        }
        func shifted(_ r: (onsets: [Double], length: Int)?, _ d: Double) -> (onsets: [Double], length: Int)? {
            guard let r else { return nil }
            let l = Double(r.length)
            return (r.onsets.map { x in let m = (x + d).truncatingRemainder(dividingBy: l); return m < 0 ? m + l : m }.sorted(), r.length)
        }
        switch p.technique {
        case .melody, .second, .process: return of(plays(id))
        case .phase:
            // a copy ahead by k steps plays, at each moment, what its source plays k steps later
            guard let v = voices(p, seq).first, seq.state.voices.indices.contains(v) else { return of(plays(id)) }
            return shifted(of(plays(id)), -seq.state.voices[v].phaseOffset)
        case .ostinato:
            let on = p.ostinatoNow.onsets
            let at = on.indices.filter { on[$0] }.map(Double.init)
            return at.isEmpty ? nil : (at, on.count)
        case .tvoice: return rhythm(p.source, seq)
        case .canon: return shifted(rhythm(p.source, seq), Double(p.canonBeats * 4))
        default: return nil
        }
    }
    /// Whether a player's cycle can be moved against the others: a phasing copy (its offset), an ostinato (its
    /// rhythm turned).
    func canShift(_ id: Int) -> Bool { [.phase, .ostinato].contains(player(id)?.technique) }
    /// A player's cycle moved later by n sixteenths (earlier when negative): a phasing copy glides or steps there,
    /// an ostinato's rhythm is turned and lands where its rhythm comes round.
    func shift(_ id: Int, by n: Int, _ seq: Sequencer) {
        guard n != 0, let p = player(id) else { return }
        switch p.technique {
        case .phase:
            guard let v = voices(p, seq).first, seq.state.voices.indices.contains(v) else { return }
            let s = seq.state.voices[v]
            let from = s.phaseState == 3 ? s.phaseGoal : s.phaseOffset
            seq.phase(v, .target, Int(((from - Double(n)) * 1000).rounded()))
        case .ostinato:
            setOst(id, seq) { q in
                let steps = max(2, min(32, q.ost.steps))
                q.ost.rotation = ((q.ost.rotation + n) % steps + steps) % steps
            }
        default: break
        }
    }

    // --- Harmonize ------------------------------------------------------------------------------------------
    /// A player's source read in chords, landing with it.
    func reharmonize(_ id: Int, _ seq: Sequencer, when: Int32) {
        guard let i = pi(id), players[i].technique == .harmony, let m = plays(players[i].source) else { return }
        let hs = players[i].harmony
        let slot = hs.halfBar ? max(Phrase.tpq, m.bar / 2) : m.bar
        guard let h = m.harmonized(scale: Sequencer.phraseFrame(scaleAhead ?? seq.state.scale), style: hs.style, texture: hs.texture, slotLen: slot, seed: hs.seed,
                                   veiled: keyMotion.ambiguity >= 50) else { return }
        players[i].reading = h
        let vs = voices(players[i], seq)
        guard vs.count == 3, entering[id] == nil else { return }
        _ = seq.setPhrase(vs[0], h.upper, when: when, inPlace: inPlace)
        _ = seq.setPhrase(vs[1], h.middle, when: when, inPlace: inPlace)
        _ = seq.setPhrase(vs[2], h.bass, when: when, inPlace: inPlace)
        seq.hold(vs[2], chordRoots: h.chords.map(\.root), slot: max(1, h.slotLen / (Phrase.tpq / 4)))
        refollow(seq)
    }
    func setHarmony(_ id: Int, _ seq: Sequencer, _ change: (inout HarmonySettings) -> Void) {
        guard let i = pi(id) else { return }
        change(&players[i].harmony)
        reharmonize(id, seq, when: 2)
    }
    /// Another reading of the same melody: other chords that still hold it.
    func anotherReading(_ id: Int, _ seq: Sequencer) {
        guard let i = pi(id) else { return }
        let before = players[i].reading.map { $0.chords.map(\.root) }
        for _ in 0..<12 {
            players[i].harmony.seed = .random(in: 1...UInt32.max)
            reharmonize(id, seq, when: 2)
            if players[i].reading.map({ $0.chords.map(\.root) }) != before { break }
        }
    }
    /// The chords as Roman numerals in the key that sounds now.
    func chordNames(_ id: Int, _ seq: Sequencer) -> String {
        guard let r = player(id)?.reading else { return "" }
        let steps = Sequencer.scaleSteps(Sequencer.phraseFrame(seq.state.scale))   // the reading is in seven degrees
        let n = steps.count
        guard n > 0 else { return "" }
        let numerals = ["I", "II", "III", "IV", "V", "VI", "VII"]
        func semis(_ d: Int) -> Int { steps[((d % n) + n) % n] + 12 * (d >= 0 ? d / n : -((-d + n - 1) / n)) }
        var out: [String] = []
        for ch in r.chords {
            let t = semis(ch.root + 2) - semis(ch.root), f = semis(ch.root + 4) - semis(ch.root)
            // a reading made in a scale of another size (the key has moved since) may name a degree this one lacks
            var name = n == 7 && numerals.indices.contains(Int(ch.root)) ? numerals[Int(ch.root)] : "\(Int(ch.root) + 1)"
            if t == 3 { name = name.lowercased() }
            if t == 3 && f == 6 { name += "°" } else if t == 4 && f == 8 { name += "+" }
            if ch.seventh { name += "7" }
            out.append(name)
        }
        var merged: [String] = []                                           // a chord held over slots is said once
        for c in out where merged.last != c { merged.append(c) }
        return merged.joined(separator: " – ")
    }

    /// The key: set by hand, moving by itself, or open (no home).
    @Published var keyMoves = false
    @Published var keyOpen = false
    @Published var keyNote = ""
    private var keyBar = -1
    /// How the key moves by itself (docs/ENSEMBLE.md §5): how often, how far, how strongly home, how veiled, and
    /// how often a move rehears the melody in another key rather than carrying it there.
    @Published var keyRate = 8                         // bars; 0 with the melody's cycle; −1 irregular
    @Published var keyMotion = KeyMotion.Settings()
    private var keyAway = 0                            // moves since home
    private var keyNextBar = -1
    private var keyPending: KeyMove?                   // a rehearing, waiting for the melody to come round
    private var keyWaited = 0
    private var scaleAhead: Int?                       // the scale a rehearing lands in, while its parts are written
    /// Through an arrival the Harmonize bass can hold a pedal: 0 none, 1 a note both keys share, 2 the new key's fifth.
    @Published var keyPedal = 0
    private var pedalFrom = -1                         // the bar a pedal was set at (−1: none held)

    // --- the key -------------------------------------------------------------------------------------------
    static let modes = ["lydian", "ionian", "mixolydian", "dorian", "aeolian", "phrygian", "locrian"]   // bright to dark
    static let modeOffset = ["ionian": 0, "dorian": 2, "phrygian": 4, "lydian": 5, "mixolydian": 7, "aeolian": 9, "locrian": 11]
    nonisolated private static let indexByKey: [String: Int] = {
        var d: [String: Int] = [:]
        for i in 0..<512 { let k = Sequencer.scaleKey(i); if k.isEmpty { if i > 0 { break } else { continue } }; if d[k] == nil { d[k] = i } }
        return d
    }()
    nonisolated static func scaleIndex(_ key: String) -> Int? { indexByKey[key] }
    /// Which diatonic mode sounds now, if one does.
    static func mode(_ scale: Int) -> String? {
        let pcs = Sequencer.scaleSteps(scale)
        return modes.first { scaleIndex($0).map(Sequencer.scaleSteps) == pcs }
    }
    private func key(_ seq: Sequencer, tonic: Int, scale: String, _ note: String) {
        guard let i = Self.scaleIndex(scale) else { return }
        let s = seq.state
        keyOpen = false
        seq.setKey(tonic: ((tonic % 12) + 12) % 12, scale: i, .bar)
        keyAway += 1
        keyNote = note
        pedal(from: (s.tonic, s.scale), to: (((tonic % 12) + 12) % 12, i), seq)
    }
    /// A pedal held in the Harmonize bass through an arrival: a note both keys hold (the old tonic first, then the
    /// new tonic, then the new fifth), or the new key's fifth; the chords come back where the melody next comes
    /// round, two bars on at least. Struck again every two bars while it holds.
    private func pedal(from: (tonic: Int, scale: Int), to: (tonic: Int, scale: Int), _ seq: Sequencer) {
        guard keyPedal > 0, from.tonic != to.tonic || from.scale != to.scale else { return }
        let steps = Sequencer.scaleSteps(to.scale), n = steps.count
        guard n > 0 else { return }
        let fromPcs = Set(Sequencer.scaleSteps(from.scale).map { (from.tonic + $0) % 12 })
        let toPcs = steps.map { (to.tonic + $0) % 12 }
        let fifth = toPcs.first { ($0 - to.tonic + 12) % 12 == 7 } ?? to.tonic
        let pc: Int?
        if keyPedal == 1 { pc = ([from.tonic, to.tonic, fifth] + toPcs).first { fromPcs.contains($0) && toPcs.contains($0) } }
        else { pc = fifth }
        guard let pc, toPcs.contains(pc) else { return }
        let framePcs = Sequencer.scaleSteps(Sequencer.phraseFrame(to.scale)).map { (to.tonic + $0) % 12 }   // the phrase in seven degrees
        let k = framePcs.firstIndex(of: pc) ?? 0
        let bar = Int(seq.state.barQuarters * Double(Phrase.tpq))
        var ph = Phrase()
        ph.kind = .bass
        ph.bar = bar
        ph.length = 2 * bar
        ph.notes = [Phrase.Note(degree: k - 7, at: 0, len: 2 * bar, vel: 72, gate: 980)]
        var held = false
        for p in players where p.technique == .harmony && entering[p.id] == nil {
            let vs = voices(p, seq)
            guard vs.count == 3 else { continue }
            held = seq.setPhrase(vs[2], ph, when: 2) || held
        }
        guard held else { return }
        pedalFrom = seq.state.bar
        keyNote += " · \(ComposeModel.noteName(pc)) held below"
    }
    func keyBrighter(_ seq: Sequencer) {
        guard let m = Self.mode(seq.state.scale), let k = Self.modes.firstIndex(of: m), k > 0 else { keyNote = "As bright as it goes"; return }
        key(seq, tonic: seq.state.tonic, scale: Self.modes[k - 1], "Brighter: \(Self.modes[k - 1].capitalized)")
    }
    func keyDarker(_ seq: Sequencer) {
        guard let m = Self.mode(seq.state.scale), let k = Self.modes.firstIndex(of: m), k < Self.modes.count - 1 else { keyNote = "As dark as it goes"; return }
        key(seq, tonic: seq.state.tonic, scale: Self.modes[k + 1], "Darker: \(Self.modes[k + 1].capitalized)")
    }
    func keyFifth(_ seq: Sequencer, up: Bool) {
        let m = Self.mode(seq.state.scale) ?? "aeolian"
        key(seq, tonic: seq.state.tonic + (up ? 7 : 5), scale: m, up ? "Up a fifth" : "Down a fifth")
    }
    func keyRelative(_ seq: Sequencer) {
        let m = Self.mode(seq.state.scale) ?? "aeolian"
        let off = Self.modeOffset[m] ?? 0
        if m == "ionian" { key(seq, tonic: seq.state.tonic + 9, scale: "aeolian", "Relative minor") }
        else { key(seq, tonic: seq.state.tonic - off, scale: "ionian", "Relative major") }
    }
    func keyHome(_ seq: Sequencer) {
        let s = seq.state
        keyOpen = false
        keyAway = 0
        keyPending = nil
        chosen = nil
        let h = home
        seq.setKey(tonic: h.tonic, scale: h.scale, .bar)
        keyNote = "Home"
        pedal(from: (s.tonic, s.scale), to: (h.tonic, h.scale), seq)
    }
    /// A key chosen outright: the piece's own key from now on (kept with it, and where Home leads), from the next
    /// bar line. A tonic and then a mode chosen before the bar line both count.
    func keyChoose(_ seq: Sequencer, tonic: Int?, scale: String?) {
        let s = seq.state
        let now = chosen ?? (s.tonic % 12, Self.scaleKey(s.scale) ?? homeScale)
        let t = tonic.map { (($0 % 12) + 12) % 12 } ?? now.tonic, k = scale ?? now.scale
        guard let i = Self.scaleIndex(k) else { return }
        chosen = (t, k)
        homeTonic = t
        homeScale = k
        keyOpen = false
        keyAway = 0
        keyPending = nil
        seq.setKey(tonic: t, scale: i, .bar)                            // the scene takes it at its next load (not now: no disruption)
        keyNote = "\(Self.noteName(t)) \(Sequencer.scaleName(i).lowercased()): the piece's key"
    }
    /// What a key is shown as while it is on its way: the one chosen, else the one playing.
    func keyShown(_ s: EngineState) -> (tonic: Int, scale: Int) {
        if let k = chosen, let i = Self.scaleIndex(k.scale) { return (k.tonic, i) }
        return (s.tonic % 12, s.scale)
    }
    static func scaleKey(_ i: Int) -> String? { indexByKey.first { $0.value == i }?.key }
    /// The piece's own key (chosen outright, else the scene's), where Home returns and key motion is drawn to.
    var home: (tonic: Int, scale: Int) { (homeTonic, Self.scaleIndex(homeScale) ?? 0) }
    /// A collection with no home note: the phrase floats; new phrases do not close on the tonic.
    func openCollection(_ seq: Sequencer, _ scale: String, _ name: String) {
        guard let i = Self.scaleIndex(scale) else { return }
        seq.setKey(tonic: seq.state.tonic, scale: i, .bar)
        keyOpen = true
        keyNote = "Open: \(name)"
    }
    /// The key moving by itself, at the rate set (aligned to bar groups, with the melody's cycle, or irregular): home
    /// when it is drawn there, else a move as far as the distance allows; a rehearing waits for the melody to come round.
    func keyTick(_ seq: Sequencer) {
        guard seq.state.playing else { return }
        let bar = seq.state.bar
        guard bar != keyBar else { return }
        keyBar = bar
        if pedalFrom >= 0, bar >= pedalFrom + 2, melodyComesRound(seq) || bar >= pedalFrom + 16 || bar < pedalFrom {
            pedalFrom = -1                                                  // the chords again, with the melody's cycle
            for p in players where p.technique == .harmony { reharmonize(p.id, seq, when: 2) }
        }
        if let m = keyPending {
            keyWaited += 1
            if melodyComesRound(seq) || keyWaited > 8 { keyPending = nil; rehearNow(m, seq) }
            return
        }
        guard keyMoves, bar > 0 else { return }
        switch keyRate {
        case 0: guard melodyComesRound(seq) else { return }
        case ..<0:
            if keyNextBar < 0 { keyNextBar = bar + Int.random(in: 3...12) }
            guard bar >= keyNextBar else { return }
            keyNextBar = bar + Int.random(in: 3...12)
        default: guard (bar + 1) % keyRate == 0 else { return }
        }
        let s = seq.state
        if keyOpen {                                                        // open: the collection drifts, no home to return to
            let step = [-2, -1, 1, 2].randomElement() ?? 2
            seq.setKey(tonic: ((s.tonic + step) % 12 + 12) % 12, scale: s.scale, .bar)
            keyNote = "Moving by itself: open, \(step > 0 ? "up" : "down") \(abs(step) == 1 ? "a half step" : "a whole step")"
            return
        }
        keyMove(.next, seq, by: "Moving by itself")
    }
    /// One move, by the settings (`.next`), or a transposition or a rehearing asked for by hand.
    func keyMove(_ op: KeyMotion.Op, _ seq: Sequencer, by who: String = "") {
        let s = seq.state
        keyOpen = false
        guard let m = KeyMotion.move(op, home: (home.tonic, KeyMotion.pcs(home.scale)), now: (s.tonic, KeyMotion.pcs(s.scale)),
                                     away: keyAway, melody: melodyPitchClasses(seq), keyMotion, seed: .random(in: 1...UInt64.max)) else {
            keyNote = op == .reinterpret ? "No other key holds the melody's notes" : "Nowhere to go"
            return
        }
        let lead = who.isEmpty ? "" : who + ": "
        switch m.kind {
        case .stay: return
        case .home:
            keyHome(seq)
            keyNote = (lead.isEmpty ? "Home" : lead + "home") + (keyNote.contains("held below") ? keyNote.dropFirst(4) : "")
        case .transpose:
            guard let i = Self.scale(for: m.pcs, near: s.scale) else { return }
            seq.setKey(tonic: m.tonic, scale: i, .bar)
            keyAway += 1
            keyNote = lead + (lead.isEmpty ? m.what.prefix(1).uppercased() + m.what.dropFirst() : m.what)
            pedal(from: (s.tonic, s.scale), to: (m.tonic, i), seq)
        case .reinterpret:
            if melodyComesRound(seq) || !s.playing { rehearNow(m, seq, by: lead) }
            else {
                keyPending = m
                keyWaited = 0
                keyNote = lead + "rehearing where the melody comes round"
            }
        }
    }
    /// The melody's (and second melodies') pitch classes in the key that sounds now.
    private func melodyPitchClasses(_ seq: Sequencer) -> UInt16 {
        let s = seq.state
        var m: UInt16 = 0
        for l in lanes where l.player == 0 || player(l.player)?.technique == .second {
            if let p = l.phrase { m |= p.pitchClasses(tonic: s.tonic, pcs: KeyMotion.pcs(s.scale)) }
        }
        return m
    }
    private func melodyComesRound(_ seq: Sequencer) -> Bool {
        guard let v = lanes.first?.voice, v >= 0 else { return true }
        return comesRound(v, seq)
    }
    /// Rehear: the melody's pitches stay; the key under them changes, and every part that reads the key follows.
    /// Its phrases are written again in the new key's degrees, landing with the key at the next bar line.
    private func rehearNow(_ m: KeyMove, _ seq: Sequencer, by lead: String = "") {
        let s = seq.state
        guard let scale = Self.scale(for: m.pcs, near: s.scale) else { return }
        let from = (tonic: s.tonic, pcs: KeyMotion.pcs(s.scale))
        scaleAhead = scale
        for i in lanes.indices where lanes[i].player == 0 || player(lanes[i].player)?.technique == .second {
            guard let p = lanes[i].phrase, lanes[i].voice >= 0, s.voices.indices.contains(lanes[i].voice) else { continue }
            let q = p.reinterpreted(registerBase: s.voices[lanes[i].voice].registerBase, from: from, to: (m.tonic, m.pcs))
            showing(i) { adoptNow(i, q, "Reheard in \(ComposeModel.noteName(m.tonic)) \(Sequencer.scaleName(scale))", seq, remember: true) }
        }
        scaleAhead = nil
        seq.setKey(tonic: m.tonic, scale: scale, .bar)
        keyAway = m.tonic == home.tonic && m.pcs == KeyMotion.pcs(home.scale) ? 0 : keyAway + 1
        keyNote = lead + (lead.isEmpty ? "Reheard: " : "reheard, ") + m.what
        pedal(from: (s.tonic, s.scale), to: (m.tonic, scale), seq)
    }
    /// The scale index for pitch classes: a diatonic mode by name, else the scale playing, else any.
    static func scale(for pcs: UInt16, near now: Int) -> Int? {
        for m in modes { if let i = scaleIndex(m), KeyMotion.pcs(i) == pcs { return i } }
        if KeyMotion.pcs(now) == pcs { return now }
        return (0..<512).first { !Sequencer.scaleKey($0).isEmpty && KeyMotion.pcs($0) == pcs }
    }

    // --- the score and the performance --------------------------------------------------------------------
    /// What the players with phrases play, written as MusicXML and as a MIDI file; and the last recording of
    /// what was actually played (every note of every player, live processes included), ready to share.
    func exportScore(_ seq: Sequencer) -> [URL] {
        let s = seq.state
        var parts: [Score.Part] = []
        for p in players where audible(p) {                       // what is heard: not the muted, held out or unsoloed
            let vs = voices(p, seq)
            if p.technique == .harmony, let h = p.reading, vs.count == 3 {
                for (ph, part, v) in [(h.upper, "upper", vs[0]), (h.middle, "middle", vs[1]), (h.bass, "bass", vs[2])] where s.voices.indices.contains(v) {
                    parts.append(Score.Part(phrase: ph, registerBase: s.voices[v].registerBase, name: "\(p.name) \(part)", channel: p.channel))
                }
            } else if p.technique == .ostinato, let v = vs.first, s.voices.indices.contains(v) {
                let o = p.ostinatoNow
                let ph = o.phrase(steps: min(o.period, 128), bar: Int(s.barQuarters * Double(Phrase.tpq)), scaleSize: 7)
                parts.append(Score.Part(phrase: ph, registerBase: s.voices[v].registerBase, name: p.name, channel: p.channel))
            } else if let ph = plays(p.id), let v = vs.first, s.voices.indices.contains(v) {
                parts.append(Score.Part(phrase: ph, registerBase: s.voices[v].registerBase, name: p.name, channel: p.channel))
            }
        }
        let stamp = Date().formatted(.iso8601.year().month().day().time(includingFractionalSeconds: false).timeSeparator(.omitted).dateTimeSeparator(.space))
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("score", isDirectory: true)
        try? FileManager.default.removeItem(at: dir)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        var out: [URL] = []
        if !parts.isEmpty {
            let xml = dir.appendingPathComponent("Numerus \(stamp).musicxml"), mid = dir.appendingPathComponent("Numerus \(stamp).mid")
            if (try? Score.musicXML(parts, tonic: s.tonic, scale: s.scale, bpm: s.bpm).write(to: xml, atomically: true, encoding: .utf8)) != nil { out.append(xml) }
            if (try? Score.midiFile(parts, tonic: s.tonic, scale: s.scale, bpm: s.bpm).write(to: mid)) != nil { out.append(mid) }
        }
        // every part, as the engine plays it from the start (chords, pulses, drifts and the rest that have no phrase
        // of their own): only while stopped, as the score on Form
        if !s.playing, players.contains(where: { audible($0) && !$0.technique.holdsPhrase && $0.technique != .ostinato && $0.technique != .harmony }),
           let (sections, ps) = scoreMaterial(seq, current: true),
           case .success(let xml) = Score.fullScore(sections: sections, parts: ps) {
            let f = dir.appendingPathComponent("Numerus \(stamp) every part.musicxml")
            if (try? xml.write(to: f, atomically: true, encoding: .utf8)) != nil { out.append(f) }
        }
        if let rec = seq.recordingMIDI() {
            let f = dir.appendingPathComponent("Numerus \(stamp) performance.mid")
            if (try? rec.write(to: f)) != nil { out.append(f) }
            let x = dir.appendingPathComponent("Numerus \(stamp) performance.musicxml")
            if let score = Score.musicXML(recording: rec, tonic: home.tonic, scale: home.scale, beatsPerBar: max(1, s.beatsPerBar), beatUnit: s.beatUnit),
               (try? score.write(to: x, atomically: true, encoding: .utf8)) != nil { out.append(x) }
        }
        return out
    }
    /// The full score (docs/FORM.md, "The full score"): every part through every section of the form (or the
    /// arrangement as set, with no form), as the engine plays each from its start, written as one MusicXML file.
    /// Only while stopped: each section is set in turn to give its material, then the piece is put back as it was.
    func fullScore(_ seq: Sequencer) -> Result<URL, SceneError> {
        guard let (sections, parts) = scoreMaterial(seq) else { return .failure(SceneError(message: "Stop first: the score is written from each section's start")) }
        switch Score.fullScore(sections: sections, parts: parts) {
        case .failure(let e): return .failure(e)
        case .success(let xml):
            let stamp = Date().formatted(.iso8601.year().month().day().time(includingFractionalSeconds: false).timeSeparator(.omitted).dateTimeSeparator(.space))
            let dir = FileManager.default.temporaryDirectory.appendingPathComponent("full score", isDirectory: true)
            try? FileManager.default.removeItem(at: dir)
            try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            let name = (piece ?? "Numerus").replacingOccurrences(of: "/", with: "-").replacingOccurrences(of: ":", with: "-")
            let f = dir.appendingPathComponent("\(name) \(stamp) full score.musicxml")
            do { try xml.write(to: f, atomically: true, encoding: .utf8) } catch { return .failure(SceneError(message: "Not written: \(error.localizedDescription)")) }
            return .success(f)
        }
    }

    // the score view on Form (docs/FORM.md, "The score on Form"): the same score, drawn
    @Published private(set) var score: FullScore?
    @Published private(set) var scoreNote = ""
    private var scoreOf: [Section]?                                     // the form the score was written from
    /// Whether the score drawn is the form as it stands.
    var scoreCurrent: Bool { score != nil && scoreOf == form }
    /// The score written again from the form as it stands (only while stopped; while playing, the last one stays).
    func refreshScore(_ seq: Sequencer) {
        guard !form.isEmpty, !scoreCurrent, let (sections, parts) = scoreMaterial(seq) else { return }
        switch Score.fullScoreLayout(sections: sections, parts: parts) {
        case .success(let s): score = s; scoreOf = form; scoreNote = ""
        case .failure(let e): scoreNote = e.message
        }
    }

    /// Each section's material for the score: what it gives the engine from its start (its tape), its bars, and a
    /// name for each channel heard. Only while stopped: each section is set in turn, then the piece is put back as
    /// it was, undo histories included.
    /// `current`: what plays now alone, for as many bars as its longest Drift period (8 at least, 64 at most).
    private func scoreMaterial(_ seq: Sequencer, current: Bool = false) -> (sections: [(name: String, tape: String, bars: Int)], parts: [(channel: Int, name: String)])? {
        guard !seq.state.playing else { return nil }
        let back = snapshot(), was = sectionPlaying, tempo = seq.state.bpm
        let lanesBack = lanes, undoBack = progressionUndo, barBack = sectionBar
        var sections: [(name: String, tape: String, bars: Int)] = []
        var parts: [(channel: Int, name: String)] = []
        func take(_ name: String, bars: Int, tempo t: Double) {
            seq.tape = []
            _ = seq.load(json: ensembleJSON())
            restore(seq)
            seq.setTempo(t)
            sections.append((name, (seq.tape ?? []).joined(separator: "\n") + "\n", bars))
            seq.tape = nil
            for p in players where !p.muted && (1...16).contains(p.channel) {
                if let i = parts.firstIndex(where: { $0.channel == p.channel }) {
                    if !parts[i].name.components(separatedBy: " / ").contains(p.name) { parts[i].name += " / " + p.name }
                } else { parts.append((p.channel, p.name)) }
            }
        }
        if current {
            let longest = players.filter { $0.technique == .drift }.flatMap(driftPlayed).map(\.e.period).max() ?? 0
            let bpb = max(1, Int((seq.state.barQuarters * Double(Drift.stepsPerBeat)).rounded()))
            take(sectionPlaying.flatMap { form.indices.contains($0) ? form[$0].name : nil } ?? arrangement ?? piece ?? "Arrangement",
                 bars: min(64, max(8, (longest + bpb - 1) / bpb)), tempo: tempo)
        } else if form.isEmpty {
            take(arrangement ?? piece ?? "Arrangement", bars: 8, tempo: tempo)
        } else {
            for k in form.indices {
                goToSection(k, seq)
                take(form[k].name, bars: form[k].bars > 0 ? form[k].bars : 8, tempo: form[k].saved.tempo ?? tempo)
            }
            apply(back, keepForm: true)                       // the piece as it was before
            lanes = lanesBack                                 // with every lane's whole history, and the chords' undo
            progressionUndo = undoBack
            sectionPlaying = was; sectionGoing = nil; sectionBar = barBack
            _ = seq.load(json: ensembleJSON())
            restore(seq)
            seq.setTempo(tempo)
        }
        parts.sort { $0.channel < $1.channel }
        return (sections, parts)
    }
    /// Recording what the ensemble plays: from the next bar line until stopped.
    func record(_ seq: Sequencer) {
        let on = seq.state.recording == .off
        seq.record(on)
        if on && !seq.state.playing { seq.play() }
    }

    // --- the library --------------------------------------------------------------------------------------
    func keep(_ i: Int) {
        guard var p = lanes[i].shown else { return }
        if lanes[i].process.kind != .none { p.shape = 0; p.surface = 0 }     // a stage has no shape of its own
        let n = library.filter { $0.phrase.kind == p.kind }.count + 1
        library.insert(Kept(phrase: p, name: "\(p.kind.name) \(n)", kept: Date()), at: 0)
        save()
        lanes[i].status = "Kept in the library"
    }
    /// A kept phrase to the melody, or to the second melody (added if there is none).
    func use(_ k: Kept, second: Bool, _ seq: Sequencer) {
        var p = k.phrase
        var i = 0
        if second {
            if let l = players.first(where: { $0.technique == .second })?.lane { i = l }
            else {
                guard players.count < Self.maxPlayers else { return }
                add(.second, seq)
                guard players.last?.technique == .second, let l = players.last?.lane else { return }   // no room: not added
                i = l
            }
            if p.kind == .motif { p.notes = p.notes.map { var n = $0; n.degree -= 7; return n } }
            selected = lanes[i].player
        }
        adopt(i, p, "From the library: \(k.name)", seq, fresh: true)
    }
    func remove(_ k: Kept) { library.removeAll { $0.id == k.id }; save() }
    private func save() { if let d = try? JSONEncoder().encode(library) { UserDefaults.standard.set(d, forKey: "composeLibrary") } }
}

// MARK: - Form: arrangements in order as sections (docs/UNIFIED.md, "Form")

extension ComposeModel {
    /// A section: a copy of a saved arrangement (its players, their lines and settings, the key and its motion, the
    /// tempo and the meter), a length in bars (0: until moved on), and the way into the next one (bars of
    /// transition; 0, or another meter: a cut at the bar line).
    struct Section: Codable, Identifiable, Equatable {
        var id = UUID()
        var name: String
        var from: String                 // the saved arrangement it was taken from
        var saved: Saved
        var bars = 8
        var transition = 0
        var way: Way?                    // how the bars of transition are used (nil: a crossfade)
        var territory: Territory?        // its place in its musical territory (docs/TERRITORY.md); nil: never entered
        var beats: Int { saved.beats ?? 4 }
        var meter: Meter { Meter.of(saved.beats ?? 4, saved.unit ?? 4) }
        var tempo: Int { Int((saved.tempo ?? 80).rounded()) }
        @MainActor var key: String { "\(ComposeModel.noteName(saved.tonic ?? 9)) \(Sequencer.scaleName(ComposeModel.scaleIndex(saved.scale ?? "aeolian") ?? 0).lowercased())" }
        /// What it holds, in a line.
        @MainActor var summary: String { "\(key)  ·  \(tempo) bpm  ·  \(meter.label)  ·  \(saved.players.count) player\(saved.players.count == 1 ? "" : "s")" }
    }
    enum FormEnd: String, Codable { case stay, again }
    /// The way from one section into the next (docs/FORM.md, "Transitions"), over the section's bars of transition.
    enum Way: String, Codable, CaseIterable {
        case crossfade, accumulate, dissolve, suspend
        var name: String {
            switch self { case .crossfade: "Crossfade"; case .accumulate: "Accumulate"; case .dissolve: "Dissolve"; case .suspend: "Suspend" }
        }
        /// What it does, in a line.
        var meaning: String {
            switch self {
            case .crossfade: "the one gives way to the other"
            case .accumulate: "the next arrives, its new players coming in one at a time"
            case .dissolve: "the players not in the next leave one at a time, then it arrives"
            case .suspend: "everything rests over a held fifth in the next key, then it arrives"
            }
        }
    }
    /// A transition under way: who is still to come in (Accumulate) or to leave (Dissolve), and the bars to the next.
    struct Transit: Equatable {
        var way: Way
        var target: Int
        var queue: [Int]
        var every: Int
        var wait: Int
        var arrived = false
    }

    static let transitions = [0, 1, 2, 4, 8]

    private func uniqueName(_ n: String) -> String {
        var name = n, k = 2
        while form.contains(where: { $0.name == name }) { name = "\(n) \(k)"; k += 1 }
        return name
    }
    private static func strip(_ s: Saved) -> Saved { var t = s; t.form = nil; t.formEnd = nil; t.arrangements = nil; t.progression = nil; return t }

    /// A section from one of the piece's arrangements, at the end.
    func addSection(from a: Arrangement) {
        form.append(Section(name: uniqueName(a.name), from: a.name, saved: Self.strip(a.saved)))
    }
    /// Where a section can be taken again from: the piece's arrangement of that name (or, for a section made before
    /// arrangements were kept in the piece, a saved piece of that name).
    func source(of s: Section) -> Saved? {
        arrangements.first(where: { $0.name == s.from })?.saved ?? pieces.first(where: { $0.name == s.from })?.saved
    }
    /// The section taken again from the arrangement it came from (as it is kept now).
    func takeAgain(_ i: Int) {
        guard form.indices.contains(i), let s = source(of: form[i]) else { return }
        form[i].saved = Self.strip(s)
        form[i].territory = nil                                   // a new line: its territory is found again from it
    }

    // --- arrangements: what plays, kept in the piece under a name ---------------------------------------------
    /// An arrangement: the players, their lines and settings, the key and its motion, the tempo and the meter.
    struct Arrangement: Codable, Identifiable, Equatable {
        var id = UUID()
        var name: String
        var date = Date()
        var saved: Saved
        var players: Int { saved.players.count }
    }
    /// What plays now, kept under a name: an arrangement of that name is replaced, else one is added. True if it
    /// replaced one.
    @discardableResult func keepArrangement(_ name: String) -> Bool {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty else { return false }
        let s = Self.strip(snapshotForSection())
        arrangement = n
        if let i = arrangements.firstIndex(where: { $0.name == n }) {
            arrangements[i].saved = s; arrangements[i].date = Date()
            return true
        }
        arrangements.append(Arrangement(name: n, saved: s))
        return false
    }
    /// False if not renamed: no name, or another arrangement has it.
    @discardableResult func renameArrangement(_ id: UUID, _ name: String) -> Bool {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, let i = arrangements.firstIndex(where: { $0.id == id }), !arrangements.contains(where: { $0.name == n && $0.id != id }) else { return false }
        let old = arrangements[i].name
        arrangements[i].name = n
        for k in form.indices where form[k].from == old { form[k].from = n }
        if arrangement == old { arrangement = n }
        return true
    }
    func removeArrangement(_ id: UUID) {
        guard let i = arrangements.firstIndex(where: { $0.id == id }) else { return }
        if arrangement == arrangements[i].name { arrangement = nil }
        arrangements.remove(at: i)
    }
    /// An arrangement played in place of what plays: at the next bar line while playing, at once when stopped.
    /// Outside the form: the section playing, if any, is left.
    func openArrangement(_ a: Arrangement, _ seq: Sequencer) {
        bring(Self.strip(a.saved), a.name, over: 0, seq, section: nil)
        arrangement = a.name
    }
    var nextArrangementName: String {
        var k = arrangements.count + 1
        while arrangements.contains(where: { $0.name == "Arrangement \(k)" }) { k += 1 }
        return "Arrangement \(k)"
    }
    /// The section made of what plays now (the players and their settings as set on Arrange, the key, tempo, meter).
    func takeNow(_ i: Int) {
        guard form.indices.contains(i) else { return }
        form[i].saved = Self.strip(snapshotForSection())
        form[i].territory = nil                                   // a new line: its territory is found again from it
    }
    func moveSection(_ i: Int, by d: Int) {
        let j = i + d
        guard form.indices.contains(i), form.indices.contains(j) else { return }
        form.swapAt(i, j)
        func moved(_ k: Int) -> Int { k == i ? j : (k == j ? i : k) }   // every index that names a section follows it
        sectionPlaying = sectionPlaying.map(moved)
        sectionGoing = sectionGoing.map(moved)
        loopSection = loopSection.map(moved)
        territoryOpen = territoryOpen.map(moved)
        if let t = transit { transit?.target = moved(t.target) }
    }
    func removeSection(_ i: Int, _ seq: Sequencer) {
        guard form.indices.contains(i) else { return }
        if transit?.target == i || sectionGoing == i { endTransit(seq); sectionGoing = nil }   // the change was to it: none now
        form.remove(at: i)
        func shifted(_ k: Int?) -> Int? { k.flatMap { $0 == i ? nil : ($0 > i ? $0 - 1 : $0) } }
        sectionPlaying = shifted(sectionPlaying)
        sectionGoing = shifted(sectionGoing)
        loopSection = shifted(loopSection)
        territoryOpen = shifted(territoryOpen)
        if let t = transit, t.target > i { transit?.target = t.target - 1 }
    }
    func renameSection(_ i: Int, _ name: String) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard form.indices.contains(i), !n.isEmpty else { return }
        form[i].name = n
    }
    func setSectionBars(_ i: Int, _ n: Int) { if form.indices.contains(i) { form[i].bars = max(0, min(256, n)) } }
    func setTransition(_ i: Int, _ n: Int) {
        guard form.indices.contains(i) else { return }
        form[i].transition = max(0, min(8, n))
        if n == 0 { form[i].way = nil }
    }
    func setWay(_ i: Int, _ w: Way) {
        guard form.indices.contains(i) else { return }
        form[i].way = w == .crossfade ? nil : w
        if form[i].transition == 0 { form[i].transition = 4 }
        if w == .crossfade && cutOnly(i) { form[i].transition = 0 }
    }
    /// The way into the next as it will be taken: a crossfade only where the meter allows; nil, a cut.
    func way(_ i: Int) -> Way? {
        guard form.indices.contains(i), form[i].transition > 0 else { return nil }
        let w = form[i].way ?? .crossfade
        return w == .crossfade && cutOnly(i) ? nil : w
    }
    /// Whether going from section `i` to the next can be a transition (the same meter), or only a cut.
    func cutOnly(_ i: Int) -> Bool {
        guard form.indices.contains(i) else { return true }
        let j = i + 1 < form.count ? i + 1 : (formEnd == .again ? 0 : -1)
        return j < 0 || j == i || form[j].meter != form[i].meter
    }
    /// The section after `i`, or nil at the end of a form that stays on its last.
    func after(_ i: Int) -> Int? { i + 1 < form.count ? i + 1 : (formEnd == .again && !form.isEmpty ? 0 : nil) }

    /// To section `i`: its arrangement in place of the one playing, at the next bar line (over the transition of
    /// the section playing, when the meter allows); stopped, it is simply set, to play from its start. A player in
    /// both, with the same line, keeps its process where it was; everything else starts as the section has it.
    func goToSection(_ i: Int, _ seq: Sequencer) {
        guard form.indices.contains(i) else { return }
        endTransit(seq)
        let k = sectionPlaying.flatMap { form.indices.contains($0) ? $0 : nil }
        let n = k.map { form[$0].transition } ?? 0
        let w = k.flatMap { way($0) }
        guard seq.state.playing, let w, w != .crossfade else {
            bring(form[i].saved, form[i].name, over: w == .crossfade ? n : 0, seq, section: i)
            return
        }
        let target = form[i].saved.players
        func same(_ a: Player, _ b: Player) -> Bool { a.id == b.id && a.technique == b.technique }
        switch w {
        case .accumulate:                                       // the next at once, its new players held back
            let before = players
            bring(form[i].saved, form[i].name, over: 0, seq, section: i)
            let new = players.filter { p in p.technique != .melody && !before.contains { same($0, p) } }.map(\.id)
            guard !new.isEmpty else { return }
            heldOut = Set(new)
            let every = max(1, n / new.count)
            transit = Transit(way: .accumulate, target: i, queue: new, every: every, wait: every)
        case .dissolve:                                         // those not in the next leave first, one at a time
            let leaving = players.filter { p in p.technique != .melody && !p.heldThrough && !target.contains { same($0, p) } }.map(\.id)
            guard !leaving.isEmpty else { bring(form[i].saved, form[i].name, over: 0, seq, section: i); return }
            sectionGoing = i
            transit = Transit(way: .dissolve, target: i, queue: leaving, every: max(1, n / leaving.count), wait: 0)
        case .suspend:                                          // a held fifth in the next key, everything else resting
            let t = form[i].saved
            bridge = (t.tonic ?? 9, t.scale ?? "aeolian")
            sectionGoing = i
            transit = Transit(way: .suspend, target: i, queue: [], every: n, wait: n)
            _ = seq.replace(json: ensembleJSON())
        case .crossfade: break
        }
    }
    /// A transition left before it is done (another section asked for, or stopped): every player as it is set.
    func endTransit(_ seq: Sequencer) {
        guard transit != nil || bridge != nil || !heldOut.isEmpty else { return }
        // a Dissolve or Suspend not yet arrived has not brought its section: it is no longer on its way
        if let w = transit, w.way == .dissolve || w.way == .suspend, sectionGoing == w.target { sectionGoing = nil }
        transit = nil
        heldOut = []
        if bridge != nil {
            bridge = nil
            if seq.state.playing { _ = seq.replace(json: ensembleJSON()) }
        }
        applyLive(seq)
    }
    /// At each bar line: the transition under way takes its next step.
    func transitTick(_ seq: Sequencer) {
        guard var w = transit else { return }
        guard seq.state.playing else { endTransit(seq); return }
        switch w.way {
        case .accumulate:
            guard sectionGoing == nil else { return }               // counted from the arrival
            w.wait -= 1
            if w.wait > 0 { transit = w; return }
            if !w.queue.isEmpty { heldOut.remove(w.queue.removeFirst()); applyLive(seq) }
            w.wait = w.every
            transit = w.queue.isEmpty ? nil : w
        case .dissolve:
            w.wait -= 1
            if w.wait > 0 { transit = w; return }
            if !w.queue.isEmpty {
                heldOut.insert(w.queue.removeFirst()); applyLive(seq)
                w.wait = w.every
                transit = w
            } else if form.indices.contains(w.target) {
                transit = nil
                bring(form[w.target].saved, form[w.target].name, over: 0, seq, section: w.target)
            } else { endTransit(seq) }
        case .suspend:
            guard w.arrived else { return }
            w.wait -= 1
            if w.wait > 0 { transit = w; return }
            transit = nil
            bridge = nil
            if form.indices.contains(w.target) { bring(form[w.target].saved, form[w.target].name, over: 0, seq, section: w.target) }
            else { endTransit(seq) }
        case .crossfade: transit = nil
        }
    }
    /// Bars before a section's end at which its way into the next must begin, to arrive on time.
    func lead(_ k: Int) -> Int {
        switch way(k) { case .dissolve?, .suspend?: form[k].transition + 1; default: 0 }
    }
    /// An arrangement in place of the one playing (a section's, or one kept on Arrange): at the next bar line over
    /// `over` bars while playing, at once when stopped. A player in both, with the same line, keeps its process.
    private func bring(_ s: Saved, _ label: String, over: Int, _ seq: Sequencer, section i: Int?) {
        let oldPlayers = players, oldLanes = lanes, name = piece
        heldOut = []                                                             // a transition's rests end with the arrival
        apply(s, keepForm: true)
        piece = name
        for held in oldPlayers where held.heldThrough {                         // each held Pulse, by its id, not the arrangement's
            players.removeAll { $0.id == held.id }
            players.append(held)
        }
        for j in lanes.indices {
            guard let np = player(lanes[j].player), let op = oldPlayers.first(where: { $0.id == np.id }), op.technique == np.technique,
                  let l = op.lane ?? (op.id == 0 ? 0 : nil), oldLanes.indices.contains(l),
                  oldLanes[l].phrase == lanes[j].phrase, oldLanes[l].process.kind == lanes[j].process.kind else { continue }
            lanes[j].process = oldLanes[l].process                                   // the process goes on where it was
            lanes[j].history = oldLanes[l].history
        }
        for j in lanes.indices { lanes[j].status = label }
        if seq.state.playing {
            sectionGoing = i
            if i == nil { sectionPlaying = nil }
            sectionBar = -1
            meterChanged = true                                  // on arrival: each line given again, but those going on
            meterKey = (homeTonic, Self.scaleIndex(homeScale) ?? 0)
            sectionTempo = s.tempo
            let json = ensembleJSON()
            goingOn = playersGoingOn(oldPlayers, oldLanes, before: seq.sceneJSON, after: json)
            _ = seq.replace(json: json, over: over)
        } else {
            sectionPlaying = i
            sectionGoing = nil
            sectionBar = 0
            ready = true
            _ = seq.load(json: ensembleJSON(), keeping: true)
            restore(seq)
            if let t = s.tempo { seq.setTempo(t) }
        }
    }
    /// From the first section, playing.
    func playForm(_ seq: Sequencer) { playForm(from: 0, seq) }
    /// The form played from section `k`'s start (from the score on Form: a bar tapped plays its section).
    func playForm(from k: Int, _ seq: Sequencer) {
        guard form.indices.contains(k) else { return }
        if seq.state.playing { seq.stop() }
        goToSection(k, seq)
        seq.play()
    }
    func nextSection(_ seq: Sequencer) {
        guard let k = sectionGoing ?? sectionPlaying else { if !form.isEmpty { goToSection(0, seq) }; return }
        if let n = after(k) { goToSection(n, seq) }
    }
    /// At each bar line: the section playing counts its bars, and in its last asks for the next, to land on time.
    func formTick(_ seq: Sequencer) {
        guard seq.state.playing, let k = sectionPlaying, sectionGoing == nil, form.indices.contains(k) else { return }
        sectionBar += 1
        let n = form[k].bars
        if loopSection == k { if n > 0 && sectionBar >= n { sectionBar = 0 }; return }   // a territory open: it stays
        if n > 0 && sectionBar >= max(0, n - 1 - lead(k)), let next = after(k), next != k { goToSection(next, seq) }
    }
}

// MARK: Direction

/// One of the conductor's axes on Perform (docs/UNIFIED.md, "Direction"): 0 … 1, 0.5 as written. Each moves two of
/// the engine's macros, with it or against it, so every technique hears it in its own terms.
enum DirectionAxis: Int, CaseIterable, Codable {
    case activity, independence, stability, pace
    var name: String { ["Activity", "Independence", "Stability", "Pace"][rawValue] }
    var low: String { ["restrained", "together", "wandering", "slow"][rawValue] }
    var high: String { ["intense", "apart", "resolving", "quick"][rawValue] }
    var about: String {
        ["Fewer notes and more silence, down to none; or fuller. (Density, with Space against it.)",
         "Tighter, plainer timing; or looser, with more ornament and choice. (Motion and Complexity.)",
         "More tension, harmony that wanders; or a pull toward stable notes and chords. (Resolution, with Tension against it.)",
         "Players develop and the harmony moves more slowly; or sooner. (Evolution, with Memory against it.)"][rawValue]
    }
    /// The two macros it moves (indices as the engine numbers them), and whether the second goes against it.
    var macros: (first: Int, second: Int, against: Bool) { [(1, 5, true), (6, 2, false), (8, 4, true), (3, 0, true)][rawValue] }
    static let macroNames = ["memory", "density", "complexity", "evolution", "tension", "space", "motion", "phraseLength", "resolution"]
    func values(_ x: Double) -> (Double, Double) { (x, macros.against ? 1 - x : x) }
    /// Where it stands as the music hears it (a recorded movement, or the hand), from the macros' live values.
    func heard(_ m: [Double]) -> Double {
        let k = macros
        guard m.count > max(k.first, k.second) else { return 0.5 }
        return (m[k.first] + (k.against ? 1 - m[k.second] : m[k.second])) / 2
    }
    func word(_ x: Double) -> String {
        let d = abs(x - 0.5)
        if d < 0.04 { return "as written" }
        return (d > 0.42 ? "fully " : d < 0.2 ? "a little " : "") + (x < 0.5 ? low : high)
    }
}

/// Where the axes stand, and the movements recorded on Perform: kept with the piece, not with an arrangement, so a
/// change of arrangement or section leaves the direction as it is. A movement is written into the scene as
/// automation of its axis's two macros, looping over its bars.
struct Direction: Codable, Equatable {
    var at: [Double] = Array(repeating: 0.5, count: DirectionAxis.allCases.count)
    var lanes: [Lane] = []
    struct Lane: Codable, Equatable {
        var axis: Int
        var bars: Int
        var points: [[Double]]           // [bar, value], the first at bar 0
    }
    func value(_ a: DirectionAxis) -> Double { at.indices.contains(a.rawValue) ? at[a.rawValue] : 0.5 }
    func lane(_ a: DirectionAxis) -> Lane? { lanes.first { $0.axis == a.rawValue } }
    var automation: [[String: Any]] {
        lanes.flatMap { l -> [[String: Any]] in
            guard let a = DirectionAxis(rawValue: l.axis) else { return [] }
            let k = a.macros
            func r(_ x: Double) -> Double { (x * 1000).rounded() / 1000 }
            return [["macro": DirectionAxis.macroNames[k.first], "bars": l.bars, "points": l.points.map { [r($0[0]), r($0[1])] }],
                    ["macro": DirectionAxis.macroNames[k.second], "bars": l.bars, "points": l.points.map { [r($0[0]), r(k.against ? 1 - $0[1] : $0[1])] }]]
        }
    }
}

/// A movement being recorded: armed until the next bar line, then for `bars` bars.
struct DirectionRecording: Equatable {
    var bars: Int
    var start: Double?                   // beats, at the bar line it began
    var samples: [Int: [[Double]]] = [:] // axis → [bar, value]
    var bar = 0                          // bars recorded so far
}

extension ComposeModel {
    /// The hand moves an axis: its two macros at once; recorded if a recording is under way.
    func setAxis(_ a: DirectionAxis, _ x: Double, _ seq: Sequencer) {
        let v = min(1, max(0, x))
        direction.at[a.rawValue] = v
        let (p, s) = a.values(v)
        seq.setMacro(a.macros.first, p)
        seq.setMacro(a.macros.second, s)
        if var r = directionRec, let start = r.start {
            let bar = (seq.state.position(at: ProcessInfo.processInfo.systemUptime) - start) / meter.quarters
            if bar >= 0 && bar < Double(r.bars) { r.samples[a.rawValue, default: []].append([bar, v]); directionRec = r }
        }
    }
    /// Every axis where it stands, given to the engine (after a scene is loaded afresh).
    func applyDirection(_ seq: Sequencer) {
        for a in DirectionAxis.allCases {
            let (p, s) = a.values(direction.value(a))
            seq.setMacro(a.macros.first, p)
            seq.setMacro(a.macros.second, s)
        }
    }
    func directionAsWritten(_ seq: Sequencer) { for a in DirectionAxis.allCases { setAxis(a, 0.5, seq) } }
    /// Records the axes' movement over the next `bars` bars, from the next bar line.
    func recordDirection(bars: Int, _ seq: Sequencer) {
        guard seq.state.playing else { return }
        directionRec = DirectionRecording(bars: max(1, min(64, bars)))
    }
    func cancelDirectionRecording() { directionRec = nil }
    /// The recorded movements let go: the axes stay where the hand last put them.
    func forgetMovement(_ seq: Sequencer) {
        directionRec = nil
        guard !direction.lanes.isEmpty else { return }
        direction.lanes = []
        rebuild(seq)
        applyDirection(seq)
    }
    /// At each bar line: a recording armed begins; one under way counts its bars and, at its end, becomes a movement.
    func directionTick(_ seq: Sequencer) {
        guard var r = directionRec else { return }
        guard seq.state.playing else { directionRec = nil; return }
        let bpb = meter.quarters
        if r.start == nil {
            r.start = (seq.state.positionBeats / bpb).rounded() * bpb
            for a in DirectionAxis.allCases { r.samples[a.rawValue] = [[0, direction.value(a)]] }
            directionRec = r
            return
        }
        r.bar += 1
        directionRec = r
        guard r.bar >= r.bars else { return }
        directionRec = nil
        var moved = false
        for a in DirectionAxis.allCases {
            guard let ss = r.samples[a.rawValue], ss.contains(where: { abs($0[1] - ss[0][1]) > 0.01 }) else { continue }
            var pts: [[Double]] = []
            for p in ss where p[0] < Double(r.bars) {                       // at most one point every 32nd of a bar
                if let last = pts.last, p[0] - last[0] < 1.0 / 32 { pts[pts.count - 1] = [last[0], p[1]] }
                else if pts.last.map({ abs($0[1] - p[1]) > 0.005 }) ?? true { pts.append(p) }
            }
            if pts.count > 120 { pts = stride(from: 0, to: pts.count, by: (pts.count + 119) / 120).map { pts[$0] } }
            direction.lanes.removeAll { $0.axis == a.rawValue }
            direction.lanes.append(Direction.Lane(axis: a.rawValue, bars: r.bars, points: pts))
            moved = true
        }
        if moved { rebuild(seq) }
    }
}

// MARK: - Over 64 bars: the ensemble played through, described bar by bar (docs/UNIFIED.md, "Over 64 bars")

/// What an offline render of the ensemble does, bar by bar: each bar new, a transformation of an earlier one, the
/// return of an earlier one after something else, or a repetition of the cycle just heard. A description, not a
/// judgement: repetition and return are as much music as change.
struct Wear: Equatable {
    enum Kind: String, CaseIterable {
        case new, transformation, recurrence, repetition, silence
        var word: String {
            switch self {
            case .new: "new"; case .transformation: "transformed"; case .recurrence: "earlier material returns"
            case .repetition: "repeats"; case .silence: "silent"
            }
        }
    }
    struct Bar: Equatable { var kind: Kind; var period: Int? }        // period: for a repetition, the cycle's length
    struct Run: Equatable { var from: Int; var to: Int; var kind: Kind; var period: Int? }
    struct Part: Equatable, Identifiable {
        var id: Int
        var name: String
        var notes: Int
        var runs: [Run]
        var words: String { notes == 0 ? "silent" : Wear.describe(runs) }
    }
    var bars: Int
    var each: [Bar]
    var runs: [Run]
    var parts: [Part]
    var pitchClasses: Int
    var low: Int?, high: Int?

    /// A bar as heard: each note as (channel, start in 96ths of the bar, key).
    typealias Heard = [(ch: Int, at: Int, key: Int)]
    static func bars(_ notes: [RenderedNote], count: Int) -> [Heard] {
        var out = [Heard](repeating: [], count: count)
        for n in notes {
            let tick = Int((n.bar * 96).rounded())
            let b = tick / 96
            if b >= 0 && b < count { out[b].append((n.channel, tick % 96, n.key)) }
        }
        return out.map { $0.sorted { ($0.ch, $0.at, $0.key) < ($1.ch, $1.at, $1.key) } }
    }
    static func key(_ h: Heard) -> String { h.map { "\($0.ch).\($0.at).\($0.key)" }.joined(separator: " ") }
    /// Whether `a` is recognisably made from `b`: the same rhythm (each channel's starts) with other notes, the same
    /// notes moved by one interval, or at least half of the same notes kept (some added or taken away).
    static func derived(_ a: Heard, from b: Heard) -> Bool {
        guard !a.isEmpty, !b.isEmpty else { return false }
        let ra = a.map { "\($0.ch).\($0.at)" }, rb = b.map { "\($0.ch).\($0.at)" }
        if ra == rb { return true }                                         // the same rhythm, other notes (or moved)
        let sa = Set(a.map { "\($0.ch).\($0.at).\($0.key)" }), sb = Set(b.map { "\($0.ch).\($0.at).\($0.key)" })
        return Double(sa.intersection(sb).count) / Double(sa.union(sb).count) >= 0.5
    }
    /// Each bar described against the bars before it.
    static func classify(_ h: [Heard], window: Int = 16) -> [Bar] {
        let k = h.map(key)
        var first = [String: Int](), out: [Bar] = []
        for b in h.indices {
            if h[b].isEmpty { out.append(Bar(kind: .silence)); first[k[b]] = first[k[b]] ?? b; continue }
            if let p = (1...window).first(where: { b - $0 >= 0 && k[b - $0] == k[b] }) {
                out.append(Bar(kind: .repetition, period: p))
            } else if first[k[b]] != nil {
                out.append(Bar(kind: .recurrence))
            } else if h[0..<b].contains(where: { derived(h[b], from: $0) }) {
                out.append(Bar(kind: .transformation))
            } else {
                out.append(Bar(kind: .new))
            }
            first[k[b]] = first[k[b]] ?? b
        }
        return out
    }
    /// Consecutive bars of the same kind (and, for repetitions, the same cycle) as one run.
    static func runs(_ bars: [Bar]) -> [Run] {
        var out: [Run] = []
        for (b, x) in bars.enumerated() {
            if var last = out.last, last.kind == x.kind, last.period == x.period { last.to = b; out[out.count - 1] = last }
            else { out.append(Run(from: b, to: b, kind: x.kind, period: x.period)) }
        }
        return out
    }
    /// Runs in words, bars counted from 1: "1–2 new · 3–64 repeats every 2 bars".
    static func describe(_ runs: [Run], most: Int = 6) -> String {
        let shown = runs.prefix(most).map { r -> String in
            let span = r.from == r.to ? "\(r.from + 1)" : "\(r.from + 1)–\(r.to + 1)"
            let what = r.kind == .repetition ? "repeats every \(r.period ?? 1) bar\(r.period == 1 ? "" : "s")" : r.kind.word
            return "\(span) \(what)"
        }
        return shown.joined(separator: "  ·  ") + (runs.count > most ? "  ·  and \(runs.count - most) more changes" : "")
    }

    init(_ notes: [RenderedNote], bars: Int, players: [(id: Int, name: String, channel: Int)]) {
        self.bars = bars
        let heard = notes.filter { n in players.contains { $0.channel == n.channel } }
        each = Self.classify(Self.bars(heard, count: bars))
        runs = Self.runs(each)
        parts = players.map { p in
            let mine = heard.filter { $0.channel == p.channel }
            return Part(id: p.id, name: p.name, notes: mine.count, runs: Self.runs(Self.classify(Self.bars(mine, count: bars))))
        }
        pitchClasses = Set(heard.map { $0.key % 12 }).count
        low = heard.map(\.key).min(); high = heard.map(\.key).max()
    }
    func count(_ k: Kind) -> Int { each.filter { $0.kind == k }.count }
    /// The whole, counted.
    var summary: String {
        let parts = Kind.allCases.compactMap { k -> String? in
            let n = count(k)
            return n == 0 ? nil : "\(n) \(k == .repetition ? "repeating" : k == .recurrence ? "returning" : k.word)"
        }
        return "\(bars) bars: " + parts.joined(separator: ", ") + "."
    }
    @MainActor var range: String {
        guard let lo = low, let hi = high else { return "" }
        return "\(pitchClasses) of 12 pitch classes, from \(ComposeModel.midiName(lo)) to \(ComposeModel.midiName(hi))."
    }
}

extension ComposeModel {
    static func midiName(_ k: Int) -> String { noteName(((k % 12) + 12) % 12) + "\(k / 12 - 1)" }
    /// The ensemble as it plays now, played through offline for `bars` bars, described.
    func tryWear(_ seq: Sequencer, bars: Int = 64) {
        guard !wearing, case .success(let json) = seq.sceneWithLive(name: "Wear") else { return }
        wearing = true
        let token = wearToken
        let who = players.map { (id: $0.id, name: $0.name, channel: $0.channel) }
        Task.detached(priority: .userInitiated) {
            let notes = Sequencer.render(json: json, bars: bars) ?? []
            let w = Wear(notes, bars: bars, players: who)
            await MainActor.run {
                if self.wearToken == token { self.wear = w }      // not if the line changed meanwhile
                self.wearing = false
            }
        }
    }
}

// MARK: - Passages: a moment kept with its exact state, to hear again (docs/LISTENING.md)

extension ComposeModel {
    /// A passage kept while playing: the scene as the engine had it, the engine's whole state at a bar line, the
    /// piece's state in the app, the tempo and the seed. Opened, it plays on from that bar line as it went on then
    /// (until something is changed by hand: what was done after it was kept is not part of it).
    struct Passage: Codable, Identifiable, Equatable {
        var id = UUID()
        var name: String
        var notes = ""
        var date = Date()
        var piece: String?
        var bar: Int                     // the bar it starts at, from 0
        var seed: String
        var tempo: Double
        var scene: String
        var state: String
        var saved: Saved
        var section: Int?
        var sectionBar: Int
    }
    static var passageFolder: URL {
        let u = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Passages", isDirectory: true)
        try? FileManager.default.createDirectory(at: u, withIntermediateDirectories: true)
        return u
    }
    /// The listening examples' passages (presets/listening, docs/LISTENING.md), put among the passages once each:
    /// one deleted stays deleted.
    private static func seedListeningExamples() {
        guard let dir = Bundle.main.url(forResource: "presets", withExtension: nil)?.appendingPathComponent("listening"),
              let files = try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil) else { return }
        var seeded = Set(UserDefaults.standard.stringArray(forKey: "listeningSeeded") ?? [])
        for f in files where f.lastPathComponent.hasSuffix(".passage") {
            guard let d = try? Data(contentsOf: f), let k = try? JSONDecoder().decode(Passage.self, from: d),
                  !seeded.contains(k.id.uuidString) else { continue }
            guard (try? writeFile(d, passageFolder.appendingPathComponent("\(k.id.uuidString).json"))) != nil else { continue }   // tried again next time
            seeded.insert(k.id.uuidString)
        }
        UserDefaults.standard.set(Array(seeded), forKey: "listeningSeeded")
    }
    static func loadPassages() -> [Passage] {
        seedListeningExamples()
        let files = (try? FileManager.default.contentsOfDirectory(at: passageFolder, includingPropertiesForKeys: nil)) ?? []
        return files.filter { $0.pathExtension == "json" }
            .compactMap { try? JSONDecoder().decode(Passage.self, from: Data(contentsOf: $0)) }
            .sorted { $0.date > $1.date }
    }
    private func write(_ k: Passage) throws {
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        try Self.writeFile(enc.encode(k), Self.passageFolder.appendingPathComponent("\(k.id.uuidString).json"))
    }
    /// Keeps what plays from the next bar line: the engine writes its state there; the app's state goes with it.
    func keepPassage(_ seq: Sequencer) {
        guard !keeping else { return }
        guard seq.state.playing else { passageStatus = "Play first: a passage is kept while it plays"; return }
        guard transit == nil, sectionGoing == nil else { passageStatus = "Not while a section is changing: keep it once the next has arrived"; return }
        guard let scene = seq.sceneJSON, let token = seq.requestCapture() else { passageStatus = "Nothing to keep"; return }
        keeping = true
        passageStatus = "Keeping from the next bar line…"
        let askedOf = piece
        Task { @MainActor in
            for _ in 0..<400 {
                try? await Task.sleep(nanoseconds: 25_000_000)
                guard let got = seq.takeCapture(token) else { continue }
                // the engine's state goes with the scene and the piece it was asked of: not if either changed meanwhile
                guard seq.sceneJSON == scene, piece == askedOf else {
                    keeping = false
                    passageStatus = "Not kept: the piece changed before the bar line came"
                    return
                }
                let seed = (try? JSONSerialization.jsonObject(with: Data(scene.utf8)) as? [String: Any])?["seed"].map { "\($0)" } ?? ""
                let name = "\(piece ?? "Untitled piece"), bar \(got.bar + 1)"
                let k = Passage(name: name, piece: piece, bar: got.bar, seed: seed, tempo: seq.state.bpm, scene: scene, state: got.state,
                                saved: snapshot(), section: sectionPlaying, sectionBar: sectionBar)
                keeping = false
                do { try write(k) } catch {
                    passageStatus = "Not kept: the passage could not be written (\(Self.reason(error))). Nothing was added to the Library."
                    return
                }
                passages.insert(k, at: 0)
                passageStatus = "Kept: \(name). In the Library, under Passages."
                return
            }
            keeping = false
            passageStatus = "Not kept: the bar line did not come (a section changing, or stopped)"
        }
    }
    #if !NUMERUS_PLUGIN
    /// A passage opened: the piece as it was then, the engine at that bar line; Play goes on from there.
    func openPassage(_ k: Passage, _ app: AppModel) {
        guard let seq = app.sequencer else { return }
        seqRef = seq
        if seq.state.playing { seq.stop() }
        if !(app.current?.id.hasSuffix("compose.json") ?? false), let p = app.presets.first(where: { $0.id.hasSuffix("compose.json") }) {
            app.open(p)
        }
        applyPassage(k.saved)
        guard seq.loadResumed(json: k.scene, state: k.state) else {
            passageStatus = "This passage could not be opened: \(seq.lastError ?? "")"
            ready = false
            prepare(app)
            return
        }
        ready = true
        sync(seq)
        seq.setTempo(k.tempo)
        sectionPlaying = k.section
        sectionGoing = nil
        sectionBar = k.sectionBar
        passageStatus = "Opened: \(k.name). Play goes on from bar \(k.bar + 1) as it was kept."
        app.page = .perform
    }
    #endif
    /// Nil when renamed (its file written); else what to tell the musician, the passage as it was.
    func renamePassage(_ k: Passage, _ name: String) -> String? {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, let i = passages.firstIndex(where: { $0.id == k.id }) else { return nil }
        var q = passages[i]
        q.name = n
        do { try write(q) } catch { return "Not renamed: “\(passages[i].name)” could not be written (\(Self.reason(error))). It is unchanged." }
        passages[i] = q
        return nil
    }
    /// Nil when the notes are written; else what to tell the musician, the notes as they were.
    func notePassage(_ k: Passage, _ notes: String) -> String? {
        guard let i = passages.firstIndex(where: { $0.id == k.id }) else { return nil }
        var q = passages[i]
        q.notes = notes
        do { try write(q) } catch { return "Notes not kept: “\(q.name)” could not be written (\(Self.reason(error))). They are as they were." }
        passages[i] = q
        return nil
    }
    func deletePassage(_ k: Passage) {
        try? FileManager.default.removeItem(at: Self.passageFolder.appendingPathComponent("\(k.id.uuidString).json"))
        passages.removeAll { $0.id == k.id }
    }
}

// MARK: - Musical territory (docs/TERRITORY.md)

extension ComposeModel {
    /// A section's place in its territory: its Home (the line, the key and the Harmonize readings it had when it was
    /// first entered), the seed its transformations draw on, and where it stands. Every place is made afresh from
    /// Home, so Home is never lost and a place always means the same music.
    struct Territory: Codable, Equatable {
        var home: Phrase
        var tonic: Int
        var scale: String
        var readings: [Reading] = []
        var seed: UInt32
        var x = 0                        // Rhythm (right, +) or Time (left, −): steps
        var y = 0                        // Harmony (up, +) or Material (down, −): steps
        struct Reading: Codable, Equatable { var player: Int; var settings: HarmonySettings }

        /// How far each direction reaches (its chain of steps), and the outermost ring: a place is at most four steps
        /// from Home, and only adjacent directions combine.
        static let harmonyReach = 4, rhythmReach = 3, materialReach = 4, timeReach = 3, ring = 4
        static func valid(_ x: Int, _ y: Int) -> Bool {
            abs(x) + abs(y) <= ring && (x >= 0 ? x <= rhythmReach : -x <= timeReach) && (y >= 0 ? y <= harmonyReach : -y <= materialReach)
        }
        static let places: [(Int, Int)] = (-ring...ring).flatMap { y in (-ring...ring).compactMap { x in valid(x, y) ? (x, y) : nil } }
        var steps: Int { abs(x) + abs(y) }
        /// "H2 · R1", or "Home".
        static func label(_ x: Int, _ y: Int) -> String {
            var p: [String] = []
            if y > 0 { p.append("H\(y)") }
            if y < 0 { p.append("M\(-y)") }
            if x > 0 { p.append("R\(x)") }
            if x < 0 { p.append("T\(-x)") }
            return p.isEmpty ? "Home" : p.joined(separator: " · ")
        }
    }

    /// What a place plays: its line, its key, its Harmonize readings, and in words what was done to Home.
    struct Realized: Equatable {
        var line: Phrase
        var tonic: Int
        var scale: String
        var readings: [Territory.Reading]
        var words: [String]
    }

    /// A place made from Home, always in one order (material, then rhythm or time on the line; harmony on the key and
    /// the readings), each operation seeded by the territory's seed and its step: the same place is the same music,
    /// whichever way it was reached.
    /// A place realized once and kept: the Territory draws every frame and asks for the place it stands on each
    /// time; the last few places asked for are kept, and found again by their territory and place.
    @MainActor private static var realizedKept: [(t: Territory, x: Int, y: Int, r: Realized)] = []
    @MainActor static func realized(_ t: Territory, _ x: Int, _ y: Int) -> Realized {
        if let k = realizedKept.firstIndex(where: { $0.x == x && $0.y == y && $0.t == t }) { return realizedKept[k].r }
        let r = realize(t, x, y)
        realizedKept.append((t, x, y, r))
        if realizedKept.count > 6 { realizedKept.removeFirst() }
        return r
    }
    static func realize(_ t: Territory, _ x: Int, _ y: Int) -> Realized {
        var line = t.home, words: [String] = []
        if y < 0 {                                                          // Material: development, step by step
            let chain: [Phrase.Step] = [.ornament, .sequence, .fragment, .turnedEnding]
            let spare: [Phrase.Step] = [.newEnding, .octave, .sequence, .ornament, .fragment]
            for k in 0..<min(-y, chain.count) {
                let s = t.seed &+ UInt32(101 * (k + 1))
                for st in [chain[k]] + spare {
                    if let d = line.developed(st, seed: s) { line = d; words.append(stepName(st)); break }
                }
            }
        }
        if x > 0 {                                                          // Rhythm: syncopation, displacement, redistribution
            for k in 0..<min(x, Territory.rhythmReach) {
                let s = t.seed &+ UInt32(211 * (k + 1))
                let ops: [(String, (Phrase) -> Phrase?)] = [
                    ("syncopated", { $0.syncopated(seed: s) }),
                    ("displaced by an eighth", { $0.displaced(by: Phrase.tpq / 2) }),
                    ("rhythm redistributed", { $0.developed(.rhythm, seed: s) }),
                    ("displaced by a sixteenth", { $0.displaced(by: Phrase.tpq / 4) })]
                for j in 0..<ops.count {
                    let (name, f) = ops[(k + j) % ops.count]
                    if let d = f(line) { line = d; words.append(name); break }
                }
            }
        }
        if x < 0 {                                                          // Time: augmentation, wider at each step
            let ratio = [(3, 2), (2, 1), (3, 1)][min(-x, Territory.timeReach) - 1]
            if let d = line.scaled(ratio.0, ratio.1) {
                let cut = d.length < t.home.length * ratio.0 / ratio.1
                line = d
                words.append("augmented ×\(ratio.1 == 1 ? "\(ratio.0)" : "\(ratio.0)/\(ratio.1)")" + (cut ? ", its end left out (eight bars at most)" : ""))
            }
        }
        var tonic = t.tonic, scale = t.scale, readings = t.readings
        if y > 0 {                                                          // Harmony: the mode, then the key, one note at a time
            if let i = modes.firstIndex(of: t.scale) {
                let darker = modes.count - 1 - i, brighter = i
                let dir = brighter > darker ? -1 : darker > brighter ? 1 : (t.seed & 1 == 0 ? 1 : -1)
                let room = dir < 0 ? brighter : darker, n = min(y, room)
                scale = modes[i + dir * n]
                let beyond = y - n                                          // past the last mode: the tonic by fifths
                tonic = ((t.tonic + (dir < 0 ? 7 : 5) * beyond) % 12 + 12) % 12
            } else {
                let dir = t.seed & 1 == 0 ? 1 : -1
                tonic = ((t.tonic + (dir < 0 ? 7 : 5) * y) % 12 + 12) % 12
            }
            words.insert("\(noteName(tonic)) \(scale)", at: 0)
            for k in readings.indices {
                readings[k].settings.seed = t.readings[k].settings.seed &+ UInt32(y)
                if y >= 2 { readings[k].settings.style = 2 }
            }
            if !readings.isEmpty { words.insert(y >= 2 ? "reharmonized, rich" : "reharmonized", at: 1) }
        }
        return Realized(line: line, tonic: tonic, scale: scale, readings: readings, words: words)
    }
    static func stepName(_ s: Phrase.Step) -> String {
        switch s {
        case .sequence: "sequence"
        case .ornament: "ornament"
        case .turnedEnding: "turned ending"
        case .fragment: "fragment"
        case .newEnding: "new ending"
        case .octave: "octave"
        case .rhythm: "rhythm"
        }
    }
    /// A short fingerprint of what a place plays (for tests and the eye): the line's notes and the key.
    static func digest(_ r: Realized) -> String {
        var h: UInt64 = 1469598103934665603
        func mix(_ v: Int) { h = (h ^ UInt64(bitPattern: Int64(v))) &* 1099511628211 }
        for n in r.line.notes { mix(n.at); mix(n.len); mix(Int(n.degree)); mix(Int(n.alter)) }
        mix(r.line.length); mix(r.tonic); for u in r.scale.unicodeScalars { mix(Int(u.value)) }
        return String(h % 0xFFFFFF, radix: 16)
    }

    // --- the editor ---------------------------------------------------------------------------------------
    /// The section's territory opened: it plays from its start and loops; its Home is taken the first time.
    /// Opens the section's territory; or, when the section has no line to start from, says so (nil: opened).
    @discardableResult
    func enterTerritory(_ i: Int, _ seq: Sequencer) -> String? {
        guard form.indices.contains(i) else { return nil }
        if form[i].territory == nil {
            let s = form[i].saved
            guard let home = s.lanes.first?.phrase else {
                return "Not opened: “\(form[i].name)” has no line, and its territory starts from one. Make a line on Line, then Take what plays now."
            }
            let readings = s.players.filter { $0.technique == .harmony }.map { Territory.Reading(player: $0.id, settings: $0.harmony) }
            form[i].territory = Territory(home: home, tonic: s.tonic ?? 9, scale: s.scale ?? "aeolian", readings: readings,
                                          seed: .random(in: 1...UInt32.max))
        }
        territoryEntry = form[i]
        let t = form[i].territory!
        territoryUndo = []
        territorySent = [t.x, t.y]
        territorySounding = [t.x, t.y]
        territoryOpen = i
        loopSection = i
        if seq.state.playing { seq.stop() }
        goToSection(i, seq)
        seq.play()
        return nil
    }
    var territory: Territory? { territoryOpen.flatMap { form.indices.contains($0) ? form[$0].territory : nil } }
    /// To a place: made from Home and heard from the next beat, the line going on where it was.
    func territoryMove(_ x: Int, _ y: Int, _ seq: Sequencer, remember: Bool = true) {
        guard let i = territoryOpen, var t = form[i].territory, Territory.valid(x, y), x != t.x || y != t.y else { return }
        if remember { territoryUndo.append([t.x, t.y]) }
        t.x = x; t.y = y
        form[i].territory = t
        territoryApply(Self.realize(t, x, y), seq)
        territorySent = [x, y]
    }
    func territoryHome(_ seq: Sequencer) { territoryMove(0, 0, seq) }
    // --- the Pulse surface ---------------------------------------------------------------------------------------
    func pulseRings(_ id: Int) {
        guard let p = player(id), p.technique == .pulse else { return }
        pulseEntry = p.layers; pulseUndo = []; pulseLands = [:]
        pulseOpen = id
    }
    /// An edit to the layers from the rings: written at the next bar line, and one Undo. `landing`: a layer whose
    /// drawn breath shows in vermilion until it sounds.
    func pulseEdit(_ seq: Sequencer, landing: Int? = nil, _ f: (inout [PulseLayer]) -> Void) {
        guard let id = pulseOpen, let p = player(id) else { return }
        var x = p.layers
        f(&x)
        guard x != p.layers else { return }
        pulseUndo.append(p.layers)
        if let k = landing, seq.state.playing {
            let bpb = seq.state.barQuarters
            pulseLands[k] = (floor(seq.state.positionBeats / bpb) + 1) * bpb
        }
        set(id, seq) { $0.pulseLayers = x }
    }
    func pulseLanding(_ k: Int, _ pos: Double) -> Bool { pulseLands[k].map { pos < $0 } ?? false }
    func pulseUndoEdit(_ seq: Sequencer) {
        guard let id = pulseOpen, let before = pulseUndo.popLast() else { return }
        pulseLands = [:]
        set(id, seq) { $0.pulseLayers = before }
    }
    /// Back to Arrange with the layers as they were when the rings were opened.
    func pulseBack(_ seq: Sequencer) {
        if let id = pulseOpen, let e = pulseEntry, player(id)?.layers != e { set(id, seq) { $0.pulseLayers = e } }
        pulseClose()
    }
    func pulseKeep() { pulseClose() }
    private func pulseClose() { pulseOpen = nil; pulseEntry = nil; pulseUndo = []; pulseLands = [:] }

    // --- the Drift surface (DriftView, docs/DRIFT.md): the orbits ------------------------------------------------
    func driftOrbits(_ id: Int) {
        guard let p = player(id), p.technique == .drift else { return }
        driftEntry = p.elements; driftUndo = []; driftLands = [:]
        driftOpen = id
    }
    /// The line a Drift's phrase elements sound: the melody's, as written on Line (and moved on the Territory).
    var driftLine: Phrase? { written(players.first { $0.technique == .melody }?.id ?? 0) }
    /// Each element as it plays with the line as it is (Drift.Played).
    func driftPlayed(_ p: Player) -> [Drift.Played] { p.elements.map { Drift.played($0, line: driftLine, bar: meter.ticks) } }
    /// An element made playable, as kept: the period chosen (a phrase element plays a longer one if its phrase would
    /// not fit, and goes back to the chosen one if the line shortens), the length it sounds as notes kept for when it
    /// sounds notes again, its place where it plays.
    func driftValid(_ e: DriftElement) -> DriftElement {
        var x = Drift.valid(e)
        if e.kind > 0 { x.offset = Drift.played(e, line: driftLine, bar: meter.ticks).e.offset }
        return x
    }
    /// An edit from the orbits: written at the next bar line, and one Undo; the elements changed show as pending.
    func driftEdit(_ seq: Sequencer, _ f: (inout [DriftElement]) -> Void) {
        guard let id = driftOpen, let p = player(id) else { return }
        var x = p.elements
        f(&x)
        x = x.map(driftValid)
        guard x != p.elements else { return }
        driftUndo.append(p.elements)
        if seq.state.playing {
            let bpb = seq.state.barQuarters, at = (floor(seq.state.positionBeats / bpb) + 1) * bpb
            for k in x.indices where !p.elements.indices.contains(k) || p.elements[k] != x[k] { driftLands[k] = at }
        }
        set(id, seq) { $0.driftElements = x }
    }
    func driftLanding(_ k: Int, _ pos: Double) -> Bool { driftLands[k].map { pos < $0 } ?? false }
    func driftUndoEdit(_ seq: Sequencer) {
        guard let id = driftOpen, let before = driftUndo.popLast() else { return }
        driftLands = [:]
        set(id, seq) { $0.driftElements = before }
    }
    /// Back to Arrange with the elements as they were when the orbits were opened.
    func driftBack(_ seq: Sequencer) {
        if let id = driftOpen, let e = driftEntry, player(id)?.elements != e { set(id, seq) { $0.driftElements = e } }
        driftClose()
    }
    func driftKeep() { driftClose() }
    private func driftClose() { driftOpen = nil; driftEntry = nil; driftUndo = []; driftLands = [:] }

    func territoryUndoMove(_ seq: Sequencer) {
        guard let p = territoryUndo.popLast() else { return }
        territoryMove(p[0], p[1], seq, remember: false)
    }
    /// The place kept for this section, and back to Form; the arrangement it came from is untouched.
    func territoryKeep(_ seq: Sequencer) {
        guard let i = territoryOpen else { return }
        let t = form[i].territory
        takeNow(i)
        form[i].territory = t
        territoryClose()
    }
    /// Back to Form as the section was when entered: what was tried is let go.
    func territoryBack(_ seq: Sequencer) {
        guard let i = territoryOpen, let e = territoryEntry else { return }
        if let t = e.territory ?? form[i].territory { territoryApply(Self.realize(t, e.territory?.x ?? 0, e.territory?.y ?? 0), seq) }
        form[i] = e
        territoryClose()
    }
    private func territoryClose() {
        territoryOpen = nil
        territoryEntry = nil
        loopSection = nil
        territoryUndo = []
    }
    private func territoryApply(_ r: Realized, _ seq: Sequencer) {
        if r.tonic != homeTonic || r.scale != homeScale, let k = Self.scaleIndex(r.scale) {
            homeTonic = r.tonic
            homeScale = r.scale
            seq.setKey(tonic: r.tonic, scale: k, .beat)
        }
        for rd in r.readings { if let j = pi(rd.player) { players[j].harmony = rd.settings } }
        wear = nil
        lanes[0].phrase = r.line
        var play = r.line
        if lanes[0].process.kind != .none {
            let g = lanes[0].process.range(r.line)
            lanes[0].process.level = min(max(lanes[0].process.level, g.lowerBound), g.upperBound)
            play = lanes[0].process.apply(r.line)
            lanes[0].process.stage = play
        }
        lanes[0].changed = []
        if lanes[0].voice >= 0 { _ = seq.setPhrase(lanes[0].voice, play, when: 1, inPlace: true) }
        propagate(lanes[0].player, seq, when: 1)
    }
    /// What is heard: the place asked for, once the line has landed.
    fileprivate func territoryHeard(_ seq: Sequencer) {
        guard territoryOpen != nil, territorySounding != territorySent else { return }
        let v = lanes[0].voice
        if v >= 0, seq.state.voices.indices.contains(v), !seq.state.voices[v].varPending { territorySounding = territorySent }
    }
    /// The section played from the one before it, so that its way in and its way out are heard. Section 1 of a
    /// form that goes round again comes after the last; of one that does not, nothing comes before it.
    func hearInContext(_ i: Int, _ seq: Sequencer) {
        guard form.indices.contains(i) else { return }
        let from = i > 0 ? i - 1 : (formEnd == .again && form.count > 1 ? form.count - 1 : 0)
        contextAsk &+= 1
        guard seq.state.playing else { goToSection(from, seq); seq.play(); return }
        // Stop is a request to the real-time thread: the section is brought in, and played, only once the
        // transport has stopped, or the change would be taken for one made while playing (and refused).
        seq.stop()
        let ask = contextAsk
        func restart(_ tries: Int) {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.03) { [weak self] in
                guard let self, ask == self.contextAsk else { return }
                if seq.state.playing && tries > 0 { restart(tries - 1); return }
                self.goToSection(from, seq)
                seq.play()
            }
        }
        restart(60)
    }
}
