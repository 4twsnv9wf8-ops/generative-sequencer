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
    struct Process: Codable {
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

    struct Lane: Codable {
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
        /// What the voice plays: the phrase, or the stage of its process.
        var shown: Phrase? { process.kind == .none ? phrase : (process.stage ?? phrase) }
        private enum CodingKeys: String, CodingKey { case player, kind, character, bars, phrase, history, process }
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
    private func pi(_ id: Int) -> Int? { players.firstIndex { $0.id == id } }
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
        if let b = bridge {                                                  // Suspend: a held drone in the next section's key
            let ch = players.first(where: { $0.technique == .melody })?.channel ?? 1
            let drone: [String: Any] = ["id": "bridge", "name": "Bridge", "engine": "drone", "port": 0, "channel": ch, "register": "A2",
                                        "range": ["E2", "E3"], "velocity": [52, 52], "drone": ["mode": "tonic-fifth", "retriggerBars": 2, "followHarmony": false]]
            return EnsembleScene.json(players, beats: beatsPerBar, tonic: b.tonic, scale: b.scale, lines: lines, relations: relations,
                                      automation: direction.automation, extra: [drone])
        }
        return EnsembleScene.json(players, beats: beatsPerBar, tonic: homeTonic, scale: homeScale, lines: lines, relations: relations, automation: direction.automation)
    }
    /// Who listens to whom (docs/ENSEMBLE.md, "Relationships"): one way only.
    @Published var relations: [Relation] = []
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

    func add(_ t: Technique, _ seq: Sequencer, rebuild: Bool = true, _ configure: (inout Player) -> Void = { _ in }) {
        guard players.count < Self.maxPlayers else { return }
        let used = Set(players.map(\.channel))
        let ch = (1...15).first { !used.contains($0) } ?? 15
        let same = players.filter { $0.technique == t }.count
        var p = Player(id: nextId, technique: t, name: same == 0 ? t.name : "\(t.name) \(same + 1)", channel: ch, writtenChannel: ch)
        nextId += 1
        if same > 0 && t != .canon { p.octave = [0, 1, -1, 2, -2][same % 5] }   // not on top of the one already there
        if t == .tvoice && same == 1 { p.octave = 0; p.tint = 1 }
        configure(&p)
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
                if s[v].muted == audible(p) { seq.setMuted(voice: v, !audible(p)) }
            }
        }
    }

    /// The ensemble written as a scene and handed over: at the next bar line while playing, at once when stopped.
    private func rebuild(_ seq: Sequencer) {
        let json = ensembleJSON()
        guard json != seq.sceneJSON else { applyLive(seq); return }
        rebuilding = true
        defer { rebuilding = false; satieAgain = false }
        if seq.state.playing { _ = seq.replace(json: json) }
        else { _ = seq.load(json: json, keeping: true); restore(seq) }
    }
    /// After a load: every voice is given what it plays again, and what was set live.
    private func restore(_ seq: Sequencer) {
        sync(seq)
        entering.removeAll()
        for i in lanes.indices where lanes[i].player == 0 || player(lanes[i].player)?.technique == .second {
            if let p = lanes[i].shown, lanes[i].voice >= 0 { _ = seq.setPhrase(lanes[i].voice, p, when: 2) }
            propagate(lanes[i].player, seq, when: 2)
        }
        for p in players where p.technique == .ostinato { if let v = voices(p, seq).first { sendOst(p, v, seq, when: 2) } }
        applyLive(seq)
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
            heldOut = Set(players.map(\.id))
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
        let perBar = max(1, seq.state.beatsPerBar) * 4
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
            switch f.technique {
            case .phase:
                if let v = voices(f, seq).first, let ph = plays(id) { _ = seq.setPhrase(v, ph, when: when, inPlace: auditioning) }
                propagate(f.id, seq, when: when)
            case .process:
                guard let l = f.lane, let ph = plays(id) else { continue }
                lanes[l].phrase = ph
                let r = lanes[l].process.range(ph)
                lanes[l].process.level = min(max(lanes[l].process.level, r.lowerBound), r.upperBound)
                showing(l) { stageNow(l, seq, when: when) }
            case .harmony: reharmonize(f.id, seq, when: when)
            case .satie: satieAgain = true            // its motif is the line as written: written again after this
            default: break
            }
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
    struct Saved: Codable {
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
        var tonic: Int?                  // the piece's key, as chosen (nil: A aeolian)
        var scale: String?
        var form: [Section]? = nil       // its sections, in order (Form)
        var formEnd: String? = nil
        var arrangements: [Arrangement]? = nil   // the piece's arrangements, kept on Arrange
        var relations: [Relation]? = nil  // who listens to whom (Arrange)
        var direction: Direction? = nil   // where the direction axes stand, and a movement recorded on Perform
    }
    /// The piece's key as chosen outright: it starts there when opened, and Home returns to it.
    @Published private(set) var homeTonic = 9
    @Published private(set) var homeScale = "aeolian"
    private var chosen: (tonic: Int, scale: String)?    // chosen and not yet arrived (it lands at the bar line)
    /// Beats in a bar (quarter notes): the piece's meter. A change lands at the next bar line, the music from its start.
    @Published private(set) var beatsPerBar = 4
    private var meterChanged = false
    private var meterKey: (tonic: Int, scale: Int)?
    static let meters = 2...9
    func setMeter(_ n: Int, _ seq: Sequencer) {
        let b = min(max(n, Self.meters.lowerBound), Self.meters.upperBound)
        guard b != beatsPerBar else { return }
        beatsPerBar = b
        meterChanged = seq.state.playing
        meterKey = (seq.state.tonic % 12, seq.state.scale)
        rebuild(seq)
    }
    private static let savedKey = "composeEnsemble"
    private weak var seqRef: Sequencer?
    private var savedTempo: Double?
    private var saving: AnyCancellable?

    private func snapshot() -> Saved {
        var ls = lanes
        for i in ls.indices { ls[i].history = Array(ls[i].history.suffix(16)) }
        return Saved(players: players, lanes: ls, nextId: nextId, selected: selected, keyMoves: keyMoves, keyRate: keyRate,
                     keyMotion: keyMotion, tempo: seqRef?.state.bpm ?? savedTempo, keyPedal: keyPedal, piece: piece, beats: beatsPerBar, tonic: homeTonic, scale: homeScale,
                     form: form, formEnd: formEnd.rawValue, arrangements: arrangements, relations: relations, direction: direction)
    }
    func saveNow() {
        if let d = try? JSONEncoder().encode(snapshot()) { UserDefaults.standard.set(d, forKey: Self.savedKey) }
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
            lineLane = 0
            livedBars = [:]
            lineChanging = []
        }
        piece = s.piece
        entering.removeAll()
        players = s.players
        lanes = s.lanes
        relations = (s.relations ?? []).filter { r in s.players.contains { $0.id == r.listener } && s.players.contains { $0.id == r.to } }
        nextId = max(s.nextId, (s.players.map(\.id).max() ?? 0) + 1)
        selected = s.selected
        keyMoves = s.keyMoves
        keyRate = s.keyRate
        keyMotion = s.keyMotion
        keyPedal = s.keyPedal ?? 0
        beatsPerBar = s.beats ?? 4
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
        static func == (a: Piece, b: Piece) -> Bool { a.id == b.id && a.name == b.name && a.date == b.date }
    }
    @Published var pieces: [Piece] = []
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
    var contextAsk = 0                   // the latest "Hear it in context", so an earlier one waiting to restart gives way
    var territoryEntry: Section?
    @Published var territoryUndo: [[Int]] = []
    @Published var territorySent: [Int] = [0, 0]
    @Published var territorySounding: [Int] = [0, 0]
    var loopSection: Int?
    /// Changes land on the beat, in place, while a territory is open; at the bar line otherwise.
    var auditioning: Bool { territoryOpen != nil }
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
    private static let piecesKey = "composePieces"
    private func savePieces() { if let d = try? JSONEncoder().encode(pieces) { UserDefaults.standard.set(d, forKey: Self.piecesKey) } }

    /// The ensemble as it is now, under a name: a piece of that name is replaced, else a new one is added.
    func savePiece(_ name: String, _ seq: Sequencer) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty else { return }
        piece = n
        let s = seq.state
        let p = Piece(name: n, date: Date(), key: "\(Self.noteName(s.tonic)) \(Sequencer.scaleName(s.scale).lowercased())",
                      tempo: Int(s.bpm.rounded()), players: players.count, saved: snapshot())
        if let i = pieces.firstIndex(where: { $0.name == n }) { pieces[i] = p } else { pieces.insert(p, at: 0) }
        savePieces()
    }
    /// A piece opened: its players, phrases, key motion and tempo, played from the next load of the scene.
    func open(_ p: Piece, _ app: AppModel) {
        apply(p.saved)
        piece = p.name
        ready = false
        if app.page == .line || app.page == .arrange { prepare(app) }
        app.page = .line
    }
    /// A new, untitled piece: the melody (a first line made at once) and a T-voice, in A aeolian at 80, 4/4; no
    /// arrangements, no sections. Saved pieces are untouched.
    func newPiece(_ app: AppModel) {
        let fresh = Saved(players: [Player(id: 0, technique: .melody, name: "Melody", channel: 1, writtenChannel: 1, lane: 0),
                                    Player(id: 1, technique: .tvoice, name: "T-voice", channel: 2, writtenChannel: 2)],
                          lanes: [Lane(player: 0, voice: V.phrase, kind: .motif)], nextId: 2, selected: 1, keyMoves: false,
                          keyRate: 8, keyMotion: KeyMotion.Settings(), tempo: 80, keyPedal: 0, piece: nil, beats: 4, tonic: 9,
                          scale: "aeolian")
        apply(fresh)
        piece = nil
        lineLane = 0
        ready = false
        app.page = .line
        prepare(app)
    }
    func renamePiece(_ p: Piece, to name: String) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, let i = pieces.firstIndex(where: { $0.id == p.id }) else { return }
        if piece == pieces[i].name { piece = n }
        pieces[i].name = n
        savePieces()
    }
    func deletePiece(_ p: Piece) {
        pieces.removeAll { $0.id == p.id }
        savePieces()
    }
    static func noteName(_ pc: Int) -> String { ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"][((pc % 12) + 12) % 12] }

    init() {
        if let d = UserDefaults.standard.data(forKey: Self.piecesKey), let k = try? JSONDecoder().decode([Piece].self, from: d) { pieces = k }
        if let d = UserDefaults.standard.data(forKey: "composeLibrary"), let k = try? JSONDecoder().decode([Kept].self, from: d) { library = k }
        if let d = UserDefaults.standard.data(forKey: "composeLived"), let k = try? JSONDecoder().decode([Kept].self, from: d) { lived = k }
        if !ProcessInfo.processInfo.arguments.contains("-freshEnsemble") { load() }
        saving = objectWillChange                                  // sent before the change: received after it
            .receive(on: RunLoop.main)
            .throttle(for: .seconds(2), scheduler: RunLoop.main, latest: true)
            .sink { [weak self] _ in self?.saveNow() }
    }

    /// The Compose ensemble playing, with a phrase in the melody.
    func prepare(_ app: AppModel) {
        guard let seq = app.sequencer else { return }
        seqRef = seq
        if !(app.current?.id.hasSuffix("compose.json") ?? false) {
            guard let p = app.presets.first(where: { $0.id.hasSuffix("compose.json") }) else { return }
            app.open(p, show: false)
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
            if lanes[0].phrase == nil {
                generate(0, seq)
                lanes[0].status = "A first phrase. Play, then shape it."
            }
        }
    }

    // --- making and adopting material -------------------------------------------------------------------
    private func adopt(_ i: Int, _ p: Phrase, _ what: String, _ seq: Sequencer, remember: Bool = true) {
        showing(i) { adoptNow(i, p, what, seq, remember: remember) }
    }
    private func adoptNow(_ i: Int, _ p: Phrase, _ what: String, _ seq: Sequencer, remember: Bool) {
        wear = nil                                                           // what was tried was another line
        if remember, let old = lanes[i].phrase { lanes[i].history.append(old); if lanes[i].history.count > 64 { lanes[i].history.removeFirst() } }
        if lanes[i].phrase != p { livedBars[lanes[i].player] = 0 }
        lanes[i].phrase = p
        var play = p
        if lanes[i].process.kind != .none {                                  // the process goes on with the new material
            let r = lanes[i].process.range(p)
            lanes[i].process.level = min(max(lanes[i].process.level, r.lowerBound), r.upperBound)
            play = lanes[i].process.apply(p)
            lanes[i].process.stage = play
            lanes[i].process.stagedAt = cycles(lanes[i].voice, seq)
        }
        if entering[lanes[i].player] != nil || lanes[i].voice < 0 { lanes[i].status = "\(what) · comes in at a bar line"; return }
        let ok = seq.setPhrase(lanes[i].voice, play, when: 2)
        if ok && seq.state.playing { lineChanging.insert(lanes[i].player) }
        propagate(lanes[i].player, seq, when: 2)
        lanes[i].status = ok ? (seq.state.playing ? "\(what) · at the next bar line" : what) : "Not taken: try again"
    }

    /// The line changed by hand (a note added, removed or moved): adopted at once, landing at the next bar line,
    /// with the line before it kept for Undo. Only the line as written: not while a process plays a stage of it.
    func editLine(_ i: Int, _ what: String, _ seq: Sequencer, _ change: (inout Phrase) -> Bool) {
        guard lanes.indices.contains(i), var p = lanes[i].phrase else { return }
        guard lanes[i].process.kind == .none else { lanes[i].status = "Editing works on the line as written: its process is set on Arrange"; return }
        guard change(&p) else { return }
        p.notes.sort { $0.at < $1.at }
        adopt(i, p, what, seq)
    }

    func generate(_ i: Int, _ seq: Sequencer) {
        let l = lanes[i]
        guard let (made, leant) = leaning({ $0 }, { Phrase.generate(l.kind, l.character, bars: l.bars, beatsPerBar: max(2, seq.state.beatsPerBar)) }) else { return }
        var p = made
        let n = max(1, Sequencer.scaleSteps(seq.state.scale).count)
        if keyOpen || keyMotion.ambiguity >= 50, let last = p.notes.indices.last, ((p.notes[last].degree % n) + n) % n == 0 { p.notes[last].degree += 1 }   // no home to close on
        adopt(i, p, "New \(l.kind.name.lowercased()), \(l.character.name.lowercased())" + (leant ? ", leaning to yours" : ""), seq)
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
        adopt(i, p, "Taken from the keyboard", seq)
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
        _ = seq.setPhrase(lanes[i].voice, s, when: when, inPlace: auditioning)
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
        guard p.followsChords else { return -1 }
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
        let bar = max(1, seq.state.beatsPerBar) * Phrase.tpq
        return o.phrase(steps: min(max(o.period, 1), 32), bar: bar, scaleSize: max(1, Sequencer.scaleSteps(seq.state.scale).count))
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
        guard let h = m.harmonized(scale: scaleAhead ?? seq.state.scale, style: hs.style, texture: hs.texture, slotLen: slot, seed: hs.seed,
                                   veiled: keyMotion.ambiguity >= 50) else { return }
        players[i].reading = h
        let vs = voices(players[i], seq)
        guard vs.count == 3, entering[id] == nil else { return }
        _ = seq.setPhrase(vs[0], h.upper, when: when, inPlace: auditioning)
        _ = seq.setPhrase(vs[1], h.middle, when: when, inPlace: auditioning)
        _ = seq.setPhrase(vs[2], h.bass, when: when, inPlace: auditioning)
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
        let steps = Sequencer.scaleSteps(seq.state.scale)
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
    private static let indexByKey: [String: Int] = {
        var d: [String: Int] = [:]
        for i in 0..<512 { let k = Sequencer.scaleKey(i); if k.isEmpty { if i > 0 { break } else { continue } }; if d[k] == nil { d[k] = i } }
        return d
    }()
    static func scaleIndex(_ key: String) -> Int? { indexByKey[key] }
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
        guard let pc, let k = toPcs.firstIndex(of: pc) else { return }
        let bar = max(1, seq.state.beatsPerBar) * Phrase.tpq
        var ph = Phrase()
        ph.kind = .bass
        ph.bar = bar
        ph.length = 2 * bar
        ph.notes = [Phrase.Note(degree: k - n, at: 0, len: 2 * bar, vel: 72, gate: 980)]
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
    func keyOpen(_ seq: Sequencer, _ scale: String, _ name: String) {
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
                let ph = o.phrase(steps: min(o.period, 128), bar: max(1, s.beatsPerBar) * Phrase.tpq, scaleSize: max(1, Sequencer.scaleSteps(s.scale).count))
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
        if let rec = seq.recordingMIDI() {
            let f = dir.appendingPathComponent("Numerus \(stamp) performance.mid")
            if (try? rec.write(to: f)) != nil { out.append(f) }
            let x = dir.appendingPathComponent("Numerus \(stamp) performance.musicxml")
            if let score = Score.musicXML(recording: rec, tonic: home.tonic, scale: home.scale, beatsPerBar: max(1, s.beatsPerBar)),
               (try? score.write(to: x, atomically: true, encoding: .utf8)) != nil { out.append(x) }
        }
        return out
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
                guard let l = players.last?.lane else { return }
                i = l
            }
            if p.kind == .motif { p.notes = p.notes.map { var n = $0; n.degree -= 7; return n } }
            selected = lanes[i].player
        }
        adopt(i, p, "From the library: \(k.name)", seq)
    }
    func remove(_ k: Kept) { library.removeAll { $0.id == k.id }; save() }
    private func save() { if let d = try? JSONEncoder().encode(library) { UserDefaults.standard.set(d, forKey: "composeLibrary") } }
}

/// The Line and Arrange stages (docs/UNIFIED.md): one page each, from the same ensemble.
struct ComposeView: View {
    enum Stage { case line, arrange }
    var stage: Stage = .line
    @AppStorage("composeSurface") private var surface = "controls"
    @State private var showVocabulary = false
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                inkPage
            }
            .padding(.horizontal, ink ? 48 : 36)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .onAppear { model.prepare(app) }
    }

    // --- the page (docs/UNIFIED.md) ------------------------------------------------------------------------------------
    // One composed page: a score header, the surfaces named in words, the music as the largest thing on the page,
    // then a quiet index of the players and the chosen one's own form. Rules, not boxes; vermilion only for
    // intervention.

    @ViewBuilder private var inkPage: some View {
        StageHeading(page: stage == .line ? .line : .arrange)
        infoLine.padding(.top, 12)
        if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8).accessibilityIdentifier("compose.error") }
        Rectangle().fill(c.rule).frame(height: 1).padding(.top, 12)
        if stage == .line {
            if model.ownLines.count > 1 { whose.padding(.top, 10) }
            surfaceTabs.padding(.top, 6)
            Group {
                if surface == "controls" { LaneView(index: model.lineShown, title: model.laneTitle(model.lineShown), process: false).id(model.lineShown) }
                else if surface == "studies" { StudiesView() }
                else { ScoreSurface() }
            }
            .padding(.top, 14)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 34)
            WearView().padding(.top, 16)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 20)
            library.padding(.top, 16)
        } else {
            if model.lanes.first?.phrase == nil {
                HStack(spacing: 14) {
                    Text("There is no line yet: the players have nothing to play.").font(Typeface.text(16)).foregroundStyle(c.ink)
                    Button { app.page = .line } label: {
                        Text("Make one on Line →").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                }
                .padding(.top, 16)
                .accessibilityIdentifier("arrange.needs")
            }
            ArrangementsRow().padding(.top, 8)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 4)
            PlayerIndex().padding(.top, 16)
            PlayerPanel(id: model.player(model.selected ?? 0) != nil ? (model.selected ?? 0) : 0).padding(.top, 24)
        }
    }

    /// What the piece is now, quietly: its name, length and players; its key, tempo and meter (set on Perform:
    /// tapping them goes there); and whether it is being recorded.
    private var infoLine: some View {
        let s = seq.state
        let bars = model.lanes.first?.phrase?.bars ?? 0
        let n = model.players.count
        return HStack(alignment: .firstTextBaseline, spacing: 22) {
            Text((model.piece ?? "Untitled piece") + "  ·  \(bars) bar\(bars == 1 ? "" : "s")  ·  \(n) player\(n == 1 ? "" : "s")")
                .font(Typeface.text(15)).foregroundStyle(c.quiet)
                .accessibilityIdentifier("compose.piece")
            Button { app.page = .perform } label: {
                Text("\(ComposeModel.noteName(s.tonic)) \(Sequencer.scaleName(s.scale).lowercased())  ·  \(Int(s.bpm.rounded())) bpm  ·  \(model.beatsPerBar)/4")
                    .font(Typeface.text(15)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityLabel("Key, tempo and meter: set on Perform")
            .accessibilityIdentifier("compose.setting")
            if s.recording != .off {
                Text("Recording").font(Typeface.text(15, .semibold)).foregroundStyle(c.accent)
            }
            Spacer()
        }
    }

    /// Whose line is being made: the melody, or a second melody's own.
    private var whose: some View {
        HStack(alignment: .firstTextBaseline, spacing: 14) {
            Text("Whose line").font(Typeface.text(13)).foregroundStyle(c.quiet)
            HStack(spacing: 4) {
                ForEach(model.ownLines, id: \.self) { k in
                    Chip(text: model.laneTitle(k), on: k == model.lineShown, height: 44) { model.lineLane = k }
                        .accessibilityIdentifier("line.whose.\(k)")
                }
            }
            .fixedSize()
            Spacer()
        }
    }

    private var surfaceTabs: some View {
        HStack(alignment: .center, spacing: 22) {
            ForEach([("score", "Score"), ("controls", "Controls"), ("studies", "Studies")], id: \.0) { key, name in
                let on = surface == key || (key == "score" && !["controls", "studies"].contains(surface))
                Button { surface = key } label: {
                    Text(name).font(Typeface.text(16, on ? .semibold : .regular)).foregroundStyle(on ? c.ink : c.quiet)
                        .frame(minHeight: 44)
                        .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).offset(y: -6) }
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(name)
                .accessibilityAddTraits(on ? .isSelected : [])
            }
            Spacer()
        }
    }

    private var library: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) {
                Text("Kept lines").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Spacer()
                Text("New material leans").font(Typeface.text(12)).foregroundStyle(c.quiet)
                HStack(spacing: 4) {
                    ForEach(Array(ComposeModel.vocabularyNames.enumerated()), id: \.offset) { k, n in
                        Chip(text: n, on: model.vocabulary == k) { model.vocabulary = k }
                    }
                }
                .fixedSize()
                Button { showVocabulary = true } label: {
                    Text("What it has learned").font(Typeface.text(13)).foregroundStyle(c.ink).underline()
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("vocabulary.learned")
                .popover(isPresented: $showVocabulary) { VocabularyPanel().environmentObject(model).padding(20).frame(width: 460) }
            }
            if model.library.isEmpty {
                Text("Lines you keep (Keep) wait here, to come back to.").font(Typeface.text(14)).foregroundStyle(c.quiet)
            } else {
                ScrollView(.horizontal) {
                    HStack(spacing: 12) {
                        ForEach(model.library) { k in
                            VStack(alignment: .leading, spacing: 6) {
                                HStack {
                                    Text(k.name).font(Typeface.text(14, .medium)).foregroundStyle(c.ink)
                                    Spacer()
                                    Button { model.remove(k) } label: { Image(systemName: "xmark").font(.system(size: 12)).frame(width: 32, height: 32) }
                                        .buttonStyle(.plain).foregroundStyle(c.quiet).accessibilityLabel("Remove \(k.name)")
                                }
                                Roll(phrase: k.phrase, playhead: nil).frame(height: 44)
                                Text("\(k.phrase.character.name) · \(k.phrase.bars) bar\(k.phrase.bars == 1 ? "" : "s")").font(Typeface.text(12)).foregroundStyle(c.quiet)
                                HStack(spacing: 6) {
                                    Button("Melody") { model.use(k, second: false, seq) }.accessibilityLabel("\(k.name) to the melody")
                                    Button("Second") { model.use(k, second: true, seq) }.accessibilityLabel("\(k.name) to the second melody")
                                }
                                .buttonStyle(OutlineButtonStyle())
                            }
                            .padding(10)
                            .frame(width: 230)
                            .overlay(Rectangle().strokeBorder(ink ? Color.clear : c.rule, lineWidth: 1))
                            .overlay(alignment: .leading) { if ink { Rectangle().fill(c.rule).frame(width: 1) } }
                        }
                    }
                }
                .scrollIndicators(.hidden)
            }
        }
    }
}

/// The ensemble's clock: processes moving by themselves, the key's motion, players coming in, voices found again
/// when the scene changes. It runs under every page (Compose and Performance alike) while the Compose piece plays.
struct ComposeDriver: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @EnvironmentObject var app: AppModel
    private var on: Bool { app.current?.id.hasSuffix("compose.json") ?? false }

    var body: some View {
        Color.clear.frame(width: 0, height: 0)
            .accessibilityHidden(true)
            .onChange(of: seq.state.voices.map(\.cycles)) { _, _ in if on { model.tick(seq) } }
            .onChange(of: seq.state.bar) { _, _ in if on { model.barTick(seq) } }
            .onChange(of: seq.state.playing) { _, p in if on && !p { model.endTransit(seq) } }
            .onChange(of: seq.state.voices.map(\.varPending)) { _, _ in if on { model.tick(seq) } }
            .onChange(of: seq.state.sceneGeneration) { _, _ in if on { model.sync(seq) } }
            .onChange(of: seq.voices.map(\.id)) { _, _ in if on { model.sync(seq) } }
    }
}

/// The ink shell's ensemble: an index, not tiles. Each player by name and channel, a mark for what it is doing
/// (filled: sounding; open: silent; a dash: muted) and a rule under the one chosen; the words say mute and solo too.
private struct PlayerIndex: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var adding = false

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline) {
                Text("Ensemble").font(Typeface.text(16, .semibold)).foregroundStyle(c.ink)
                Spacer()
                legend
            }
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 18, alignment: .leading), count: 4), alignment: .leading, spacing: 6) {
                ForEach(model.players) { p in entry(p) }
            }
            if !model.relations.isEmpty {
                Text(model.players.compactMap { p in model.relationText(p.id).map { "\(p.name) \($0)" } }.joined(separator: "  ·  "))
                    .font(Typeface.text(13)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("relations.summary")
            }
            HStack {
                if model.players.count < ComposeModel.maxPlayers {
                    Button { adding = true } label: {
                        Text("+  Add player").font(Typeface.text(15)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Add a player")
                    .popover(isPresented: $adding) { AddPanel(close: { adding = false }).environmentObject(seq).environmentObject(model).padding(20).frame(width: 520) }
                }
                Spacer()
                if let id = model.selected, id != 0, let p = model.player(id) {
                    Text("\(p.name): its settings below").font(Typeface.text(13)).foregroundStyle(c.quiet)
                } else {
                    Text("Choose a player to set how it plays").font(Typeface.text(13)).foregroundStyle(c.quiet)
                }
            }
        }
    }

    private var legend: some View {
        HStack(spacing: 14) {
            HStack(spacing: 5) { mark(.sounding); Text("sounding") }
            HStack(spacing: 5) { mark(.silent); Text("silent") }
            HStack(spacing: 5) { mark(.muted); Text("muted") }
        }
        .font(Typeface.text(12)).foregroundStyle(c.quiet)
        .accessibilityHidden(true)
    }

    enum Activity { case sounding, silent, muted }

    @ViewBuilder private func mark(_ a: Activity) -> some View {
        switch a {
        case .sounding: Circle().fill(c.ink).frame(width: 9, height: 9)
        case .silent: Circle().strokeBorder(c.ink, lineWidth: 1.2).frame(width: 9, height: 9)
        case .muted: Rectangle().fill(c.quiet).frame(width: 10, height: 1.5).frame(width: 10, height: 9)
        }
    }

    private func entry(_ p: Player) -> some View {
        let on = model.selected == p.id || (p.id == 0 && model.selected == nil)
        let sounding = model.voices(p, seq).contains { seq.state.voices.indices.contains($0) && !seq.state.voices[$0].notes.isEmpty }
        let a: Activity = !model.audible(p) ? .muted : sounding ? .sounding : .silent
        let waiting = model.isEntering(p.id)
        let detail = waiting ? "coming in" : String(format: "ch %02d", p.channel) + (model.solo == p.id ? " · solo" : p.muted ? " · muted" : "")
        return Button { model.selected = p.id == 0 ? nil : (model.selected == p.id ? nil : p.id) } label: {
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 9) {
                    mark(a)
                    Text(p.name).font(Typeface.text(16, on ? .semibold : .regular)).foregroundStyle(a == .muted ? c.quiet : c.ink).lineLimit(1)
                }
                HStack(spacing: 8) {
                    Text(detail).font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1)
                    if !waiting, let m = model.motion(p, seq) { MotionMark(motion: m, size: 11) }
                }
                .padding(.leading, 18)
            }
            .padding(.vertical, 6)
            .frame(maxWidth: .infinity, minHeight: 56, alignment: .leading)
            .overlay(alignment: .bottomLeading) { Rectangle().fill(on ? c.ink : Color.clear).frame(width: 78, height: 2).padding(.leading, 18) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(p.name)
        .accessibilityValue(a == .muted ? "muted" : a == .sounding ? "sounding" : "silent")
        .accessibilityIdentifier("player.\(p.name)")
        .accessibilityAddTraits(on ? .isSelected : [])
    }
}

/// "+": a player to add, or a line-up to begin from.
private struct AddPanel: View {
    let close: () -> Void
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Add a player").font(Typeface.title(22)).foregroundStyle(c.ink)
            ForEach(Technique.addable, id: \.self) { t in
                row(t.name, t.about) { model.add(t, seq); close() }
            }
            Text("Or begin from a line-up (the melody stays)").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.top, 6)
            ForEach(LineUp.all) { u in
                row(u.id, u.about) { model.lineUp(u, seq); close() }
            }
        }
    }

    private func row(_ name: String, _ about: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text(name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(width: 120, alignment: .leading)
                Text(about).font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                Spacer(minLength: 0)
            }
            .padding(.vertical, 4)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("add.\(name)")
    }
}

/// One player, open: what it follows, its channel and octave, mute and solo, and its technique's own controls.
private struct PlayerPanel: View {
    @AppStorage("composeSurface") private var surface = "controls"
    @Environment(\.inkShell) private var ink
    @State private var focused = false
    let id: Int
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let delays = [1, 2, 3, 4, 6, 8]
    private static let intervals = [-2, -1, 0, 1, 2]

