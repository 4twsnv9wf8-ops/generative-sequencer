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
    @Published var solo: Int?
    private var nextId = 2
    /// Players that have joined and wait for their source's pattern to come round before they take their phrase.
    private var entering: [Int: Int] = [:]            // player → bars waited

    func player(_ id: Int) -> Player? { players.first { $0.id == id } }
    private func pi(_ id: Int) -> Int? { players.firstIndex { $0.id == id } }
    private func voice(_ id: String, _ seq: Sequencer) -> Int? { seq.voices.first { $0.id == id }?.index }
    func voices(_ p: Player, _ seq: Sequencer) -> [Int] { p.voiceIds.compactMap { voice($0, seq) } }
    func laneOf(player id: Int) -> Int? { player(id)?.lane }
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
        entering[id] = nil
        if solo == id { solo = nil }
        if selected == id { selected = nil }
        if let l = gone.lane {
            lanes.remove(at: l)
            for k in players.indices { if let x = players[k].lane, x > l { players[k].lane = x - 1 } }
        }
        for k in players.indices where players[k].source == id {               // who followed it follows what it followed
            players[k].source = gone.source
            if players[k].technique.needsPhraseSource { entering[players[k].id] = 0 }
        }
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
    func audible(_ p: Player) -> Bool { !p.muted && (solo == nil || solo == p.id) }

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
        let json = EnsembleScene.json(players)
        guard json != seq.sceneJSON else { applyLive(seq); return }
        if seq.state.playing { _ = seq.replace(json: json) }
        else { _ = seq.load(json: json); restore(seq) }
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
        for i in lanes.indices {
            guard let p = player(lanes[i].player) else { continue }
            lanes[i].voice = voice(p.voiceIds[0], seq) ?? -1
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
        default: break
        }
        propagate(p.id, seq, when: 2)
    }
    /// What a player plays changed: those that take their phrase from it follow, landing with it.
    private func propagate(_ id: Int, _ seq: Sequencer, when: Int32) {
        for f in players where f.source == id && entering[f.id] == nil {
            switch f.technique {
            case .phase:
                if let v = voices(f, seq).first, let ph = plays(id) { _ = seq.setPhrase(v, ph, when: when) }
                propagate(f.id, seq, when: when)
            case .process:
                guard let l = f.lane, let ph = plays(id) else { continue }
                lanes[l].phrase = ph
                let r = lanes[l].process.range(ph)
                lanes[l].process.level = min(max(lanes[l].process.level, r.lowerBound), r.upperBound)
                showing(l) { stageNow(l, seq, when: when) }
            case .harmony: reharmonize(f.id, seq, when: when)
            default: break
            }
        }
    }

    private var ready = false

    // --- kept between launches --------------------------------------------------------------------------------
    /// The ensemble as it was left: its players and their settings, the phrases (with some of their history), the
    /// key's motion and the tempo. Written within two seconds of a change; read when the app starts.
    private struct Saved: Codable {
        var players: [Player]
        var lanes: [Lane]
        var nextId: Int
        var selected: Int?
        var keyMoves: Bool
        var keyRate: Int
        var keyMotion: KeyMotion.Settings
        var tempo: Double?
        var keyPedal: Int?
    }
    private static let savedKey = "composeEnsemble"
    private weak var seqRef: Sequencer?
    private var savedTempo: Double?
    private var saving: AnyCancellable?

    private func saveNow() {
        var ls = lanes
        for i in ls.indices { ls[i].history = Array(ls[i].history.suffix(16)) }
        let s = Saved(players: players, lanes: ls, nextId: nextId, selected: selected, keyMoves: keyMoves, keyRate: keyRate,
                      keyMotion: keyMotion, tempo: seqRef?.state.bpm ?? savedTempo, keyPedal: keyPedal)
        if let d = try? JSONEncoder().encode(s) { UserDefaults.standard.set(d, forKey: Self.savedKey) }
    }
    private func load() {
        guard let d = UserDefaults.standard.data(forKey: Self.savedKey), let s = try? JSONDecoder().decode(Saved.self, from: d),
              s.players.first?.technique == .melody, !s.lanes.isEmpty, s.lanes[0].player == 0 else { return }
        players = s.players
        lanes = s.lanes
        nextId = max(s.nextId, (s.players.map(\.id).max() ?? 0) + 1)
        selected = s.selected
        keyMoves = s.keyMoves
        keyRate = s.keyRate
        keyMotion = s.keyMotion
        keyPedal = s.keyPedal ?? 0
        savedTempo = s.tempo
        for i in lanes.indices where lanes[i].phrase != nil { lanes[i].status = "As you left it" }
    }

    init() {
        if let d = UserDefaults.standard.data(forKey: "composeLibrary"), let k = try? JSONDecoder().decode([Kept].self, from: d) { library = k }
        if let d = UserDefaults.standard.data(forKey: "composeLived"), let k = try? JSONDecoder().decode([Kept].self, from: d) { lived = k }
        if !ProcessInfo.processInfo.arguments.contains("-freshEnsemble") { load() }
        saving = objectWillChange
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
            _ = seq.load(json: EnsembleScene.json(players))
            restore(seq)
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
        propagate(lanes[i].player, seq, when: 2)
        lanes[i].status = ok ? (seq.state.playing ? "\(what) · at the next bar line" : what) : "Not taken: try again"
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
    /// Nothing waiting goes ahead: what plays goes on as it is.
    func hold(_ i: Int, _ seq: Sequencer) {
        let v = lanes[i].voice
        let waiting = seq.state.voices.indices.contains(v) && seq.state.voices[v].varPending
        if v >= 0 { seq.cancelPending(v) }
        lanes[i].process.auto = false
        if waiting, let back = lanes[i].history.popLast() { lanes[i].phrase = back }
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
    /// What was played on the keyboard in the last bars becomes the phrase.
    func take(_ i: Int, _ seq: Sequencer) async {
        guard seq.state.playing else { lanes[i].status = "Press Play, play on the keyboard, then Take"; return }
        let bars = lanes[i].bars
        seq.recordPattern(V.take, from: V.keys, bars: bars)
        try? await Task.sleep(for: .milliseconds(150))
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
        let s = lanes[i].process.apply(p)
        lanes[i].process.stage = s
        lanes[i].process.stagedAt = cycles(lanes[i].voice, seq)
        guard lanes[i].voice >= 0, entering[lanes[i].player] == nil else { return }
        _ = seq.setPhrase(lanes[i].voice, s, when: when)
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
        _ = seq.setPhrase(vs[0], h.upper, when: when)
        _ = seq.setPhrase(vs[1], h.middle, when: when)
        _ = seq.setPhrase(vs[2], h.bass, when: when)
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
        let numerals = ["I", "II", "III", "IV", "V", "VI", "VII", "VIII"]
        func semis(_ d: Int) -> Int { steps[((d % n) + n) % n] + 12 * (d >= 0 ? d / n : -((-d + n - 1) / n)) }
        var out: [String] = []
        for ch in r.chords {
            let t = semis(ch.root + 2) - semis(ch.root), f = semis(ch.root + 4) - semis(ch.root)
            var name = n == 7 ? numerals[ch.root] : "\(ch.root + 1)"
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
        keyNote += " · \(ComposeView.noteName(pc)) held below"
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
        seq.setKey(tonic: nil, scale: nil, .bar)
        keyNote = "Home"
        pedal(from: (s.tonic, s.scale), to: (s.sceneTonic, s.sceneScale), seq)
    }
    func keyChoose(_ seq: Sequencer, tonic: Int?, scale: Int?) {
        keyOpen = false
        seq.setKey(tonic: tonic ?? seq.state.tonic, scale: scale ?? seq.state.scale, .bar)
        keyNote = ""
    }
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
        guard let m = KeyMotion.move(op, home: (s.sceneTonic, KeyMotion.pcs(s.sceneScale)), now: (s.tonic, KeyMotion.pcs(s.scale)),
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
            showing(i) { adoptNow(i, q, "Reheard in \(ComposeView.noteName(m.tonic)) \(Sequencer.scaleName(scale))", seq, remember: true) }
        }
        scaleAhead = nil
        seq.setKey(tonic: m.tonic, scale: scale, .bar)
        keyAway = m.tonic == s.sceneTonic && m.pcs == KeyMotion.pcs(s.sceneScale) ? 0 : keyAway + 1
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
        for p in players {
            let vs = voices(p, seq)
            if p.technique == .harmony, let h = p.reading, vs.count == 3 {
                for (ph, part, v) in [(h.upper, "upper", vs[0]), (h.middle, "middle", vs[1]), (h.bass, "bass", vs[2])] where s.voices.indices.contains(v) {
                    parts.append(Score.Part(phrase: ph, registerBase: s.voices[v].registerBase, name: "\(p.name) \(part)", channel: p.channel))
                }
            } else if p.technique == .ostinato, let v = vs.first, s.voices.indices.contains(v), audible(p) {
                let o = p.ostinatoNow
                let ph = o.phrase(steps: min(o.period, 128), bar: max(1, s.beatsPerBar) * Phrase.tpq, scaleSize: max(1, Sequencer.scaleSteps(s.scale).count))
                parts.append(Score.Part(phrase: ph, registerBase: s.voices[v].registerBase, name: p.name, channel: p.channel))
            } else if let ph = plays(p.id), let v = vs.first, s.voices.indices.contains(v), audible(p) {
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
            if let score = Score.musicXML(recording: rec, tonic: s.sceneTonic, scale: s.sceneScale, beatsPerBar: max(1, s.beatsPerBar)),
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

struct ComposeView: View {
    @AppStorage("composeSurface") private var surface = "controls"
    @State private var exported: [URL] = []
    @State private var showVocabulary = false
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                transport
                if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8) }
                surfaceSwitch.padding(.top, 22)
                if surface == "touch" { TouchSurface().padding(.top, 14) }
                else { LaneView(index: 0, title: "Melody").padding(.top, 14) }
                EnsembleStrip().padding(.top, 30)
                if let id = model.selected, id != 0, model.player(id) != nil { PlayerPanel(id: id).padding(.top, 18) }
                library.padding(.top, 30)
            }
            .padding(.horizontal, 36)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .onAppear { model.prepare(app) }
        .sheet(isPresented: Binding(get: { !exported.isEmpty }, set: { if !$0 { exported = [] } })) {
            ShareSheet(items: exported).ignoresSafeArea()
        }
        .onChange(of: seq.state.voices.map(\.cycles)) { _, _ in model.tick(seq) }
        .onChange(of: seq.state.bar) { _, _ in model.barTick(seq) }
        .onChange(of: seq.state.voices.map(\.varPending)) { _, _ in model.tick(seq) }
        .onChange(of: seq.state.sceneGeneration) { _, _ in model.sync(seq) }
        .onChange(of: seq.voices.map(\.id)) { _, _ in model.sync(seq) }
    }

    private var transport: some View {
        let s = seq.state
        return HStack(alignment: .center, spacing: 24) {
            Button { s.playing ? seq.stop() : seq.play() } label: {
                ZStack {
                    Rectangle().fill(s.playing ? c.ink : Color.clear)
                    Rectangle().strokeBorder(c.ink, lineWidth: 1.5)
                    Image(systemName: s.playing ? "stop.fill" : "play.fill").font(.system(size: 20)).foregroundStyle(s.playing ? c.ground : c.ink)
                }
                .frame(width: 56, height: 56)
            }
            .buttonStyle(.plain)
            .accessibilityLabel(s.playing ? "Stop" : "Play")
            VStack(alignment: .leading, spacing: 2) {
                Text("tempo").font(Typeface.text(12)).foregroundStyle(c.quiet)
                HStack(spacing: 6) {
                    Button { seq.setTempo(max(30, s.bpm - 4)) } label: { Image(systemName: "minus").frame(width: 44, height: 44) }
                        .accessibilityLabel("Slower")
                    Text("\(Int(s.bpm.rounded()))").font(Typeface.number(28)).foregroundStyle(c.ink).frame(minWidth: 52)
                    Button { seq.setTempo(min(240, s.bpm + 4)) } label: { Image(systemName: "plus").frame(width: 44, height: 44) }
                        .accessibilityLabel("Faster")
                }
                .buttonStyle(.plain).foregroundStyle(c.quiet)
            }
            VStack(alignment: .leading, spacing: 2) {
                Text("bar · beat").font(Typeface.text(12)).foregroundStyle(c.quiet)
                Text(String(format: "%d·%d", s.bar + 1, Int(s.beat) + 1)).font(Typeface.number(28)).foregroundStyle(c.ink).frame(minWidth: 80, alignment: .leading)
            }
            KeyMenu()
            Spacer()
            let rec = s.recording
            Button { model.record(seq) } label: {
                VStack(spacing: 3) {
                    Image(systemName: rec == .off ? "record.circle" : "stop.circle").font(.system(size: 16))
                    Text(rec == .off ? "Record" : rec == .waiting ? "From the bar" : rec == .full ? "Full" : "Recording").font(Typeface.text(12))
                }
                .foregroundStyle(rec == .off ? c.ink : c.accent).frame(width: 96, height: 56)
                .overlay(Rectangle().strokeBorder(rec == .off ? c.rule : c.accent, lineWidth: 1))
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityLabel(rec == .off ? "Record" : "Stop recording")
            Button { exported = model.exportScore(seq) } label: {
                VStack(spacing: 3) {
                    Image(systemName: "square.and.arrow.up").font(.system(size: 16))
                    Text("Export").font(Typeface.text(12))
                }
                .foregroundStyle(c.ink).frame(width: 96, height: 56)
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityLabel("Export score")
        }
    }

    /// Controls, or the touch surface: an experiment in playing the phrase by hand (docs/TOUCH.md).
    private var surfaceSwitch: some View {
        HStack(spacing: 10) {
            Text("Surface").font(Typeface.text(12)).foregroundStyle(c.quiet)
            HStack(spacing: 4) {
                Chip(text: "Controls", on: surface != "touch", height: 44) { surface = "controls" }
                Chip(text: "Touch", on: surface == "touch", height: 44) { surface = "touch" }
            }
            .fixedSize()
            Text(surface == "touch" ? "An experiment: draw on the phrase, hear it at the next bar line, keep it or go back."
                                    : "Touch: draw on the phrase instead (an experiment).")
                .font(Typeface.text(13)).foregroundStyle(c.quiet)
            Spacer()
        }
    }

    private var library: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) {
                Text("Library").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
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
                Text("Phrases you keep wait here, to come back to.").font(Typeface.text(14)).foregroundStyle(c.quiet)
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
                            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                        }
                    }
                }
                .scrollIndicators(.hidden)
            }
        }
    }

    static func noteName(_ pc: Int) -> String { ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"][((pc % 12) + 12) % 12] }
}