    var body: some View {
        if let p = model.player(id) {
            VStack(alignment: .leading, spacing: 16) {
                HStack(alignment: .firstTextBaseline, spacing: 14) {
                    Text(p.name).font(Typeface.title(26)).foregroundStyle(c.ink)
                    Text(p.technique.about).font(Typeface.text(14)).foregroundStyle(c.quiet).lineLimit(2)
                    Spacer()
                    if id != 0 {
                        Button { model.remove(id, seq) } label: {
                            Label("Remove", systemImage: "xmark").font(Typeface.text(ink ? 15 : 13)).foregroundStyle(c.quiet)
                                .padding(.horizontal, 10).frame(minHeight: ink ? 44 : 36)
                                .modifier(Boxed())
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel("Remove \(p.name)")
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    let srcs = model.sources(for: p)
                    if p.technique != .second && p.technique != .ostinato && p.technique != .coincide && !srcs.isEmpty {
                        group("Follows") {
                            ForEach(srcs) { s in Chip(text: s.name, on: p.source == s.id) { model.set(id, seq) { $0.source = s.id } } }
                        }
                    }
                    group("Channel") {
                        stepper("\(p.channel)", "channel", p.channel > 1, p.channel < 16) { d in model.live(id, seq) { $0.channel += d } }
                    }
                    group("Octave") {
                        stepper(p.octave == 0 ? "0" : String(format: "%+d", p.octave), "octave", p.octave > -3, p.octave < 3) { d in model.live(id, seq) { $0.octave += d } }
                    }
                }
                technique(p)
                if model.players.count > 1 { ListensTo(id: id) }
            }
        }
    }

    @ViewBuilder private func technique(_ p: Player) -> some View {
        switch p.technique {
        case .tvoice:
            group("Its tones") {
                ForEach(0..<3, id: \.self) { k in
                    Chip(text: ["Below", "Above", "Alternating"][k], on: p.tint == k) { model.set(id, seq) { $0.tint = k } }
                }
            }
        case .counter:
            HStack(alignment: .top, spacing: 24) {
                group("Position") {
                    Chip(text: "Below", on: !p.counterAbove) { model.set(id, seq) { $0.counterAbove = false } }
                    Chip(text: "Above", on: p.counterAbove) { model.set(id, seq) { $0.counterAbove = true } }
                }
                group("Rules") {
                    ForEach(Player.strictnesses.indices, id: \.self) { k in
                        Chip(text: Player.strictnesses[k], on: p.strictness == k) { model.set(id, seq) { $0.strictness = k } }
                    }
                }
                group("Against") {
                    Chip(text: "Its source", on: !p.againstAll) { model.set(id, seq) { $0.counterAll = false } }
                    Chip(text: "Everyone", on: p.againstAll) { model.set(id, seq) { $0.counterAll = true } }
                }
            }
        case .canon:
            HStack(alignment: .top, spacing: 24) {
                group("Later by") {
                    ForEach(Self.delays, id: \.self) { b in
                        Chip(text: b % 4 == 0 ? "\(b / 4) bar\(b == 4 ? "" : "s")" : "\(b) beat\(b == 1 ? "" : "s")", on: p.canonBeats == b) { model.set(id, seq) { $0.canonBeats = b } }
                    }
                }
                group("Octave from its source") {
                    ForEach(Self.intervals, id: \.self) { o in
                        Chip(text: o == 0 ? "Same" : "\(abs(o)) \(o < 0 ? "below" : "above")", on: p.canonOctave == o) { model.set(id, seq) { $0.canonOctave = o } }
                    }
                }
            }
        case .phase:
            if let v = model.voices(p, seq).first {
                VStack(alignment: .leading, spacing: 14) {
                    PhaseRing(voice: v, phrase: model.plays(p.source))
                    if ink {
                        Button { focused = true } label: {
                            Text("Open the phase space  →").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("phase.open")
                        .fullScreenCover(isPresented: $focused) {
                            PhaseSpace(voice: v, phrase: model.plays(p.source), source: model.player(p.source)?.name ?? "Melody") { focused = false }
                                .environmentObject(seq).environmentObject(model)
                                .environment(\.palette, Palette.inkDark).environment(\.inkShell, true)
                        }
                    }
                    PhasePanel(voice: v)                                     // directed on Performance
                }
            }
        case .harmony:
            HarmonyPanel(id: id)
        case .process:
            if let l = p.lane {
                VStack(alignment: .leading, spacing: 18) {
                    GrowthField(index: l)
                    LaneView(index: l, title: "What it plays", copy: true)
                }
            }
        case .second:
            if let l = p.lane {
                VStack(alignment: .leading, spacing: 14) {
                    HStack(spacing: 12) {
                        Text("Its own line is made on Line. Here, how it unfolds as it plays.").font(Typeface.text(14)).foregroundStyle(c.quiet)
                        Button { model.lineLane = l; app.page = .line } label: {
                            Text("Its line →").font(Typeface.text(14, .medium)).foregroundStyle(c.ink).frame(minHeight: 40).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain).accessibilityIdentifier("arrange.toLine.\(id)")
                    }
                    ProcessRow(index: l)
                    if model.lanes.indices.contains(l), model.lanes[l].process.kind != .none { GrowthField(index: l) }
                }
            }
        case .ostinato:
            OstinatoPanel(id: id)
        case .satie:
            VStack(alignment: .leading, spacing: 10) {
                HStack(alignment: .top, spacing: 24) {
                    group("Manner") {
                        ForEach(Player.manners.indices, id: \.self) { k in
                            Chip(text: Player.manners[k], on: p.manner == k) { model.set(id, seq) { $0.satieManner = k; $0.satieDevelops = nil } }
                        }
                    }
                    group("Develops") {
                        ForEach(Player.developings.indices, id: \.self) { k in
                            Chip(text: Player.developings[k], on: p.develops == k) { model.set(id, seq) { $0.satieDevelops = k } }
                        }
                    }
                }
                Text(model.written(p.source) == nil ? "Its source has no line yet: it states a motif of its own."
                     : ["Its source’s line, half as fast, with long silences after it; a few ornaments.",
                        "Its source’s line in pairs, the second of each pair varied; short silences, modal ornaments.",
                        "Its source’s line restated, scored each time anew: in octaves, full chords, thin, full."][min(2, max(0, p.manner))])
                    .font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("satie.about")
            }
        case .markov:
            VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .top, spacing: 24) {
                group("Learns from") {
                    Chip(text: "Its source", on: !p.fromKeys) { model.set(id, seq) { $0.mkKeys = false } }
                    Chip(text: "The keyboard", on: p.fromKeys) { model.set(id, seq) { $0.mkKeys = true } }
                }
                group("Looks back") {
                    Chip(text: "One note", on: p.order == 1) { model.set(id, seq) { $0.mkOrder = 1 } }
                    Chip(text: "Two notes", on: p.order == 2) { model.set(id, seq) { $0.mkOrder = 2 } }
                }
                group("Its line") {
                    ForEach(Player.changes.indices, id: \.self) { k in
                        Chip(text: Player.changes[k], on: p.change == k) { model.set(id, seq) { $0.mkChange = k } }
                    }
                }
                group("Strays") {
                    ForEach(Player.novelties.indices, id: \.self) { k in
                        Chip(text: Player.novelties[k], on: p.novelty == k) { model.set(id, seq) { $0.mkNovelty = k } }
                    }
                }
            }
            Text(heardText(p))
                .font(Typeface.text(14)).foregroundStyle(c.quiet)
                .accessibilityIdentifier("markov.heard")
            }
        case .coincide:
            CoincidencePanel(id: id)
        case .melody:
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 12) {
                    Text("Its line is made on Line. Here, how it unfolds as it plays.").font(Typeface.text(14)).foregroundStyle(c.quiet)
                    Button { model.lineLane = 0; app.page = .line } label: {
                        Text("Line →").font(Typeface.text(14, .medium)).foregroundStyle(c.ink).frame(minHeight: 40)
                    }
                    .buttonStyle(.plain).accessibilityIdentifier("arrange.toLine")
                }
                ProcessRow(index: 0)
                if model.lanes.indices.contains(0), model.lanes[0].process.kind != .none { GrowthField(index: 0) }
            }
        }
    }

    /// What a Markov player has learned by listening: kept when its settings change, the piece is written again,
    /// or it stops and plays again; only new material to learn from starts it over.
    private func heardText(_ p: Player) -> String {
        let s = seq.state.voices
        let n = model.voices(p, seq).first.flatMap { s.indices.contains($0) ? s[$0].markovHeard : nil } ?? 0
        let from = p.fromKeys ? "the keyboard" : "its source"
        return n == 0 ? "Has heard nothing yet from \(from)."
                      : "Has heard \(n) note\(n == 1 ? "" : "s") from \(from). Kept when you change how it plays."
    }

    private func group<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 6) { content() }.fixedSize()
        }
    }
    private func stepper(_ value: String, _ what: String, _ down: Bool, _ up: Bool, _ f: @escaping (Int) -> Void) -> some View {
        HStack(spacing: 4) {
            Button { f(-1) } label: { Image(systemName: "minus").frame(width: 40, height: 40) }
                .accessibilityLabel("Lower \(what)").disabled(!down)
            Text(value).font(Typeface.number(20)).foregroundStyle(c.ink).frame(minWidth: 36)
                .accessibilityIdentifier("player.\(what)")
            Button { f(1) } label: { Image(systemName: "plus").frame(width: 40, height: 40) }
                .accessibilityLabel("Higher \(what)").disabled(!up)
        }
        .buttonStyle(.plain).foregroundStyle(c.quiet)
    }
}

/// One voice's material: what it is made of, the phrase as it plays, and what can be asked of it.
private struct LaneView: View {
    let index: Int
    let title: String
    var copy = false
    var process = true
    @AppStorage("composeNotation") private var notation = "staff"
    @State private var cache = StaffCache()
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let lane = model.lanes[index]
        let s = seq.state
        let pending = s.voices.indices.contains(lane.voice) && s.voices[lane.voice].varPending
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text(title).font(copy ? Typeface.text(14, .medium) : Typeface.title(index == 0 ? 26 : 20)).foregroundStyle(copy ? c.quiet : c.ink)
                if let p = lane.phrase {
                    Text("\(p.kind.name) · \(p.character.name.lowercased()) · \(p.bars) bar\(p.bars == 1 ? "" : "s") · \(p.notes.count) notes")
                        .font(Typeface.text(14)).foregroundStyle(c.quiet)
                }
                Spacer()
                Text(lane.status).font(Typeface.text(14)).foregroundStyle(pending ? c.accent : c.quiet)
                    .accessibilityIdentifier("lane\(index).status")
                HStack(spacing: 4) {
                    Chip(text: "Staff", on: notation != "roll") { notation = "staff" }
                    Chip(text: "Roll", on: notation == "roll") { notation = "roll" }
                }
                .fixedSize()
                .padding(.leading, 10)
            }
            if !copy { HStack(spacing: 18) {
                group("Material") {
                    ForEach(Phrase.Kind.allCases, id: \.self) { k in
                        Chip(text: k.name, on: lane.kind == k) { model.lanes[index].kind = k }
                    }
                }
                group("Character") {
                    ForEach(Phrase.Character.allCases, id: \.self) { ch in
                        Chip(text: ch.name, on: lane.character == ch) { model.lanes[index].character = ch }
                    }
                }
                group("Length") {
                    ForEach([1, 2, 4], id: \.self) { b in
                        Chip(text: "\(b) bar\(b == 1 ? "" : "s")", on: lane.bars == b) { model.lanes[index].bars = b }
                    }
                }

            } }
            TimelineView(.animation(paused: !seq.state.playing)) { _ in              // the playhead drawn every frame
                let ph = playhead(lane, at: ProcessInfo.processInfo.systemUptime)
                if notation == "roll" { Roll(phrase: lane.shown, playhead: ph, waiting: pending) }
                else { StaffView(staff: cache.staff(lane.shown, seq.state, lane.voice), playhead: ph, changed: lane.changed) }
            }
                .frame(height: 150)
                .overlay(alignment: .bottom) { Rectangle().fill(pending ? c.accent : c.rule).frame(height: 1) }   // a rule, vermilion while a change waits
            if !copy { HStack(spacing: 8) {
                act("Generate", "sparkles") { model.generate(index, seq) }
                act("More like this", "arrow.triangle.2.circlepath") { model.more(index, seq) }
                act("Take from keyboard", "pianokeys") { Task { await model.take(index, seq) } }
                Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                act("Develop", "arrow.up.right") { model.develop(index, seq) }
                act("Simplify", "minus") { model.simplify(index, seq) }
                act("Answer", "arrowshape.turn.up.left") { model.answer(index, seq) }
                act("Augment", "arrow.left.and.right") { model.augment(index, seq) }
                act("Diminish", "arrow.right.and.line.vertical.and.arrow.left") { model.diminish(index, seq) }
                act("Hold", "pause") { model.hold(index, seq) }
                act("Undo", "arrow.uturn.backward") { model.undo(index, seq) }
                act("Keep", "tray.and.arrow.down") { model.keep(index) }
            } }
            if process { ProcessRow(index: index) }
        }
    }

    /// Where the lane's voice is in its pattern (0 … 1), at a moment: from where the pattern last began in the
    /// room and the time since, so it glides between the engine's reads rather than stepping with them.
    private func playhead(_ lane: ComposeModel.Lane, at uptime: TimeInterval) -> Double? { lanePlayhead(seq, lane, at: uptime) }
}

/// Where a lane's voice is in its pattern (0 … 1).
@MainActor private func lanePlayhead(_ seq: Sequencer, _ lane: ComposeModel.Lane, at uptime: TimeInterval) -> Double? {
    do {
        let s = seq.state
        guard s.playing, s.voices.indices.contains(lane.voice) else { return nil }
        let v = s.voices[lane.voice]
        guard v.cycleLen > 0, !v.varPending || lane.process.kind == .none else { return nil }
        if v.cycleStart >= 0, v.cycleBeats > 0 {
            let x = (s.position(at: uptime) - v.cycleStart).truncatingRemainder(dividingBy: v.cycleBeats)
            return (x < 0 ? x + v.cycleBeats : x) / v.cycleBeats
        }
        let frac = (seq.state.positionBeats * 4).truncatingRemainder(dividingBy: 1)   // through the sixteenth
        let at = (Double(v.cyclePos) - 1 + frac + Double(v.cycleLen)).truncatingRemainder(dividingBy: Double(v.cycleLen))
        return at / Double(v.cycleLen)
    }
}

private extension LaneView {

    private func group<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 6) { content() }
        }
    }

    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 16))
                Text(name).font(Typeface.text(12)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .foregroundStyle(c.ink)
            .frame(maxWidth: .infinity, minHeight: 56)
            .modifier(Boxed())
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("lane\(index).\(name)")
    }
}

private struct Chip: View {
    let text: String
    let on: Bool
    var height: CGFloat = 40
    let action: () -> Void
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    var body: some View {
        if ink {
            Button(action: action) {
                Text(text).font(Typeface.text(15, on ? .semibold : .regular))
                    .foregroundStyle(on ? c.ink : c.quiet)
                    .padding(.horizontal, 9).frame(minHeight: max(44, height))
                    .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).padding(.horizontal, 9).offset(y: -6) }
                    .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityAddTraits(on ? .isSelected : [])
        } else {
        Button(action: action) {
            Text(text).font(Typeface.text(14, on ? .medium : .regular))
                .foregroundStyle(on ? c.ground : c.ink)
                .padding(.horizontal, 12).frame(minHeight: height)
                .background(on ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(on ? .isSelected : [])
        }
    }
}

/// The phrase drawn as it plays: time across (bar lines and beats), scale degrees up.
private struct Roll: View {
    let phrase: Phrase?
    let playhead: Double?
    var waiting = false
    var echoes: [Phrase.Note] = []                                       // drawn faintly, as outlines
    @Environment(\.palette) private var c

    var body: some View {
        Canvas { g, size in
            guard let p = phrase, p.length > 0 else { return }
            let w = size.width / CGFloat(p.length)                          // per tick
            for k in stride(from: 0, through: p.length, by: Phrase.tpq) {     // beats, and bar lines stronger
                let x = CGFloat(k) * w
                let barLine = p.bar > 0 && k % p.bar == 0
                g.fill(Path(CGRect(x: x, y: 0, width: barLine ? 1 : 0.5, height: size.height)), with: .color(barLine ? c.rule : c.faint))
            }
            guard !p.notes.isEmpty else { return }
            let lo = (p.notes.map(\.degree).min() ?? 0) - 1, hi = (p.notes.map(\.degree).max() ?? 0) + 1
            let rows = CGFloat(max(4, hi - lo + 1))
            let h = size.height / rows
            for n in echoes {
                let r = CGRect(x: CGFloat(n.at) * w + 1, y: size.height - CGFloat(n.degree - lo + 1) * h, width: max(2, CGFloat(n.len) * w - 2), height: max(3, h * 0.8))
                g.stroke(Path(r.insetBy(dx: 0.5, dy: 0.5)), with: .color(c.ink.opacity(0.12 + 0.4 * Double(n.vel) / 127)), lineWidth: 1)
            }
            for n in p.notes {
                let r = CGRect(x: CGFloat(n.at) * w + 1, y: size.height - CGFloat(n.degree - lo + 1) * h, width: max(2, CGFloat(n.len) * w - 2), height: max(3, h * 0.8))
                g.fill(Path(r), with: .color(c.ink.opacity(0.35 + 0.65 * Double(n.vel) / 127)))
            }
            if let ph = playhead {
                g.fill(Path(CGRect(x: CGFloat(ph) * size.width, y: 0, width: 2, height: size.height)), with: .color(c.accent))
            }
        }
        .background(waiting ? c.surface.opacity(0.6) : Color.clear)          // ground, not a box; tinted only while a change waits
        .accessibilityElement()
        .accessibilityLabel(phrase.map { "\($0.notes.count) notes" } ?? "empty")
    }
}

/// Phasing directed by hand: the copy drifts ahead or behind the phrase, by gliding (continuous, Reich’s
/// Piano Phase) or by whole steps (discrete), on its own or one step at a time, and returns to unison.
struct PhasePanel: View {
    let voice: Int
    var settingsOnly = false
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    private static let drifts: [Double] = [0.5, 1, 2, 4, 8, 16]      // bars
    private static let holds: [Double] = [0, 0.5, 1, 2, 4, 8]        // bars

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let bpb = Double(max(1, seq.state.beatsPerBar))
        let discrete = v.phaseMode == 2
        VStack(alignment: .leading, spacing: 14) {
            if !settingsOnly {
            HStack(alignment: .firstTextBaseline, spacing: 16) {
                Text(Self.offset(v.phaseOffset)).font(ink ? Typeface.title(28) : Typeface.number(28)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("phase.offset")
                Text(Self.state(v)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("phase.state")
            }
            }
            HStack(alignment: .top, spacing: 28) {
                group("Drift") {
                    Chip(text: "Gliding", on: !discrete) { seq.phase(voice, .mode, 0) }
                    Chip(text: "By steps", on: discrete) { seq.phase(voice, .mode, 1) }
                }
                group(discrete ? "Each step takes" : "Each step drifts over") {
                    stepper(v.phaseTransition / bpb, Self.drifts, "drift") { seq.phase(voice, .transition, Int($0 * bpb * 96)) }
                }
                group("Then stays in place for") {
                    stepper(v.phaseHold / bpb, Self.holds, "hold") { seq.phase(voice, .holdTime, Int($0 * bpb * 96)) }
                }
            }
        }
    }

    static func offset(_ o: Double) -> String {
        if abs(o) < 0.02 { return "In unison" }
        let q = (abs(o) * 4).rounded() / 4
        let whole = Int(q), frac = q - Double(whole)
        let f = frac == 0.25 ? "¼" : frac == 0.5 ? "½" : frac == 0.75 ? "¾" : ""
        let n = whole == 0 ? f : "\(whole)\(f)"
        return "\(n) step\(q <= 1 ? "" : "s") \(o > 0 ? "ahead" : "behind")"
    }
    static func state(_ v: EngineState.VoiceState) -> String {
        switch v.phaseState {
        case 1: return "moving one step"
        case 2: return v.phaseDirection < 0 ? "drifting behind by itself" : "drifting ahead by itself"
        case 3: return abs(v.phaseGoal) > 0.01 ? "gliding to " + offset(v.phaseGoal).lowercased() : "returning to unison"
        default: return "still"
        }
    }
    static func bars(_ b: Double) -> String {
        b == 0 ? "no time" : b == 0.5 ? "½ bar" : b == 1 ? "1 bar" : "\(Int(b)) bars"
    }

    private func stepper(_ now: Double, _ choices: [Double], _ id: String, _ set: @escaping (Double) -> Void) -> some View {
        let i = choices.indices.min { abs(choices[$0] - now) < abs(choices[$1] - now) } ?? 0
        return HStack(spacing: 4) {
            Button { if i > 0 { set(choices[i - 1]) } } label: { Image(systemName: "minus").frame(width: 40, height: 40) }
                .accessibilityLabel("Shorter \(id)").disabled(i == 0)
            Text(Self.bars(choices[i])).font(Typeface.text(16)).foregroundStyle(c.ink).frame(minWidth: 64)
                .accessibilityIdentifier("phase.\(id)")
            Button { if i < choices.count - 1 { set(choices[i + 1]) } } label: { Image(systemName: "plus").frame(width: 40, height: 40) }
                .accessibilityLabel("Longer \(id)").disabled(i == choices.count - 1)
        }
        .buttonStyle(.plain).foregroundStyle(c.quiet)
    }

    private func group<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 6) { content() }
        }
    }
}

/// Phase, as an interior space: an inverted field with the ring at full size, the offset and where it is going,
/// the essential directions, and the drift settings a tap away. Done returns to the page.
private struct PhaseSpace: View {
    let voice: Int
    let phrase: Phrase?
    let source: String
    let close: () -> Void
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var settings = false

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let moving = v.phaseState == 1 || v.phaseState == 3
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .firstTextBaseline) {
                VStack(alignment: .leading, spacing: 8) {
                    Text("Phase").font(Typeface.title(64)).tracking(Typeface.tight(64)).foregroundStyle(c.ink)
                    Text("SOURCE / \(source.uppercased())").font(Typeface.text(11)).tracking(2.6).foregroundStyle(c.quiet)
                }
                Spacer()
                Button(action: close) {
                    Text("Done").font(Typeface.text(18, .medium)).foregroundStyle(c.ink).frame(minWidth: 64, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("phase.done")
            }
            Spacer(minLength: 20)
            // one prominent value beside the ring, what it means beneath, the motion in vermilion only while it moves
            let (value, meaning) = Self.split(PhasePanel.offset(v.phaseOffset))
            HStack(alignment: .center, spacing: 56) {
                PhaseRing(voice: voice, phrase: phrase, size: 540, readout: false)
                VStack(alignment: .leading, spacing: 10) {
                    Text(value).font(Typeface.title(120)).tracking(Typeface.tight(120)).foregroundStyle(c.ink)
                    Text(meaning).font(Typeface.text(26)).foregroundStyle(c.ink)
                    Text(PhasePanel.state(v).prefix(1).uppercased() + PhasePanel.state(v).dropFirst()).font(Typeface.text(17))
                        .foregroundStyle(moving ? c.accent : c.quiet)
                        .accessibilityIdentifier("space.state")
                }
                .accessibilityElement(children: .combine)
                .accessibilityLabel(PhasePanel.offset(v.phaseOffset))
                .accessibilityIdentifier("space.offset")
                Spacer(minLength: 0)
            }
            Spacer(minLength: 20)
            Rectangle().fill(c.rule).frame(height: 1)
            HStack(spacing: 0) {
                if v.phaseState == 2 { act("Hold") { seq.phase(voice, .hold) } } else { act("Drift") { seq.phase(voice, .go) } }
                Spacer()
                act("Step behind") { seq.phase(voice, .back) }
                Spacer()
                act("Step ahead") { seq.phase(voice, .forward) }
                Spacer()
                act("Return") { seq.phase(voice, .returnToUnison) }
                Spacer()
                act("Reverse") { seq.phase(voice, .reverse) }
            }
            .padding(.top, 6)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 6)
            HStack {
                Spacer()
                Button { withAnimation(.easeOut(duration: 0.2)) { settings.toggle() } } label: {
                    Text(settings ? "Hide drift settings" : "Drift settings").font(Typeface.text(15)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("space.settings")
            }
            if settings { PhasePanel(voice: voice, settingsOnly: true).padding(.top, 6) }
        }
        .padding(.horizontal, 56).padding(.vertical, 44)
        .background(c.ground.ignoresSafeArea())
        .preferredColorScheme(.dark)
        .accessibilityAction(.escape, close)
    }

    /// "1¾ steps ahead" → ("1¾", "steps ahead"); "In unison" → ("0", "in unison").
    static func split(_ s: String) -> (String, String) {
        guard let f = s.first, f.isNumber || "¼½¾".contains(f), let sp = s.firstIndex(of: " ") else { return ("0", s.lowercased()) }
        return (String(s[..<sp]), String(s[s.index(after: sp)...]))
    }

    private func act(_ name: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(17, .medium)).foregroundStyle(c.ink).padding(.horizontal, 4).frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("space.\(name)")
    }
}

/// A process on the lane's phrase: which one, where it is, and how it is directed.
private struct ProcessRow: View {
    let index: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let repeats = [1, 2, 3, 4, 6, 8]

    var body: some View {
        let lane = model.lanes[index]
        let pr = lane.process
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("Process").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                ForEach(ComposeModel.ProcessKind.allCases, id: \.self) { k in
                    Chip(text: k.name, on: pr.kind == k) { model.setProcess(index, k, seq) }
                        .accessibilityIdentifier("lane\(index).process.\(k.name)")
                }
                Spacer()
                if pr.kind != .none, let p = lane.phrase {
                    Text(pr.describe(p) + (pr.auto ? (pr.direction > 0 ? " · growing" : " · shrinking") : " · staying"))
                        .font(Typeface.text(14)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("lane\(index).process.state")
                }
            }
            if pr.kind == .none {
                Text(ComposeModel.ProcessKind.cells.about + " " + ComposeModel.ProcessKind.build.about)
                    .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            } else {
                HStack(spacing: 8) {
                    if pr.kind == .build {
                        act("Another order", "shuffle") { model.processOrder(index, seq) }
                        Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                    }
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Each stage plays").font(Typeface.text(12)).foregroundStyle(c.quiet)
                        HStack(spacing: 4) {
                            let i = Self.repeats.firstIndex(of: pr.repeats) ?? 1
                            Button { if i > 0 { model.lanes[index].process.repeats = Self.repeats[i - 1] } } label: { Image(systemName: "minus").frame(width: 36, height: 36) }
                                .accessibilityLabel("Fewer repeats").disabled(i == 0)
                            Text("\(pr.repeats)×").font(Typeface.number(20)).foregroundStyle(c.ink).frame(minWidth: 36)
                                .accessibilityIdentifier("lane\(index).process.repeats")
                            Button { if i < Self.repeats.count - 1 { model.lanes[index].process.repeats = Self.repeats[i + 1] } } label: { Image(systemName: "plus").frame(width: 36, height: 36) }
                                .accessibilityLabel("More repeats").disabled(i == Self.repeats.count - 1)
                        }
                        .buttonStyle(.plain).foregroundStyle(c.quiet)
                    }
                    VStack(alignment: .leading, spacing: 2) {
                        Text("At the end").font(Typeface.text(12)).foregroundStyle(c.quiet)
                        HStack(spacing: 4) {
                            Chip(text: "Turn back", on: pr.turnBack) { model.lanes[index].process.turnBack = true }
                            Chip(text: "Stop", on: !pr.turnBack) { model.lanes[index].process.turnBack = false }
                        }
                        .fixedSize()
                    }
                }
            }
        }
    }

    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 14))
                Text(name).font(Typeface.text(12)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .foregroundStyle(c.ink)
            .frame(minWidth: 72, maxWidth: .infinity, minHeight: 48)
            .modifier(Boxed())
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("lane\(index).process.\(name)")
    }
}

/// The last staff written for a lane, kept while the phrase, key and register stay the same.
@MainActor
private final class StaffCache {
    private var key: (Phrase, Int, Int, Int)?
    private var value: Staff?
    func staff(_ p: Phrase?, _ s: EngineState, _ v: Int) -> Staff? {
        guard let p else { return nil }
        let reg = s.voices.indices.contains(v) ? s.voices[v].registerBase : 60
        if let k = key, k.0 == p, k.1 == s.tonic, k.2 == s.scale, k.3 == reg { return value }
        key = (p, s.tonic, s.scale, reg)
        value = Staff(p, tonic: s.tonic, scale: s.scale, registerBase: reg)
        return value
    }
}

/// The system share sheet: save to Files, AirDrop, or open in a notation app.
struct ShareSheet: UIViewControllerRepresentable {
    let items: [URL]
    func makeUIViewController(context: Context) -> UIActivityViewController { UIActivityViewController(activityItems: items, applicationActivities: nil) }
    func updateUIViewController(_ vc: UIActivityViewController, context: Context) {}
}

/// The key, directed: brighter or darker, by fifths, to the relative, home; left to move by itself; or open.
struct KeyMenu: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    @State private var shown = false

    var body: some View {
        let s = seq.state
        Button { shown = true } label: {
            VStack(alignment: .leading, spacing: 2) {
                Text(ink ? "KEY" : "key").font(Typeface.text(ink ? 10 : 12)).tracking(ink ? 2.2 : 0).foregroundStyle(c.quiet)
                HStack(spacing: 6) {
                    let k = model.keyShown(s)
                    Text("\(ComposeModel.noteName(k.tonic)) \(Sequencer.scaleName(k.scale))").font(Typeface.text(20)).foregroundStyle(c.ink)
                    Image(systemName: "chevron.down").font(.system(size: 12)).foregroundStyle(c.quiet)
                }
                Text(model.keyNote).font(Typeface.text(12)).foregroundStyle(model.keyMoves ? c.accent : c.quiet).lineLimit(1)
                    .accessibilityIdentifier("key.note")
            }
            .frame(minWidth: 170, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("key")
        .popover(isPresented: $shown) { KeyPanel().environmentObject(seq).environmentObject(model).padding(20).frame(width: 560) }
    }
}

struct KeyPanel: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let open = [("major-pentatonic", "Pentatonic"), ("whole-tone", "Whole tone"), ("half-whole-dim", "Octatonic")]
    private static let modes = [("ionian", "Major"), ("dorian", "Dorian"), ("phrygian", "Phrygian"), ("lydian", "Lydian"),
                                ("mixolydian", "Mixolydian"), ("aeolian", "Minor"), ("locrian", "Locrian")]
    private static let modes2 = [("harmonic-minor", "Harmonic minor"), ("melodic-minor", "Melodic minor"),
                                 ("major-pentatonic", "Major pentatonic"), ("minor-pentatonic", "Minor pentatonic")]

    var body: some View {
        let s = seq.state
        VStack(alignment: .leading, spacing: 14) {
            Text("\(ComposeModel.noteName(model.keyShown(s).tonic)) \(Sequencer.scaleName(model.keyShown(s).scale))").font(Typeface.title(24)).foregroundStyle(c.ink)
            Text("Changes land at the next bar line. The phrases keep their degrees, so they follow.")
                .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            let shown = model.keyShown(s)
            section("Choose the key") {
                HStack(spacing: 4) {
                    ForEach(0..<12, id: \.self) { t in
                        chip(ComposeModel.noteName(t), shown.tonic == t, "key.tonic.\(t)") { model.keyChoose(seq, tonic: t, scale: nil) }
                    }
                }
                HStack(spacing: 4) {
                    ForEach(Self.modes, id: \.0) { k, n in
                        if let i = ComposeModel.scaleIndex(k) {
                            chip(n, shown.scale == i, "key.mode.\(k)") { model.keyChoose(seq, tonic: nil, scale: k) }
                        }
                    }
                }
                HStack(spacing: 4) {
                    ForEach(Self.modes2, id: \.0) { k, n in
                        if let i = ComposeModel.scaleIndex(k) {
                            chip(n, shown.scale == i, "key.mode.\(k)") { model.keyChoose(seq, tonic: nil, scale: k) }
                        }
                    }
                }
            }
            section("Direct it") {
                HStack(spacing: 6) {
                    button("Brighter") { model.keyBrighter(seq) }
                    button("Darker") { model.keyDarker(seq) }
                    button("Up a fifth") { model.keyFifth(seq, up: true) }
                    button("Down a fifth") { model.keyFifth(seq, up: false) }
                }
                HStack(spacing: 6) {
                    button("Relative") { model.keyRelative(seq) }
                    button("Home: \(ComposeModel.noteName(model.home.tonic)) \(Sequencer.scaleName(model.home.scale))") { model.keyHome(seq) }
                }
                HStack(spacing: 6) {
                    button("Move key") { model.keyMove(.transpose, seq) }
                    button("Rehear") { model.keyMove(.reinterpret, seq) }
                }
                Text("Move key carries the music into another key, as far as the distance below. Rehear keeps the melody's notes and finds another key that holds them; the harmony, bass, ostinato and T-voice change under it.")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            }
            Toggle("Let it move by itself", isOn: Binding(get: { model.keyMoves }, set: {
                model.keyMoves = $0
                model.keyNote = $0 ? "Moving by itself" : ""
            }))
            .font(Typeface.text(15)).tint(c.accent)
            .accessibilityIdentifier("key.moves")
            section("Every") {
                HStack(spacing: 6) {
                    ForEach([2, 4, 8, 16, 32], id: \.self) { n in chip("\(n)", model.keyRate == n, "key.rate.\(n)") { model.keyRate = n } }
                    chip("Melody", model.keyRate == 0, "key.rate.melody") { model.keyRate = 0 }
                    chip("Irregular", model.keyRate < 0, "key.rate.irregular") { model.keyRate = -1 }
                }
            }
            HStack(alignment: .top, spacing: 18) {
                section("How far") {
                    HStack(spacing: 6) {
                        ForEach(Array(["Near", "Middle", "Far"].enumerated()), id: \.offset) { k, n in
                            chip(n, model.keyMotion.distance == k, "key.distance.\(n)") { model.keyMotion.distance = k }
                        }
                    }
                }
                section("Drawn home") {
                    HStack(spacing: 6) {
                        ForEach([("Free", 0), ("Some", 40), ("Strongly", 75), ("Always", 100)], id: \.1) { n, v in
                            chip(n, model.keyMotion.pull == v, "key.pull.\(n)") { model.keyMotion.pull = v }
                        }
                    }
                }
            }
            HStack(alignment: .top, spacing: 18) {
                section("Arrivals") {
                    HStack(spacing: 6) {
                        ForEach([("Clear", 0), ("Veiled", 100)], id: \.1) { n, v in
                            chip(n, model.keyMotion.ambiguity == v, "key.ambiguity.\(n)") { model.setAmbiguity(v, seq) }
                        }
                    }
                }
                section("Moves") {
                    HStack(spacing: 6) {
                        ForEach([("Carried", 0), ("Either", 50), ("Reheard", 100)], id: \.1) { n, v in
                            chip(n, model.keyMotion.rehear == v, "key.rehear.\(n)") { model.keyMotion.rehear = v }
                        }
                    }
                }
            }
            section("Through an arrival, the Harmonize bass holds") {
                HStack(spacing: 6) {
                    ForEach(Array(["Nothing", "A shared note", "The new fifth"].enumerated()), id: \.offset) { k, n in
                        chip(n, model.keyPedal == k, "key.pedal.\(k)") { model.keyPedal = k }
                    }
                }
            }
            section("Open: no home note") {
                HStack(spacing: 6) { ForEach(Self.open, id: \.0) { k in button(k.1) { model.keyOpen(seq, k.0, k.1) } } }
            }
        }
    }

    private func section<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            content()
        }
    }
    private func button(_ name: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(14)).foregroundStyle(c.ink).lineLimit(1)
                .padding(.horizontal, 10).frame(minHeight: 40)
                .modifier(Boxed())
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
    }
    private func chip(_ name: String, _ on: Bool, _ id: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(14)).foregroundStyle(on ? c.ground : c.ink).lineLimit(1)
                .padding(.horizontal, 10).frame(minHeight: 36)
                .background(on ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
        .accessibilityAddTraits(on ? .isSelected : [])
    }
}

/// Harmonize: the style of the reading, its texture and pace, another reading, and the chords as numerals.
private struct HarmonyPanel: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let h = model.player(id)?.harmony ?? ComposeModel.HarmonySettings()
        VStack(alignment: .leading, spacing: 12) {
            Text(model.chordNames(id, seq)).font(Typeface.text(22)).foregroundStyle(c.ink)
                .accessibilityIdentifier("harmony.chords")
            HStack(alignment: .top, spacing: 24) {
                group("Style") {
                    ForEach(ComposeModel.HarmonySettings.styles.indices, id: \.self) { i in
                        Chip(text: ComposeModel.HarmonySettings.styles[i], on: h.style == i) { model.setHarmony(id, seq) { $0.style = i } }
                    }
                }
                group("Texture") {
                    Chip(text: "Held", on: h.texture == 0) { model.setHarmony(id, seq) { $0.texture = 0 } }
                    Chip(text: "Pulsed", on: h.texture == 1) { model.setHarmony(id, seq) { $0.texture = 1 } }
                }
                group("A chord every") {
                    Chip(text: "Bar", on: !h.halfBar) { model.setHarmony(id, seq) { $0.halfBar = false } }
                    Chip(text: "Half bar", on: h.halfBar) { model.setHarmony(id, seq) { $0.halfBar = true } }
                }
                Spacer()
                Button { model.anotherReading(id, seq) } label: {
                    VStack(spacing: 3) {
                        Image(systemName: "arrow.triangle.2.circlepath").font(.system(size: 16))
                        Text("Another reading").font(Typeface.text(12))
                    }
                    .foregroundStyle(c.ink).frame(width: 120, height: 56)
                    .modifier(Boxed())
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Another reading")
            }
        }
    }

    private func group<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 6) { content() }.fixedSize()
        }
    }
}

/// The ostinato, directed: its notes, rhythm, accents, octaves, pedal and delay; its development, stage by stage.
private struct OstinatoPanel: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    private static let vocabs: [(String, [Int])] = [("Root and fifth", [0, 4]), ("Triad", [0, 2, 4]), ("Seventh", [0, 2, 4, 6]),
                                                    ("Suspended", [0, 3, 4]), ("Five notes", [0, 1, 2, 4, 5])]
    private static let accents: [(String, [Int])] = [("None", []), ("3", [1, 0, 0]), ("4", [1, 0, 0, 0]), ("5", [1, 0, 0, 0, 0]), ("7", [1, 0, 0, 0, 0, 0, 0])]
    private static let octaves: [(String, [Int])] = [("None", []), ("Up every 3rd", [0, 0, 1]), ("Down every 4th", [0, 0, 0, -1]), ("Rocking", [0, 1])]
    private static let delays: [(String, Int)] = [("Off", 0), ("⅛", 2), ("⅛.", 3), ("¼", 4), ("¼.", 6)]
    private static let repeats = [1, 2, 3, 4, 6, 8]

    var body: some View {
        if let p = model.player(id) {
            let o = p.ost
            VStack(alignment: .leading, spacing: 14) {
                Roll(phrase: model.ostinatoPhrase(p, seq), playhead: nil, echoes: model.ostinatoEchoes(p, seq)).frame(height: 90)
                    .modifier(Boxed())
                    .accessibilityIdentifier("ostinato.roll")
                    .accessibilityValue("\(model.ostinatoEchoes(p, seq).count) echoes")
                VStack(alignment: .leading, spacing: 6) {
                    HStack {
                        Text(o.drawn != 0 ? "The rhythm, as you drew it: tap a sixteenth" : "The rhythm: tap a sixteenth to draw your own")
                            .font(Typeface.text(12)).foregroundStyle(c.quiet)
                        Spacer()
                        if o.drawn != 0 { Chip(text: "Spread evenly", on: false) { set { $0.ost.drawn = 0 } } }
                    }
                    let on = o.onsets
                    HStack(spacing: 2) {
                        ForEach(on.indices, id: \.self) { i in
                            Button { set { $0.ost.toggle(step: i) } } label: {
                                Rectangle().fill(on[i] ? c.ink : c.surface)
                                    .overlay(Rectangle().strokeBorder(i % 4 == 0 ? c.ink.opacity(0.5) : c.rule, lineWidth: 1))
                                    .frame(height: 30).contentShape(Rectangle())
                            }
                            .buttonStyle(.plain)
                            .accessibilityLabel("Sixteenth \(i + 1)")
                            .accessibilityValue(on[i] ? "note" : "rest")
                            .accessibilityIdentifier("ostinato.step.\(i)")
                        }
                    }
                }
                HStack(alignment: .firstTextBaseline, spacing: 14) {
                    let period = p.ostinatoNow.period
                    let bars = Double(period) / Double(max(1, seq.state.beatsPerBar) * 4)
                    Text("Comes round every \(bars == bars.rounded() ? "\(Int(bars))" : String(format: "%.1f", bars)) bar\(bars == 1 ? "" : "s")")
                        .font(Typeface.text(14)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("ostinato.period")
                    Spacer()
                    Text(p.ostStatus).font(Typeface.text(14)).foregroundStyle(c.quiet)
                        .accessibilityIdentifier("ostinato.status")
                }
                HStack(alignment: .top, spacing: 24) {
                    group("Notes") {
                        ForEach(Self.vocabs, id: \.0) { v in
                            Chip(text: v.0, on: o.vocab == v.1) { set { $0.ost.vocab = v.1; $0.ost.order = [] } }
                        }
                    }
                    group("Order") {
                        Chip(text: "Up", on: o.order.isEmpty) { set { $0.ost.order = [] } }
                        Chip(text: "Up and down", on: !o.order.isEmpty && o.order == Self.upDown(o.vocab.count)) { set { $0.ost.order = Self.upDown($0.ost.vocab.count) } }
                        Chip(text: "Leaping", on: !o.order.isEmpty && o.order == Self.leaping(o.vocab.count)) { set { $0.ost.order = Self.leaping($0.ost.vocab.count) } }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    group("Notes in the rhythm") {
                        let shown = o.onsets.filter { $0 }.count          // as drawn, or as spread: what − and + start from
                        stepper("\(shown)", "notes", shown > 2, shown < o.steps - 1) { d in
                            set { if $0.ost.drawn != 0 { $0.ost.pulses = $0.ost.onsets.filter { $0 }.count }; $0.ost.drawn = 0; $0.ost.pulses += d }
                        }
                    }
                    group("Sixteenths in it") {
                        stepper("\(o.steps)", "sixteenths", o.steps > 5, o.steps < 32) { d in set { $0.ost.steps += d; $0.ost.pulses = min($0.ost.pulses, $0.ost.steps - 1) } }
                    }
                    group(" ") { Chip(text: "Turn", on: false) { set { $0.ost.rotation = ($0.ost.rotation + 1) % max(1, $0.ost.steps) } } }
                    group("Syncopation") {
                        ForEach([("None", 0), ("Some", 350), ("Much", 700)], id: \.0) { s in
                            Chip(text: s.0, on: o.syncopation == s.1) { set { $0.ost.syncopation = s.1 } }
                        }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    group("An accent every") {
                        ForEach(Self.accents, id: \.0) { a in Chip(text: a.0, on: o.accents == a.1) { set { $0.ost.accents = a.1 } } }
                    }
                    group("Octaves") {
                        ForEach(Self.octaves, id: \.0) { a in Chip(text: a.0, on: o.octaves == a.1) { set { $0.ost.octaves = a.1 } } }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    group("Pedal") {
                        ForEach([("None", 0), ("Every 2nd", 2), ("Every 3rd", 3), ("Every 4th", 4)], id: \.0) { k in
                            Chip(text: k.0, on: o.pedalEvery == k.1) { set { $0.ost.pedalEvery = k.1 } }
                        }
                        Chip(text: "Held below", on: p.pedalHeld) { set { $0.pedalHeld.toggle() } }
                    }
                    group("Delay") {
                        ForEach(Self.delays, id: \.0) { d in Chip(text: d.0, on: p.delayTime == d.1) { set { $0.delayTime = d.1 } } }
                    }
                    if p.delayTime > 0 {
                        group("Echoes heard") {
                            stepper("\(p.delayRepeats)", "echoes", p.delayRepeats > 1, p.delayRepeats < 4) { d in set { $0.delayRepeats += d } }
                        }
                        group("Echoes from") {
                            Chip(text: "Your delay", on: !p.delayMIDI) { set { $0.delayMIDI = false } }
                            Chip(text: "MIDI", on: p.delayMIDI) { set { $0.delayMIDI = true } }
                        }
                    }
                }
                let harmonized = model.players.contains(where: { $0.technique == .harmony })
                if p.delayTime > 0 || harmonized {
                    HStack(alignment: .top, spacing: 24) {
                        if p.delayTime > 0 {
                            group("A note against an echo") {
                                Chip(text: "Step aside", on: o.avoidEchoes) { set { $0.ost.avoidEchoes = true } }
                                Chip(text: "Clash", on: !o.avoidEchoes) { set { $0.ost.avoidEchoes = false } }
                            }
                        }
                        if harmonized {
                            group("With the Harmonize chords") {
                                Chip(text: "Follow them", on: p.followsChords) { set { $0.ostChords = true } }
                                Chip(text: "Stay in the key", on: !p.followsChords) { set { $0.ostChords = false } }
                            }
                        }
                    }
                }
                HStack(spacing: 8) {
                    act("Another way", "shuffle") { model.ostAnother(id, seq) }
                    Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Each stage plays").font(Typeface.text(12)).foregroundStyle(c.quiet)
                        let i = Self.repeats.firstIndex(of: p.ostRepeats) ?? 3
                        stepper("\(p.ostRepeats)×", "stage repeats", i > 0, i < Self.repeats.count - 1) { d in
                            model.live(id, seq) { $0.ostRepeats = Self.repeats[min(max(i + d, 0), Self.repeats.count - 1)] }
                        }
                    }
                }
            }
        }
    }

    private func set(_ f: (inout Player) -> Void) { model.setOst(id, seq, f) }
    static func upDown(_ n: Int) -> [Int] { n < 3 ? Array(0..<n) : Array(0..<n) + Array((1..<(n - 1)).reversed()) }
    static func leaping(_ n: Int) -> [Int] {
        var out: [Int] = [], lo = 0, hi = n - 1
        while lo <= hi { out.append(lo); if lo != hi { out.append(hi) }; lo += 1; hi -= 1 }
        return out
    }

    private func group<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 6) { content() }.fixedSize()
        }
    }
    private func stepper(_ value: String, _ what: String, _ down: Bool, _ up: Bool, _ f: @escaping (Int) -> Void) -> some View {
        HStack(spacing: 4) {
            Button { f(-1) } label: { Image(systemName: "minus").frame(width: 36, height: 36) }
                .accessibilityLabel("Fewer \(what)").disabled(!down)
            Text(value).font(Typeface.number(20)).foregroundStyle(c.ink).frame(minWidth: 36)
                .accessibilityIdentifier("ostinato.\(what)")
            Button { f(1) } label: { Image(systemName: "plus").frame(width: 36, height: 36) }
                .accessibilityLabel("More \(what)").disabled(!up)
        }
        .buttonStyle(.plain).foregroundStyle(c.quiet)
    }
    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 14))
                Text(name).font(Typeface.text(12)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .foregroundStyle(c.ink)
            .frame(minWidth: 72, maxWidth: .infinity, minHeight: 48)
            .modifier(Boxed())
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("ostinato.\(name)")
    }
}

/// What the vocabulary has learned from the kept phrases, in words; and starting again.
private struct VocabularyPanel: View {
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let v = model.vocab
        VStack(alignment: .leading, spacing: 12) {
            Text("Your vocabulary").font(Typeface.title(24)).foregroundStyle(c.ink)
            Text("Learned from the phrases kept in the library, and, at half the weight, from melodies you let play twice round. Blend and Mine make several candidates (phrases, an ostinato's changes, a build-up's order) and keep the one nearest these; nothing is ruled out.")
                .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            if v.phrases == 0 {
                Text("Nothing kept yet. Keep phrases you like, or let them play; after about ten it knows your way of writing.")
                    .font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("vocabulary.summary")
            } else {
                let k = model.vocabularyKept.count, l = model.vocabularyLived.count
                Text("From \(k) kept phrase\(k == 1 ? "" : "s") and \(l) you let play\(k * 2 + l < 20 ? " (it means more after about ten kept)" : "")")
                    .font(Typeface.text(15, .medium)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("vocabulary.summary")
                row("Motion", v.steps)
                row("Rhythm", v.rhythm)
                row("Register", v.register)
                row("Endings", v.endings)
                row("Repetition", v.repeats)
            }
            Button { model.startVocabularyAgain() } label: {
                Text("Start learning again").font(Typeface.text(14)).foregroundStyle(c.ink)
                    .padding(.horizontal, 10).frame(minHeight: 40)
                    .modifier(Boxed())
                    .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            Text("Phrases kept from now on; the library itself stays as it is.")
                .font(Typeface.text(12)).foregroundStyle(c.quiet)
        }
    }
    private func row(_ name: String, _ text: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            Text(text).font(Typeface.text(14)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
        }
    }
}

// MARK: - The touch surface (docs/TOUCH.md) ------------------------------------------------------------------------

/// How a drawn shape and a chosen span are named back to the musician.
enum PhraseGesture {
    static func shapeName(_ c: [Float]) -> String {
        guard let first = c.first, let last = c.last else { return "a" }
        let mid = c[c.count / 2], top = c.max() ?? 0, bottom = c.min() ?? 0
        if top - bottom < 0.12 { return "a level" }
        if top > max(first, last) + 0.15, mid > max(first, last) { return "an arching" }
        if bottom < min(first, last) - 0.15, mid < min(first, last) { return "a dipping" }
        return last > first ? "a rising" : "a falling"
    }

    static func describe(_ r: Range<Int>, _ p: Phrase) -> String {
        let beat = { (t: Int) in t / Phrase.tpq + 1 }
        let a = beat(r.lowerBound), b = max(a, beat(r.upperBound - 1))
        return a == b ? "Beat \(a)" : "Beats \(a)–\(b)"
    }
}

/// Where a voice is in its cycle (0 … 1), gliding between the engine's reads.
@MainActor private func voicePlayhead(_ seq: Sequencer, _ voice: Int, at uptime: TimeInterval) -> Double? {
    let s = seq.state
    guard s.playing, s.voices.indices.contains(voice) else { return nil }
    let v = s.voices[voice]
    guard v.cycleLen > 0 else { return nil }
    if v.cycleStart >= 0, v.cycleBeats > 0 {
        let x = (s.position(at: uptime) - v.cycleStart).truncatingRemainder(dividingBy: v.cycleBeats)
        return (x < 0 ? x + v.cycleBeats : x) / v.cycleBeats
    }
    let frac = (s.positionBeats * 4).truncatingRemainder(dividingBy: 1)
    let at = (Double(v.cyclePos) - 1 + frac + Double(v.cycleLen)).truncatingRemainder(dividingBy: Double(v.cycleLen))
    return at / Double(v.cycleLen)
}

/// A line through points, drawn smooth (Catmull–Rom, as cubic curves).
private func smoothPath(_ pts: [CGPoint]) -> Path {
    var p = Path()
    guard let first = pts.first else { return p }
    p.move(to: first)
    guard pts.count > 2 else { if pts.count == 2 { p.addLine(to: pts[1]) }; return p }
    for i in 0..<(pts.count - 1) {
        let p0 = pts[max(0, i - 1)], p1 = pts[i], p2 = pts[i + 1], p3 = pts[min(pts.count - 1, i + 2)]
        p.addCurve(to: p2, control1: CGPoint(x: p1.x + (p2.x - p0.x) / 6, y: p1.y + (p2.y - p0.y) / 6),
                   control2: CGPoint(x: p2.x - (p3.x - p1.x) / 6, y: p2.y - (p3.y - p1.y) / 6))
    }
    return p
}

/// The size of a note's point: its velocity, with the contrast of scale kept wide.
private func emphasis(_ vel: Int) -> CGFloat { 2.5 + 15 * CGFloat(pow(Double(max(1, min(127, vel))) / 127, 2.2)) }
/// Its emphasis in the phrase: the velocity, weighed by where it falls (the bar's start most, a passing note least).
private func emphasis(_ n: Phrase.Note, bar: Int) -> CGFloat {
    let b = max(Phrase.tpq, bar)
    let w: CGFloat = n.at % b == 0 ? 1.25 : (n.at % (b / 2) == 0 && b % 2 == 0 ? 1.0 : (n.at % Phrase.tpq == 0 ? 0.85 : 0.68))
    return emphasis(n.vel) * w
}

/// The Score surface: the phrase as a living graphic score, and the place it is changed by hand.
/// Every mark has one meaning: across is time, up is pitch, a point's size its emphasis, its horizontal band its
/// duration, the fine line through the points the melodic contour, the heavy axis the tonic, the ring at its end
/// the phrase's cycle (one fine ring more for each time it has come round as it is). Solid is what is established,
/// an outline what is proposed or about to come, a faint impression what was there before; vermilion is the play
/// position and whatever is being done to the music now; olive, other voices (only when asked for).
private struct ScoreSurface: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @AppStorage("scoreOthers") private var others = false
    @State private var cache = StaffCache()
    @State private var mode = Mode.draw
    @State private var details = false
    @State private var span: Range<Int>?
    @State private var stroke: [CGPoint] = []
    @State private var lastStroke: [CGPoint] = []
    @State private var taps: [CGPoint] = []
    @State private var tapToken = 0
    @State private var picked: Int?                 // Move: the note held (its index in the phrase)
    @State private var lift = 0                     // Move: how many degrees up (+) or down
    @State private var focus = 0                    // Move, by buttons: the note chosen
    @State private var since = Since()

    final class Since { var phrase: Phrase?; var cycles = 0 }   // when the phrase heard now began

    enum Mode: String, CaseIterable {
        case edit = "Edit", draw = "Draw", tap = "Tap", move = "Move", select = "Select"
        var hint: String {
            switch self {
            case .edit: return "Tap a note: gone. Tap a space: a note. Drag one: up or down."
            case .draw: return "Draw the shape the line should take."
            case .tap: return "Tap a rhythm; higher taps weigh more."
            case .move: return "Hold a note and move it up or down."
            case .select: return "Drag across the part to work on."
            }
        }
    }

    /// Where things go in the field.
    struct Frame {
        let size: CGSize
        let left: CGFloat, right: CGFloat, top: CGFloat, rowH: CGFloat
        let length: Int, lo: Int, rows: Int, axis: Int
        let ring: CGPoint, ringR: CGFloat
        func x(_ t: Double) -> CGFloat { left + CGFloat(t / Double(max(1, length))) * (right - left) }
        func y(_ d: Double) -> CGFloat { top + CGFloat(Double(lo + rows - 1) - d) * rowH }
        var axisY: CGFloat { y(Double(axis)) }
        func tick(_ px: CGFloat) -> Double { Double(max(0, min(1, (px - left) / max(1, right - left)))) * Double(length) }
    }

    enum Ink { case established, muted, faint, proposed, anticipated, other }