/// The ensemble: a tile for each player (tap to open it), and "+" to add one or begin from a line-up.
private struct EnsembleStrip: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var adding = false

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Ensemble").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
            HStack(spacing: 8) {
                ForEach(model.players) { p in tile(p) }
                if model.players.count < ComposeModel.maxPlayers {
                    Button { adding = true } label: {
                        Image(systemName: "plus").font(.system(size: 18)).foregroundStyle(c.ink)
                            .frame(width: 56, height: 56)
                            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Add a player")
                    .popover(isPresented: $adding) { AddPanel(close: { adding = false }).environmentObject(seq).environmentObject(model).padding(20).frame(width: 520) }
                }
                Spacer(minLength: 0)
            }
        }
    }

    private func tile(_ p: Player) -> some View {
        let on = model.selected == p.id || (p.id == 0 && model.selected == nil)
        let sounding = model.voices(p, seq).contains { seq.state.voices.indices.contains($0) && !seq.state.voices[$0].notes.isEmpty }
        let waiting = model.isEntering(p.id)
        return Button { model.selected = p.id == 0 ? nil : (model.selected == p.id ? nil : p.id) } label: {
            VStack(alignment: .leading, spacing: 4) {
                HStack(spacing: 6) {
                    Circle().fill(sounding ? c.accent : c.rule).frame(width: 8, height: 8)
                    Text(p.name).font(Typeface.text(14, .medium)).foregroundStyle(c.ink).lineLimit(1)
                }
                Text(waiting ? "coming in" : "ch \(p.channel)" + (model.solo == p.id ? " · solo" : p.muted ? " · muted" : ""))
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1)
            }
            .padding(.horizontal, 10)
            .frame(minWidth: 104, minHeight: 56, alignment: .leading)
            .background(on ? c.surface : Color.clear)
            .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: on ? 1.5 : 1))
            .opacity(model.audible(p) ? 1 : 0.45)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(p.name)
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
    let id: Int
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
                    Button { model.remove(id, seq) } label: {
                        Label("Remove", systemImage: "xmark").font(Typeface.text(13)).foregroundStyle(c.quiet)
                            .padding(.horizontal, 10).frame(minHeight: 36)
                            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Remove \(p.name)")
                }
                HStack(alignment: .top, spacing: 24) {
                    let srcs = model.sources(for: p)
                    if p.technique != .second && p.technique != .ostinato && !srcs.isEmpty {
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
                    group(" ") {
                        Chip(text: "Mute", on: p.muted) { model.live(id, seq) { $0.muted.toggle() } }
                        Chip(text: "Solo", on: model.solo == id) { model.toggleSolo(id, seq) }
                    }
                }
                technique(p)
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
                    if surface == "touch" { PhaseStrip(voice: v, phrase: model.plays(p.source)) }
                    PhasePanel(voice: v)
                }
            }
        case .harmony:
            HarmonyPanel(id: id)
        case .process:
            if let l = p.lane { LaneView(index: l, title: "What it plays", copy: true) }
        case .second:
            if let l = p.lane { LaneView(index: l, title: "Its phrase") }
        case .ostinato:
            OstinatoPanel(id: id)
        case .melody:
            EmptyView()
        }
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
                .overlay(Rectangle().strokeBorder(pending ? c.accent : c.rule, lineWidth: 1))
            if !copy { HStack(spacing: 8) {
                act("Generate", "sparkles") { model.generate(index, seq) }
                act("More like this", "arrow.triangle.2.circlepath") { model.more(index, seq) }
                act("Take from keyboard", "pianokeys") { Task { await model.take(index, seq) } }
                Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                act("Develop", "arrow.up.right") { model.develop(index, seq) }
                act("Simplify", "minus") { model.simplify(index, seq) }
                act("Answer", "arrowshape.turn.up.left") { model.answer(index, seq) }
                act("Hold", "pause") { model.hold(index, seq) }
                act("Undo", "arrow.uturn.backward") { model.undo(index, seq) }
                act("Keep", "tray.and.arrow.down") { model.keep(index) }
            } }
            ProcessRow(index: index)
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
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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
    var body: some View {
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
        .background(c.surface.opacity(waiting ? 0.9 : 0.5))
        .accessibilityElement()
        .accessibilityLabel(phrase.map { "\($0.notes.count) notes" } ?? "empty")
    }
}