    var body: some View {
        let i = model.lineShown
        let lane = model.lanes[i]
        let s = seq.state
        let pending = s.voices.indices.contains(lane.voice) && s.voices[lane.voice].varPending
        let trying = model.trial?.lane == i
        VStack(alignment: .leading, spacing: 0) {
            header(i, lane, pending)
            TimelineView(.animation(paused: !s.playing)) { _ in
                StaffView(staff: cache.staff(lane.shown, s, lane.voice), playhead: lanePlayhead(seq, lane, at: ProcessInfo.processInfo.systemUptime), changed: lane.changed)
            }
            .frame(height: 112)
            .padding(.top, 10)
            TimelineView(.animation(paused: !s.playing)) { _ in
                field(i, lane, pending: pending, trying: trying, playhead: lanePlayhead(seq, lane, at: ProcessInfo.processInfo.systemUptime))
            }
            .frame(height: 340)
            .padding(.top, 6)
            modes(lane).padding(.top, 8)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 10)
            rail(i, trying).padding(.top, 4)
            if mode == .move || mode == .edit { moveByButtons(i, lane).padding(.top, 6) }
            if details {
                LaneView(index: i, title: model.laneTitle(i), process: false).padding(.top, 22)
                    .accessibilityElement(children: .contain).accessibilityIdentifier("score.detailsPanel")
            }
        }
        .onChange(of: lane.phrase) { _, p in focus = max(0, min(focus, (p?.notes.count ?? 0) - 1)) }   // the note chosen stays chosen through an edit
        .onChange(of: model.lineShown) { _, _ in span = nil; taps = []; lastStroke = []; picked = nil; focus = 0 }
    }

    private func header(_ i: Int, _ lane: ComposeModel.Lane, _ pending: Bool) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 14) {
            Text(model.laneTitle(i)).font(Typeface.title(30)).foregroundStyle(c.ink)
            Spacer()
            Text(lane.status).font(Typeface.text(14)).foregroundStyle(pending ? c.accent : c.quiet).lineLimit(1)
                .accessibilityIdentifier("score.status")
        }
    }

    // --- the field ----------------------------------------------------------------------------------------------------

    private func layout(_ size: CGSize, _ phrases: [Phrase]) -> Frame {
        let degrees = phrases.flatMap { $0.notes.map(\.degree) }
        let lo0 = (degrees.min() ?? 0) - 2, hi0 = (degrees.max() ?? 7) + 2
        let rows = max(10, hi0 - lo0 + 1)
        let lo = lo0 - (rows - (hi0 - lo0 + 1)) / 2
        let n = max(1, Sequencer.scaleSteps(seq.state.scale).count)
        let mid = Double(lo) + Double(rows - 1) / 2
        let axis = min(lo + rows - 1, max(lo, Int((mid / Double(n)).rounded()) * n))
        let top: CGFloat = 22, bottom: CGFloat = 34
        let rowH = (size.height - top - bottom) / CGFloat(rows)
        let ringR = min(size.height * 0.26, 86)
        let length = max(1, phrases.first?.length ?? Phrase.tpq * 4)
        let yAxis = top + CGFloat(Double(lo + rows - 1) - Double(axis)) * rowH
        let ring = CGPoint(x: size.width - ringR - 26, y: yAxis)
        return Frame(size: size, left: 34, right: ring.x - ringR - 46, top: top, rowH: rowH, length: length, lo: lo, rows: rows,
                     axis: axis, ring: ring, ringR: ringR)
    }

    private func field(_ i: Int, _ lane: ComposeModel.Lane, pending: Bool, trying: Bool, playhead: Double?) -> some View {
        GeometryReader { geo in
            let shown = lane.shown
            let base = trying ? model.trial?.base.map { lane.process.kind == .none ? $0 : lane.process.apply($0) } : nil
            let before = (!trying && lane.history.last != lane.phrase) ? lane.history.last : nil
            let f = layout(geo.size, [shown, base, before].compactMap { $0 })
            Canvas { g, size in
                composition(g, f, i, lane, shown: shown, base: base, before: before, pending: pending, trying: trying, playhead: playhead)
            }
            .contentShape(Rectangle())
            .highPriorityGesture(DragGesture(minimumDistance: 0)
                .onChanged { v in changed(v, f, lane) }
                .onEnded { v in ended(v, f, i, lane) })
            .accessibilityElement()
            .accessibilityLabel("Score, \(mode.rawValue.lowercased())")
            .accessibilityValue(shown.map { "\($0.notes.count) notes, \($0.bars) bar\($0.bars == 1 ? "" : "s")" + (trying ? ", trying a change" : "") } ?? "empty")
            .accessibilityIdentifier("score.field")
        }
    }

    private func composition(_ g: GraphicsContext, _ f: Frame, _ i: Int, _ lane: ComposeModel.Lane, shown: Phrase?, base: Phrase?, before: Phrase?,
                             pending: Bool, trying: Bool, playhead: Double?) {
        let h = f.size.height
        // the part chosen to work on
        if let sp = span {
            let a = f.x(Double(sp.lowerBound)), b = f.x(Double(sp.upperBound))
            g.fill(Path(CGRect(x: a, y: 0, width: b - a, height: h)), with: .color(c.accent.opacity(0.05)))
            for x in [a, b] { g.fill(Path(CGRect(x: x - 0.5, y: 6, width: 1, height: h - 12)), with: .color(c.accent.opacity(0.55))) }
        }
        // time: bars across the axis, numbered quietly beneath
        let p0 = shown ?? base
        let bar = max(Phrase.tpq, p0?.bar ?? Phrase.tpq * 4)
        var t = 0, b = 1
        while t <= f.length {
            let x = f.x(Double(t))
            g.fill(Path(CGRect(x: x - 0.5, y: f.axisY - 9, width: 1, height: 18)), with: .color(c.ink.opacity(0.8)))
            if t < f.length {
                g.draw(Text("\(b)").font(Typeface.number(10)).foregroundColor(c.quiet), at: CGPoint(x: x + 8, y: h - 12))
                var q = t + Phrase.tpq
                while q < min(t + bar, f.length) { let xq = f.x(Double(q)); g.fill(Path(CGRect(x: xq - 0.25, y: f.axisY - 3, width: 0.5, height: 6)), with: .color(c.ink.opacity(0.5))); q += Phrase.tpq }
            }
            t += bar; b += 1
        }
        // the axis (the tonic), heavy, running into the cycle's ring
        g.fill(Path(CGRect(x: 12, y: f.axisY - 1.25, width: f.ring.x - f.ringR - 12, height: 2.5)), with: .color(c.ink))
        cycleRing(g, f, lane, playhead: playhead)
        // other voices, when asked for: the other phrases, and copies phasing against this one
        if others { otherVoices(g, f, i, lane) }
        // what was, what is, what is proposed
        if let before { draw(g, f, before, .faint) }
        let tick = playhead.map { $0 * Double(f.length) }
        if trying {
            if let base { draw(g, f, base, .muted) }
            if let shown { draw(g, f, shown, .proposed, sounding: tick) }
        } else if pending, let old = lane.history.last {
            draw(g, f, old, .established, sounding: tick)
            if let shown { draw(g, f, shown, .anticipated) }
        } else if let shown {
            draw(g, f, shown, .established, sounding: tick)
        }
        // the hand at work
        for (points, alpha) in [(lastStroke, 0.22), (stroke, 0.95)] where points.count > 1 {
            g.stroke(smoothPath(points), with: .color(c.accent.opacity(alpha)), style: StrokeStyle(lineWidth: 2.5, lineCap: .round, lineJoin: .round))
        }
        for tp in taps {
            let r = emphasis(Self.tapVel(tp.y, h))
            let x = f.x((f.tick(tp.x) / Double(Phrase.tpq / 4)).rounded() * Double(Phrase.tpq / 4))
            g.fill(Path(ellipseIn: CGRect(x: x - r, y: f.axisY - r, width: 2 * r, height: 2 * r)), with: .color(c.accent))
            g.fill(Path(CGRect(x: x - 0.25, y: 8, width: 0.5, height: h - 16)), with: .color(c.accent.opacity(0.35)))
        }
        if mode == .move || mode == .edit, let p = lane.phrase, lane.process.kind == .none {
            let k = picked ?? (p.notes.indices.contains(focus) ? focus : -1)
            if p.notes.indices.contains(k) {
                let n = p.notes[k]
                let x = f.x(Double(n.at)), y0 = f.y(Double(n.degree) + Double(n.alter) * 0.5), r = emphasis(n.vel) + 6
                g.stroke(Path(ellipseIn: CGRect(x: x - r, y: y0 - r, width: 2 * r, height: 2 * r)), with: .color(c.accent), lineWidth: 1.2)
                if picked != nil && lift != 0 {
                    let y1 = f.y(Double(n.degree + lift))
                    g.stroke(Path { $0.move(to: CGPoint(x: x, y: y0)); $0.addLine(to: CGPoint(x: x, y: y1)) }, with: .color(c.accent.opacity(0.6)), style: StrokeStyle(lineWidth: 1, dash: [2, 3]))
                    let rr = emphasis(n.vel)
                    g.stroke(Path(ellipseIn: CGRect(x: x - rr, y: y1 - rr, width: 2 * rr, height: 2 * rr)), with: .color(c.accent), lineWidth: 1.6)
                }
            }
        }
        // the play position: a point on the axis, and a hairline through the field
        if let ph = playhead {
            let x = f.x(ph * Double(f.length))
            g.fill(Path(CGRect(x: x - 0.25, y: 4, width: 0.5, height: h - 8)), with: .color(c.accent.opacity(0.35)))
            g.fill(Path(ellipseIn: CGRect(x: x - 4.5, y: f.axisY - 4.5, width: 9, height: 9)), with: .color(c.accent))
        }
    }

    /// The phrase's cycle: a ring the axis runs into, the play position going round it, and a fine ring within for
    /// each time the phrase has come round as it is.
    private func cycleRing(_ g: GraphicsContext, _ f: Frame, _ lane: ComposeModel.Lane, playhead: Double?) {
        let s = seq.state
        let cycles = s.voices.indices.contains(lane.voice) ? s.voices[lane.voice].cycles : 0
        if since.phrase != lane.shown { since.phrase = lane.shown; since.cycles = cycles }
        let rounds = max(0, cycles - since.cycles)
        let R = f.ringR, cx = f.ring.x, cy = f.ring.y
        g.stroke(Path(ellipseIn: CGRect(x: cx - R, y: cy - R, width: 2 * R, height: 2 * R)), with: .color(c.ink), lineWidth: 1.2)
        for k in 0..<min(9, rounds) {
            let r = R - 9 - CGFloat(k) * 7
            guard r > 6 else { break }
            g.stroke(Path(ellipseIn: CGRect(x: cx - r, y: cy - r, width: 2 * r, height: 2 * r)), with: .color(c.ink.opacity(0.42 - Double(k) * 0.03)), lineWidth: 0.6)
        }
        if let ph = playhead {
            let a = ph * 2 * .pi - .pi / 2
            let pt = CGPoint(x: cx + R * CGFloat(cos(a)), y: cy + R * CGFloat(sin(a)))
            g.stroke(Path { $0.move(to: CGPoint(x: cx, y: cy)); $0.addLine(to: pt) }, with: .color(c.accent.opacity(0.5)), lineWidth: 0.75)
            g.fill(Path(ellipseIn: CGRect(x: pt.x - 5, y: pt.y - 5, width: 10, height: 10)), with: .color(c.accent))
        }
        g.draw(Text(rounds == 0 ? "new" : "\(rounds)×").font(Typeface.number(11)).foregroundColor(c.quiet), at: CGPoint(x: cx, y: cy + R + 14))
    }

    private func otherVoices(_ g: GraphicsContext, _ f: Frame, _ i: Int, _ lane: ComposeModel.Lane) {
        for k in model.lanes.indices where k != i {
            if let p = model.lanes[k].shown { draw(g, f, p, .other) }
        }
        guard let me = lane.shown else { return }
        let s = seq.state
        for p in model.players where p.technique == .phase && p.source == lane.player {
            guard let v = model.voices(p, seq).first, s.voices.indices.contains(v) else { continue }
            let shift = s.voices[v].phaseOffset * Double(Phrase.tpq / 4)
            draw(g, f, me, .other, shift: shift)
            // where the copy and the phrase meet in time: a fine ring at the meeting
            for n in me.notes {
                let ats = me.notes.map { (Double($0.at) + shift).truncatingRemainder(dividingBy: Double(me.length)) }
                if ats.contains(where: { abs(($0 < 0 ? $0 + Double(me.length) : $0) - Double(n.at)) < Double(Phrase.tpq) / 16 }) {
                    let x = f.x(Double(n.at)), y = f.y(Double(n.degree) + Double(n.alter) * 0.5), r = emphasis(n.vel) + 3.5
                    g.stroke(Path(ellipseIn: CGRect(x: x - r, y: y - r, width: 2 * r, height: 2 * r)), with: .color(c.cells), lineWidth: 0.9)
                }
            }
        }
    }

    /// One phrase in the field, in one of the inks.
    private func draw(_ g: GraphicsContext, _ f: Frame, _ p: Phrase, _ ink: Ink, sounding: Double? = nil, shift: Double = 0) {
        guard !p.notes.isEmpty else { return }
        let L = Double(f.length)
        struct Mark { let at: Double; let end: Double; let pt: CGPoint; let r: CGFloat; let vel: Int }
        var marks: [Mark] = p.notes.map { n in
            var a = Double(n.at) + shift
            if shift != 0 { a = a.truncatingRemainder(dividingBy: L); if a < 0 { a += L } }
            let y = f.y(Double(n.degree) + Double(n.alter) * 0.5)
            return Mark(at: a, end: a + Double(n.len) * Double(max(100, n.gate)) / 1000, pt: CGPoint(x: f.x(a), y: y), r: emphasis(n, bar: p.bar), vel: n.vel)
        }
        marks.sort { $0.at < $1.at }
        let colour: Color = ink == .proposed ? c.accent : (ink == .other ? c.cells : c.ink)
        let alpha: Double = ink == .faint ? 0.13 : (ink == .muted ? 0.4 : 1)
        // the contour: a fine line through the points, broken where the music rests a beat or more
        var run: [CGPoint] = []
        var lastEnd = -Double.infinity
        func flush() {
            guard run.count > 1 else { run = []; return }
            let width: CGFloat = ink == .proposed ? 1.4 : (ink == .other ? 1 : 0.8)
            let style = ink == .anticipated ? StrokeStyle(lineWidth: width, dash: [3, 4]) : StrokeStyle(lineWidth: width, lineCap: .round)
            let a = ink == .established ? 0.55 : (ink == .anticipated ? 0.45 : (ink == .other ? 0.75 : alpha * 0.9))
            g.stroke(smoothPath(run), with: .color(colour.opacity(a)), style: style)
            run = []
        }
        for m in marks {
            if m.at - lastEnd >= Double(Phrase.tpq) { flush() }
            run.append(m.pt); lastEnd = m.end
        }
        flush()
        for m in marks {
            // the stem: how far from the tonic
            if ink == .established || ink == .proposed {
                g.fill(Path(CGRect(x: m.pt.x - 0.25, y: min(m.pt.y, f.axisY), width: 0.5, height: abs(f.axisY - m.pt.y))), with: .color(colour.opacity(ink == .proposed ? 0.3 : 0.25)))
            }
            // the duration: a band from the onset
            let w = max(0, f.x(m.end) - m.pt.x)
            let bh = max(1.2, m.r * 0.42)
            let band = CGRect(x: m.pt.x, y: m.pt.y - bh / 2, width: w, height: bh)
            switch ink {
            case .anticipated: g.stroke(Path(band), with: .color(colour.opacity(0.5)), lineWidth: 0.6)
            case .proposed: g.fill(Path(band), with: .color(colour.opacity(0.35)))
            case .other: g.fill(Path(band), with: .color(colour.opacity(0.35)))
            default: g.fill(Path(band), with: .color(colour.opacity(alpha * 0.8)))
            }
            // the onset: a point, its size the emphasis
            let r = ink == .other ? m.r * 0.6 : m.r
            let dot = CGRect(x: m.pt.x - r, y: m.pt.y - r, width: 2 * r, height: 2 * r)
            switch ink {
            case .proposed:
                g.fill(Path(ellipseIn: dot), with: .color(c.ground))
                g.stroke(Path(ellipseIn: dot), with: .color(colour), lineWidth: 1.5)
            case .anticipated:
                g.fill(Path(ellipseIn: dot), with: .color(c.ground))
                g.stroke(Path(ellipseIn: dot), with: .color(colour.opacity(0.8)), lineWidth: 1.1)
            default:
                g.fill(Path(ellipseIn: dot), with: .color(colour.opacity(ink == .other ? 0.85 : alpha)))
            }
            if let t = sounding, t >= m.at, t < max(m.end, m.at + Double(Phrase.tpq / 4)) {
                let rr = m.r + 5
                g.stroke(Path(ellipseIn: CGRect(x: m.pt.x - rr, y: m.pt.y - rr, width: 2 * rr, height: 2 * rr)), with: .color(c.accent), lineWidth: 1.2)
            }
        }
    }

    // --- the hand ------------------------------------------------------------------------------------------------------

    static func tapVel(_ y: CGFloat, _ h: CGFloat) -> Int { Int(48 + 74 * max(0, min(1, 1 - y / max(1, h)))) }

    private func grid(_ t: Double, _ g: Int = Phrase.tpq / 4, _ rule: FloatingPointRoundingRule = .toNearestOrAwayFromZero) -> Int {
        Int((t / Double(g)).rounded(rule)) * g
    }

    private func changed(_ v: DragGesture.Value, _ f: Frame, _ lane: ComposeModel.Lane) {
        guard let p = lane.phrase else { return }
        switch mode {
        case .draw: stroke.append(v.location)
        case .select:
            guard abs(v.translation.width) > 8 else { return }
            let a = grid(f.tick(min(v.startLocation.x, v.location.x)), Phrase.tpq, .down)
            let b = grid(f.tick(max(v.startLocation.x, v.location.x)), Phrase.tpq, .up)
            span = a..<min(p.length, max(b, a + Phrase.tpq))
        case .move, .edit:
            guard lane.process.kind == .none else { return }
            if picked == nil {
                func dist(_ k: Int) -> CGFloat {
                    let n = p.notes[k]
                    return hypot(f.x(Double(n.at)) - v.startLocation.x, f.y(Double(n.degree) + Double(n.alter) * 0.5) - v.startLocation.y)
                }
                if let k = p.notes.indices.min(by: { dist($0) < dist($1) }), dist(k) < 36 { picked = k; focus = k }
            }
            if picked != nil { lift = Int((-v.translation.height / max(1, f.rowH)).rounded()) }
        case .tap: break
        }
    }

    private func ended(_ v: DragGesture.Value, _ f: Frame, _ i: Int, _ lane: ComposeModel.Lane) {
        guard let p = lane.phrase else { stroke = []; return }
        let moved = hypot(v.translation.width, v.translation.height)
        switch mode {
        case .select:
            if moved <= 8 { span = nil }
        case .tap:
            guard moved <= 12 else { return }
            taps.append(v.location)
            tapToken += 1
            let token = tapToken
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.9) { if token == tapToken { commitTaps(f, i, p) } }
        case .move:
            defer { picked = nil; lift = 0 }
            guard lane.process.kind == .none else { model.lanes[i].status = "Move works on the phrase as written: set its process to As it is"; return }
            if let k = picked, lift != 0 { moveNote(i, p, k, lift) }
        case .edit:
            defer { picked = nil; lift = 0 }
            if moved > 12 {
                if let k = picked, lift != 0 { editMove(i, p, k, lift) }
            } else if let k = nearest(p, f, v.location, within: 28) {
                editRemove(i, p, k)
            } else {
                editAdd(i, p, f, v.location)
            }
        case .draw:
            let pts = stroke
            stroke = []
            guard pts.count >= 3, let x0 = pts.map(\.x).min(), let x1 = pts.map(\.x).max(), x1 - x0 >= 24 else { return }
            lastStroke = pts
            let a = grid(f.tick(x0), Phrase.tpq / 4, .down)
            let range = span ?? a..<max(grid(f.tick(x1), Phrase.tpq / 4, .up), a + Phrase.tpq / 4)
            let inner = f.size.height - f.top - 34
            let curve: [Float] = (0..<16).map { k in
                let x = x0 + (x1 - x0) * CGFloat(k) / 15
                let near = pts.sorted { abs($0.x - x) < abs($1.x - x) }.prefix(3)
                let y = near.map(\.y).reduce(0, +) / CGFloat(max(1, near.count))
                return Float(max(0, min(1, 1 - (y - f.top) / max(1, inner))))
            }
            let name = PhraseGesture.shapeName(curve)
            model.tryOut(i, "\(name) contour", seq) { $0.contour(from: range.lowerBound, to: range.upperBound, curve: curve, seed: $1) }
        }
    }

    // --- Edit: the line changed by hand, at once (Undo brings back the line before) ---------------------------------

    private func nearest(_ p: Phrase, _ f: Frame, _ at: CGPoint, within r: CGFloat) -> Int? {
        func dist(_ k: Int) -> CGFloat {
            let n = p.notes[k]
            return hypot(f.x(Double(n.at)) - at.x, f.y(Double(n.degree) + Double(n.alter) * 0.5) - at.y)
        }
        guard let k = p.notes.indices.min(by: { dist($0) < dist($1) }), dist(k) < r else { return nil }
        return k
    }

    private func editRemove(_ i: Int, _ p: Phrase, _ k: Int) {
        guard p.notes.indices.contains(k) else { return }
        guard p.notes.count > 1 else { model.lanes[i].status = "A line keeps at least one note"; return }
        let at = p.notes[k].at, d = p.notes[k].degree
        model.editLine(i, "a note removed", seq) { q in
            guard let j = q.notes.firstIndex(where: { $0.at == at && $0.degree == d }) else { return false }
            q.notes.remove(at: j)
            return true
        }
        focus = max(0, min(focus, p.notes.count - 2))
    }

    private func editAdd(_ i: Int, _ p: Phrase, _ f: Frame, _ pt: CGPoint) {
        let step = Phrase.tpq / 4
        let t = min(p.length - step, max(0, grid(f.tick(pt.x), step, .down)))
        let deg = Int((Double(f.lo + f.rows - 1) - Double(pt.y - f.top) / Double(max(1, f.rowH))).rounded())
        model.editLine(i, "a note added", seq) { q in
            if let j = q.notes.firstIndex(where: { $0.at == t }) {        // a note already starts here: it takes the new pitch
                guard q.notes[j].degree != deg || q.notes[j].alter != 0 else { return false }
                q.notes[j].degree = deg; q.notes[j].alter = 0
                return true
            }
            let next = q.notes.filter { $0.at > t }.map(\.at).min() ?? q.length
            let vel = q.notes.last(where: { $0.at < t })?.vel ?? 80
            for j in q.notes.indices where q.notes[j].at < t && q.notes[j].at + q.notes[j].len > t {
                q.notes[j].len = max(step, t - q.notes[j].at)              // the note sounding there ends where this begins
            }
            q.notes.append(.init(degree: deg, at: t, len: max(step, min(Phrase.tpq, next - t)), vel: vel))
            return true
        }
    }

    private func editMove(_ i: Int, _ p: Phrase, _ k: Int, _ by: Int) {
        guard p.notes.indices.contains(k), by != 0 else { return }
        let at = p.notes[k].at, d = p.notes[k].degree
        model.editLine(i, by > 0 ? "a note \(by == 1 ? "a step" : "\(by) steps") higher" : "a note \(by == -1 ? "a step" : "\(-by) steps") lower", seq) { q in
            guard let j = q.notes.firstIndex(where: { $0.at == at && $0.degree == d }) else { return false }
            q.notes[j].degree += by
            q.notes[j].alter = 0
            return true
        }
    }

    private func moveNote(_ i: Int, _ p: Phrase, _ k: Int, _ by: Int) {
        guard p.notes.indices.contains(k) else { return }
        let at = p.notes[k].at, d = p.notes[k].degree
        model.tryOut(i, by > 0 ? "a note \(by == 1 ? "a step" : "\(by) steps") higher" : "a note \(by == -1 ? "a step" : "\(-by) steps") lower", seq) { src, _ in
            var q = src
            guard let j = q.notes.firstIndex(where: { $0.at == at && $0.degree == d }) else { return nil }
            q.notes[j].degree += by
            q.notes[j].alter = 0
            return q
        }
    }

    private func commitTaps(_ f: Frame, _ i: Int, _ p: Phrase) {
        let marks = taps
        taps = []
        guard !marks.isEmpty else { return }
        let ticks = marks.map { min(p.length - Phrase.tpq / 4, grid(f.tick($0.x))) }
        let vels = marks.map { Self.tapVel($0.y, f.size.height) }
        let bar = max(Phrase.tpq, p.bar)
        let range = span ?? ((ticks.min()! / bar) * bar)..<min(p.length, ((ticks.max()! / bar) + 1) * bar)
        let hits = zip(ticks, vels).filter { range.contains($0.0) }.map { (at: $0.0, vel: $0.1) }
        guard !hits.isEmpty else { return }
        let n = Set(hits.map(\.at)).count
        model.tryOut(i, "a rhythm of \(n) tap\(n == 1 ? "" : "s")", seq) { $0.rhythm(from: range.lowerBound, to: range.upperBound, taps: hits, seed: $1) }
    }

    // --- modes, the rail, and the buttons that do what the hand does -----------------------------------------------------

    private func modes(_ lane: ComposeModel.Lane) -> some View {
        HStack(spacing: 10) {
            HStack(spacing: 4) {
                ForEach(Mode.allCases, id: \.self) { m in
                    Chip(text: m.rawValue, on: mode == m, height: 44) { mode = m; taps = []; picked = nil }
                        .accessibilityIdentifier("score.mode.\(m.rawValue)")
                }
            }
            .fixedSize()
            Text(mode.hint).font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(1)
            Spacer()
            if let sp = span, let p = lane.phrase {
                Text(PhraseGesture.describe(sp, p)).font(Typeface.text(13)).foregroundStyle(c.accent)
                Chip(text: "Whole phrase", on: false, height: 44) { span = nil }
            }
            Chip(text: "Other voices", on: others, height: 44) { others.toggle() }
                .accessibilityIdentifier("score.others")
            Chip(text: "Details", on: details, height: 44) { details.toggle() }
                .accessibilityIdentifier("score.details")
        }
    }

    private func rail(_ i: Int, _ trying: Bool) -> some View {
        HStack(alignment: .center, spacing: 26) {
            if trying {
                VStack(alignment: .leading, spacing: 0) {
                    Text("Trying").font(Typeface.text(12)).foregroundStyle(c.quiet)
                    Text(model.trial?.what ?? "").font(Typeface.text(17, .medium)).foregroundStyle(c.accent).lineLimit(1)
                        .accessibilityIdentifier("score.trying")
                }
                Spacer()
                word("Another way") { model.tryAgain(seq) }
                word("Keep", strong: true) { model.keepTrial(); lastStroke = [] }
                word("Back") { model.backFromTrial(seq); lastStroke = [] }
            } else {
                word("Generate") { model.generate(i, seq) }
                word("More like this") { model.more(i, seq) }
                word("Develop") { model.develop(i, seq) }
                word("Simplify") { model.simplify(i, seq) }
                word("Answer") { model.answer(i, seq) }
                word("Augment") { model.augment(i, seq) }
                word("Diminish") { model.diminish(i, seq) }
                word("Hold") { model.hold(i, seq) }
                Spacer()
                word("Undo") { model.undo(i, seq) }
            }
        }
        .frame(minHeight: 52)
    }

    private func word(_ name: String, strong: Bool = false, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(17, strong ? .semibold : .medium)).foregroundStyle(strong ? c.accent : c.ink)
                .frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("score.\(name)")
    }

    /// Move, without dragging: choose a note, then higher or lower.
    private func moveByButtons(_ i: Int, _ lane: ComposeModel.Lane) -> some View {
        let n = lane.phrase?.notes.count ?? 0
        return HStack(spacing: 18) {
            Text(n == 0 ? "No notes" : "Note \(min(focus, n - 1) + 1) of \(n)").font(Typeface.number(15)).foregroundStyle(c.ink)
                .accessibilityIdentifier("score.move.note")
            word("Previous note") { focus = max(0, focus - 1) }
            word("Next note") { focus = min(max(0, n - 1), focus + 1) }
            word("Higher") { if let p = lane.phrase, lane.process.kind == .none { mode == .edit ? editMove(i, p, min(focus, n - 1), 1) : moveNote(i, p, min(focus, n - 1), 1) } }
            word("Lower") { if let p = lane.phrase, lane.process.kind == .none { mode == .edit ? editMove(i, p, min(focus, n - 1), -1) : moveNote(i, p, min(focus, n - 1), -1) } }
            if mode == .edit {
                word("Remove") { if let p = lane.phrase { editRemove(i, p, min(focus, n - 1)) } }
            }
            Spacer()
        }
    }
}

/// The phase ring: the phrase on the outer circle, its copy on the inner one, turned by how far ahead it is. Turn the
/// inner ring by hand (hold, then drag round) and the copy glides to where you leave it; the exact place is read out.
/// Where a note of the copy meets a note of the phrase, a fine line joins them across the rings.
private struct PhaseRing: View {
    let voice: Int
    let phrase: Phrase?
    var size: CGFloat = 380
    var readout = true
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    @State private var from: Double?                // the offset when the hand took the ring
    @State private var last: Double?                // the hand's last angle
    @State private var target: Double?
    @State private var turned = 0.0                 // the angle turned through, unwrapped

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let steps = max(1, (phrase?.length ?? Phrase.tpq * 4) / (Phrase.tpq / 4))
        HStack(alignment: .top, spacing: 30) {
            TimelineView(.animation(paused: !seq.state.playing)) { _ in
                let ph = voicePlayhead(seq, voice, at: ProcessInfo.processInfo.systemUptime)
                GeometryReader { geo in
                    let size = geo.size
                    let centre = CGPoint(x: size.width / 2, y: size.height / 2)
                    Canvas { g, _ in ring(g, size, v, steps, ph) }
                        .contentShape(Circle())
                        .gesture(LongPressGesture(minimumDuration: 0.12).sequenced(before: DragGesture(minimumDistance: 0))
                            .onChanged { value in
                                guard case .second(true, let d?) = value else { return }
                                let a = atan2(Double(d.location.y - centre.y), Double(d.location.x - centre.x))
                                if from == nil { from = v.phaseState == 3 ? v.phaseGoal : v.phaseOffset; turned = 0; last = a }
                                var da = a - (last ?? a)
                                while da > .pi { da -= 2 * .pi }
                                while da < -.pi { da += 2 * .pi }
                                turned += da; last = a
                                let raw = (from ?? 0) + turned / (2 * .pi) * Double(steps)
                                let snapped = v.phaseMode == 2 ? raw.rounded() : (raw * 4).rounded() / 4
                                target = max(-64, min(64, snapped))
                            }
                            .onEnded { _ in
                                if let t = target { seq.phase(voice, .target, Int((t * 1000).rounded())) }
                                target = nil; from = nil; last = nil; turned = 0
                            })
                }
            }
            .frame(width: size, height: size)
            .accessibilityElement()
            .accessibilityLabel("Phase ring: the phrase outside, its copy inside")
            .accessibilityValue(PhasePanel.offset(v.phaseOffset))
            .accessibilityAdjustableAction { d in seq.phase(voice, d == .increment ? .forward : .back) }
            .accessibilityIdentifier("phase.ring")
            if readout {
            VStack(alignment: .leading, spacing: 10) {
                Text(PhasePanel.offset(target ?? v.phaseOffset)).font(ink ? Typeface.title(34) : Typeface.number(32)).foregroundStyle(target == nil ? c.ink : c.accent)
                    .accessibilityIdentifier("phase.ring.readout")
                Text(target != nil ? "Leave it here and the copy glides there"
                     : v.phaseState == 3 && abs(v.phaseGoal - v.phaseOffset) > 0.01 ? "Gliding to " + PhasePanel.offset(v.phaseGoal).lowercased()
                     : PhasePanel.state(v))
                    .font(Typeface.text(15)).foregroundStyle(target != nil || v.phaseState == 3 ? c.accent : c.quiet)
                    .fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("phase.ring.state")
                Text("\(steps) steps round · \(v.phaseMode == 2 ? "whole steps" : "quarter steps")").font(Typeface.number(12)).foregroundStyle(c.quiet)
                Text("Hold the ring, then turn it. The buttons below move it a step at a time.").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .frame(maxWidth: 300, alignment: .leading)
            .padding(.top, 40)
            Spacer(minLength: 0)
            }
        }
    }

    private func ring(_ g: GraphicsContext, _ size: CGSize, _ v: EngineState.VoiceState, _ steps: Int, _ ph: Double?) {
        let cx = size.width / 2, cy = size.height / 2
        let R1 = min(size.width, size.height) * 0.43, R2 = R1 * 0.68
        func at(_ step: Double, _ r: CGFloat) -> CGPoint {
            let a = step / Double(steps) * 2 * .pi - .pi / 2
            return CGPoint(x: cx + r * CGFloat(cos(a)), y: cy + r * CGFloat(sin(a)))
        }
        func circle(_ r: CGFloat) -> Path { Path(ellipseIn: CGRect(x: cx - r, y: cy - r, width: 2 * r, height: 2 * r)) }
        g.stroke(circle(R1), with: .color(c.ink.opacity(0.7)), lineWidth: 0.8)
        g.stroke(circle(R2), with: .color(c.cells.opacity(0.7)), lineWidth: 0.8)
        for k in 0..<steps {                                                   // the steps round, beats longer
            let beat = k % 4 == 0
            let a = at(Double(k), R1 + 4), b = at(Double(k), R1 + (beat ? 14 : 8))
            g.stroke(Path { $0.move(to: a); $0.addLine(to: b) }, with: .color(c.ink.opacity(beat ? 0.7 : 0.3)), lineWidth: beat ? 1 : 0.5)
        }
        guard let p = phrase, !p.notes.isEmpty else { return }
        let step = Double(Phrase.tpq / 4)
        let lead = p.notes.map { Double($0.at) / step }
        func wrap(_ x: Double) -> Double { let m = x.truncatingRemainder(dividingBy: Double(steps)); return m < 0 ? m + Double(steps) : m }
        let copy = lead.map { wrap($0 + v.phaseOffset) }
        // where they meet: a line across the rings
        for (k, s) in copy.enumerated() {
            if let j = lead.firstIndex(where: { abs($0 - s) < 0.13 || abs($0 - s) > Double(steps) - 0.13 }) {
                g.stroke(Path { $0.move(to: at(s, R2)); $0.addLine(to: at(lead[j], R1)) }, with: .color(c.ink.opacity(0.45)), lineWidth: 0.7)
                _ = k
            }
        }
        // the hands: the phrase's start, and the copy's, the arc between them how far ahead
        let zero = at(0, R1 - 8), mine = at(v.phaseOffset, R2 - 8)
        g.stroke(Path { $0.move(to: CGPoint(x: cx, y: cy)); $0.addLine(to: zero) }, with: .color(c.ink.opacity(0.6)), lineWidth: 0.7)
        g.stroke(Path { $0.move(to: CGPoint(x: cx, y: cy)); $0.addLine(to: mine) }, with: .color(c.accent), lineWidth: 1.4)
        let span = max(-Double(steps), min(Double(steps), v.phaseOffset)) / Double(steps) * 360
        g.stroke(Path { $0.addArc(center: CGPoint(x: cx, y: cy), radius: 30, startAngle: .degrees(-90), endAngle: .degrees(-90 + span), clockwise: span < 0) },
                 with: .color(c.accent), lineWidth: 1.4)
        // the notes: the phrase on the outer ring, solid; the copy on the inner, olive
        for (k, n) in p.notes.enumerated() {
            let r = emphasis(n.vel) * 0.8
            let o = at(lead[k], R1), i = at(copy[k], R2)
            g.fill(Path(ellipseIn: CGRect(x: o.x - r, y: o.y - r, width: 2 * r, height: 2 * r)), with: .color(c.ink))
            g.fill(Path(ellipseIn: CGRect(x: i.x - r * 0.85, y: i.y - r * 0.85, width: 1.7 * r, height: 1.7 * r)), with: .color(c.cells))
        }
        // where it is going: the copy outlined there
        let goal: Double? = target ?? (v.phaseState == 3 && abs(v.phaseGoal - v.phaseOffset) > 0.01 ? v.phaseGoal : nil)
        if let t = goal {
            for (k, n) in p.notes.enumerated() {
                let r = emphasis(n.vel) * 0.8 + 1.5
                let q = at(wrap(lead[k] + t), R2)
                g.stroke(Path(ellipseIn: CGRect(x: q.x - r, y: q.y - r, width: 2 * r, height: 2 * r)), with: .color(c.accent.opacity(target == nil ? 0.6 : 1)), lineWidth: 1.2)
            }
            let hand = at(t, R2 + 10)
            g.stroke(Path { $0.move(to: CGPoint(x: cx, y: cy)); $0.addLine(to: hand) }, with: .color(c.accent.opacity(0.6)), style: StrokeStyle(lineWidth: 1, dash: [3, 3]))
        }
        // the play position, going round
        if let ph {
            let q = at(ph * Double(steps), R1)
            g.fill(Path(ellipseIn: CGRect(x: q.x - 5, y: q.y - 5, width: 10, height: 10)), with: .color(c.accent))
        }
        g.fill(Path(ellipseIn: CGRect(x: cx - 2.5, y: cy - 2.5, width: 5, height: 5)), with: .color(c.ink))
    }
}

/// An additive process as it grows: every stage a row, from the least at the top to the most below. Grow cells
/// changes the pattern's length (rows of different lengths); Build up fills a fixed cycle, note for rest (rows of
/// one length, the rests still to fill outlined). The stage playing is solid, what it brought in vermilion, the
/// stages heard on the way faint, those to come outlined. Tap a stage, or hold and drag through them, to go there.
private struct GrowthField: View {
    let index: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var cache = Rows()
    @State private var aim: Int?

    final class Rows {
        var key: (Phrase, ComposeModel.ProcessKind, UInt32)?
        var cached: [Phrase] = []
        func rows(_ p: Phrase, _ pr: ComposeModel.Process) -> [Phrase] {
            if let k = key, k.0 == p, k.1 == pr.kind, k.2 == pr.seed { return cached }
            key = (p, pr.kind, pr.seed)
            cached = pr.range(p).map { l in var x = pr; x.level = l; return x.apply(p) }
            return cached
        }
    }

    var body: some View {
        let lane = model.lanes[index]
        if let p = lane.phrase, lane.process.kind != .none {
            let pr = lane.process
            let r = pr.range(p)
            let rows = cache.rows(p, pr)
            let height = min(340, max(150, CGFloat(rows.count) * 20))
            VStack(alignment: .leading, spacing: 8) {
                HStack(alignment: .firstTextBaseline, spacing: 14) {
                    Text(pr.kind == .cells ? "Growth" : "Build").font(Typeface.title(22)).foregroundStyle(c.ink)
                    Text("Stage \(pr.level)").font(Typeface.number(15)).foregroundStyle(c.ink)
                    Text(aim.map { a in var x = pr; x.level = a; return "To stage \(a): " + x.describe(p).lowercased() }
                         ?? pr.describe(p) + (pr.auto ? (pr.direction > 0 ? " · growing" : " · shrinking") : " · staying"))
                        .font(Typeface.text(14, aim == nil ? .regular : .medium)).foregroundStyle(aim == nil ? c.quiet : c.accent).lineLimit(1)
                        .accessibilityIdentifier("lane\(index).growth.aim")
                    Spacer()
                }
                TimelineView(.animation(paused: !seq.state.playing)) { _ in
                    let ph = lanePlayhead(seq, lane, at: ProcessInfo.processInfo.systemUptime)
                    GeometryReader { geo in
                        let rowH = geo.size.height / CGFloat(max(1, rows.count))
                        let pick = { (y: CGFloat) in r.lowerBound + min(rows.count - 1, max(0, Int(y / rowH))) }
                        Canvas { g, size in draw(g, size, rows, pr, r, ph) }
                            .contentShape(Rectangle())
                            .gesture(SpatialTapGesture().onEnded { t in model.processTo(index, pick(t.location.y), seq) })
                            .simultaneousGesture(LongPressGesture(minimumDuration: 0.15).sequenced(before: DragGesture(minimumDistance: 0))
                                .onChanged { value in if case .second(true, let d?) = value { aim = pick(d.location.y) } }
                                .onEnded { _ in if let a = aim { model.processTo(index, a, seq) }; aim = nil })
                    }
                }
                .frame(height: height)
                .accessibilityElement()
                .accessibilityLabel(pr.kind == .cells ? "Growth: the stages of the cells" : "Build: the stages of the pattern")
                .accessibilityValue("stage \(pr.level) of \(r.lowerBound) to \(r.upperBound)")
                .accessibilityAdjustableAction { d in model.processTo(index, pr.level + (d == .increment ? 1 : -1), seq) }
                .accessibilityIdentifier("lane\(index).growth")
            }
        }
    }

    private func draw(_ g: GraphicsContext, _ size: CGSize, _ rows: [Phrase], _ pr: ComposeModel.Process, _ r: ClosedRange<Int>, _ ph: Double?) {
        let gutter: CGFloat = 40
        let rowH = size.height / CGFloat(max(1, rows.count))
        let longest = max(1, rows.map(\.length).max() ?? 1)
        let W = size.width - gutter - 8
        let now = pr.level - r.lowerBound, aimed = aim.map { $0 - r.lowerBound }
        for (k, row) in rows.enumerated() {
            let y = CGFloat(k) * rowH
            let mid = y + rowH / 2
            let scale = W / CGFloat(pr.kind == .cells ? longest : row.length)
            let rowW = CGFloat(row.length) * scale
            // the row's own line: its length (Grow cells) or the fixed cycle (Build up)
            g.fill(Path(CGRect(x: gutter, y: y + rowH - 0.5, width: rowW, height: 0.5)), with: .color(c.rule))
            if k == now || k == aimed || rowH >= 13 || k % 4 == 0 {
                g.draw(Text("\(r.lowerBound + k)").font(Typeface.number(10)).foregroundColor(k == now ? c.ink : c.quiet), at: CGPoint(x: gutter - 16, y: mid))
            }
            let previous: Phrase? = k > 0 ? rows[k - 1] : nil
            let bh = max(2, min(9, rowH * 0.5))
            if pr.kind == .build, let full = rows.last {                   // the rests still to be filled: outlined
                for n in full.notes where !row.notes.contains(where: { $0.at == n.at }) && k >= now {
                    let rect = CGRect(x: gutter + CGFloat(n.at) * scale, y: mid - bh / 2, width: max(3, CGFloat(n.len) * scale - 2), height: bh)
                    g.stroke(Path(rect), with: .color(c.ink.opacity(0.22)), lineWidth: 0.6)
                }
            }
            for n in row.notes {
                let rect = CGRect(x: gutter + CGFloat(n.at) * scale, y: mid - bh / 2, width: max(3, CGFloat(n.len) * scale - 2), height: bh)
                let brought = pr.kind == .build && !(previous?.notes.contains(where: { $0.at == n.at }) ?? false)
                if k == now {
                    g.fill(Path(rect), with: .color(brought ? c.accent : c.ink))
                } else if k < now {
                    g.fill(Path(rect), with: .color(c.ink.opacity(0.22)))
                } else {
                    g.stroke(Path(rect), with: .color(c.ink.opacity(0.4)), lineWidth: 0.7)
                }
            }
            if pr.kind == .cells, k == now, let prev = previous, row.length > prev.length {   // how much longer this stage is
                let a = gutter + CGFloat(prev.length) * scale
                g.fill(Path(CGRect(x: a, y: y + rowH - 2, width: rowW - (a - gutter), height: 2)), with: .color(c.accent))
            }
            if k == aimed {
                g.stroke(Path(CGRect(x: gutter - 4, y: y + 1, width: W + 8, height: rowH - 2)), with: .color(c.accent), lineWidth: 1.2)
            }
            if k == now, let ph {
                let x = gutter + CGFloat(ph) * rowW
                g.fill(Path(ellipseIn: CGRect(x: x - 3.5, y: mid - 3.5, width: 7, height: 7)), with: .color(c.accent))
            }
        }
    }
}

// MARK: - Ink studies (docs/INK.md) ---------------------------------------------------------------------------------
//
// The musical geometry is computed exactly (time, pitch, emphasis, phase, stage); only its drawing passes through
// an Ink, which may vary width, taper ends, round forms a little off true and thin the ink a little. Every
// irregularity comes from a seed tied to the mark's musical identity, never from time: a mark keeps the same
// imperfections while the music plays, and they change only when the music does.

enum InkNoise {
    static func hash(_ i: Int, _ seed: UInt32) -> Double {
        var x = (UInt64(bitPattern: Int64(i)) &* 0x9E3779B97F4A7C15) ^ (UInt64(seed) &* 0xC2B2AE3D27D4EB4F)
        x ^= x >> 31; x = x &* 0xBF58476D1CE4E5B9; x ^= x >> 29
        return Double(x % 10_000) / 10_000
    }
    /// Smooth noise in −1 … 1 along t.
    static func smooth(_ t: Double, _ seed: UInt32) -> Double {
        let i = Int(floor(t)), f = t - floor(t), u = f * f * (3 - 2 * f)
        let a = hash(i, seed), b = hash(i + 1, seed)
        return (a + (b - a) * u) * 2 - 1
    }
}

struct Ink {
    let level: Int                                        // 0 exact, 1 organic, 2 expressive
    var wobble: Double { [0, 0.35, 1.0][level] }          // points off the true line
    var widthVar: Double { [0, 0.14, 0.4][level] }        // of the width
    var taper: Double { [0, 0.35, 0.85][level] }          // at a line's ends
    var roundVar: Double { [0, 0.014, 0.045][level] }     // of a round form's radius
    var density: Double { [0, 0.05, 0.12][level] }        // ink thinner here and there
    var swell: Double { [0, 0.5, 1.3][level] }            // how far a melodic line swells toward its emphasis
    var mass: Double { [0, 0.5, 1][level] }               // how far sustained and structural forms grow into masses
    static let names = ["Exact", "Organic", "Expressive"]

    func alpha(_ seed: UInt32) -> Double { 1 - density * InkNoise.hash(7, seed) }

    /// Points along a smooth curve through `pts`, with each one's width interpolated from `widths`.
    static func sampled(_ pts: [CGPoint], _ widths: [CGFloat], per: Int = 10) -> ([CGPoint], [CGFloat]) {
        guard pts.count > 2 else { return (pts, widths) }
        var out: [CGPoint] = [], ws: [CGFloat] = []
        for i in 0..<(pts.count - 1) {
            let p0 = pts[max(0, i - 1)], p1 = pts[i], p2 = pts[i + 1], p3 = pts[min(pts.count - 1, i + 2)]
            for k in 0..<per {
                let t = CGFloat(k) / CGFloat(per), t2 = t * t, t3 = t2 * t
                func cr(_ a: CGFloat, _ b: CGFloat, _ c: CGFloat, _ d: CGFloat) -> CGFloat {
                    0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3)
                }
                out.append(CGPoint(x: cr(p0.x, p1.x, p2.x, p3.x), y: cr(p0.y, p1.y, p2.y, p3.y)))
                ws.append(widths[i] + (widths[i + 1] - widths[i]) * t)
            }
        }
        out.append(pts[pts.count - 1]); ws.append(widths[widths.count - 1])
        return (out, ws)
    }

    /// A line of ink along points, its width given at each point, then varied and tapered; filled as one shape.
    func stroke(_ g: GraphicsContext, _ pts: [CGPoint], widths: [CGFloat], _ color: Color, seed: UInt32, struck: Bool = false) {
        guard pts.count > 1, widths.count == pts.count else { return }
        var s: [Double] = [0]
        for i in 1..<pts.count { s.append(s[i - 1] + Double(hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y))) }
        let L = s[s.count - 1]
        guard L > 0.5 else { return }
        let e = min(36, L * 0.22)
        func sm(_ x: Double) -> Double { let c = max(0, min(1, x)); return c * c * (3 - 2 * c) }
        var left: [CGPoint] = [], right: [CGPoint] = []
        for i in 0..<pts.count {
            let a = pts[max(0, i - 1)], b = pts[min(pts.count - 1, i + 1)]
            var tx = b.x - a.x, ty = b.y - a.y
            let len = max(0.0001, hypot(tx, ty)); tx /= len; ty /= len
            let nx = -ty, ny = tx
            let tp = struck ? taper * 0.55 : taper
            let tip = e > 0 ? (1 - tp) + tp * (struck ? 1 : sm(s[i] / e)) * sm((L - s[i]) / (struck ? min(L * 0.7, e * 2.5) : e)) : 1
            let w = max(0.35, Double(widths[i]) * (1 + widthVar * InkNoise.smooth(s[i] / 38, seed)) * tip)
            let off = wobble * InkNoise.smooth(s[i] / 70, seed &+ 11)
            let cx = Double(pts[i].x) + Double(nx) * off, cy = Double(pts[i].y) + Double(ny) * off
            left.append(CGPoint(x: cx + Double(nx) * w / 2, y: cy + Double(ny) * w / 2))
            right.append(CGPoint(x: cx - Double(nx) * w / 2, y: cy - Double(ny) * w / 2))
        }
        var path = Path()
        path.addLines(left + right.reversed())
        path.closeSubpath()
        g.fill(path, with: .color(color.opacity(alpha(seed))))
    }

    /// A straight line, divided finely enough for the ink to act on it.
    func line(_ g: GraphicsContext, _ a: CGPoint, _ b: CGPoint, width: CGFloat, _ color: Color, seed: UInt32, struck: Bool = false) {
        let n = max(2, Int(hypot(b.x - a.x, b.y - a.y) / 6))
        let pts = (0...n).map { k in CGPoint(x: a.x + (b.x - a.x) * CGFloat(k) / CGFloat(n), y: a.y + (b.y - a.y) * CGFloat(k) / CGFloat(n)) }
        stroke(g, pts, widths: Array(repeating: width, count: pts.count), color, seed: seed, struck: struck)
    }

    /// A round form a little off true (exactly round at the exact level).
    func blob(_ c: CGPoint, _ r: CGFloat, seed: UInt32) -> Path {
        if level == 0 { return Path(ellipseIn: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r)) }
        let p1 = InkNoise.hash(1, seed) * 2 * .pi, p2 = InkNoise.hash(2, seed) * 2 * .pi, p3 = InkNoise.hash(3, seed) * 2 * .pi
        var path = Path()
        for k in 0..<56 {
            let th = Double(k) / 56 * 2 * .pi
            let rr = Double(r) * (1 + roundVar * (0.55 * sin(2 * th + p1) + 0.3 * sin(3 * th + p2) + 0.15 * sin(5 * th + p3)))
            let pt = CGPoint(x: Double(c.x) + rr * cos(th), y: Double(c.y) + rr * sin(th))
            if k == 0 { path.move(to: pt) } else { path.addLine(to: pt) }
        }
        path.closeSubpath()
        return path
    }
    func disc(_ g: GraphicsContext, _ c: CGPoint, _ r: CGFloat, _ color: Color, seed: UInt32) {
        g.fill(blob(c, r, seed: seed), with: .color(color.opacity(alpha(seed))))
    }
    func circle(_ g: GraphicsContext, _ c: CGPoint, _ r: CGFloat, width: CGFloat, _ color: Color, seed: UInt32) {
        arc(g, c, r, from: 0, to: 1, width: width, color, seed: seed)
    }

    /// A band of ink round a centre, from one fraction of the turn to another (0 at the top, clockwise), its width
    /// varied along the turn; tapered at its ends when it is not whole.
    func arc(_ g: GraphicsContext, _ c: CGPoint, _ r: CGFloat, from a0: Double, to a1: Double, width: CGFloat, _ color: Color, seed: UInt32) {
        let whole = a1 - a0 >= 0.999
        let n = max(8, Int(abs(a1 - a0) * 160))
        let p1 = InkNoise.hash(4, seed) * 2 * .pi, p2 = InkNoise.hash(5, seed) * 2 * .pi
        var outer: [CGPoint] = [], inner: [CGPoint] = []
        for k in 0...n {
            let f = a0 + (a1 - a0) * Double(k) / Double(n)
            let th = f * 2 * .pi - .pi / 2
            let rr = Double(r) * (1 + roundVar * 0.6 * sin(2 * th + p2))
            var w = Double(width) * (1 + widthVar * 0.9 * sin(th + p1))
            if !whole {
                let len = Double(r) * 2 * .pi * abs(a1 - a0)
                let u = Double(k) / Double(n), e = min(0.45, max(18, min(70, len * 0.18)) / max(1, len))
                let x = min(1, min(u, 1 - u) / max(0.001, e)), tip = x * x * (3 - 2 * x)
                w *= (1 - taper) + taper * tip
            }
            w = max(0.35, w)
            outer.append(CGPoint(x: Double(c.x) + (rr + w / 2) * cos(th), y: Double(c.y) + (rr + w / 2) * sin(th)))
            inner.append(CGPoint(x: Double(c.x) + (rr - w / 2) * cos(th), y: Double(c.y) + (rr - w / 2) * sin(th)))
        }
        var path = Path()
        if whole {
            path.addLines(outer); path.closeSubpath()
            path.addLines(inner.reversed()); path.closeSubpath()
            g.fill(path, with: .color(color.opacity(alpha(seed))), style: FillStyle(eoFill: true))
        } else {
            path.addLines(outer + inner.reversed()); path.closeSubpath()
            g.fill(path, with: .color(color.opacity(alpha(seed))))
        }
    }
}

/// The studies' own grounds: nearly white paper and rich black ink, or the inverse; grey only where needed;
/// vermilion only where something is happening to the music now.
struct StudyPalette {
    let ground, ink, gray, faint, accent: Color
    static let light = StudyPalette(ground: Color(hex: 0xF5F3EE), ink: Color(hex: 0x131313), gray: Color(hex: 0x8E8B85),
                                    faint: Color(hex: 0xDCD9D2), accent: Color(hex: 0xB2432B))
    static let inverted = StudyPalette(ground: Color(hex: 0x111111), ink: Color(hex: 0xF0EDE6), gray: Color(hex: 0x77746E),
                                       faint: Color(hex: 0x2C2B29), accent: Color(hex: 0xDD6A4C))
}

/// What the ensemble has actually played: each player's notes, as they sounded, over the last few bars.
final class Heard {
    struct Note { var start: Double; var end: Double?; let midi: Int }
    var notes: [Int: [Note]] = [:]                 // player → notes
    private var sounding: [Int: Set<Int>] = [:]
    var lastPos = -1.0
    var phrase: Phrase?
    var cyclesAt = 0

    @MainActor func listen(_ seq: Sequencer, _ model: ComposeModel, _ now: TimeInterval, window: Double) {
        let s = seq.state
        guard s.playing else { return }
        let pos = s.position(at: now)
        if pos < lastPos - 0.5 { notes = [:]; sounding = [:] }              // started again
        lastPos = pos
        for p in model.players {
            var on: Set<Int> = []
            for v in model.voices(p, seq) where s.voices.indices.contains(v) { on.formUnion(s.voices[v].notes.map(Int.init)) }
            let was = sounding[p.id] ?? []
            var list = notes[p.id] ?? []
            for m in on.subtracting(was) { list.append(Note(start: pos, end: nil, midi: m)) }
            for m in was.subtracting(on) { if let k = list.lastIndex(where: { $0.midi == m && $0.end == nil }) { list[k].end = pos } }
            list.removeAll { $0.start < pos - window * 2 }
            notes[p.id] = list
            sounding[p.id] = on
        }
    }
}

private struct StudiesView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @AppStorage("studyKind") private var study = 0
    @AppStorage("studyInk") private var ink = 3
    @AppStorage("studyInverted") private var inverted = false
    @State private var heard = Heard()

    private static let studies = ["A · The graphic score", "B · The living process", "C · The ensemble"]

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("Ink studies").font(Typeface.title(30)).foregroundStyle(c.ink)
                Text("The same music in three hands: exact, organic, expressive. Only the drawing differs.")
                    .font(Typeface.text(14)).foregroundStyle(c.quiet)
                Spacer()
            }
            HStack(spacing: 10) {
                pick(Self.studies, $study, "study.kind")
                Spacer()
                pick(Ink.names + ["All three"], $ink, "study.ink")
                Chip(text: inverted ? "Inverted" : "Light", on: inverted, height: 44) { inverted.toggle() }
                    .accessibilityIdentifier("study.ground")
            }
            TimelineView(.animation(paused: !seq.state.playing)) { _ in
                let now = ProcessInfo.processInfo.systemUptime
                let _ = heard.listen(seq, model, now, window: window)
                if ink == 3 {
                    VStack(spacing: 3) { ForEach(0..<3, id: \.self) { k in panel(k, height: 272, now) } }
                } else {
                    panel(ink, height: 640, now)
                }
            }
        }
    }

    private var window: Double { Double(max(1, seq.state.beatsPerBar) * 2) }

    private func pick(_ names: [String], _ value: Binding<Int>, _ id: String) -> some View {
        HStack(spacing: 4) {
            ForEach(names.indices, id: \.self) { k in
                Chip(text: names[k], on: value.wrappedValue == k, height: 44) { value.wrappedValue = k }
                    .accessibilityIdentifier("\(id).\(k)")
            }
        }
        .fixedSize()
    }

    private func panel(_ level: Int, height: CGFloat, _ now: TimeInterval) -> some View {
        let pal = inverted ? StudyPalette.inverted : StudyPalette.light
        return Canvas { g, size in
            g.fill(Path(CGRect(origin: .zero, size: size)), with: .color(pal.ground))
            let k = Ink(level: level)
            switch study {
            case 0: scoreStudy(g, size, k, pal, now)
            case 1: processStudy(g, size, k, pal, now)
            default: ensembleStudy(g, size, k, pal, now)
            }
            g.draw(Text(Ink.names[level].uppercased()).font(Typeface.text(10, .medium)).foregroundColor(pal.gray),
                   at: CGPoint(x: size.width - 16, y: size.height - 14), anchor: .trailing)
        }
        .frame(height: height)
        .accessibilityElement()
        .accessibilityLabel("\(Self.studies[study]), \(Ink.names[level].lowercased()) ink")
        .accessibilityIdentifier("study.panel.\(level)")
    }

    private func caption(_ g: GraphicsContext, _ text: String, _ at: CGPoint, _ pal: StudyPalette) {
        g.draw(Text(text).font(Typeface.text(11)).foregroundColor(pal.gray), at: at, anchor: .leading)
    }

    // --- A: the graphic score --------------------------------------------------------------------------------------
    // The melody across time on its tonic axis (a long fine line, edge to edge). The contour is a line of ink that
    // swells toward the emphasised notes; each note a point sized by its emphasis; a sustained note a band whose mass
    // grows with its length and weight. The phrase's cycle is a ring the axis runs to: its black arc is how far the
    // phrase has gone round this time; fine rings within, how many times it has come round as it is. The previous
    // version stays as a grey afterimage. One long vertical: the next bar line, where any change will land.
    private func scoreStudy(_ g: GraphicsContext, _ size: CGSize, _ k: Ink, _ pal: StudyPalette, _ now: TimeInterval) {
        let lane = model.lanes[0]
        guard let p = lane.shown, p.length > 0 else { return }
        let W = size.width, H = size.height
        let prev = lane.history.last.flatMap { $0 != lane.phrase ? $0 : nil }
        let degs = (p.notes + (prev?.notes ?? [])).map(\.degree)
        let lo = (degs.min() ?? 0) - 2, hi = (degs.max() ?? 7) + 2
        let rows = max(9, hi - lo)
        let n = max(1, Sequencer.scaleSteps(seq.state.scale).count)
        let mid = Double(lo + hi) / 2
        let axis = Int((mid / Double(n)).rounded()) * n
        let x0 = W * 0.05, x1 = W * 0.60
        let top = H * 0.1, bot = H * 0.9
        func x(_ t: Double) -> CGFloat { x0 + CGFloat(t / Double(p.length)) * (x1 - x0) }
        func y(_ d: Double) -> CGFloat { bot - CGFloat((d - Double(lo) + Double(rows - (hi - lo)) / 2) / Double(rows)) * (bot - top) }
        let ay = y(Double(axis))
        let ring = CGPoint(x: W * 0.79, y: ay), R = min(H * 0.3, W * 0.12)
        let ph = lanePlayhead(seq, lane, at: now)
        let seed = UInt32(truncatingIfNeeded: p.shape &+ p.surface &+ UInt32(p.notes.count))
        // the axis, edge to edge
        k.line(g, CGPoint(x: 0, y: ay), CGPoint(x: W, y: ay), width: 1.1 + CGFloat(k.mass) * 0.5, pal.ink, seed: 101)
        // the next bar line
        if let ph {
            let t = ph * Double(p.length), bar = Double(max(Phrase.tpq, p.bar))
            var nb = (t / bar).rounded(.up) * bar; if nb >= Double(p.length) { nb = 0 }
            k.line(g, CGPoint(x: x(nb), y: H * 0.04), CGPoint(x: x(nb), y: H * 0.96), width: 0.6, pal.gray, seed: 202)
        }
        // the afterimage of what was
        if let prev {
            let pts = prev.notes.map { CGPoint(x: x(Double($0.at)), y: y(Double($0.degree) + Double($0.alter) * 0.5)) }
            if pts.count > 1 { let (sp, sw) = Ink.sampled(pts, Array(repeating: 0.7, count: pts.count)); k.stroke(g, sp, widths: sw, pal.gray.opacity(0.6), seed: seed &+ 5) }
            for (i, q) in pts.enumerated() { k.disc(g, q, 1.8, pal.gray, seed: seed &+ UInt32(i) &+ 300) }
        }
        // the notes: stems, bands, then the contour line, then the points
        let em = p.notes.map { emphasis($0, bar: p.bar) }
        let emMax = max(1, em.max() ?? 1)
        let pts = p.notes.map { CGPoint(x: x(Double($0.at)), y: y(Double($0.degree) + Double($0.alter) * 0.5)) }
        for (i, nt) in p.notes.enumerated() {
            let q = pts[i]
            k.line(g, q, CGPoint(x: q.x, y: ay), width: 0.45, pal.gray.opacity(0.7), seed: seed &+ UInt32(i) &+ 400)
            let end = x(Double(nt.at) + Double(nt.len) * Double(max(100, nt.gate)) / 1000)
            let sustain = min(1, Double(nt.len) / Double(Phrase.tpq * 2))
            let hb = 2 + CGFloat(k.mass) * 12 * CGFloat(sustain) * em[i] / emMax
            if end - q.x > 3 { k.line(g, q, CGPoint(x: end, y: q.y), width: hb, pal.ink, seed: seed &+ UInt32(i) &+ 500, struck: true) }
        }
        var runs: [[Int]] = [[]]
        for i in p.notes.indices {
            if i > 0, p.notes[i].at - (p.notes[i - 1].at + p.notes[i - 1].len) >= Phrase.tpq { runs.append([]) }
            runs[runs.count - 1].append(i)
        }
        for (r, run) in runs.enumerated() where run.count > 1 {
            let ws = run.map { 1.1 + CGFloat(k.swell) * 2.4 * em[$0] / emMax }
            let (sp, sw) = Ink.sampled(run.map { pts[$0] }, ws)
            k.stroke(g, sp, widths: sw, pal.ink, seed: seed &+ UInt32(r) &+ 600)
        }
        for (i, q) in pts.enumerated() { k.disc(g, q, em[i] * 1.15, pal.ink, seed: seed &+ UInt32(i) &+ 700) }
        // the cycle: the arc gone round, and the rounds before
        let s = seq.state
        let cycles = s.voices.indices.contains(lane.voice) ? s.voices[lane.voice].cycles : 0
        if heard.phrase != p { heard.phrase = p; heard.cyclesAt = cycles }
        let rounds = max(0, cycles - heard.cyclesAt)
        k.circle(g, ring, R, width: 1, pal.ink, seed: 800)
        let heavy = R * CGFloat([0.16, 0.22, 0.32][k.level])
        k.arc(g, ring, R, from: 0, to: max(0.002, ph ?? 1), width: heavy, pal.ink, seed: 801)
        for j in 0..<min(7, rounds) {
            let rr = R - heavy / 2 - 10 - CGFloat(j) * 7
            guard rr > 8 else { break }
            k.circle(g, ring, rr, width: 0.6, pal.ink.opacity(0.7), seed: 810 &+ UInt32(j))
        }
        // the play position: the one vermilion mark
        if let ph { k.disc(g, CGPoint(x: x(ph * Double(p.length)), y: ay), 4.5, pal.accent, seed: 900) }
        caption(g, "Melody · \(p.bars) bar\(p.bars == 1 ? "" : "s") · \(p.notes.count) notes" + (rounds > 0 ? " · heard \(rounds)× as it is" : ""), CGPoint(x: 16, y: H - 14), pal)
    }

    // --- B: the living process -------------------------------------------------------------------------------------
    // Phase as an orbit: the phrase on the outer circle, its copy on the inner, turned by how far ahead it actually
    // is; the black arc between them is that displacement, its mass growing as they part. Where a note of the copy
    // meets a note of the phrase, a line crosses between the circles. The vermilion radius is the play position.
    // Beside it, the additive process as a growing form: each stage a line of bands, the stage playing heavy, those
    // heard before fine, those to come only as points.
    private func processStudy(_ g: GraphicsContext, _ size: CGSize, _ k: Ink, _ pal: StudyPalette, _ now: TimeInterval) {
        let W = size.width, H = size.height
        let s = seq.state
        let phasePlayer = model.players.first { $0.technique == .phase }
        let pv = phasePlayer.flatMap { model.voices($0, seq).first }
        let source = phasePlayer.flatMap { model.plays($0.source) } ?? model.lanes[0].shown
        let v = pv.flatMap { s.voices.indices.contains($0) ? s.voices[$0] : nil }
        let offset = v?.phaseOffset ?? 0
        let c0 = CGPoint(x: W * 0.27, y: H * 0.5), R1 = min(H * 0.42, W * 0.22), R2 = R1 * 0.64
        if let p = source, p.length > 0 {
            let steps = Double(max(1, p.length / (Phrase.tpq / 4)))
            func at(_ step: Double, _ r: CGFloat) -> CGPoint {
                let a = step / steps * 2 * .pi - .pi / 2
                return CGPoint(x: c0.x + r * CGFloat(cos(a)), y: c0.y + r * CGFloat(sin(a)))
            }
            func wrap(_ x: Double) -> Double { let m = x.truncatingRemainder(dividingBy: steps); return m < 0 ? m + steps : m }
            let lead = p.notes.map { Double($0.at) / Double(Phrase.tpq / 4) }
            let copy = lead.map { wrap($0 + offset) }
            k.circle(g, c0, R1, width: 1.1 + CGFloat(k.mass) * 5, pal.ink, seed: 1001)
            k.circle(g, c0, R2, width: 0.8 + CGFloat(k.mass) * 1.2, pal.ink.opacity(0.8), seed: 1002)
            k.line(g, CGPoint(x: 0, y: c0.y), CGPoint(x: c0.x + R1 * 1.35, y: c0.y), width: 0.5, pal.gray, seed: 1003)
            // the displacement, as mass
            let frac = max(-1, min(1, offset / steps))
            let Rm = (R1 + R2) / 2, wm = (R1 - R2) * CGFloat([0.35, 0.5, 0.72][k.level])
            if abs(frac) > 0.002 { k.arc(g, c0, Rm, from: min(0, frac), to: max(0, frac), width: wm, pal.ink, seed: 1004) }
            // where they meet
            for (i, q) in copy.enumerated() {
                if let j = lead.firstIndex(where: { abs($0 - q) < 0.13 || abs($0 - q) > steps - 0.13 }) {
                    k.line(g, at(q, R2), at(lead[j], R1), width: 0.7, pal.ink, seed: 1100 &+ UInt32(i))
                }
            }
            let em = p.notes.map { emphasis($0, bar: p.bar) }
            for (i, _) in p.notes.enumerated() {
                let r = em[i] * 0.85 + CGFloat(k.mass) * 2
                k.disc(g, at(lead[i], R1), r, pal.ink, seed: 1200 &+ UInt32(i))
                let q = at(copy[i], R2)
                k.disc(g, q, r * 0.8 + 1.5, pal.ground, seed: 1300 &+ UInt32(i))
                k.circle(g, q, r * 0.8, width: 1.2, pal.ink, seed: 1400 &+ UInt32(i))
            }
            if let ph = pv.flatMap({ voicePlayhead(seq, $0, at: now) }) ?? lanePlayhead(seq, model.lanes[0], at: now) {
                k.line(g, c0, at(ph * steps, R1 * 1.12), width: 1.2, pal.accent, seed: 1500)
            }
            k.disc(g, c0, 3, pal.ink, seed: 1501)
            caption(g, phasePlayer == nil ? "Phase · no phase player: the copy rests on the phrase"
                    : "Phase · " + PhasePanel.offset(offset).lowercased() + (v.map { " · " + PhasePanel.state($0).lowercased() } ?? ""),
                    CGPoint(x: 16, y: H - 14), pal)
        }
        // growth
        let li = model.lanes.indices.first { model.lanes[$0].process.kind != .none }
        var pr = li.map { model.lanes[$0].process } ?? ComposeModel.Process()
        guard let base = li.flatMap({ model.lanes[$0].phrase }) ?? model.lanes[0].phrase else { return }
        if li == nil { pr.kind = .cells; pr.level = 0 }
        let range = pr.range(base)
        let rows = range.map { l -> Phrase in var x = pr; x.level = l; return x.apply(base) }
        guard !rows.isEmpty else { return }
        let gx0 = W * 0.58, gx1 = W * 0.97, gy0 = H * 0.1, gy1 = H * 0.86
        let step = min(26, (gy1 - gy0) / CGFloat(max(1, rows.count)))
        let longest = Double(max(1, rows.map(\.length).max() ?? 1))
        let now0 = pr.level - range.lowerBound
        let ph = li.flatMap { lanePlayhead(seq, model.lanes[$0], at: now) }
        for (r, row) in rows.enumerated() {
            let yy = gy0 + CGFloat(r) * step + step / 2
            let scale = (gx1 - gx0) / CGFloat(pr.kind == .cells ? longest : Double(max(1, row.length)))
            let rseed = UInt32(2000 + r * 37)
            if r < now0 {
                k.line(g, CGPoint(x: gx0, y: yy), CGPoint(x: gx0 + CGFloat(row.length) * scale, y: yy), width: 0.5, pal.gray, seed: rseed)
                for (i, n) in row.notes.enumerated() { k.disc(g, CGPoint(x: gx0 + CGFloat(n.at) * scale, y: yy), 1.4, pal.gray, seed: rseed &+ UInt32(i)) }
            } else if r == now0 {
                k.line(g, CGPoint(x: gx0, y: yy), CGPoint(x: gx0 + CGFloat(row.length) * scale, y: yy), width: 0.8, pal.ink, seed: rseed)
                for (i, n) in row.notes.enumerated() {
                    let a = CGPoint(x: gx0 + CGFloat(n.at) * scale, y: yy), b = CGPoint(x: gx0 + CGFloat(n.at + n.len) * scale - 2, y: yy)
                    k.line(g, a, b, width: 5 + CGFloat(k.mass) * 7, pal.ink, seed: rseed &+ UInt32(i) &+ 50, struck: true)
                }
                if let ph { k.disc(g, CGPoint(x: gx0 + CGFloat(ph) * CGFloat(row.length) * scale, y: yy - 11), 3.5, pal.accent, seed: 2999) }
            } else {
                for (i, n) in row.notes.enumerated() { k.disc(g, CGPoint(x: gx0 + CGFloat(n.at) * scale, y: yy), 1.1, pal.ink.opacity(0.55), seed: rseed &+ UInt32(i)) }
            }
        }
        caption(g, (li == nil ? "Grow cells on the melody, as it would go · " : "\(pr.kind.name) · ") + "stage \(pr.level), from \(range.lowerBound) to \(range.upperBound)",
                CGPoint(x: gx0, y: H - 14), pal)
    }

    // --- C: the ensemble -------------------------------------------------------------------------------------------
    // What each player actually played over the last two bars, drawn where and when it sounded: time across (the
    // two bars come round and are drawn over, the pass before left as an afterimage), pitch up. Each technique has
    // its own quality of line: the melody a substantial line; a second melody the same, lighter; the counter-line
    // a firm line of open points; the T-voice a fine line close beneath; canon and phase the melody's line again,
    // thinner and grey; harmony as sustained masses behind; ostinato short repeated strokes; a process fine points.
    // Where the melody and another line cross in pitch, an open circle marks the crossing.
    private func ensembleStudy(_ g: GraphicsContext, _ size: CGSize, _ k: Ink, _ pal: StudyPalette, _ now: TimeInterval) {
        let W = size.width, H = size.height
        let s = seq.state
        let win = window
        let pos = s.playing ? s.position(at: now) : heard.lastPos
        var start = floor(pos / win) * win - win                      // the last two bars heard whole
        let all0 = heard.notes.values.flatMap { $0 }
        if !all0.contains(where: { $0.start < start + win && $0.start >= start }) { start += win }   // none yet: what there is
        let pass = { (n: Heard.Note) in n.start >= start && n.start < start + win }
        let all = all0.filter(pass)
        guard !all.isEmpty else { caption(g, "Press Play: the ensemble is drawn as it plays", CGPoint(x: 16, y: H / 2), pal); return }
        let lo = Double((all.map(\.midi).min() ?? 48) - 2), hi = Double((all.map(\.midi).max() ?? 72) + 2)
        let x0 = W * 0.05, x1 = W * 0.95, top = H * 0.1, bot = H * 0.84
        func x(_ b: Double) -> CGFloat { x0 + CGFloat(max(0, min(1, (b - start) / win))) * (x1 - x0) }
        func y(_ m: Int) -> CGFloat { bot - CGFloat((Double(m) - lo) / max(1, hi - lo)) * (bot - top) }
        func endX(_ n: Heard.Note) -> CGFloat { x(min(n.end ?? pos, start + win)) }
        // time: a fine line beneath, the bar between the two
        k.line(g, CGPoint(x: 0, y: bot + 18), CGPoint(x: W, y: bot + 18), width: 0.6, pal.gray, seed: 3001)
        let mid = x0 + (x1 - x0) / 2
        k.line(g, CGPoint(x: mid, y: top - 14), CGPoint(x: mid, y: bot + 24), width: 0.5, pal.gray.opacity(0.7), seed: 3002)
        var melodyLine: [CGPoint] = []
        var others: [[CGPoint]] = []
        var labels: [CGRect] = []
        func label(_ text: String, _ at: CGPoint) {
            var r = CGRect(x: at.x + 6, y: at.y - 20, width: CGFloat(text.count) * 6.5 + 4, height: 14)
            while labels.contains(where: { $0.intersects(r) }) { r.origin.y -= 14 }
            labels.append(r)
            g.draw(Text(text).font(Typeface.text(11)).foregroundColor(pal.gray), at: CGPoint(x: r.minX, y: r.midY), anchor: .leading)
        }
        let order = model.players.sorted { a, b in a.technique == .harmony && b.technique != .harmony }   // masses first, behind
        for p in order {
            let cur = (heard.notes[p.id] ?? []).filter(pass).sorted { $0.start < $1.start }
            guard !cur.isEmpty else { continue }
            let sd = UInt32(truncatingIfNeeded: p.id &* 977)
            switch p.technique {
            case .harmony:
                // sustained harmony as mass: each chord a block from its lowest tone to its highest, for as long as it
                // sounds; its top voice the firm edge
                var groups: [[Heard.Note]] = []
                for n in cur { if let l = groups.last?.first, abs(l.start - n.start) < 0.06 { groups[groups.count - 1].append(n) } else { groups.append([n]) } }
                for (gi, gr) in groups.enumerated() {
                    guard let a = gr.map(\.midi).min(), let b = gr.map(\.midi).max() else { continue }
                    let xa = x(gr[0].start), xb = max(xa + 4, gr.map(endX).max() ?? xa + 4)
                    // a faint vertical tie from the lowest tone to the highest, each tone a struck band beneath it
                    k.line(g, CGPoint(x: xa, y: y(a)), CGPoint(x: xa, y: y(b)), width: 0.6 + CGFloat(k.mass), pal.gray, seed: sd &+ UInt32(gi) &+ 5)
                    for (ti, n) in gr.enumerated() {
                        let top = n.midi == b
                        k.line(g, CGPoint(x: xa, y: y(n.midi)), CGPoint(x: xb - 2, y: y(n.midi)),
                               width: (top ? 2.2 : 1.6) + CGFloat(k.mass) * (top ? 4 : 2.5),
                               pal.ink.opacity(top ? 0.7 : [0.28, 0.34, 0.42][k.level]), seed: sd &+ UInt32(gi * 8 + ti) &+ 10, struck: true)
                    }
                }
                if let f = groups.first?.first { label(p.name, CGPoint(x: x(f.start), y: y(groups[0].map(\.midi).max() ?? f.midi))) }
            case .ostinato:
                for (i, n) in cur.enumerated() {
                    k.line(g, CGPoint(x: x(n.start), y: y(n.midi)), CGPoint(x: max(x(n.start) + 5, min(endX(n), x(n.start) + 14)), y: y(n.midi)), width: 3, pal.ink, seed: sd &+ UInt32(i), struck: true)
                }
                label(p.name, CGPoint(x: x(cur[0].start), y: y(cur[0].midi)))
            default:
                let pts = cur.map { CGPoint(x: x($0.start), y: y($0.midi)) }
                let main = p.technique == .melody || p.technique == .second
                let follower = p.technique == .canon || p.technique == .phase
                let colour = follower ? pal.gray : (p.technique == .second ? pal.ink.opacity(0.75) : pal.ink)
                let w: CGFloat = main ? 1.6 + CGFloat(k.swell) * 0.8 : (p.technique == .counter ? 1.1 : (p.technique == .process ? 0.4 : 0.7))
                if pts.count > 1, p.technique != .process {
                    let (sp, sw) = Ink.sampled(pts, pts.indices.map { i in main ? w * (1 + CGFloat(k.swell) * 0.5 * CGFloat(i % 2)) : w })
                    k.stroke(g, sp, widths: sw, colour, seed: sd &+ 2)
                }
                for (i, n) in cur.enumerated() {
                    let q = pts[i]
                    if main, endX(n) - q.x > 6 { k.line(g, q, CGPoint(x: endX(n), y: q.y), width: 2 + CGFloat(k.mass) * 5, colour, seed: sd &+ UInt32(i) &+ 30, struck: true) }
                    switch p.technique {
                    case .counter:
                        k.disc(g, q, 4.2, pal.ground, seed: sd &+ UInt32(i))
                        k.circle(g, q, 3.6, width: 1.1, pal.ink, seed: sd &+ UInt32(i) &+ 60)
                    case .tvoice: k.disc(g, q, 2.2, pal.ink, seed: sd &+ UInt32(i))
                    case .process: k.disc(g, q, 1.8, pal.ink, seed: sd &+ UInt32(i))
                    default: k.disc(g, q, main ? 5 + CGFloat(k.mass) * 2 : 2.6, colour, seed: sd &+ UInt32(i))
                    }
                }
                if p.technique == .melody { melodyLine = pts } else if p.technique != .process && !follower { others.append(pts) }
                label(p.name, pts[0])
            }
        }
        // crossings: where the melody and another line pass through the same pitch at the same time
        if melodyLine.count > 1 {
            for (oi, line) in others.enumerated() where line.count > 1 {
                for i in 0..<(melodyLine.count - 1) {
                    for j in 0..<(line.count - 1) {
                        if let q = Self.cross(melodyLine[i], melodyLine[i + 1], line[j], line[j + 1]) {
                            k.disc(g, q, 5, pal.ground, seed: UInt32(oi * 1000 + i * 31 + j))
                            k.circle(g, q, 4.4, width: 1, pal.ink, seed: UInt32(oi * 1000 + i * 31 + j) &+ 7)
                        }
                    }
                }
            }
        }
        if s.playing {
            let ph = (pos - floor(pos / win) * win) / win
            k.disc(g, CGPoint(x: x0 + CGFloat(ph) * (x1 - x0), y: bot + 18), 4, pal.accent, seed: 3999)
        }
        caption(g, "The ensemble as it played · the last two bars, drawn whole", CGPoint(x: 16, y: H - 14), pal)
    }

    static func cross(_ a: CGPoint, _ b: CGPoint, _ c: CGPoint, _ d: CGPoint) -> CGPoint? {
        let r = CGPoint(x: b.x - a.x, y: b.y - a.y), s = CGPoint(x: d.x - c.x, y: d.y - c.y)
        let den = r.x * s.y - r.y * s.x
        guard abs(den) > 0.0001 else { return nil }
        let t = ((c.x - a.x) * s.y - (c.y - a.y) * s.x) / den
        let u = ((c.x - a.x) * r.y - (c.y - a.y) * r.x) / den
        guard t > 0.02, t < 0.98, u > 0.02, u < 0.98 else { return nil }
        return CGPoint(x: a.x + t * r.x, y: a.y + t * r.y)
    }
}