/// Phasing directed by hand: the copy drifts ahead or behind the phrase, by gliding (continuous, Reich’s
/// Piano Phase) or by whole steps (discrete), on its own or one step at a time, and returns to unison.
private struct PhasePanel: View {
    let voice: Int
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    private static let drifts: [Double] = [0.5, 1, 2, 4, 8, 16]      // bars
    private static let holds: [Double] = [0, 0.5, 1, 2, 4, 8]        // bars

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let bpb = Double(max(1, seq.state.beatsPerBar))
        let discrete = v.phaseMode == 2
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .firstTextBaseline, spacing: 16) {
                Text(Self.offset(v.phaseOffset)).font(Typeface.number(28)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("phase.offset")
                Text(Self.state(v)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("phase.state")
            }
            HStack(spacing: 6) {
                if v.phaseState == 2 { act("Hold", "pause.fill") { seq.phase(voice, .hold) } }
                else { act("Go", "play.fill") { seq.phase(voice, .go) } }
                act("Step ahead", "chevron.right") { seq.phase(voice, .forward) }
                act("Step behind", "chevron.left") { seq.phase(voice, .back) }
                act("Return", "arrow.uturn.backward") { seq.phase(voice, .returnToUnison) }
                act("Reverse", "arrow.left.arrow.right") { seq.phase(voice, .reverse) }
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

    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 16))
                Text(name).font(Typeface.text(12)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .foregroundStyle(c.ink)
            .frame(maxWidth: .infinity, minHeight: 56)
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("phase.\(name)")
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
                    if pr.auto { act("Stay", "pause.fill") { model.processGo(index, false) } }
                    else { act("Go on", "play.fill") { model.processGo(index, true) } }
                    act("Stage back", "minus") { model.processStep(index, -1, seq) }
                    act("Stage on", "plus") { model.processStep(index, 1, seq) }
                    act("Turn round", "arrow.left.arrow.right") { model.processReverse(index) }
                    act(pr.kind == .cells ? "As written" : "Whole", "arrow.uturn.backward") { model.processReturn(index, seq) }
                    if pr.kind == .build { act("Another order", "shuffle") { model.processOrder(index, seq) } }
                    Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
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
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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
private struct KeyMenu: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var shown = false

    var body: some View {
        let s = seq.state
        Button { shown = true } label: {
            VStack(alignment: .leading, spacing: 2) {
                Text("key").font(Typeface.text(12)).foregroundStyle(c.quiet)
                HStack(spacing: 6) {
                    Text("\(ComposeView.noteName(s.tonic)) \(Sequencer.scaleName(s.scale))").font(Typeface.text(20)).foregroundStyle(c.ink)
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

private struct KeyPanel: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let open = [("major-pentatonic", "Pentatonic"), ("whole-tone", "Whole tone"), ("half-whole-dim", "Octatonic")]
    private static let choices = ["ionian", "dorian", "phrygian", "lydian", "mixolydian", "aeolian", "locrian", "harmonic-minor", "melodic-minor", "major-pentatonic", "minor-pentatonic"]

    var body: some View {
        let s = seq.state
        VStack(alignment: .leading, spacing: 14) {
            Text("\(ComposeView.noteName(s.tonic)) \(Sequencer.scaleName(s.scale))").font(Typeface.title(24)).foregroundStyle(c.ink)
            Text("Changes land at the next bar line. The phrases keep their degrees, so they follow.")
                .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            section("Direct it") {
                HStack(spacing: 6) {
                    button("Brighter") { model.keyBrighter(seq) }
                    button("Darker") { model.keyDarker(seq) }
                    button("Up a fifth") { model.keyFifth(seq, up: true) }
                    button("Down a fifth") { model.keyFifth(seq, up: false) }
                }
                HStack(spacing: 6) {
                    button("Relative") { model.keyRelative(seq) }
                    button("Home: \(ComposeView.noteName(s.sceneTonic)) \(Sequencer.scaleName(s.sceneScale))") { model.keyHome(seq) }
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
            section("Choose") {
                HStack(spacing: 12) {
                    Picker("Tonic", selection: Binding(get: { s.tonic }, set: { model.keyChoose(seq, tonic: $0, scale: nil) })) {
                        ForEach(0..<12, id: \.self) { t in Text(ComposeView.noteName(t)).tag(t) }
                    }
                    .accessibilityIdentifier("key.tonic")
                    Picker("Mode", selection: Binding(get: { s.scale }, set: { model.keyChoose(seq, tonic: nil, scale: $0) })) {
                        ForEach(Self.choices, id: \.self) { k in
                            if let i = ComposeModel.scaleIndex(k) { Text(Sequencer.scaleName(i)).tag(i) }
                        }
                        if !Self.choices.compactMap(ComposeModel.scaleIndex).contains(s.scale) { Text(Sequencer.scaleName(s.scale)).tag(s.scale) }
                    }
                    .accessibilityIdentifier("key.mode")
                }
                .pickerStyle(.menu).tint(c.ink)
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
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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
                    .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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
                    .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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
                        stepper("\(o.onsets.filter { $0 }.count)", "notes", o.pulses > 2, o.pulses < o.steps - 1) { d in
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
                    if p.ostAuto { act("Stay", "pause.fill") { model.ostGo(id, false) } }
                    else { act("Develop", "play.fill") { model.ostGo(id, true) } }
                    act("Stage back", "minus") { model.ostStep(id, -1, seq) }
                    act("Stage on", "plus") { model.ostStep(id, 1, seq) }
                    act("Turn round", "arrow.left.arrow.right") { model.ostReverse(id) }
                    act("As written", "arrow.uturn.backward") { model.ostReturn(id, seq) }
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
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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
                    .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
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

/// The phrase played by hand: drawn on, heard at the next bar line, kept or taken back. An experiment beside the
/// controls, which stay one tap away; every gesture has a button that does the same.
private struct TouchSurface: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @State private var cache = StaffCache()
    @State private var laneIndex = 0
    @State private var mode = Mode.contour
    @State private var span: Range<Int>?                  // ticks: where gestures act (nil: where they are drawn)
    @State private var stroke: [CGPoint] = []
    @State private var lastStroke: [CGPoint] = []
    @State private var taps: [CGPoint] = []
    @State private var tapToken = 0

    enum Mode: String, CaseIterable {
        case contour = "Contour", rhythm = "Rhythm", span = "Span"
        var hint: String {
            switch self {
            case .contour: return "Trace a line over the notes: they follow its shape, their rhythm kept."
            case .rhythm: return "Tap where notes should fall, higher for louder: the same pitches take your rhythm."
            case .span: return "Drag across to choose the part to work on; tap to let go of it."
            }
        }
    }

    var body: some View {
        let i = model.lanes.indices.contains(laneIndex) ? laneIndex : 0
        let lane = model.lanes[i]
        let s = seq.state
        let pending = s.voices.indices.contains(lane.voice) && s.voices[lane.voice].varPending
        let trying = model.trial?.lane == i
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                if model.lanes.count > 1 {
                    HStack(spacing: 4) {
                        ForEach(model.lanes.indices, id: \.self) { k in
                            Chip(text: model.laneTitle(k), on: k == i, height: 44) { laneIndex = k; span = nil; taps = []; lastStroke = [] }
                                .accessibilityIdentifier("touch.lane.\(k)")
                        }
                    }
                    .fixedSize()
                } else {
                    Text("Melody").font(Typeface.title(26)).foregroundStyle(c.ink)
                }
                Spacer()
                Text(lane.status).font(Typeface.text(14)).foregroundStyle(pending ? c.accent : c.quiet)
                    .accessibilityIdentifier("touch.status")
            }
            TimelineView(.animation(paused: !s.playing)) { _ in
                StaffView(staff: cache.staff(lane.shown, s, lane.voice), playhead: lanePlayhead(seq, lane, at: ProcessInfo.processInfo.systemUptime), changed: lane.changed)
            }
            .frame(height: 120)
            .overlay(Rectangle().strokeBorder(pending ? c.accent : c.rule, lineWidth: 1))
            HStack(spacing: 10) {
                HStack(spacing: 4) {
                    ForEach(Mode.allCases, id: \.self) { m in
                        Chip(text: m.rawValue, on: mode == m, height: 44) { mode = m; taps = [] }
                            .accessibilityIdentifier("touch.mode.\(m.rawValue)")
                    }
                }
                .fixedSize()
                Text(mode.hint).font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(2)
                Spacer()
                if let sp = span, let p = lane.phrase {
                    Text(Self.describe(sp, p)).font(Typeface.text(13)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("touch.span")
                    Chip(text: "Whole phrase", on: false, height: 44) { span = nil }
                }
            }
            TimelineView(.animation(paused: !s.playing)) { _ in
                plane(lane, playhead: lanePlayhead(seq, lane, at: ProcessInfo.processInfo.systemUptime))
            }
            .frame(height: 210)
            .overlay(Rectangle().strokeBorder(pending ? c.accent : c.rule, lineWidth: 1))
            if trying { trialBar } else { alternatives(i) }
        }
    }

    // --- the plane: the phrase across time, pitch upward; what the finger does drawn on it
    private func plane(_ lane: ComposeModel.Lane, playhead: Double?) -> some View {
        GeometryReader { geo in
            let size = geo.size
            Canvas { g, size in
                guard let p = lane.shown, p.length > 0 else { return }
                let w = size.width / CGFloat(p.length)
                if let sp = span {
                    g.fill(Path(CGRect(x: CGFloat(sp.lowerBound) * w, y: 0, width: CGFloat(sp.count) * w, height: size.height)), with: .color(c.accent.opacity(0.08)))
                }
                for k in stride(from: 0, through: p.length, by: Phrase.tpq / 4) {
                    let x = CGFloat(k) * w
                    let bar = p.bar > 0 && k % p.bar == 0, beat = k % Phrase.tpq == 0
                    if bar || beat { g.fill(Path(CGRect(x: x, y: 0, width: bar ? 1 : 0.5, height: size.height)), with: .color(bar ? c.rule : c.faint)) }
                }
                let (lo, rows) = Self.rows(p)
                let h = size.height / CGFloat(rows)
                for (k, n) in p.notes.enumerated() {
                    let r = CGRect(x: CGFloat(n.at) * w + 1, y: size.height - CGFloat(n.degree - lo + 1) * h, width: max(3, CGFloat(n.len) * w - 2), height: max(4, h * 0.8))
                    let new = lane.changed.contains(k)
                    g.fill(Path(r), with: .color((new ? c.accent : c.ink).opacity(0.35 + 0.65 * Double(n.vel) / 127)))
                }
                for (points, alpha) in [(lastStroke, 0.25), (stroke, 0.9)] where points.count > 1 {
                    var path = Path()
                    path.addLines(points)
                    g.stroke(path, with: .color(c.accent.opacity(alpha)), style: StrokeStyle(lineWidth: 3, lineCap: .round, lineJoin: .round))
                }
                for t in taps {
                    let x = (t.x / (CGFloat(Phrase.tpq / 4) * w)).rounded() * CGFloat(Phrase.tpq / 4) * w
                    g.fill(Path(ellipseIn: CGRect(x: x - 9, y: t.y - 9, width: 18, height: 18)), with: .color(c.accent))
                    g.fill(Path(CGRect(x: x - 0.5, y: 0, width: 1, height: size.height)), with: .color(c.accent.opacity(0.4)))
                }
                if let ph = playhead { g.fill(Path(CGRect(x: CGFloat(ph) * size.width, y: 0, width: 2, height: size.height)), with: .color(c.accent)) }
            }
            .background(c.surface.opacity(0.5))
            .contentShape(Rectangle())
            .highPriorityGesture(DragGesture(minimumDistance: 0)
                .onChanged { g in changed(g, size, lane) }
                .onEnded { g in ended(g, size, lane) })
            .accessibilityElement()
            .accessibilityLabel("Phrase surface, \(mode.rawValue.lowercased())")
            .accessibilityValue(lane.shown.map { "\($0.notes.count) notes" } ?? "empty")
            .accessibilityIdentifier("touch.plane")
        }
    }

    private func tick(_ x: CGFloat, _ width: CGFloat, _ p: Phrase, round rule: FloatingPointRoundingRule = .toNearestOrAwayFromZero, grid: Int = Phrase.tpq / 4) -> Int {
        let t = Double(max(0, min(width, x)) / max(1, width)) * Double(p.length)
        return min(p.length, max(0, Int((t / Double(grid)).rounded(rule)) * grid))
    }

    private func changed(_ g: DragGesture.Value, _ size: CGSize, _ lane: ComposeModel.Lane) {
        guard let p = lane.phrase else { return }
        switch mode {
        case .contour: stroke.append(g.location)
        case .span:
            guard abs(g.translation.width) > 8 else { return }
            let a = tick(min(g.startLocation.x, g.location.x), size.width, p, round: .down, grid: Phrase.tpq)
            let b = tick(max(g.startLocation.x, g.location.x), size.width, p, round: .up, grid: Phrase.tpq)
            span = a..<max(b, a + Phrase.tpq)
        case .rhythm: break
        }
    }

    private func ended(_ g: DragGesture.Value, _ size: CGSize, _ lane: ComposeModel.Lane) {
        guard let p = lane.phrase else { stroke = []; return }
        let moved = hypot(g.translation.width, g.translation.height)
        switch mode {
        case .span:
            if moved <= 8 { span = nil }
        case .rhythm:
            guard moved <= 12 else { return }                              // a tap, not a stroke
            taps.append(g.location)
            tapToken += 1
            let token = tapToken
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.9) {     // a pause after the last tap: the rhythm is played
                if token == tapToken { commitTaps(size, p) }
            }
        case .contour:
            let pts = stroke
            stroke = []
            guard pts.count >= 3, let x0 = pts.map(\.x).min(), let x1 = pts.map(\.x).max(), x1 - x0 >= 24 else { return }
            lastStroke = pts
            let range = span ?? tick(x0, size.width, p, round: .down)..<max(tick(x1, size.width, p, round: .up), tick(x0, size.width, p, round: .down) + Phrase.tpq / 4)
            let curve: [Float] = (0..<16).map { k in
                let x = x0 + (x1 - x0) * CGFloat(k) / 15
                let near = pts.sorted { abs($0.x - x) < abs($1.x - x) }.prefix(3)
                let y = near.map(\.y).reduce(0, +) / CGFloat(max(1, near.count))
                return Float(max(0, min(1, 1 - y / size.height)))
            }
            let name = Self.shapeName(curve)
            model.tryOut(laneIndex, "\(name) contour", seq) { $0.contour(from: range.lowerBound, to: range.upperBound, curve: curve, seed: $1) }
        }
    }

    private func commitTaps(_ size: CGSize, _ p: Phrase) {
        let marks = taps
        taps = []
        guard !marks.isEmpty else { return }
        let ticks = marks.map { min(p.length - Phrase.tpq / 4, tick($0.x, size.width, p)) }
        let vels = marks.map { Int(48 + 74 * max(0, min(1, 1 - $0.y / size.height))) }
        let bar = max(Phrase.tpq, p.bar)
        let range = span ?? ((ticks.min()! / bar) * bar)..<min(p.length, ((ticks.max()! / bar) + 1) * bar)
        let hits = zip(ticks, vels).filter { range.contains($0.0) }.map { (at: $0.0, vel: $0.1) }
        guard !hits.isEmpty else { return }
        let n = Set(hits.map(\.at)).count
        model.tryOut(laneIndex, "a rhythm of \(n) tap\(n == 1 ? "" : "s")", seq) { $0.rhythm(from: range.lowerBound, to: range.upperBound, taps: hits, seed: $1) }
    }

    // --- what is being tried: another way, keep it, or back
    private var trialBar: some View {
        HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                Text("Trying").font(Typeface.text(12)).foregroundStyle(c.quiet)
                Text(model.trial?.what ?? "").font(Typeface.text(16, .medium)).foregroundStyle(c.accent)
                    .accessibilityIdentifier("touch.trying")
            }
            .frame(minWidth: 220, alignment: .leading)
            big("Another way", "shuffle") { model.tryAgain(seq) }
            big("Keep", "checkmark") { model.keepTrial(); lastStroke = [] }
            big("Back", "arrow.uturn.backward") { model.backFromTrial(seq); lastStroke = [] }
        }
    }

    // --- the same, by buttons; and the controls that make material
    private func alternatives(_ i: Int) -> some View {
        let p = model.lanes[i].phrase
        let range = span ?? 0..<(p?.length ?? 0)
        return VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 6) {
                Text("Shapes").font(Typeface.text(12)).foregroundStyle(c.quiet).frame(width: 60, alignment: .leading)
                ForEach(Self.shapes, id: \.0) { s in
                    Chip(text: s.0, on: false, height: 44) {
                        model.tryOut(i, "\(s.0.lowercased()) contour", seq) { $0.contour(from: range.lowerBound, to: range.upperBound, curve: s.1, seed: $1) }
                    }
                    .accessibilityIdentifier("touch.shape.\(s.0)")
                }
                Rectangle().fill(c.rule).frame(width: 1, height: 30).padding(.horizontal, 6)
                Text("Rhythms").font(Typeface.text(12)).foregroundStyle(c.quiet)
                ForEach(["Even", "Long–short", "Off the beat"], id: \.self) { name in
                    Chip(text: name, on: false, height: 44) {
                        guard let p else { return }
                        let hits = Self.rhythm(name, range, p)
                        model.tryOut(i, "\(name.lowercased()) rhythm", seq) { $0.rhythm(from: range.lowerBound, to: range.upperBound, taps: hits, seed: $1) }
                    }
                    .accessibilityIdentifier("touch.rhythm.\(name)")
                }
            }
            HStack(spacing: 8) {
                big("Generate", "sparkles") { model.generate(i, seq) }
                big("More like this", "arrow.triangle.2.circlepath") { model.more(i, seq) }
                big("Develop", "arrow.up.right") { model.develop(i, seq) }
                big("Undo", "arrow.uturn.backward") { model.undo(i, seq) }
            }
        }
    }

    private func big(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 16))
                Text(name).font(Typeface.text(13)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .foregroundStyle(c.ink)
            .frame(maxWidth: .infinity, minHeight: 56)
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("touch.\(name)")
    }

    static let shapes: [(String, [Float])] = [("Rising", [0.1, 0.9]), ("Falling", [0.9, 0.1]), ("Arch", [0.15, 0.9, 0.15]), ("Valley", [0.85, 0.1, 0.85])]

    static func rhythm(_ name: String, _ range: Range<Int>, _ p: Phrase) -> [(at: Int, vel: Int)] {
        let s16 = Phrase.tpq / 4
        var at: [Int] = []
        switch name {
        case "Even":
            let n = max(2, p.notes.filter { range.contains($0.at) }.count)
            at = (0..<n).map { range.lowerBound + (range.count * $0 / n) / s16 * s16 }
        case "Long–short":
            var t = range.lowerBound
            while t < range.upperBound { at.append(t); if t + 3 * s16 < range.upperBound { at.append(t + 3 * s16) }; t += 4 * s16 }
        default:
            var t = range.lowerBound + 2 * s16
            while t < range.upperBound { at.append(t); t += Phrase.tpq }
        }
        return at.map { (at: $0, vel: $0 % Phrase.tpq == 0 ? 100 : 72) }
    }

    static func rows(_ p: Phrase) -> (lo: Int, rows: Int) {
        let lo = (p.notes.map(\.degree).min() ?? 0) - 4, hi = (p.notes.map(\.degree).max() ?? 0) + 4
        let rows = max(14, hi - lo + 1)
        return (lo - (rows - (hi - lo + 1)) / 2, rows)
    }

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

/// Phasing by hand: the copy dragged to how far ahead or behind it should be. It glides there at the drift's pace
/// and stays, for as long as wanted; the exact place is read out, and the buttons below do the same in steps.
private struct PhaseStrip: View {
    let voice: Int
    let phrase: Phrase?
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var from: Double?
    @State private var target: Double?

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let steps = max(1, (phrase?.length ?? Phrase.tpq * 4) / (Phrase.tpq / 4))
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text(target.map { "To " + PhasePanel.offset($0).lowercased() }
                     ?? (v.phaseState == 3 && abs(v.phaseGoal) > 0.01 ? "Gliding to " + PhasePanel.offset(v.phaseGoal).lowercased() : "Drag the copy to where it should be"))
                    .font(Typeface.text(15, target == nil ? .regular : .medium)).foregroundStyle(target == nil ? c.quiet : c.accent)
                    .accessibilityIdentifier("phase.drag")
                Spacer()
                Text(v.phaseMode == 2 ? "whole steps" : "quarter steps").font(Typeface.text(12)).foregroundStyle(c.quiet)
            }
            GeometryReader { geo in
                let stepW = geo.size.width / CGFloat(steps)
                Canvas { g, size in
                    let rowH = size.height / 2
                    for k in 0...steps {
                        let x = CGFloat(k) * stepW
                        let beat = k % 4 == 0
                        g.fill(Path(CGRect(x: x, y: 0, width: beat ? 1 : 0.5, height: size.height)), with: .color(beat ? c.rule : c.faint))
                    }
                    g.fill(Path(CGRect(x: 0, y: rowH, width: size.width, height: 0.5)), with: .color(c.rule))
                    guard let p = phrase, p.length > 0 else { return }
                    func marks(_ shift: Double, _ y: CGFloat, _ colour: Color, outline: Bool) {
                        for n in p.notes {
                            var s = Double(n.at) / Double(Phrase.tpq / 4) + shift
                            s = s.truncatingRemainder(dividingBy: Double(steps)); if s < 0 { s += Double(steps) }
                            let r = CGRect(x: CGFloat(s) * stepW, y: y + 8, width: max(4, stepW * 0.8), height: rowH - 16)
                            if outline { g.stroke(Path(r), with: .color(colour), lineWidth: 1.5) } else { g.fill(Path(r), with: .color(colour)) }
                        }
                    }
                    marks(0, 0, c.ink.opacity(0.55), outline: false)                 // the phrase
                    marks(v.phaseOffset, rowH, c.ink, outline: false)                // the copy, where it is
                    if let t = target { marks(t, rowH, c.accent, outline: true) }    // where it is going
                    else if v.phaseState == 3 { marks(v.phaseGoal, rowH, c.accent.opacity(0.6), outline: true) }
                }
                .background(c.surface.opacity(0.5))
                .contentShape(Rectangle())
                .highPriorityGesture(DragGesture(minimumDistance: 6)
                    .onChanged { g in
                        if from == nil { from = v.phaseState == 3 ? v.phaseGoal : v.phaseOffset }
                        let raw = (from ?? 0) + Double(g.translation.width / stepW)
                        let snapped = v.phaseMode == 2 ? raw.rounded() : (raw * 4).rounded() / 4
                        target = max(-64, min(64, snapped))
                    }
                    .onEnded { _ in
                        if let t = target { seq.phase(voice, .target, Int((t * 1000).rounded())) }
                        target = nil; from = nil
                    })
                .accessibilityElement()
                .accessibilityLabel("Phase: the phrase above, its copy below")
                .accessibilityValue(PhasePanel.offset(v.phaseOffset))
                .accessibilityIdentifier("phase.strip")
            }
            .frame(height: 96)
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
        }
    }
}