/// The classic shell's fine outline round a control; the ink shell draws none (rules, not boxes).
struct Boxed: ViewModifier {
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    func body(content: Content) -> some View { content.overlay(Rectangle().strokeBorder(ink ? Color.clear : c.rule, lineWidth: 1)) }
}

// MARK: Interference (docs/INTERFERENCE.md)

/// A coincidence player, open: the two players it listens to, what it plays where they meet, and their rhythms
/// drawn as cycles, with the points where they coincide. A cycle that can move (a phasing copy, an ostinato) is
/// dragged sideways, or moved a sixteenth at a time; the meetings move with it.
private struct CoincidencePanel: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        if let p = model.player(id) {
            let others = model.players.filter { $0.id != id && $0.technique != .coincide }
            VStack(alignment: .leading, spacing: 18) {
                HStack(alignment: .top, spacing: 24) {
                    group("Listens to") {
                        ForEach(others) { s in
                            Chip(text: s.name, on: p.source == s.id) {
                                model.set(id, seq) { q in if q.source2 == s.id { q.source2 = q.source }; q.source = s.id }
                            }
                        }
                    }
                    group("and") {
                        ForEach(others) { s in
                            Chip(text: s.name, on: p.source2 == s.id) {
                                model.set(id, seq) { q in if q.source == s.id { q.source = q.source2 ?? 0 }; q.source2 = s.id }
                            }
                        }
                    }
                }
                HStack(alignment: .top, spacing: 24) {
                    group("Where they meet it plays") {
                        ForEach(Player.meetPitches.indices, id: \.self) { k in
                            Chip(text: Player.meetPitches[k], on: p.meetPitch == k) { model.set(id, seq) { $0.coPitch = k } }
                        }
                    }
                    group("They meet") {
                        Chip(text: "Together", on: !p.near) { model.set(id, seq) { $0.coNear = false } }
                        Chip(text: "Within a 32nd", on: p.near) { model.set(id, seq) { $0.coNear = true } }
                    }
                }
                if let b = p.source2, b != p.source, model.player(b) != nil {
                    InterferenceField(id: id)
                } else {
                    Text(others.count < 2 ? "Add a second player to listen to: a phasing copy or an ostinato can be moved against the melody."
                                          : "Choose two different players.")
                        .font(Typeface.text(14)).foregroundStyle(c.quiet)
                        .accessibilityIdentifier("interference.summary")
                }
            }
        }
    }

    private func group<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 6) { content() }.fixedSize()
        }
    }
}

/// Two cycles and where they meet: A and B as rows of onsets over the span in which they line up again (at most
/// four bars), bar lines faint, each meeting a vertical line through both rows and a mark on the third row, which
/// is what the coincidence player sounds. Every mark is an onset that is heard.
struct InterferenceField: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var dragRow: Int?             // 0 A, 1 B, −1 a drag that moves nothing
    @State private var dragDX: CGFloat = 0

    struct Row { let id: Int; let name: String; let cycle: (onsets: [Double], length: Int)?; let movable: Bool }
    struct Layout {
        let span: Int                            // sixteenths drawn
        let period: Int?                         // sixteenths until both cycles line up again
        let a: [Double], b: [Double]             // onsets within the span
        let meetings: [Double]
    }

    static func lcm(_ a: Int, _ b: Int) -> Int {
        func gcd(_ x: Int, _ y: Int) -> Int { y == 0 ? x : gcd(y, x % y) }
        return a / max(1, gcd(a, b)) * b
    }
    /// The onsets of each cycle over the span, each moved later by its shift; the meetings within the tolerance.
    static func layout(_ ra: (onsets: [Double], length: Int)?, _ rb: (onsets: [Double], length: Int)?,
                       shift: (Int, Int), near: Bool) -> Layout {
        let la = ra?.length, lb = rb?.length
        let period = la.flatMap { a in lb.map { lcm(a, $0) } }
        let span = min(64, period ?? max(la ?? 16, lb ?? 16, 16))
        func spread(_ r: (onsets: [Double], length: Int)?, _ s: Int) -> [Double] {
            guard let r, r.length > 0 else { return [] }
            let l = Double(r.length)
            var out: [Double] = []
            for k in 0..<Int((Double(span) / l).rounded(.up)) {
                for x in r.onsets {
                    var m = (x + Double(s)).truncatingRemainder(dividingBy: l)
                    if m < 0 { m += l }
                    let t = m + Double(k) * l
                    if t < Double(span) - 1e-9 { out.append(t) }
                }
            }
            return out.sorted()
        }
        let a = spread(ra, shift.0), b = spread(rb, shift.1)
        let tol = near ? 0.5 : 0.01
        var used = Set<Int>(), meet: [Double] = []
        for x in a {
            if let j = b.indices.first(where: { !used.contains($0) && abs(b[$0] - x) <= tol }) {
                used.insert(j)
                meet.append(max(x, b[j]))
            }
        }
        return Layout(span: span, period: period, a: a, b: b, meetings: meet)
    }
    static func span(_ s: Int) -> String {
        if s % 16 == 0 { let b = s / 16; return b == 1 ? "every bar" : "every \(b) bars" }
        return "every \(s) sixteenths"
    }
    static func summary(_ l: Layout, near: Bool) -> String {
        guard let period = l.period else { return "One of them makes its rhythm as it plays: their meetings are heard, not drawn." }
        let n = l.meetings.count
        if n == 0 { return near ? "They never come within a thirty-second of each other here." : "They never meet here." }
        let times = n == 1 ? "once" : n == 2 ? "twice" : "\(n) times"
        return period > l.span ? "They meet \(times) in the first four bars, and line up again \(span(period))."
                               : "They meet \(times), \(span(period))."
    }

    var body: some View {
        if let p = model.player(id), let b = p.source2 {
            let rows = [Row(id: p.source, name: model.player(p.source)?.name ?? "Melody", cycle: model.rhythm(p.source, seq), movable: model.canShift(p.source)),
                        Row(id: b, name: model.player(b)?.name ?? "", cycle: model.rhythm(b, seq), movable: model.canShift(b))]
            GeometryReader { geo in
                let w = geo.size.width
                let probe = Self.layout(rows[0].cycle, rows[1].cycle, shift: (0, 0), near: p.near)
                let unit = w / CGFloat(max(1, probe.span))
                let n = dragRow.map { $0 >= 0 ? Int((dragDX / unit).rounded()) : 0 } ?? 0
                let l = Self.layout(rows[0].cycle, rows[1].cycle, shift: (dragRow == 0 ? n : 0, dragRow == 1 ? n : 0), near: p.near)
                let ys: [CGFloat] = [44, 116, 188]
                Canvas { g, size in draw(g, size, l, rows, ys, p, n) }
                    .contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: 6)
                        .onChanged { v in
                            if dragRow == nil {
                                let r = abs(v.startLocation.y - ys[0]) < abs(v.startLocation.y - ys[1]) ? 0 : 1
                                dragRow = rows[r].movable && abs(v.translation.width) >= abs(v.translation.height) ? r : -1
                            }
                            if (dragRow ?? -1) >= 0 { dragDX = v.translation.width }
                        }
                        .onEnded { _ in
                            if let r = dragRow, r >= 0, n != 0 { model.shift(rows[r].id, by: n, seq) }
                            dragRow = nil; dragDX = 0
                        })
                    .accessibilityElement()
                    .accessibilityLabel("Interference: \(rows[0].name) and \(rows[1].name) as cycles, and where they meet")
                    .accessibilityValue(Self.summary(l, near: p.near))
                    .accessibilityIdentifier("interference.field")
            }
            .frame(height: 214)
            let l = Self.layout(rows[0].cycle, rows[1].cycle, shift: (0, 0), near: p.near)
            HStack(alignment: .firstTextBaseline, spacing: 18) {
                Text(Self.summary(l, near: p.near)).font(Typeface.text(15)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("interference.summary")
                Spacer()
                if let r = rows.last(where: \.movable) {
                    Text("Move \(r.name)").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    move("Earlier", "interference.earlier") { model.shift(r.id, by: -1, seq) }
                    move("Later", "interference.later") { model.shift(r.id, by: 1, seq) }
                }
            }
        }
    }

    private func move(_ name: String, _ ident: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minWidth: 44, minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(ident)
    }

    private func draw(_ g: GraphicsContext, _ size: CGSize, _ l: Layout, _ rows: [Row], _ ys: [CGFloat], _ p: Player, _ n: Int) {
        let left: CGFloat = 8, right = size.width - 8
        func x(_ t: Double) -> CGFloat { left + CGFloat(t / Double(max(1, l.span))) * (right - left) }
        // bar lines, faint
        for s in stride(from: 0, through: l.span, by: 16) {
            var bar = Path(); bar.move(to: CGPoint(x: x(Double(s)), y: ys[0] - 12)); bar.addLine(to: CGPoint(x: x(Double(s)), y: ys[2] + 8))
            g.stroke(bar, with: .color(c.rule), style: StrokeStyle(lineWidth: 1, dash: [2, 4]))
        }
        // the rows
        for (k, y) in ys.enumerated() {
            var line = Path(); line.move(to: CGPoint(x: left, y: y)); line.addLine(to: CGPoint(x: right, y: y))
            g.stroke(line, with: .color(c.rule), lineWidth: 1)
            let caption: Text
            if k < 2 {
                let r = rows[k]
                var t = Text("\(k == 0 ? "A" : "B") / \(r.name.uppercased())").foregroundColor(c.quiet)
                if let cy = r.cycle { t = t + Text("  ·  \(Set(cy.onsets.map { Int($0.rounded()) }).count) NOTES IN \(cy.length) SIXTEENTHS").foregroundColor(c.quiet) }
                else { t = t + Text("  ·  MADE AS IT PLAYS").foregroundColor(c.quiet) }
                if r.movable { t = t + Text(dragRow == k && n != 0 ? String(format: "  ·  %+d", n) : "  ·  DRAG").foregroundColor(dragRow == k && n != 0 ? c.accent : c.quiet) }
                caption = t
            } else {
                caption = Text("\(p.name.uppercased()) / POINTS OF COINCIDENCE").foregroundColor(c.accent)
            }
            g.draw(caption.font(Typeface.text(11)).tracking(1.4), at: CGPoint(x: left, y: y - 26), anchor: .leading)
        }
        // the meetings: a line through every row, a ring on B, a mark on the third row
        for m in l.meetings {                                 // broken where the captions are
            var v = Path()
            for (a, b) in [(ys[0] - 12, ys[1] - 36), (ys[1] - 16, ys[2] - 36), (ys[2] - 16, ys[2] + 12)] {
                v.move(to: CGPoint(x: x(m), y: a)); v.addLine(to: CGPoint(x: x(m), y: b))
            }
            g.stroke(v, with: .color(c.accent), lineWidth: 1.2)
        }
        func dot(_ t: Double, _ y: CGFloat, _ r: CGFloat, _ col: Color) {
            g.fill(Path(ellipseIn: CGRect(x: x(t) - r, y: y - r, width: 2 * r, height: 2 * r)), with: .color(col))
        }
        for t in l.a { dot(t, ys[0], 6, c.ink) }
        for t in l.b { dot(t, ys[1], 6, c.ink) }
        for m in l.meetings {
            let r: CGFloat = 11
            g.stroke(Path(ellipseIn: CGRect(x: x(m) - r, y: ys[1] - r, width: 2 * r, height: 2 * r)), with: .color(c.accent), lineWidth: 1.2)
            dot(m, ys[2], 4.5, c.ink)
        }
    }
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
        static func == (a: Section, b: Section) -> Bool {
            a.id == b.id && a.name == b.name && a.from == b.from && a.bars == b.bars && a.transition == b.transition && a.way == b.way
                && a.saved.players.count == b.saved.players.count && a.saved.tempo == b.saved.tempo && a.saved.beats == b.saved.beats
                && a.saved.tonic == b.saved.tonic && a.saved.scale == b.saved.scale && a.territory == b.territory
        }
        var beats: Int { saved.beats ?? 4 }
        var tempo: Int { Int((saved.tempo ?? 80).rounded()) }
        @MainActor var key: String { "\(ComposeModel.noteName(saved.tonic ?? 9)) \(Sequencer.scaleName(ComposeModel.scaleIndex(saved.scale ?? "aeolian") ?? 0).lowercased())" }
        /// What it holds, in a line.
        @MainActor var summary: String { "\(key)  ·  \(tempo) bpm  ·  \(beats)/4  ·  \(saved.players.count) player\(saved.players.count == 1 ? "" : "s")" }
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
    private static func strip(_ s: Saved) -> Saved { var t = s; t.form = nil; t.formEnd = nil; t.arrangements = nil; return t }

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
        static func == (a: Arrangement, b: Arrangement) -> Bool { a.id == b.id && a.name == b.name && a.date == b.date }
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
        return j < 0 || j == i || form[j].beats != form[i].beats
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
            let leaving = players.filter { p in p.technique != .melody && !target.contains { same($0, p) } }.map(\.id)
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
            meterChanged = true                                                      // on arrival: every line given again
            meterKey = (homeTonic, Self.scaleIndex(homeScale) ?? 0)
            sectionTempo = s.tempo
            let json = ensembleJSON()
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
    func playForm(_ seq: Sequencer) {
        guard !form.isEmpty else { return }
        if seq.state.playing { seq.stop() }
        goToSection(0, seq)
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

/// Form, the third stage: saved arrangements in order as sections, each with its length and its way into the next.
struct FormView: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var renaming: Int?
    @State private var newName = ""

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                StageHeading(page: .form)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18)
                if model.arrangements.isEmpty {
                    VStack(alignment: .leading, spacing: 10) {
                        Text("This piece has no arrangement yet. A section is made from one.")
                            .font(Typeface.text(17)).foregroundStyle(c.ink)
                            .accessibilityIdentifier("form.needs")
                        Text("Set the players on Arrange, then Keep as an arrangement… Keep each arrangement the piece moves through.")
                            .font(Typeface.text(15)).foregroundStyle(c.quiet)
                        word("Arrange →", id: "form.toArrange") { app.page = .arrange }
                    }
                    .padding(.top, 22)
                } else {
                    if model.form.isEmpty {
                        Text("No sections yet. Add the first from one of the piece’s arrangements.")
                            .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.top, 22)
                    }
                    ForEach(Array(model.form.enumerated()), id: \.element.id) { i, s in
                        row(i, s)
                        Rectangle().fill(c.rule).frame(height: 1)
                    }
                    adding.padding(.top, 22)
                    if !model.form.isEmpty {
                        HStack(spacing: 6) {
                            Text("After the last section").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.trailing, 8)
                            Chip(text: "Stay on it", on: model.formEnd == .stay) { model.formEnd = .stay }
                            Chip(text: "Again from the first", on: model.formEnd == .again) { model.formEnd = .again }
                            Spacer()
                            word("Play it on Perform →", id: "form.toPerform") { app.page = .perform }
                        }
                        .padding(.top, 18)
                    }
                }
            }
            .padding(.horizontal, 48).padding(.top, 22).padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .fullScreenCover(isPresented: Binding(get: { model.territoryOpen != nil }, set: { if !$0 && model.territoryOpen != nil { model.territoryBack(seq) } })) {
            TerritoryView().environmentObject(seq).environmentObject(model)
        }
        .ask(Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } }), palette: c) {
            Ask(title: "Rename the section", field: $newName,
                choices: [.init(label: "Rename") { if let i = renaming { model.renameSection(i, newName) } }])
        }
    }

    private var adding: some View {
        HStack(spacing: 6) {
            Text("Add a section from").font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.trailing, 8)
            ForEach(model.arrangements) { p in
                Button { model.addSection(from: p) } label: {
                    Text("+ \(p.name)").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).padding(.horizontal, 8).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Add a section from \(p.name)")
                .accessibilityIdentifier("form.add.\(p.name)")
            }
            Spacer()
        }
    }

    private func row(_ i: Int, _ s: ComposeModel.Section) -> some View {
        let playing = model.sectionPlaying == i
        return VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("\(i + 1)").font(Typeface.number(17)).foregroundStyle(c.quiet)
                Button { newName = s.name; renaming = i } label: {
                    Text(s.name).font(Typeface.title(24)).foregroundStyle(c.ink)
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Section \(i + 1): \(s.name)")
                .accessibilityHint("Rename it")
                .accessibilityIdentifier("form.section.\(i)")
                if playing { Text("playing").font(Typeface.text(13, .medium)).foregroundStyle(c.ink) }
                Text(s.summary).font(Typeface.text(14)).foregroundStyle(c.quiet)
                Text("from \(s.from)").font(Typeface.text(13)).foregroundStyle(c.quiet)
                Spacer()
                word("Earlier", id: "form.earlier.\(i)", quiet: true) { model.moveSection(i, by: -1) }.disabled(i == 0)
                word("Later", id: "form.later.\(i)", quiet: true) { model.moveSection(i, by: 1) }.disabled(i == model.form.count - 1)
                word("Remove", id: "form.remove.\(i)", quiet: true) { model.removeSection(i, seq) }
            }
            HStack(alignment: .center, spacing: 22) {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Length").font(Typeface.text(12)).foregroundStyle(c.quiet)
                    HStack(spacing: 4) {
                        step("minus", "Fewer bars in \(s.name)", s.bars > 1) { model.setSectionBars(i, s.bars - (s.bars > 8 ? 4 : 1)) }
                        Text(s.bars == 0 ? "until moved on" : "\(s.bars) bar\(s.bars == 1 ? "" : "s")").font(Typeface.number(17)).foregroundStyle(c.ink)
                            .frame(minWidth: 70).accessibilityIdentifier("form.bars.\(i)")
                        step("plus", "More bars in \(s.name)", true) { model.setSectionBars(i, s.bars == 0 ? 8 : s.bars + (s.bars >= 8 ? 4 : 1)) }
                        Chip(text: "Until moved on", on: s.bars == 0) { model.setSectionBars(i, s.bars == 0 ? 8 : 0) }
                    }
                }
                VStack(alignment: .leading, spacing: 4) {
                    Text("Into the next").font(Typeface.text(12)).foregroundStyle(c.quiet)
                    HStack(spacing: 4) {
                        if model.after(i) == nil {
                            Text("The end").font(Typeface.text(15)).foregroundStyle(c.quiet).frame(minHeight: 44)
                        } else {
                            ForEach(ComposeModel.transitions, id: \.self) { b in
                                Chip(text: b == 0 ? "Cut" : "Over \(b) bar\(b == 1 ? "" : "s")", on: s.transition == b) { model.setTransition(i, b) }
                                    .accessibilityIdentifier("form.into.\(i).\(b)")
                            }
                        }
                    }
                    if model.after(i) != nil && s.transition > 0 {
                        HStack(spacing: 4) {
                            ForEach(ComposeModel.Way.allCases, id: \.self) { w in
                                if !(w == .crossfade && model.cutOnly(i)) {
                                    Chip(text: w.name, on: (s.way ?? .crossfade) == w) { model.setWay(i, w) }
                                        .accessibilityIdentifier("form.way.\(i).\(w.rawValue)")
                                }
                            }
                        }
                        Text(model.way(i).map { "\($0.name): \($0.meaning)" } ?? "A cut at the bar line (the meter changes; a crossfade needs the same meter)")
                            .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                            .accessibilityIdentifier("form.way.\(i).meaning")
                    }
                }
                Spacer()
            }
            HStack(spacing: 18) {
                if model.source(of: s) != nil {
                    word("Take again from \(s.from)", id: "form.again.\(i)", quiet: true) { model.takeAgain(i) }
                }
                word("Enter its territory", id: "form.territory.\(i)") { model.enterTerritory(i, seq) }
                DepartureGlyph(territory: s.territory)
                word("Hear it in context", id: "form.context.\(i)", quiet: true) { model.hearInContext(i, seq) }
                word("Take what plays now", id: "form.now.\(i)", quiet: true) { model.takeNow(i) }
                Spacer()
            }
        }
        .padding(.vertical, 16)
    }

    private func step(_ icon: String, _ label: String, _ enabled: Bool, _ f: @escaping () -> Void) -> some View {
        Button(action: f) { Image(systemName: icon).frame(width: 40, height: 44).contentShape(Rectangle()) }
            .buttonStyle(.plain).foregroundStyle(c.quiet).disabled(!enabled).accessibilityLabel(label)
    }
    private func word(_ text: String, id: String, quiet: Bool = false, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(text).font(Typeface.text(15, quiet ? .regular : .medium)).foregroundStyle(quiet ? c.quiet : c.ink)
                .frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
    }
}

/// On Perform: the sections in order, the one playing marked, the one asked for in vermilion until it lands.
/// Tap a section to go to it at the next bar line; Next section; From the first.
struct SectionStrip: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline, spacing: 18) {
                Text("Sections").font(Typeface.text(17, .medium)).foregroundStyle(c.ink)
                Text(where_).font(Typeface.text(14)).foregroundStyle(model.sectionGoing != nil ? c.accent : c.quiet)
                    .accessibilityIdentifier("sections.where")
                Spacer()
                Button { model.playForm(seq) } label: {
                    Text("From the first").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("sections.first")
                Button { model.nextSection(seq) } label: {
                    Text("Next section →").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("sections.next")
                .disabled(model.sectionPlaying.map { model.after($0) == nil } ?? false)
            }
            HStack(spacing: 18) {
                ForEach(Array(model.form.enumerated()), id: \.element.id) { i, s in
                    let on = model.sectionPlaying == i, going = model.sectionGoing == i
                    Button { model.goToSection(i, seq) } label: {
                        Text(s.name).font(Typeface.text(16, on ? .semibold : .regular))
                            .foregroundStyle(going ? c.accent : (on ? c.ink : c.quiet))
                            .frame(minHeight: 44)
                            .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : (going ? c.accent : .clear)).frame(height: 1.5).offset(y: -4) }
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("sections.\(i)")
                    .accessibilityAddTraits(on ? .isSelected : [])
                    .accessibilityValue(on ? "playing" : (going ? "next, at the bar line" : ""))
                }
                Spacer()
                Button { app.page = .form } label: {
                    Text("Set on Form").font(Typeface.text(13)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
            }
        }
    }

    private var where_: String {
        if let g = model.sectionGoing, model.form.indices.contains(g) {
            let to = model.form[g].name
            switch model.transit {
            case let w? where w.way == .dissolve:
                return w.queue.isEmpty ? "To \(to): dissolving, at the bar line" : "To \(to): dissolving, \(w.queue.count) still to leave"
            case let w? where w.way == .suspend:
                return w.arrived ? "To \(to): suspended, \(max(1, w.wait)) bar\(w.wait == 1 ? "" : "s")" : "To \(to): suspended from the bar line"
            default: return "To \(to) at the bar line"
            }
        }
        guard let k = model.sectionPlaying, model.form.indices.contains(k) else { return "Not in the form: the arrangement as set" }
        let s = model.form[k]
        let bar = max(1, model.sectionBar + 1)
        let at = s.bars == 0 ? "\(s.name): bar \(bar), until moved on" : "\(s.name): bar \(min(bar, s.bars)) of \(s.bars)"
        if let w = model.transit, w.way == .accumulate, !w.queue.isEmpty { return at + ", accumulating: \(w.queue.count) still to come in" }
        return at
    }
}

/// Whether a player drifts (changes by itself), moves (goes where it was sent) or holds (stays as it is until it
/// is moved): a mark and a word, ink when it changes, quiet when it holds (docs/UNIFIED.md, "Drifting and holding").
struct MotionMark: View {
    let motion: ComposeModel.Motion
    var size: CGFloat = 12
    @Environment(\.palette) private var c

    var body: some View {
        let ink = motion == .holding ? c.quiet : c.ink
        HStack(spacing: 5) {
            glyph.stroke(ink, style: StrokeStyle(lineWidth: 1.4, lineCap: .round, lineJoin: .round))
                .frame(width: size * 1.3, height: size * 0.8)
            Text(motion.rawValue).font(Typeface.text(size, motion == .holding ? .regular : .medium))
        }
        .foregroundStyle(ink)
        .fixedSize()
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(motion.rawValue)
    }

    /// Drifting, a wave that goes on; moving, a line to an arrival; holding, two bars.
    private var glyph: some Shape {
        let m = motion
        return GlyphShape { r in
            var p = Path()
            switch m {
            case .drifting:
                p.move(to: CGPoint(x: r.minX, y: r.midY))
                p.addCurve(to: CGPoint(x: r.midX, y: r.midY), control1: CGPoint(x: r.minX + r.width * 0.15, y: r.minY - r.height * 0.3),
                           control2: CGPoint(x: r.midX - r.width * 0.15, y: r.minY - r.height * 0.3))
                p.addCurve(to: CGPoint(x: r.maxX, y: r.midY), control1: CGPoint(x: r.midX + r.width * 0.15, y: r.maxY + r.height * 0.3),
                           control2: CGPoint(x: r.maxX - r.width * 0.15, y: r.maxY + r.height * 0.3))
            case .moving:
                p.move(to: CGPoint(x: r.minX, y: r.midY)); p.addLine(to: CGPoint(x: r.maxX, y: r.midY))
                p.move(to: CGPoint(x: r.maxX - r.height * 0.45, y: r.minY)); p.addLine(to: CGPoint(x: r.maxX, y: r.midY))
                p.addLine(to: CGPoint(x: r.maxX - r.height * 0.45, y: r.maxY))
            case .holding:
                p.move(to: CGPoint(x: r.midX - r.width * 0.15, y: r.minY)); p.addLine(to: CGPoint(x: r.midX - r.width * 0.15, y: r.maxY))
                p.move(to: CGPoint(x: r.midX + r.width * 0.15, y: r.minY)); p.addLine(to: CGPoint(x: r.midX + r.width * 0.15, y: r.maxY))
            }
            return p
        }
    }
}

private struct GlyphShape: Shape {
    let draw: (CGRect) -> Path
    func path(in rect: CGRect) -> Path { draw(rect) }
}

/// On Arrange: the piece's arrangements. Keep what plays as one (a name; the same name replaces it); tap one to
/// play it in place of what plays (at the next bar line); hold one to rename it, replace it with what plays, or
/// remove it. Form makes sections from them; Save… keeps them with the piece.
struct ArrangementsRow: View {
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var keeping = false
    @State private var holding: ComposeModel.Arrangement?
    @State private var name = ""

    var body: some View {
        HStack(alignment: .center, spacing: 16) {
            Text("Arrangements").font(Typeface.text(13)).foregroundStyle(c.quiet)
            if model.arrangements.isEmpty {
                Text("none kept yet").font(Typeface.text(15)).foregroundStyle(c.quiet)
            }
            ForEach(model.arrangements) { a in
                let on = model.arrangement == a.name
                Text(a.name).font(Typeface.text(15, on ? .semibold : .regular)).foregroundStyle(c.ink)
                    .frame(minHeight: 44)
                    .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).offset(y: -8) }
                    .contentShape(Rectangle())
                    .onTapGesture { model.openArrangement(a, seq); app.message = seq.state.playing ? "“\(a.name)” at the next bar line" : "“\(a.name)”" }
                    .onLongPressGesture(minimumDuration: 0.6) { name = a.name; holding = a }
                    .accessibilityElement()
                    .accessibilityLabel(a.name)
                    .accessibilityHint("Plays it in place of what plays. Hold to rename, replace or remove it.")
                    .accessibilityAddTraits(.isButton)
                    .accessibilityAddTraits(on ? .isSelected : [])
                    .accessibilityAction(named: "Rename, replace or remove") { name = a.name; holding = a }
                    .accessibilityIdentifier("arrangement.\(a.name)")
            }
            Spacer()
            Button { name = model.nextArrangementName; keeping = true } label: {
                Text("Keep as an arrangement…").font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("arrangement.keep")
        }
        .ask($keeping, palette: c) {
            Ask(title: "Keep as an arrangement",
                message: "What plays now: the players, their lines and settings, the key and its motion, the tempo and the meter. Form makes sections from the piece’s arrangements. An arrangement of the same name is replaced.",
                field: $name,
                choices: [.init(label: "Keep") {
                    let n = name.trimmingCharacters(in: .whitespaces)
                    guard !n.isEmpty else { app.message = "Nothing kept: an arrangement needs a name"; return }
                    let replaced = model.keepArrangement(n)
                    app.message = replaced ? "“\(n)” replaced with what plays" : "Kept “\(n)”"
                }])
        }
        .ask(Binding(get: { holding != nil }, set: { if !$0 { holding = nil } }), palette: c) {
            Ask(title: holding?.name ?? "", message: "\(holding?.players ?? 0) player\(holding?.players == 1 ? "" : "s"). Rename it, replace it with what plays now, or remove it from the piece (its sections on Form stay as they are).",
                field: $name,
                choices: [.init(label: "Rename") {
                              guard let a = holding else { return }
                              let n = name.trimmingCharacters(in: .whitespaces)
                              if !model.renameArrangement(a.id, n) {
                                  app.message = n.isEmpty ? "Not renamed: an arrangement needs a name" : "Not renamed: there is already one called “\(n)”"
                              }
                          },
                          .init(label: "Replace with what plays") { if let a = holding { _ = model.keepArrangement(a.name); app.message = "“\(a.name)” replaced with what plays" } },
                          .init(label: "Remove", destructive: true) { if let a = holding { model.removeArrangement(a.id) } }])
        }
    }
}

/// Whom a player listens to, and how (docs/ENSEMBLE.md, "Relationships"): one row for each other player. One way
/// only: choosing here turns round a relation the other way.
private struct ListensTo: View {
    let id: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Rectangle().fill(c.rule).frame(height: 1).padding(.bottom, 6)
            HStack(alignment: .firstTextBaseline) {
                Text("Listens to").font(Typeface.text(16, .semibold)).foregroundStyle(c.ink)
                Text("While the other plays, this one makes room (plays less, or softer) or swells. One way: the other does not answer.")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet)
            }
            ForEach(model.players.filter { $0.id != id }) { o in row(o) }
        }
    }

    private func row(_ o: Player) -> some View {
        let r = model.relation(id, o.id)
        let back = model.relation(o.id, id)
        return HStack(spacing: 6) {
            Text(o.name).font(Typeface.text(15)).foregroundStyle(c.ink).frame(width: 150, alignment: .leading).lineLimit(1)
            Chip(text: "Not", on: r == nil) { model.setRelation(id, o.id, nil, much: false, seq) }
                .accessibilityIdentifier("relation.\(id).\(o.id).none")
            ForEach(Relation.Kind.allCases, id: \.self) { k in
                Chip(text: k.name, on: r?.kind == k) { model.setRelation(id, o.id, k, much: r?.much ?? false, seq) }
                    .accessibilityIdentifier("relation.\(id).\(o.id).\(k.rawValue)")
            }
            if let r {
                Rectangle().fill(c.rule).frame(width: 1, height: 22).padding(.horizontal, 8)
                Chip(text: "A little", on: !r.much) { model.setRelation(id, o.id, r.kind, much: false, seq) }
                    .accessibilityIdentifier("relation.\(id).\(o.id).little")
                Chip(text: "Much", on: r.much) { model.setRelation(id, o.id, r.kind, much: true, seq) }
                    .accessibilityIdentifier("relation.\(id).\(o.id).much")
            } else if let back {
                Text("(\(o.name) \(back.kind.phrase("this one")): choosing here turns that round)")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).padding(.leading, 8)
            }
            Spacer(minLength: 0)
        }
    }
}

// MARK: Direction

/// One of the conductor's axes on Perform (docs/UNIFIED.md, "Direction"): 0 … 1, 0.5 as written. Each moves two of
/// the engine's macros, with it or against it, so every technique hears it in its own terms.
enum Axis: Int, CaseIterable, Codable {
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
    var at: [Double] = Array(repeating: 0.5, count: Axis.allCases.count)
    var lanes: [Lane] = []
    struct Lane: Codable, Equatable {
        var axis: Int
        var bars: Int
        var points: [[Double]]           // [bar, value], the first at bar 0
    }
    func value(_ a: Axis) -> Double { at.indices.contains(a.rawValue) ? at[a.rawValue] : 0.5 }
    func lane(_ a: Axis) -> Lane? { lanes.first { $0.axis == a.rawValue } }
    var automation: [[String: Any]] {
        lanes.flatMap { l -> [[String: Any]] in
            guard let a = Axis(rawValue: l.axis) else { return [] }
            let k = a.macros
            func r(_ x: Double) -> Double { (x * 1000).rounded() / 1000 }
            return [["macro": Axis.macroNames[k.first], "bars": l.bars, "points": l.points.map { [r($0[0]), r($0[1])] }],
                    ["macro": Axis.macroNames[k.second], "bars": l.bars, "points": l.points.map { [r($0[0]), r(k.against ? 1 - $0[1] : $0[1])] }]]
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
    func setAxis(_ a: Axis, _ x: Double, _ seq: Sequencer) {
        let v = min(1, max(0, x))
        direction.at[a.rawValue] = v
        let (p, s) = a.values(v)
        seq.setMacro(a.macros.first, p)
        seq.setMacro(a.macros.second, s)
        if var r = directionRec, let start = r.start {
            let bar = (seq.state.position(at: ProcessInfo.processInfo.systemUptime) - start) / Double(max(1, beatsPerBar))
            if bar >= 0 && bar < Double(r.bars) { r.samples[a.rawValue, default: []].append([bar, v]); directionRec = r }
        }
    }
    /// Every axis where it stands, given to the engine (after a scene is loaded afresh).
    func applyDirection(_ seq: Sequencer) {
        for a in Axis.allCases {
            let (p, s) = a.values(direction.value(a))
            seq.setMacro(a.macros.first, p)
            seq.setMacro(a.macros.second, s)
        }
    }
    func directionAsWritten(_ seq: Sequencer) { for a in Axis.allCases { setAxis(a, 0.5, seq) } }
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
        let bpb = Double(max(1, beatsPerBar))
        if r.start == nil {
            r.start = (seq.state.positionBeats / bpb).rounded() * bpb
            for a in Axis.allCases { r.samples[a.rawValue] = [[0, direction.value(a)]] }
            directionRec = r
            return
        }
        r.bar += 1
        directionRec = r
        guard r.bar >= r.bars else { return }
        directionRec = nil
        var moved = false
        for a in Axis.allCases {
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

/// On Line, under the line: what the ensemble does with it over 64 bars, bar by bar.
struct WearView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("Over 64 bars").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Text("the line through its players, as the engine plays it from the start").font(Typeface.text(12)).foregroundStyle(c.quiet)
                Spacer()
                Button { model.tryWear(seq) } label: {
                    Text(model.wearing ? "Playing it through…" : (model.wear == nil ? "Play it through" : "Again"))
                        .font(Typeface.text(16, .medium)).foregroundStyle(model.wearing ? c.quiet : c.ink)
                        .frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .disabled(model.wearing)
                .accessibilityIdentifier("line.wear")
            }
            if let w = model.wear {
                strip(w)
                legend
                Text(w.summary).font(Typeface.text(16)).foregroundStyle(c.ink).accessibilityIdentifier("line.wear.summary")
                Text(Wear.describe(w.runs)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .fixedSize(horizontal: false, vertical: true).accessibilityIdentifier("line.wear.runs")
                ForEach(w.parts) { p in
                    HStack(alignment: .firstTextBaseline, spacing: 10) {
                        Text(p.name).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(width: 150, alignment: .leading)
                        Text(p.words).font(Typeface.text(15)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
                    }
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("line.wear.part.\(p.id)")
                }
                if !w.range.isEmpty { Text(w.range).font(Typeface.text(14)).foregroundStyle(c.quiet) }
            }
        }
    }

    /// One mark per kind, in ink of different heights and weights (no colour carries a value).
    private func mark(_ k: Wear.Kind) -> some View {
        Group {
            switch k {
            case .new: Rectangle().fill(c.ink).frame(height: 18)
            case .transformation: Rectangle().fill(c.ink).frame(height: 11)
            case .recurrence: Rectangle().strokeBorder(c.ink, lineWidth: 1.2).frame(height: 11)
            case .repetition: Rectangle().fill(c.quiet).frame(height: 4)
            case .silence: Rectangle().fill(Color.clear).frame(height: 1)
            }
        }
    }
    private var legend: some View {
        HStack(spacing: 16) {
            ForEach(Wear.Kind.allCases, id: \.self) { k in
                HStack(spacing: 5) {
                    mark(k).frame(width: 7, height: 18, alignment: .bottom)
                    Text(k == .recurrence ? "returns" : k.word).font(Typeface.text(12)).foregroundStyle(c.quiet)
                }
            }
        }
    }
    private func strip(_ w: Wear) -> some View {
        HStack(alignment: .bottom, spacing: 2) {
            ForEach(0..<w.each.count, id: \.self) { b in mark(w.each[b].kind).frame(maxWidth: .infinity) }
        }
        .frame(height: 20, alignment: .bottom)
        .accessibilityElement()
        .accessibilityLabel("The \(w.bars) bars, each new, transformed, returning, repeating or silent")
        .accessibilityValue(w.summary)
        .accessibilityIdentifier("line.wear.strip")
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
        static func == (a: Passage, b: Passage) -> Bool { a.id == b.id && a.name == b.name && a.notes == b.notes && a.date == b.date }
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
            try? d.write(to: passageFolder.appendingPathComponent("\(k.id.uuidString).json"), options: .atomic)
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
    private func write(_ k: Passage) {
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let d = try? enc.encode(k) { try? d.write(to: Self.passageFolder.appendingPathComponent("\(k.id.uuidString).json"), options: .atomic) }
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
                write(k)
                passages.insert(k, at: 0)
                keeping = false
                passageStatus = "Kept: \(name). In the Library, under Passages."
                return
            }
            keeping = false
            passageStatus = "Not kept: the bar line did not come (a section changing, or stopped)"
        }
    }
    /// A passage opened: the piece as it was then, the engine at that bar line; Play goes on from there.
    func openPassage(_ k: Passage, _ app: AppModel) {
        guard let seq = app.sequencer else { return }
        seqRef = seq
        if seq.state.playing { seq.stop() }
        if !(app.current?.id.hasSuffix("compose.json") ?? false), let p = app.presets.first(where: { $0.id.hasSuffix("compose.json") }) {
            app.open(p, show: false)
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
    func renamePassage(_ k: Passage, _ name: String) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, let i = passages.firstIndex(where: { $0.id == k.id }) else { return }
        passages[i].name = n
        write(passages[i])
    }
    func notePassage(_ k: Passage, _ notes: String) {
        guard let i = passages.firstIndex(where: { $0.id == k.id }) else { return }
        passages[i].notes = notes
        write(passages[i])
    }
    func deletePassage(_ k: Passage) {
        try? FileManager.default.removeItem(at: Self.passageFolder.appendingPathComponent("\(k.id.uuidString).json"))
        passages.removeAll { $0.id == k.id }
    }
}

// MARK: - Listening examples (docs/LISTENING.md, "Examples")

/// `-listening [1,3,…] [-exampleSeconds s]`, for the simulator: each example built as a person would on Line,
/// Arrange and Form (a theme, sections from arrangements, transitions), its form played in real time with Record on,
/// a passage kept near its start, and the recording (MIDI), the passage and a description written to
/// Documents/Listening. Phase players are sent off (Go) once in each section, as a performer would.
@MainActor
enum Listening {
    static var wanted: Bool { ProcessInfo.processInfo.arguments.contains("-listening") }
    static func arg(_ name: String) -> String? {
        let a = ProcessInfo.processInfo.arguments
        guard let i = a.firstIndex(of: name), i + 1 < a.count else { return nil }
        return a[i + 1]
    }
    enum Line {
        case theme, developed(Int, UInt32), answered, simplified, more(UInt32)
        var words: String {
            switch self {
            case .theme: "the theme"
            case .developed(let n, _): "the theme developed (\(n) step\(n == 1 ? "" : "s"))"
            case .answered: "the theme answered"
            case .simplified: "the theme simplified"
            case .more: "the theme said another way (More)"
            }
        }
    }
    struct Sec {
        var name: String
        var bars: Int
        var transition = 0
        var way: ComposeModel.Way? = nil
        var tonic: Int? = nil
        var scale: String? = nil
        var tempo: Double? = nil
        var line = Line.theme
        var melodyMuted = false
        var process: ComposeModel.ProcessKind? = nil
        var players: [(Technique, (inout Player) -> Void)]
        var relations: [(Int, Int, Relation.Kind, Bool)] = []   // listener, to: places in the line-up (0 the melody)
    }
    struct Example {
        var slug: String, name: String, about: String
        var tonic: Int, scale: String, beats: Int, tempo: Double
        var kind: Phrase.Kind, character: Phrase.Character, bars: Int, shape: UInt32, surface: UInt32
        var sections: [Sec]
        var seconds: Double {
            sections.reduce(0) { $0 + Double($1.bars * beats) * 60 / ($1.tempo ?? tempo) } + 3
        }
    }

    static let all: [Example] = [
        Example(slug: "1-drift", name: "Drift",
                about: "Reich: a one-bar driving figure against a copy of itself that drifts out of line; a build-up below and a T-voice join; the figure is developed and canoned; the drift returns with the theme.",
                tonic: 4, scale: "dorian", beats: 4, tempo: 108, kind: .ostinato, character: .driving, bars: 1, shape: 41, surface: 42,
                sections: [
                    Sec(name: "Unison and drift", bars: 32, players: [(.phase, { _ in })]),
                    Sec(name: "Built below", bars: 40, transition: 4, way: .dissolve, process: .build,
                        players: [(.phase, { _ in }), (.process, { $0.octave = -1 }), (.tvoice, { $0.tint = 1 })]),
                    Sec(name: "Turned", bars: 32, transition: 2, line: .developed(2, 31),
                        players: [(.phase, { _ in }), (.canon, { $0.canonBeats = 3; $0.canonOctave = 1 })]),
                    Sec(name: "Unison again", bars: 32, players: [(.phase, { _ in }), (.tvoice, { $0.tint = 0 })]),
                ]),
        Example(slug: "2-cells", name: "Cells",
                about: "Glass: a two-bar figure in growing cells over a bass line; a second process builds up below; a suspension into F lydian, the figure developed and harmonized in pulses; the cells return in A.",
                tonic: 9, scale: "aeolian", beats: 4, tempo: 138, kind: .ostinato, character: .driving, bars: 2, shape: 181, surface: 182,
                sections: [
                    Sec(name: "Cells", bars: 40, transition: 4, way: .accumulate,
                        players: [(.process, { _ in }), (.second, { $0.octave = -1 })]),
                    Sec(name: "Building", bars: 48, transition: 2, way: .suspend,
                        players: [(.process, { _ in }), (.process, { $0.octave = -2 }), (.second, { $0.octave = -1 })]),
                    Sec(name: "Away", bars: 40, transition: 2, tonic: 5, scale: "lydian", line: .developed(1, 41),
                        players: [(.process, { _ in }), (.harmony, { $0.harmony.texture = 1 })]),
                    Sec(name: "Cells again", bars: 40,
                        players: [(.process, { _ in }), (.second, { $0.octave = -1 }), (.tvoice, { $0.tint = 1 })]),
                ]),
        Example(slug: "3-gymnopedie", name: "Gymnopédie",
                about: "Satie: a tender four-bar line taken as a motif, stated phrase by phrase with silence between, in the manner of a Gymnopédie, over the line harmonized in pulsed chords below (the line itself silent); then a Gnossienne in D dorian over modal chords; an Ogive on the line said another way, over a pedal reading; the Gymnopédie again, developing often.",
                tonic: 2, scale: "ionian", beats: 3, tempo: 70, kind: .motif, character: .tender, bars: 4, shape: 101, surface: 102,
                sections: [
                    Sec(name: "Gymnopédie", bars: 36, transition: 2, melodyMuted: true, players: [(.satie, { $0.satieManner = 0 }), (.harmony, { $0.harmony.texture = 1; $0.octave = -1 })]),
                    Sec(name: "Gnossienne", bars: 36, transition: 2, scale: "dorian", melodyMuted: true, players: [(.satie, { $0.satieManner = 1 }), (.harmony, { $0.harmony.style = 1; $0.octave = -1 })]),
                    Sec(name: "Ogive", bars: 24, transition: 2, line: .more(33), melodyMuted: true, players: [(.satie, { $0.satieManner = 2 }), (.harmony, { $0.harmony.style = 3; $0.octave = -1 })]),
                    Sec(name: "Gymnopédie again", bars: 28, melodyMuted: true, players: [(.satie, { $0.satieManner = 0; $0.satieDevelops = 2 }), (.harmony, { $0.harmony.texture = 1; $0.octave = -1 })]),
                ]),
        Example(slug: "4-rewriting", name: "Rewriting",
                about: "Markov, in 5/4: a line of its own learned from the melody's manner, making room for it, under a T-voice; then always new and straying, with a counter-line; thinned to the line simplified; home, looping.",
                tonic: 7, scale: "mixolydian", beats: 5, tempo: 96, kind: .motif, character: .contemplative, bars: 2, shape: 161, surface: 162,
                sections: [
                    Sec(name: "Learning", bars: 32, transition: 4, way: .accumulate,
                        players: [(.markov, { $0.mkChange = 1; $0.mkNovelty = 1; $0.octave = -1 }), (.tvoice, { $0.tint = 1 })],
                        relations: [(1, 0, .makesRoom, false)]),
                    Sec(name: "Straying", bars: 32, transition: 4, way: .dissolve, line: .developed(1, 51),
                        players: [(.markov, { $0.mkChange = 2; $0.mkNovelty = 2; $0.octave = -1 }), (.counter, { _ in }), (.tvoice, { $0.tint = 1 })],
                        relations: [(1, 0, .makesRoom, true)]),
                    Sec(name: "Thinning", bars: 20, transition: 2, line: .simplified,
                        players: [(.markov, { $0.mkChange = 1; $0.mkNovelty = 0; $0.octave = -1 })]),
                    Sec(name: "Home", bars: 24, players: [(.markov, { $0.mkChange = 0; $0.mkNovelty = 0; $0.octave = -1 }), (.tvoice, { $0.tint = 1 })]),
                ]),
        Example(slug: "5-delay", name: "Delay",
                about: "Frahm: an ostinato thinned for a dotted-eighth delay (echoes written as notes), developing by itself, over a plainer one with a held pedal; the line enters; a suspension into B♭ lydian with the line developed; the return to D.",
                tonic: 2, scale: "aeolian", beats: 4, tempo: 84, kind: .motif, character: .tender, bars: 2, shape: 281, surface: 282,
                sections: [
                    Sec(name: "Ostinato alone", bars: 20, transition: 2, melodyMuted: true, players: ostinatos),
                    Sec(name: "The line enters", bars: 32, transition: 4, way: .suspend, players: ostinatos),
                    Sec(name: "Elsewhere", bars: 24, transition: 2, tonic: 10, scale: "lydian", line: .developed(1, 63),
                        players: ostinatos + [(.tvoice, { $0.tint = 1 })]),
                    Sec(name: "Return", bars: 28, players: ostinatos),
                ]),
        Example(slug: "6-chorale", name: "Chorale",
                about: "Pärt and counterpoint, slow: a sparse four-bar line between T-voices below and above; harmonized as a chorale; answered, against a counter-line and a canon of it; the tintinnabuli again, over the chorale.",
                tonic: 11, scale: "aeolian", beats: 4, tempo: 60, kind: .motif, character: .sparse, bars: 4, shape: 21, surface: 22,
                sections: [
                    Sec(name: "Tintinnabuli", bars: 20, transition: 2, players: [(.tvoice, { $0.tint = 0 }), (.tvoice, { $0.tint = 1 })]),
                    Sec(name: "Chorale", bars: 20, transition: 2, players: [(.harmony, { _ in }), (.tvoice, { $0.tint = 1 })]),
                    Sec(name: "Counterpoint", bars: 20, transition: 2, line: .answered,
                        players: [(.counter, { _ in }), (.canon, { $0.source = -1; $0.canonBeats = 4; $0.canonOctave = 2 })]),
                    Sec(name: "Tintinnabuli again", bars: 16, players: [(.tvoice, { $0.tint = 0 }), (.tvoice, { $0.tint = 1 }), (.harmony, { _ in })]),
                ]),
    ]
    static let ostinatos: [(Technique, (inout Player) -> Void)] = [
        (.ostinato, { $0.ost.pulses = 9; $0.delayTime = 3; $0.delayRepeats = 2; $0.delayMIDI = true; $0.ostAuto = true }),
        (.ostinato, { $0.ost.vocab = [0, 4]; $0.ost.pulses = 5; $0.ost.accents = [1, 0, 0]; $0.octave = -1; $0.pedalHeld = true }),
    ]

    static var folder: URL {
        let u = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Listening", isDirectory: true)
        try? FileManager.default.createDirectory(at: u, withIntermediateDirectories: true)
        return u
    }

    static func run(_ app: AppModel, _ model: ComposeModel) async {
        try? await Task.sleep(for: .seconds(2))
        guard let seq = app.sequencer else { print("LISTENING FAIL no sequencer"); return }
        let which = arg("-listening").map { $0.split(separator: ",").compactMap { Int($0) } } ?? []
        let cap = arg("-exampleSeconds").flatMap(Double.init)
        for (n, e) in all.enumerated() where which.isEmpty || which.contains(n + 1) {
            guard model.buildExample(e, app) else { print("LISTENING FAIL \(e.slug) not built"); continue }
            app.page = .perform
            try? await Task.sleep(for: .seconds(1))
            seq.record(true)
            model.playForm(seq)
            let total = cap ?? e.seconds
            let start = Date()
            var kept: Int?, sent = Set<Int>()
            print("LISTENING \(e.slug) playing \(Int(total)) s, \(model.form.count) sections")
            while Date().timeIntervalSince(start) < total {
                try? await Task.sleep(for: .milliseconds(200))
                if let k = model.sectionPlaying, model.transit == nil, model.sectionBar >= 1, !sent.contains(k) {
                    sent.insert(k)                                             // the phase players sent off, once a section
                    for p in model.players where p.technique == .phase {
                        for v in model.voices(p, seq) { seq.phase(v, .go) }
                    }
                }
                if kept == nil, model.sectionPlaying == 0, model.sectionBar >= 4, !model.keeping {
                    kept = model.passages.count
                    model.keepPassage(seq)
                }
            }
            seq.stop()
            try? await Task.sleep(for: .milliseconds(300))
            let midi = seq.recordingMIDI()
            seq.record(false)
            let dir = folder
            if let midi { try? midi.write(to: dir.appendingPathComponent("\(e.slug).mid")) }
            if var p = model.passages.first(where: { $0.piece == e.name }) {
                p.name = "Example \(n + 1): \(e.name), bar \(p.bar + 1)"
                p.notes = e.about
                let enc = JSONEncoder()
                enc.outputFormatting = [.prettyPrinted, .sortedKeys]
                if let d = try? enc.encode(p) { try? d.write(to: dir.appendingPathComponent("\(e.slug).passage")) }
            }
            try? describe(e, model).write(to: dir.appendingPathComponent("\(e.slug).txt"), atomically: true, encoding: .utf8)
            print("LISTENING \(e.slug) done: midi \(midi?.count ?? 0) bytes, passage \(model.passages.contains { $0.piece == e.name } ? "kept" : "MISSING")")
            model.savePiece(e.name, seq)
        }
        print("LISTENING DONE")
    }

    static func describe(_ e: Example, _ model: ComposeModel) -> String {
        var s = "\(e.name)\n\n\(e.about)\n\n"
        s += "Key \(ComposeModel.noteName(e.tonic)) \(e.scale), \(e.beats)/4, \(Int(e.tempo)) bpm. "
        s += "Theme: \(e.kind.name.lowercased()), \(e.character.name.lowercased()), \(e.bars) bar\(e.bars == 1 ? "" : "s") (shape \(e.shape), surface \(e.surface)).\n"
        s += "About \(Int(e.seconds / 60)) min \(Int(e.seconds) % 60) s.\n\nForm\n"
        for (i, x) in e.sections.enumerated() {
            let key = x.tonic.map { ComposeModel.noteName($0) } ?? ComposeModel.noteName(e.tonic)
            s += "\(i + 1). \(x.name): \(x.bars) bars, \(key) \(x.scale ?? e.scale), \(x.line.words)"
            s += x.melodyMuted ? " (the melody silent)" : ""
            s += "; " + x.players.map { $0.0.name }.joined(separator: ", ")
            if x.transition > 0 { s += "; into the next: \((x.way ?? .crossfade).name), \(x.transition) bars" }
            s += "\n"
        }
        s += "\nThe passage file opens in the app (Library, Passages) at the bar it was kept, as it was then.\n"
        return s
    }
}

extension ComposeModel {
    /// An example built through the model, as the pages would: a new piece, its key, meter and theme; for each
    /// section a line-up, the line it plays, kept as an arrangement and added to the form.
    fileprivate func buildExample(_ e: Listening.Example, _ app: AppModel) -> Bool {
        guard let seq = app.sequencer else { return false }
        if seq.state.playing { seq.stop() }
        newPiece(app)
        piece = e.name
        arrangements = []
        form = []
        relations = []
        formEnd = .stay
        setMeter(e.beats, seq)
        keyChoose(seq, tonic: e.tonic, scale: e.scale)
        seq.setTempo(e.tempo)
        lanes[0].kind = e.kind
        lanes[0].character = e.character
        lanes[0].bars = e.bars
        let theme = Phrase.generate(e.kind, e.character, bars: e.bars, beatsPerBar: e.beats, shape: e.shape, surface: e.surface)
        for s in e.sections {
            keyChoose(seq, tonic: s.tonic ?? e.tonic, scale: s.scale ?? e.scale)
            var line = theme
            switch s.line {
            case .theme: break
            case .developed(let n, let seed):
                for k in 0..<n { if let d = line.developed(seed: seed &+ UInt32(k)) { line = d.0 } }
            case .answered: line = theme.answered()
            case .simplified: line = theme.simplified() ?? theme
            case .more(let seed): line = theme.more(surface: seed)
            }
            lineUp(LineUp(id: s.name, about: "", players: s.players), seq)
            adoptNow(0, line, "Example", seq, remember: false)
            if let i = pi(0) { players[i].muted = s.melodyMuted }
            if let k = s.process {
                for i in lanes.indices where i > 0 && player(lanes[i].player)?.technique == .process {
                    lanes[i].process.kind = k
                    lanes[i].process.auto = true
                    if k == .build && lanes[i].process.seed == 0 { lanes[i].process.seed = UInt32(i) &* 7919 }
                }
            }
            for (a, b, kind, much) in s.relations where players.indices.contains(a) && players.indices.contains(b) {
                setRelation(players[a].id, players[b].id, kind, much: much, seq)
            }
            rebuild(seq)
            keepArrangement(s.name)
            guard let a = arrangements.first(where: { $0.name == s.name }) else { return false }
            addSection(from: a)
            let k = form.count - 1
            form[k].saved.tempo = s.tempo ?? e.tempo
            form[k].saved.beats = e.beats
            setSectionBars(k, s.bars)
            if let w = s.way { setWay(k, w) }
            setTransition(k, s.transition)
            if let w = s.way, s.transition > 0 { form[k].way = w == .crossfade ? nil : w }
        }
        return !form.isEmpty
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
    func enterTerritory(_ i: Int, _ seq: Sequencer) {
        guard form.indices.contains(i) else { return }
        if form[i].territory == nil {
            let s = form[i].saved
            guard let home = s.lanes.first?.phrase else { return }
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
    /// The section played from the one before it, so that its way in and its way out are heard.
    func hearInContext(_ i: Int, _ seq: Sequencer) {
        guard form.indices.contains(i) else { return }
        let from = max(0, i - 1)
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

// MARK: - The territory, full screen (docs/TERRITORY.md, "The field")

/// Ink that behaves like ink: seeded, so a mark is the same every time it is drawn (no flicker), over exact geometry.
fileprivate enum Brush {
    static func noise(_ i: Int, _ seed: UInt32) -> Double {
        var h = UInt64(bitPattern: Int64(i)) &* 0x9E3779B97F4A7C15 ^ (UInt64(seed) &* 0xBF58476D1CE4E5B9)
        h ^= h >> 31; h = h &* 0x94D049BB133111EB; h ^= h >> 29
        return Double(h % 20001) / 10000 - 1
    }
    /// Smooth noise along t (0 … 1).
    static func smooth(_ t: Double, _ seed: UInt32, knots: Int = 5) -> Double {
        let x = t * Double(knots), i = Int(floor(x)), f = x - Double(i)
        let a = noise(i, seed), b = noise(i + 1, seed), s = f * f * (3 - 2 * f)
        return a + (b - a) * s
    }
    static func bezier(_ a: CGPoint, _ b: CGPoint, _ c: CGPoint, _ d: CGPoint, _ n: Int = 48) -> [CGPoint] {
        (0...n).map { k in
            let t = CGFloat(k) / CGFloat(n), u = 1 - t
            return CGPoint(x: u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                           y: u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y)
        }
    }
    /// A line through points (Catmull–Rom), sampled.
    static func through(_ p: [CGPoint], _ per: Int = 16) -> [CGPoint] {
        guard p.count > 2 else { return p }
        var out: [CGPoint] = []
        for i in 0..<(p.count - 1) {
            let p0 = p[max(0, i - 1)], p1 = p[i], p2 = p[i + 1], p3 = p[min(p.count - 1, i + 2)]
            for k in 0..<per {
                let t = CGFloat(k) / CGFloat(per), t2 = t * t, t3 = t2 * t
                func f(_ a: CGFloat, _ b: CGFloat, _ c: CGFloat, _ d: CGFloat) -> CGFloat {
                    0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3)
                }
                out.append(CGPoint(x: f(p0.x, p1.x, p2.x, p3.x), y: f(p0.y, p1.y, p2.y, p3.y)))
            }
        }
        out.append(p[p.count - 1])
        return out
    }
    /// A stroke along points: its width tapered at the ends and breathing along it, as a brush or pen leaves it.
    static func stroke(_ pts: [CGPoint], width: CGFloat, seed: UInt32, taper: (CGFloat, CGFloat) = (0.2, 0.3), breathe: CGFloat = 0.35,
                       floor: CGFloat = 0.12) -> Path {
        var path = Path()
        guard pts.count > 1 else { return path }
        var left: [CGPoint] = [], right: [CGPoint] = []
        let n = pts.count
        for i in 0..<n {
            let a = pts[max(0, i - 1)], b = pts[min(n - 1, i + 1)]
            var dx = b.x - a.x, dy = b.y - a.y
            let l = max(0.0001, (dx * dx + dy * dy).squareRoot()); dx /= l; dy /= l
            let t = CGFloat(i) / CGFloat(n - 1)
            let env = max(floor, min(1, taper.0 > 0 ? t / taper.0 : 1, taper.1 > 0 ? (1 - t) / taper.1 : 1))
            let w = width * env * (1 + breathe * CGFloat(smooth(Double(t), seed, knots: 4))) / 2
            left.append(CGPoint(x: pts[i].x - dy * w, y: pts[i].y + dx * w))
            right.append(CGPoint(x: pts[i].x + dy * w, y: pts[i].y - dx * w))
        }
        path.move(to: left[0])
        for p in left.dropFirst() { path.addLine(to: p) }
        for p in right.reversed() { path.addLine(to: p) }
        path.closeSubpath()
        return path
    }
    /// A closed shape around points, its edge moved in and out a little: a mass laid down with a loaded brush.
    static func mass(_ outline: [CGPoint], wobble: CGFloat, seed: UInt32, knots: Int = 22) -> Path {
        var path = Path()
        guard outline.count > 2 else { return path }
        var c = CGPoint.zero
        for p in outline { c.x += p.x; c.y += p.y }
        c.x /= CGFloat(outline.count); c.y /= CGFloat(outline.count)
        let n = outline.count
        for i in 0..<n {
            let p = outline[i], t = Double(i) / Double(n)
            var dx = p.x - c.x, dy = p.y - c.y
            let l = max(0.0001, (dx * dx + dy * dy).squareRoot()); dx /= l; dy /= l
            let o = wobble * CGFloat(smooth(t, seed, knots: knots)) + wobble * 0.25 * CGFloat(noise(i, seed &+ 7))
            let q = CGPoint(x: p.x + dx * o, y: p.y + dy * o)
            if i == 0 { path.move(to: q) } else { path.addLine(to: q) }
        }
        path.closeSubpath()
        return path
    }
    static func circle(_ c: CGPoint, _ r: CGFloat, _ n: Int = 64) -> [CGPoint] {
        (0..<n).map { k in let a = Double(k) / Double(n) * 2 * .pi; return CGPoint(x: c.x + r * CGFloat(cos(a)), y: c.y + r * CGFloat(sin(a))) }
    }
    /// A rounded rectangle's outline, sampled.
    static func capsule(_ r: CGRect, _ radius: CGFloat, _ step: CGFloat = 5) -> [CGPoint] {
        let rr = min(radius, r.width / 2, r.height / 2)
        var out: [CGPoint] = []
        let corners = [(CGPoint(x: r.maxX - rr, y: r.minY + rr), -Double.pi / 2), (CGPoint(x: r.maxX - rr, y: r.maxY - rr), 0.0),
                       (CGPoint(x: r.minX + rr, y: r.maxY - rr), Double.pi / 2), (CGPoint(x: r.minX + rr, y: r.minY + rr), Double.pi)]
        for (c, a0) in corners {
            let k = max(4, Int(rr * .pi / 2 / step))
            for j in 0...k { let a = a0 + Double(j) / Double(k) * .pi / 2; out.append(CGPoint(x: c.x + rr * CGFloat(cos(a)), y: c.y + rr * CGFloat(sin(a)))) }
        }
        return out
    }
}

/// Where everything is: Home at the centre of the page, the unit step (one terrace), the score, the loop's dial.
fileprivate struct TerritoryLayout {
    let size: CGSize
    var wide: Bool { size.width >= size.height }
    var home: CGPoint { CGPoint(x: size.width * 0.5, y: size.height * (wide ? 0.47 : 0.445)) }
    var u: CGFloat { wide ? size.height * 0.080 : size.width * 0.098 }
    func at(_ x: Int, _ y: Int) -> CGPoint { CGPoint(x: home.x + CGFloat(x) * u, y: home.y - CGFloat(y) * u) }
    func cell(_ x: Int, _ y: Int) -> CGRect { let p = at(x, y); return CGRect(x: p.x - u / 2, y: p.y - u / 2, width: u, height: u) }
    /// The place nearest a point, if one is near enough.
    func place(near p: CGPoint) -> (Int, Int)? {
        let x = Int(((p.x - home.x) / u).rounded()), y = Int(((home.y - p.y) / u).rounded())
        let q = at(x, y)
        guard ComposeModel.Territory.valid(x, y), hypot(q.x - p.x, q.y - p.y) < u * 0.62 else { return nil }
        return (x, y)
    }
    var dial: CGPoint { CGPoint(x: size.width - 70, y: 74) }
    var score: CGRect {
        wide ? CGRect(x: 48, y: size.height - 116, width: size.width * 0.30, height: 52)
             : CGRect(x: 48, y: size.height - 168, width: size.width * 0.42, height: 62)
    }
}

/// The geometry of the terraces: which cells a place is made through, and the stepped outline of a set of cells.
fileprivate enum Terrain {
    /// The cells from Home to a place in the order it is made: Material down Home's column, then Rhythm or Time
    /// along the row, then Harmony up the place's column. Home itself is not included.
    static func route(_ x: Int, _ y: Int) -> [[Int]] {
        var out: [[Int]] = []
        if y < 0 { for k in 1...(-y) { out.append([0, -k]) } }
        let row = min(y, 0)
        if x != 0 { for k in 1...abs(x) { out.append([x > 0 ? k : -k, row]) } }
        if y > 0 { for k in 1...y { out.append([x, k]) } }
        return out
    }
    /// The outside edges of a set of cells, as segments.
    static func edges(_ cells: Set<[Int]>, _ rect: ([Int]) -> CGRect) -> [(CGPoint, CGPoint)] {
        var out: [(CGPoint, CGPoint)] = []
        for c in cells {
            let r = rect(c), x = c[0], y = c[1]
            if !cells.contains([x + 1, y]) { out.append((CGPoint(x: r.maxX, y: r.minY), CGPoint(x: r.maxX, y: r.maxY))) }
            if !cells.contains([x - 1, y]) { out.append((CGPoint(x: r.minX, y: r.minY), CGPoint(x: r.minX, y: r.maxY))) }
            if !cells.contains([x, y + 1]) { out.append((CGPoint(x: r.minX, y: r.minY), CGPoint(x: r.maxX, y: r.minY))) }
            if !cells.contains([x, y - 1]) { out.append((CGPoint(x: r.minX, y: r.maxY), CGPoint(x: r.maxX, y: r.maxY))) }
        }
        return out
    }
    /// The small cells (a third of a step) within m small steps of Home, held to the reach of Rhythm and Time.
    static func fine(_ m: Int) -> Set<[Int]> {
        var out = Set<[Int]>()
        for i in -m...m { for j in -m...m where abs(i) + abs(j) <= m && abs(i) <= 3 * ComposeModel.Territory.rhythmReach + 1 && abs(j) <= 3 * ComposeModel.Territory.harmonyReach + 1 { out.insert([i, j]) } }
        return out
    }
    static func ring(_ k: Int) -> Set<[Int]> {
        Set(ComposeModel.Territory.places.filter { abs($0.0) + abs($0.1) <= k }.map { [$0.0, $0.1] })
    }
}

/// The page that does not move: paper, the terraces (one for each step from Home, stepped as the places are, so
/// their shape is the reach of each direction), washes laid on them, the four directions, Home, and the places.
/// Drawn once for a size, a palette and a territory; seeded, so it is the same each time.
fileprivate struct TerritoryGround: View, Equatable {
    let size: CGSize
    let inverted: Bool
    let seed: UInt32

    var body: some View {
        Canvas { g, _ in paint(g) }
    }

    private func paint(_ g: GraphicsContext) {
        typealias T = ComposeModel.Territory
        let c: Palette = inverted ? .inkDark : .inkLight
        let L = TerritoryLayout(size: size), u = L.u, ink = c.ink, w = size.width, h = size.height
        g.fill(Path(CGRect(origin: .zero, size: size)), with: .color(c.ground))

        // the paper: a grain of fine specks and a few broad, faint stains
        var grain = Path()
        for k in 0..<3200 {
            let x = (Brush.noise(k, 7) + 1) / 2 * w, y = (Brush.noise(k, 8) + 1) / 2 * h, r = 0.25 + 0.45 * abs(Brush.noise(k, 9))
            grain.addEllipse(in: CGRect(x: x - r, y: y - r, width: 2 * r, height: 2 * r))
        }
        g.fill(grain, with: .color(ink.opacity(inverted ? 0.05 : 0.04)))
        for k in 0..<6 {
            let p = CGPoint(x: (Brush.noise(k, 11) + 1) / 2 * w, y: (Brush.noise(k, 12) + 1) / 2 * h)
            g.fill(Brush.mass(Brush.circle(p, 140 + 120 * abs(Brush.noise(k, 13)), 60), wobble: 40, seed: 14 &+ UInt32(k), knots: 7),
                   with: .color(ink.opacity(0.006)))
        }

        // the terraces are traced on a grid a third of a step fine: ring k holds the small cells whose centres are
        // within 3k+1 small steps of Home, so its stepped edge always falls between two rings of places and never
        // on one; the outer ring is held in by the reach of Rhythm and Time
        let f = u / 3
        let fineRect: ([Int]) -> CGRect = { CGRect(x: L.home.x + CGFloat($0[0]) * f - f / 2, y: L.home.y - CGFloat($0[1]) * f - f / 2, width: f, height: f) }
        let rings = (0...T.ring).map { Terrain.fine($0 == 0 ? 2 : 3 * $0 + 1) }

        // washes: the bands two and four steps out, and two quadrants a shade deeper, mottled as watercolour dries
        var washed = Path()
        for k in 1...T.ring {
            var band = Path(), deep = Path()
            for cc in rings[k].subtracting(rings[k - 1]) {
                let r = fineRect(cc)
                band.addRect(r)
                let (x, y) = (cc[0], cc[1])
                if (x < 0 && y >= 0 && k >= 2) || (x > 0 && y < 0 && k >= 3) { deep.addRect(r) }
            }
            let a = [0, 0, 0.06, 0.018, 0.075][k]
            if a > 0 { g.fill(band, with: .color(ink.opacity(a))); washed.addPath(band) }
            g.fill(deep, with: .color(ink.opacity(0.03))); washed.addPath(deep)
        }
        var mottle = g
        mottle.clip(to: washed)
        for (k, (x, y)) in T.places.enumerated() {
            let r = L.cell(x, y)
            for j in 0..<3 {
                let s = seed &+ UInt32(k * 5 + j)
                let p = CGPoint(x: r.midX + CGFloat(Brush.noise(j, s)) * u * 0.4, y: r.midY + CGFloat(Brush.noise(j + 9, s)) * u * 0.4)
                mottle.fill(Brush.mass(Brush.circle(p, u * (0.18 + 0.2 * abs(CGFloat(Brush.noise(j + 3, s)))), 32), wobble: u * 0.05, seed: s),
                            with: .color(ink.opacity(0.016)))
            }
        }

        // the terraces' edges, drawn as a pen draws, now and then lifted
        func pen(_ a: CGPoint, _ b: CGPoint, _ width: CGFloat, _ s: UInt32, _ alpha: Double, lift: Bool = true) {
            let len = hypot(b.x - a.x, b.y - a.y)
            guard len > 0.5 else { return }
            let nx = -(b.y - a.y) / len, ny = (b.x - a.x) / len
            func pts(_ t0: CGFloat, _ t1: CGFloat) -> [CGPoint] {
                (0...6).map { j in
                    let t = t0 + (t1 - t0) * CGFloat(j) / 6, d = CGFloat(Brush.smooth(Double(t), s, knots: 2)) * 0.3
                    return CGPoint(x: a.x + (b.x - a.x) * t + nx * d, y: a.y + (b.y - a.y) * t + ny * d)
                }
            }
            let pieces: [(CGFloat, CGFloat)]
            if lift && Brush.noise(1, s) > 0.72 {
                let m = 0.3 + 0.4 * CGFloat(Brush.noise(2, s) + 1) / 2, gap = (2 + 2.5 * CGFloat(Brush.noise(3, s) + 1) / 2) / len
                pieces = [(0, max(0, m - gap / 2)), (min(1, m + gap / 2), 1)]
            } else { pieces = [(0, 1)] }
            for (t0, t1) in pieces where t1 > t0 {
                g.fill(Brush.stroke(pts(t0, t1), width: width, seed: s &+ 1, taper: (0.0, 0.0), breathe: 0.3, floor: 0.6), with: .color(ink.opacity(alpha)))
            }
        }
        for k in 1...T.ring {
            for (j, (a, b)) in Terrain.edges(rings[k], fineRect).enumerated() {
                pen(a, b, k == T.ring ? 1.1 : 0.85, seed &+ UInt32(k * 1000 + j), k == T.ring ? 0.85 : 0.6)
            }
        }

        // the four directions: exact, through Home to past the last step, a stroke across, and the name
        func line(_ a: CGPoint, _ b: CGPoint) -> Path { var p = Path(); p.move(to: a); p.addLine(to: b); return p }
        let dirs: [(String, Int, Int, Int)] = [("HARMONY", 0, 1, T.harmonyReach), ("RHYTHM", 1, 0, T.rhythmReach),
                                               ("MATERIAL", 0, -1, T.materialReach), ("TIME", -1, 0, T.timeReach)]
        for (name, dx, dy, reach) in dirs {
            let r = CGFloat(reach) + (dx == 0 ? 0.85 : 1.3)
            let end = CGPoint(x: L.home.x + CGFloat(dx) * r * u, y: L.home.y - CGFloat(dy) * r * u)
            g.stroke(line(L.home, end), with: .color(ink.opacity(0.78)), lineWidth: 0.8)
            let across = CGPoint(x: CGFloat(abs(dy)) * 6, y: CGFloat(abs(dx)) * 6)
            g.stroke(line(CGPoint(x: end.x - across.x, y: end.y - across.y), CGPoint(x: end.x + across.x, y: end.y + across.y)),
                     with: .color(ink), lineWidth: 1.4)
            let label = Text(name).font(Typeface.text(12, .medium)).tracking(4).foregroundColor(ink)
            switch (dx, dy) {
            case (0, 1): g.draw(label, at: CGPoint(x: end.x, y: end.y - 16), anchor: .bottom)
            case (0, _): g.draw(label, at: CGPoint(x: end.x, y: end.y + 16), anchor: .top)
            case (1, _): g.draw(label, at: CGPoint(x: end.x, y: end.y - 16), anchor: .bottom)
            default:     g.draw(label, at: CGPoint(x: end.x, y: end.y - 16), anchor: .bottom)
            }
        }

        // the places: a point at the centre of each step, exact
        for (x, y) in T.places where !(x == 0 && y == 0) {
            let p = L.at(x, y), r: CGFloat = x == 0 || y == 0 ? 2.4 : 1.9
            g.fill(Path(ellipseIn: CGRect(x: p.x - r, y: p.y - r, width: 2 * r, height: 2 * r)), with: .color(ink))
        }

        // Home: the same stepped diamond drawn small and firm, inside the first ring
        var fill = Path(); for cc in rings[0] { fill.addRect(fineRect(cc)) }
        g.fill(fill, with: .color(c.ground))
        for (j, (a, b)) in Terrain.edges(rings[0], fineRect).enumerated() { pen(a, b, 1.6, seed &+ UInt32(5000 + j), 1, lift: false) }
        g.draw(Text("HOME").font(Typeface.text(11, .medium)).tracking(3.5).foregroundColor(ink), at: CGPoint(x: L.home.x + 2, y: L.home.y - 8), anchor: .bottom)
    }
}

/// What the hand is doing on the territory: the pen's stroke and the one before it, the place it is held to, the
/// two-finger spread, and the ring's spring. A reference, so that drawing can move the spring without re-rendering.
fileprivate final class TerritoryFeel {
    var pen: [CGPoint] = [], trace: [CGPoint] = []
    var lifted: TimeInterval?, start: TimeInterval = 0
    var held: [Int]?, origin = [0, 0], first = true, usedTwo = false
    var two = false, base = [0, 0], baseAngle = 0.0, lastAngle = 0.0, ringShown: Int?
    private var ring: CGPoint?, vel = CGPoint.zero, last: TimeInterval = 0

    /// The place the pen is drawn to: the one held, until the pen is clearly nearer another (or off the territory).
    func magnet(_ L: TerritoryLayout, _ p: CGPoint) -> [Int]? {
        let x = Int(((p.x - L.home.x) / L.u).rounded()), y = Int(((L.home.y - p.y) / L.u).rounded())
        guard ComposeModel.Territory.valid(x, y) else { return nil }
        if let h = held, h != [x, y] {
            let a = L.at(h[0], h[1]), b = L.at(x, y)
            if hypot(p.x - a.x, p.y - a.y) < hypot(p.x - b.x, p.y - b.y) + L.u * 0.12 { return h }
        }
        return [x, y]
    }
    /// The place on terrace r nearest the direction a (radians, Rhythm 0, Harmony π/2).
    static func onRing(_ r: Int, _ a: Double) -> [Int] {
        guard r > 0 else { return [0, 0] }
        let d = abs(cos(a)) + abs(sin(a)), px = Double(r) * cos(a) / d, py = Double(r) * sin(a) / d
        let ring = ComposeModel.Territory.places.filter { abs($0.0) + abs($0.1) == r }
        let best = ring.min { hypot(Double($0.0) - px, Double($0.1) - py) < hypot(Double($1.0) - px, Double($1.1) - py) }
        return best.map { [$0.0, $0.1] } ?? [0, 0]
    }
    /// A critically damped spring towards the goal.
    func spring(to goal: CGPoint, at t: TimeInterval) -> CGPoint {
        guard var p = ring else { ring = goal; last = t; return goal }
        let dt = CGFloat(min(0.05, max(0, t - last))); last = t
        let k: CGFloat = 260, c: CGFloat = 2 * k.squareRoot()
        vel.x += (k * (goal.x - p.x) - c * vel.x) * dt; vel.y += (k * (goal.y - p.y) - c * vel.y) * dt
        p.x += vel.x * dt; p.y += vel.y * dt
        ring = p
        return p
    }
}

/// A playable graphic score: the section's territory, entered from Form (docs/TERRITORY.md). Home at the centre;
/// each terrace outward is one more step; up Harmony, right Rhythm, down Material, left Time. Touch or drag to a
/// place: it is heard from the next beat, the line going on where it was. Keep, and Form has it.
struct TerritoryView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @AppStorage("territoryInverted") private var inverted = false
    @State private var feel = TerritoryFeel()
    @State private var moving = false

    private var c: Palette { inverted ? .inkDark : .inkLight }

    var body: some View {
        GeometryReader { geo in
            let L = TerritoryLayout(size: geo.size)
            ZStack(alignment: .topLeading) {
                TerritoryGround(size: geo.size, inverted: inverted, seed: model.territory?.seed ?? 1).equatable()
                TimelineView(.animation(minimumInterval: 1.0 / 60, paused: !(seq.state.playing || moving))) { tl in
                    Canvas { g, _ in draw(g, L, uptime: ProcessInfo.processInfo.systemUptime) }
                        .id(tl.date.timeIntervalSinceReferenceDate > 0)
                }
                .contentShape(Rectangle())
                .gesture(SimultaneousGesture(
                    DragGesture(minimumDistance: 0)
                        .onChanged { v in pen(L, v.location) }
                        .onEnded { _ in lift(L) },
                    SimultaneousGesture(MagnifyGesture(), RotateGesture())
                        .onChanged { v in spread(scale: v.first?.magnification ?? 1, turn: v.second?.rotation ?? .zero) }
                        .onEnded { _ in feel.two = false; feel.ringShown = nil }))
                places(L)
                shell(L)
            }
        }
        .ignoresSafeArea()
        .environment(\.palette, c)
        .statusBarHidden()
    }

    // --- the hand: a pen with one finger, spread and turn with two (docs/TERRITORY.md, "Playing it") ----------
    /// One finger draws: the ink follows it exactly; the place it is drawn to is the one nearest the pen, held
    /// until the pen is clearly nearer another, and is sent at once (it lands on the beat, so a fast sweep is heard
    /// only where the pen is when the beat comes). A whole stroke is one Undo.
    private func pen(_ L: TerritoryLayout, _ p: CGPoint) {
        let now = ProcessInfo.processInfo.systemUptime
        if feel.lifted != nil || !moving {                                  // a new stroke
            feel.trace = feel.pen
            feel.pen = []
            feel.lifted = nil
            feel.first = true
            feel.held = model.territory.map { [$0.x, $0.y] }
            feel.origin = feel.held ?? [0, 0]
            feel.start = now
            feel.usedTwo = false
            moving = true
        }
        if feel.two || feel.usedTwo { return }
        feel.pen.append(p)
        if feel.pen.count > 600 { feel.pen.removeFirst(feel.pen.count - 600) }
        // a moment's grace, so that the first of two fingers does not move the music before the second arrives
        guard now - feel.start > 0.12, let to = feel.magnet(L, p) else { return }
        send(to)
    }
    private func lift(_ L: TerritoryLayout) {
        if !feel.usedTwo, let p = feel.pen.last, let to = feel.magnet(L, p) { send(to) }   // a tap
        feel.lifted = ProcessInfo.processInfo.systemUptime
        feel.two = false
        feel.ringShown = nil
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.8) { if feel.lifted != nil { moving = false } }
    }
    /// Two fingers: spreading goes out a terrace at a time, pinching comes back towards Home; turning walks round
    /// the terrace, through the places where two directions meet.
    private func spread(scale: CGFloat, turn: Angle) {
        guard let t = model.territory else { return }
        if !feel.two {
            if !moving || feel.lifted != nil {                              // two fingers before the pen knew of one
                feel.origin = [t.x, t.y]; feel.held = feel.origin; feel.first = true; feel.lifted = nil; moving = true
            }
            feel.two = true
            feel.usedTwo = true
            feel.pen = []
            feel.base = feel.origin
            feel.baseAngle = feel.base == [0, 0] ? feel.lastAngle : atan2(Double(feel.base[1]), Double(feel.base[0]))
            _ = t
        }
        let r0 = abs(feel.base[0]) + abs(feel.base[1])
        let r = min(ComposeModel.Territory.ring, max(0, r0 + Int((log(max(0.05, Double(scale))) / log(1.32)).rounded())))
        let a = feel.baseAngle - turn.radians
        feel.ringShown = r
        if r > 0 { feel.lastAngle = a }
        send(TerritoryFeel.onRing(r, a))
    }
    private func send(_ to: [Int]) {
        guard to != feel.held else { return }
        feel.held = to
        model.territoryMove(to[0], to[1], seq, remember: feel.first)
        feel.first = false
    }

    /// The places as the accessibility tree sees them (the field itself takes the touches).
    private func places(_ L: TerritoryLayout) -> some View {
        ForEach(ComposeModel.Territory.places.indices, id: \.self) { k in
            let (x, y) = ComposeModel.Territory.places[k]
            Color.clear.frame(width: 30, height: 30)
                .position(L.at(x, y))
                .allowsHitTesting(false)
                .accessibilityElement()
                .accessibilityLabel(ComposeModel.Territory.label(x, y))
                .accessibilityAddTraits(.isButton)
                .accessibilityAction { model.territoryMove(x, y, seq) }
                .accessibilityIdentifier("territory.\(x).\(y)")
        }
    }

    // --- the shell: which section, where it stands, and Back, Home, Undo, Keep --------------------------------------
    private func shell(_ L: TerritoryLayout) -> some View {
        let i = model.territoryOpen ?? 0
        let s = model.form.indices.contains(i) ? model.form[i] : nil
        let t = model.territory
        let r = t.map { ComposeModel.realize($0, $0.x, $0.y) }
        let pending = model.territorySent != model.territorySounding
        let steps = t?.steps ?? 0
        let rule = Rectangle().fill(c.ink.opacity(0.55)).frame(width: 84, height: 0.7)
        return ZStack(alignment: .topLeading) {
            VStack(alignment: L.wide ? .leading : .center, spacing: 8) {
                HStack(spacing: 16) {
                    if !L.wide { rule }
                    Text("\(i + 1)   \((s?.name ?? "").uppercased())").font(Typeface.text(14, .medium)).tracking(5).foregroundStyle(c.ink)
                        .accessibilityIdentifier("territory.section")
                    if !L.wide { rule }
                }
                Text("\(s.map { $0.bars == 0 ? "until moved on" : "\($0.bars) bars" } ?? "")  ·  from \(s?.from ?? "")  ·  looping")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet)
            }
            .frame(maxWidth: L.wide ? nil : .infinity, alignment: L.wide ? .leading : .center)
            .padding(.leading, L.wide ? 48 : 0).padding(.top, 40)
            HStack {
                Spacer()
                Button { inverted.toggle() } label: {
                    Text(inverted ? "Light" : "Inverted").font(Typeface.text(13)).foregroundStyle(c.quiet)
                        .frame(minWidth: 44, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("territory.invert")
            }
            .padding(.trailing, 118).padding(.top, 52)
            VStack(alignment: .trailing, spacing: 6) {
                Spacer()
                Text(ComposeModel.Territory.label(t?.x ?? 0, t?.y ?? 0))
                    .font(Typeface.title(30)).foregroundStyle(c.ink).tracking(Typeface.tight(30))
                    .accessibilityIdentifier("territory.place")
                    .accessibilityValue(r.map { ComposeModel.digest($0) } ?? "")
                Text(steps == 0 ? "the section as it was written" : "\(["", "one step", "two steps", "three steps", "four steps"][min(4, steps)]) from Home")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet)
                Text(r?.words.joined(separator: "  ·  ") ?? "")
                    .font(Typeface.text(13)).foregroundStyle(c.ink).multilineTextAlignment(.trailing)
                    .frame(maxWidth: L.size.width * 0.36, alignment: .trailing)
                    .accessibilityIdentifier("territory.words")
                Text(pending ? "from the next beat" : "sounding").font(Typeface.text(12, .medium))
                    .foregroundStyle(pending ? c.accent : c.quiet).accessibilityIdentifier("territory.state")
                HStack(spacing: 26) {
                    word("Back", "territory.back") { model.territoryBack(seq) }
                    word("Home", "territory.home") { model.territoryHome(seq) }
                    word("Undo", "territory.undo") { model.territoryUndoMove(seq) }.disabled(model.territoryUndo.isEmpty)
                    word("Keep", "territory.keep", strong: true) { model.territoryKeep(seq) }
                }
                .padding(.top, 10)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing)
            .padding(.trailing, 48).padding(.bottom, 30)
        }
    }
    private func word(_ s: String, _ id: String, strong: Bool = false, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(s.uppercased()).font(Typeface.text(14, strong ? .semibold : .medium)).tracking(3.5).foregroundStyle(strong ? c.accent : c.ink)
                .frame(minWidth: 44, minHeight: 48).contentShape(Rectangle())
        }
        .buttonStyle(.plain).accessibilityIdentifier(id).accessibilityLabel(s)
    }

    // --- what moves: vermilion where you intervene, the loop, the line as it sounds ------------------------------
    private func draw(_ g: GraphicsContext, _ L: TerritoryLayout, uptime: TimeInterval) {
        guard let t = model.territory else { return }
        let ink = c.ink, accent = c.accent, u = L.u
        let sx = model.territorySounding.first ?? 0, sy = model.territorySounding.last ?? 0
        let tx = model.territorySent.first ?? 0, ty = model.territorySent.last ?? 0
        func disc(_ p: CGPoint, _ r: CGFloat) -> Path { Path(ellipseIn: CGRect(x: p.x - r, y: p.y - r, width: 2 * r, height: 2 * r)) }
        func line(_ pts: [CGPoint]) -> Path { var p = Path(); p.addLines(pts); return p }
        // a route is drawn on the fine grid of the terraces, so that it steps around Home as they do
        let f = u / 3, home = Terrain.fine(2)
        let rect: ([Int]) -> CGRect = { CGRect(x: L.home.x + CGFloat($0[0]) * f - f / 2, y: L.home.y - CGFloat($0[1]) * f - f / 2, width: f, height: f) }
        func fine(_ cells: [[Int]]) -> [[Int]] {
            cells.flatMap { c in (-1...1).flatMap { i in (-1...1).map { j in [3 * c[0] + i, 3 * c[1] + j] } } }.filter { !home.contains($0) }
        }

        // what sounds: the steps it is made through, laid in vermilion wash with a firmer edge
        let sounding = fine(Terrain.route(sx, sy))
        if !sounding.isEmpty {
            var area = Path(); for cc in sounding { area.addRect(rect(cc)) }
            g.fill(area, with: .color(accent.opacity(inverted ? 0.26 : 0.17)))
            var m = g
            m.clip(to: area)
            for (k, cc) in sounding.enumerated() {
                let r = rect(cc).insetBy(dx: -f, dy: -f)
                for j in 0..<(k % 3 == 0 ? 1 : 0) {
                    let s = t.seed &+ UInt32(7000 + k * 5 + j)
                    let p = CGPoint(x: r.midX + CGFloat(Brush.noise(j, s)) * u * 0.45, y: r.midY + CGFloat(Brush.noise(j + 4, s)) * u * 0.45)
                    m.fill(Brush.mass(Brush.circle(p, u * 0.28, 32), wobble: u * 0.06, seed: s), with: .color(accent.opacity(0.07)))
                }
            }
            for (a, b) in Terrain.edges(Set(sounding), rect) { g.stroke(line([a, b]), with: .color(accent), lineWidth: 1.3) }
        }
        // what is coming: the steps of the place asked for, outlined
        if tx != sx || ty != sy {
            for (a, b) in Terrain.edges(Set(fine(Terrain.route(tx, ty))), rect) {
                g.stroke(line([a, b]), with: .color(accent), style: StrokeStyle(lineWidth: 1.2, dash: [4, 3]))
            }
        }
        // the terrace being spread to, while two fingers are down
        if let r = feel.ringShown, r > 0 {
            for (a, b) in Terrain.edges(Terrain.fine(3 * r + 1), rect) { g.stroke(line([a, b]), with: .color(accent.opacity(0.55)), lineWidth: 1.4) }
        }
        // the stroke before this one, left in the paper; the pen's ink, vermilion while it draws, settling into it
        if feel.trace.count > 1 {
            g.fill(Brush.stroke(Brush.through(feel.trace, 4), width: 1.6, seed: t.seed &+ 31, taper: (0.1, 0.3), breathe: 0.4, floor: 0.2), with: .color(ink.opacity(0.10)))
        }
        if feel.pen.count > 1 {
            let fade = feel.lifted.map { min(1, (uptime - $0) / 1.4) } ?? 0
            let p = Brush.stroke(Brush.through(feel.pen, 4), width: 2.2, seed: t.seed &+ 33, taper: (0.15, 0.05), breathe: 0.4, floor: 0.25)
            if fade < 1 { g.fill(p, with: .color(accent.opacity(0.85 * (1 - fade)))) }
            g.fill(p, with: .color(ink.opacity(0.10 * fade)))
        }
        // the ring: it follows the place asked for on a spring, and rests on what sounds
        let goal = L.at(tx, ty)
        let rp = feel.spring(to: goal, at: uptime)
        if tx != sx || ty != sy || hypot(rp.x - goal.x, rp.y - goal.y) > 1 {
            g.stroke(disc(rp, 10), with: .color(accent), lineWidth: 2)
        }
        g.fill(disc(L.at(sx, sy), 4.5), with: .color(accent))
        if sx != 0 || sy != 0 { g.fill(disc(L.home, 2.4), with: .color(ink)) }

        // the loop of the section: a small exact dial, a mark for each bar, the arc of how far it has played
        if let i = model.territoryOpen, model.form.indices.contains(i) {
            let bars = max(1, model.form[i].bars == 0 ? 8 : model.form[i].bars)
            let lc = L.dial, lr: CGFloat = 22
            g.stroke(disc(lc, lr), with: .color(ink.opacity(0.7)), lineWidth: 0.8)
            for b in 0..<bars {
                let a = -Double.pi / 2 + Double(b) / Double(bars) * 2 * .pi, d = CGPoint(x: cos(a), y: sin(a))
                let r1 = lr + (b == 0 ? 7 : 4)
                g.stroke(line([CGPoint(x: lc.x + lr * d.x, y: lc.y + lr * d.y), CGPoint(x: lc.x + r1 * d.x, y: lc.y + r1 * d.y)]),
                         with: .color(ink), lineWidth: b == 0 ? 1.4 : 0.8)
            }
            let beats = Double(max(1, seq.state.beatsPerBar))
            let frac = min(1, max(0, (Double(model.sectionBar) + seq.state.beat.truncatingRemainder(dividingBy: beats) / beats) / Double(bars)))
            var arc = Path()
            arc.addArc(center: lc, radius: lr - 5, startAngle: .radians(-.pi / 2), endAngle: .radians(-.pi / 2 + frac * 2 * .pi), clockwise: false)
            g.stroke(arc, with: .color(ink), style: StrokeStyle(lineWidth: 4, lineCap: .butt))
            g.draw(Text("BAR \(min(bars, model.sectionBar + 1)) OF \(bars)").font(Typeface.text(10, .medium)).tracking(2.5).foregroundColor(c.quiet),
                   at: CGPoint(x: lc.x, y: lc.y + lr + 14), anchor: .top)
        }

        // the line as it sounds, along the foot, over Home in grey
        let box = L.score
        let now = ComposeModel.realize(t, sx, sy).line
        let span = CGFloat(max(now.length, t.home.length, 1))
        let degs = (now.notes + t.home.notes).map { Int($0.degree) }
        let lo = CGFloat((degs.min() ?? 0) - 1), hi = CGFloat((degs.max() ?? 7) + 1)
        func y(_ d: Int) -> CGFloat { box.maxY - (CGFloat(d) - lo) / max(1, hi - lo) * box.height }
        func xx(_ tick: Int) -> CGFloat { box.minX + CGFloat(tick) / span * box.width }
        var bl = 0
        while bl <= Int(span) {
            g.stroke(line([CGPoint(x: xx(bl), y: box.minY - 6), CGPoint(x: xx(bl), y: box.maxY + 6)]), with: .color(ink.opacity(0.3)), lineWidth: 0.7)
            bl += max(1, now.bar)
        }
        for n in t.home.notes {
            g.stroke(line([CGPoint(x: xx(n.at), y: y(n.degree)), CGPoint(x: xx(n.at + n.len), y: y(n.degree))]), with: .color(ink.opacity(0.18)), lineWidth: 3)
        }
        for n in now.notes {
            let a = CGPoint(x: xx(n.at), y: y(n.degree))
            g.stroke(line([a, CGPoint(x: xx(n.at + n.len), y: y(n.degree))]), with: .color(ink), lineWidth: 1.2)
            g.fill(disc(a, 2.4), with: .color(ink))
        }
        if seq.state.playing, model.lanes.indices.contains(0), let ph = lanePlayhead(seq, model.lanes[0], at: uptime) {
            let px = box.minX + CGFloat(ph) * CGFloat(now.length) / span * box.width
            g.stroke(line([CGPoint(x: px, y: box.minY - 12), CGPoint(x: px, y: box.maxY + 12)]), with: .color(ink), lineWidth: 1)
        }
    }
}

/// On Form: how far a section stands from its Home, as a small diamond with its place marked, and in words.
struct DepartureGlyph: View {
    let territory: ComposeModel.Territory?
    @Environment(\.palette) private var c
    var body: some View {
        let x = territory?.x ?? 0, y = territory?.y ?? 0
        HStack(spacing: 8) {
            Canvas { g, size in
                let m = CGPoint(x: size.width / 2, y: size.height / 2), s = size.width / 2 / CGFloat(ComposeModel.Territory.ring)
                var d = Path()
                for k in [2, 4] {
                    let r = CGFloat(k) * s
                    d.move(to: CGPoint(x: m.x, y: m.y - r)); d.addLine(to: CGPoint(x: m.x + r, y: m.y))
                    d.addLine(to: CGPoint(x: m.x, y: m.y + r)); d.addLine(to: CGPoint(x: m.x - r, y: m.y)); d.closeSubpath()
                }
                g.stroke(d, with: .color(c.quiet), lineWidth: 0.7)
                g.fill(Path(ellipseIn: CGRect(x: m.x - 2.5, y: m.y - 2.5, width: 5, height: 5)), with: .color(c.ink))
                if x != 0 || y != 0 {
                    let p = CGPoint(x: m.x + CGFloat(x) * s, y: m.y - CGFloat(y) * s)
                    var l = Path(); l.move(to: m); l.addLine(to: p)
                    g.stroke(l, with: .color(c.ink), lineWidth: 1.2)
                    g.fill(Path(ellipseIn: CGRect(x: p.x - 3.5, y: p.y - 3.5, width: 7, height: 7)), with: .color(c.ink))
                }
            }
            .frame(width: 30, height: 30)
            Text(ComposeModel.Territory.label(x, y)).font(Typeface.text(13)).foregroundStyle(c.quiet)
        }
        .accessibilityElement(children: .combine)
        .accessibilityLabel("Departure: \(ComposeModel.Territory.label(x, y))")
    }
}
