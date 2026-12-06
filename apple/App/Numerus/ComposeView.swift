import SwiftUI
import GenSeqKit

/// The prototype instrument (docs/DIRECTION.md §5): material made with one touch or taken from the keyboard,
/// adopted, repeated exactly, accompanied, and developed only when asked. Everything lands at the next bar line.
@MainActor
final class ComposeModel: ObservableObject {
    /// The Compose scene's voices (presets/compose.json).
    enum V { static let phrase = 0, tint = 1, counter = 2, canon = 3, second = 4, keys = 5, take = 6, phase = 7, upper = 8, middle = 9, low = 10 }

    enum Accompaniment: Int, CaseIterable, Codable {
        case tvoice, counter, canon, phase, harmony, phrase, none
        var name: String { ["T-voice", "Counter-line", "Canon", "Phase", "Harmonize", "Its own phrase", "None"][rawValue] }
        var about: String {
            ["Pärt’s tintinnabuli: each note answered by the nearest tone of the triad below it.",
             "A second line below, moving against the phrase by the rules of counterpoint.",
             "The phrase itself, an octave lower and two beats later.",
             "Reich’s phasing: the phrase against a copy of itself that drifts out of line, step by step, and back.",
             "The phrase in chords: three parts below it. The melody stays as it is; Another reading finds other chords.",
             "A phrase of its own: a bass line or an ostinato under the first.",
             "The phrase alone."][rawValue]
        }
    }

    /// A process run on a voice's phrase, stage by stage (docs/DIRECTION.md §5.1).
    enum ProcessKind: Int, CaseIterable {
        case none, cells, build
        var name: String { ["As it is", "Grow cells", "Build up"][rawValue] }
        var about: String {
            ["The phrase as it is.",
             "Glass: the phrase in cells of a few notes. From one note in each, the cells grow back to the phrase, then repeat, one more time each stage, and turn back.",
             "Reich: the pattern built up in its own cycle, one note in place of a rest at a time, and taken away again."][rawValue]
        }
    }
    struct Process {
        var kind = ProcessKind.none
        var level = 0
        var auto = false
        var direction = 1
        var repeats = 2                    // cycles each stage plays
        var turnBack = true                // at either end: back the other way, or stop
        var seed: UInt32 = 0               // Build up: the order the notes come in
        var stagedAt = 0                   // the voice's cycle count when the last stage was handed over
        var stage: Phrase?                 // what plays, when it is not the phrase as written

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

    struct Lane {
        var voice: Int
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
    }

    struct Kept: Codable, Identifiable, Equatable {
        var id = UUID()
        var phrase: Phrase
        var name: String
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

    @Published var lanes = [Lane(voice: V.phrase, kind: .motif), Lane(voice: V.second, kind: .bass)]
    @Published var accompaniment = Accompaniment.tvoice
    @Published var library: [Kept] = []

    /// Harmonize: how the first voice's phrase is read in chords.
    struct HarmonySettings: Equatable {
        var style = 0                    // 0 plain, 1 modal, 2 rich, 3 pedal
        var texture = 0                  // 0 held, 1 pulsed
        var halfBar = false              // a chord every half bar (else every bar)
        var seed: UInt32 = 0             // 0 the plainest reading
        static let styles = ["Plain", "Modal", "Rich", "Pedal"]
    }
    @Published var harmony = HarmonySettings()
    @Published var reading: Phrase.Harmony?

    /// The key: set by hand, moving by itself, or open (no home).
    @Published var keyMoves = false
    @Published var keyOpen = false
    @Published var keyNote = ""
    private var keyBar = -1
    private var ready = false

    init() {
        if let d = UserDefaults.standard.data(forKey: "composeLibrary"), let k = try? JSONDecoder().decode([Kept].self, from: d) { library = k }
    }

    /// The Compose scene playing, with a phrase in the first voice.
    func prepare(_ app: AppModel) {
        guard let seq = app.sequencer else { return }
        if !(app.current?.id.hasSuffix("compose.json") ?? false) {
            guard let p = app.presets.first(where: { $0.id.hasSuffix("compose.json") }) else { return }
            app.open(p, show: false)
            ready = false
        }
        if !ready {                                                         // the scene (re)loaded: what was here plays again
            ready = true
            applyAccompaniment(seq)
            for i in lanes.indices { if let p = lanes[i].phrase { adopt(i, p, "As you left it", seq, remember: false) } }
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
        lanes[i].phrase = p
        var play = p
        if lanes[i].process.kind != .none {                                  // the process goes on with the new material
            let r = lanes[i].process.range(p)
            lanes[i].process.level = min(max(lanes[i].process.level, r.lowerBound), r.upperBound)
            play = lanes[i].process.apply(p)
            lanes[i].process.stage = play
            lanes[i].process.stagedAt = cycles(lanes[i].voice, seq)
        }
        let ok = seq.setPhrase(lanes[i].voice, play, when: 2)
        if i == 0 { _ = seq.setPhrase(V.phase, play, when: 2) }              // the phasing copy follows the first voice
        if i == 0 { reharmonize(seq, when: 2) }
        lanes[i].status = ok ? (seq.state.playing ? "\(what) · at the next bar line" : what) : "Not taken: try again"
    }

    func generate(_ i: Int, _ seq: Sequencer) {
        let l = lanes[i]
        var p = Phrase.generate(l.kind, l.character, bars: l.bars, beatsPerBar: max(2, seq.state.beatsPerBar))
        let n = max(1, Sequencer.scaleSteps(seq.state.scale).count)
        if keyOpen, let last = p.notes.indices.last, ((p.notes[last].degree % n) + n) % n == 0 { p.notes[last].degree += 1 }   // no home to close on
        adopt(i, p, "New \(l.kind.name.lowercased()), \(l.character.name.lowercased())", seq)
    }
    func more(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return generate(i, seq) }
        if p.shape == 0 { return generate(i, seq) }                          // a recorded phrase has no shape to say again
        adopt(i, p.more(), "More like this", seq)
    }
    func develop(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase, let (d, name) = p.developed() else { return }
        adopt(i, d, "Developed: \(name.lowercased())", seq)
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
        seq.cancelPending(v)
        lanes[i].process.auto = false
        if waiting, let back = lanes[i].history.popLast() { lanes[i].phrase = back }
        lanes[i].status = "Holding: it plays on as it is"
    }
    func undo(_ i: Int, _ seq: Sequencer) {
        guard let back = lanes[i].history.popLast() else { lanes[i].status = "Nothing to undo"; return }
        adopt(i, back, "Undone", seq, remember: false)
    }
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
        if i == 1 { p.notes = p.notes.map { var n = $0; n.degree -= 7; return n } }   // the second voice sits an octave lower
        adopt(i, p, "Taken from the keyboard", seq)
    }

    // --- processes ------------------------------------------------------------------------------------------
    private func cycles(_ v: Int, _ seq: Sequencer) -> Int {
        seq.state.voices.indices.contains(v) ? seq.state.voices[v].cycles : 0
    }
    /// The stage at the process's level goes to the voice, where its pattern next comes round.
    private func stage(_ i: Int, _ seq: Sequencer) {
        showing(i) { stageNow(i, seq) }
    }
    private func stageNow(_ i: Int, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        let s = lanes[i].process.apply(p)
        lanes[i].process.stage = s
        lanes[i].process.stagedAt = cycles(lanes[i].voice, seq)
        _ = seq.setPhrase(lanes[i].voice, s, when: 3)
        if i == 0 { _ = seq.setPhrase(V.phase, s, when: 3); reharmonize(seq, when: 3) }
    }
    func setProcess(_ i: Int, _ k: ProcessKind, _ seq: Sequencer) {
        guard let p = lanes[i].phrase else { return }
        lanes[i].process.kind = k
        lanes[i].process.direction = 1
        lanes[i].process.seed = k == .build ? .random(in: 1...UInt32.max) : 0
        lanes[i].process.level = lanes[i].process.range(p).lowerBound        // from the least, growing
        lanes[i].process.auto = k != .none
        stage(i, seq)
        lanes[i].status = k == .none ? "As it is · when the pattern comes round" : "\(k.name) · it grows by itself; Hold to stay"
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
        lanes[i].process.seed = .random(in: 1...UInt32.max)
        stage(i, seq)
    }
    /// Called as the music moves: a process going by itself hands over its next stage during the last repeat
    /// of the one playing, so the change lands exactly where the pattern comes round.
    func tick(_ seq: Sequencer) {
        guard seq.state.playing else { return }
        for i in lanes.indices where lanes[i].process.kind != .none && lanes[i].process.auto {
            guard let p = lanes[i].phrase else { continue }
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

    // --- the second voice -------------------------------------------------------------------------------
    func setAccompaniment(_ a: Accompaniment, _ seq: Sequencer) {
        accompaniment = a
        applyAccompaniment(seq)
        if a == .phrase && lanes[1].phrase == nil { generate(1, seq) }
        if a == .harmony, let m = lanes[0].shown {                          // the melody begins again with its chords
            _ = seq.setPhrase(V.phrase, m, when: 2)
            _ = seq.setPhrase(V.phase, m, when: 2)
            reharmonize(seq, when: 2)
        }
    }

    // --- Harmonize ------------------------------------------------------------------------------------------
    /// The first voice's phrase read in chords, landing with it.
    func reharmonize(_ seq: Sequencer, when: Int32) {
        guard accompaniment == .harmony, let m = lanes[0].shown else { return }
        let slot = harmony.halfBar ? max(Phrase.tpq, m.bar / 2) : m.bar
        guard let h = m.harmonized(scale: seq.state.scale, style: harmony.style, texture: harmony.texture, slotLen: slot, seed: harmony.seed) else { return }
        reading = h
        _ = seq.setPhrase(V.upper, h.upper, when: when)
        _ = seq.setPhrase(V.middle, h.middle, when: when)
        _ = seq.setPhrase(V.low, h.bass, when: when)
    }
    func setHarmony(_ seq: Sequencer, _ change: (inout HarmonySettings) -> Void) {
        change(&harmony)
        reharmonize(seq, when: 2)
    }
    /// Another reading of the same melody: other chords that still hold it.
    func anotherReading(_ seq: Sequencer) {
        let before = reading.map { $0.chords.map(\.root) }
        for _ in 0..<12 {
            harmony.seed = .random(in: 1...UInt32.max)
            reharmonize(seq, when: 2)
            if reading.map({ $0.chords.map(\.root) }) != before { break }
        }
    }
    /// The chords as Roman numerals in the key that sounds now.
    func chordNames(_ seq: Sequencer) -> String {
        guard let r = reading else { return "" }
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
        keyOpen = false
        seq.setKey(tonic: ((tonic % 12) + 12) % 12, scale: i, .bar)
        keyNote = note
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
        keyOpen = false
        seq.setKey(tonic: nil, scale: nil, .bar)
        keyNote = "Home"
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
    /// The key moving by itself: every eight bars, to a near key (a mode brighter or darker, a fifth, the relative),
    /// drawn back toward home the further it has gone.
    func keyTick(_ seq: Sequencer) {
        guard keyMoves, seq.state.playing else { return }
        let bar = seq.state.bar
        guard bar > 0, bar % 8 == 7, bar != keyBar else { return }
        keyBar = bar
        let s = seq.state
        if keyOpen {                                                        // open: the collection drifts, no home to return to
            let step = [-2, -1, 1, 2].randomElement() ?? 2
            seq.setKey(tonic: ((s.tonic + step) % 12 + 12) % 12, scale: s.scale, .bar)
            keyNote = "Moving by itself: open, \(step > 0 ? "up" : "down") \(abs(step) == 1 ? "a half step" : "a whole step")"
            return
        }
        let f = (((s.tonic - s.sceneTonic) * 7) % 12 + 12) % 12
        let away = min(f, 12 - f)                                           // fifths from home
        let atHome = s.tonic == s.sceneTonic && Sequencer.scaleSteps(s.scale) == Sequencer.scaleSteps(s.sceneScale)
        if !atHome && Int.random(in: 0..<4) < away + 1 { keyHome(seq); keyNote = "Moving by itself: home"; return }
        let m = Self.mode(s.scale) ?? "aeolian"
        var moves: [() -> Void] = [{ self.keyFifth(seq, up: true) }, { self.keyFifth(seq, up: false) }, { self.keyRelative(seq) }]
        if m != "lydian" && m != "ionian" { moves.append { self.keyBrighter(seq) } }
        if m != "phrygian" && m != "locrian" { moves.append { self.keyDarker(seq) } }
        moves.randomElement()?()
        keyNote = "Moving by itself: " + keyNote.lowercased()
    }

    private func applyAccompaniment(_ seq: Sequencer) {
        seq.setMuted(voice: V.tint, accompaniment != .tvoice)
        seq.setMuted(voice: V.counter, accompaniment != .counter)
        seq.setMuted(voice: V.canon, accompaniment != .canon)
        seq.setMuted(voice: V.second, accompaniment != .phrase)
        seq.setMuted(voice: V.phase, accompaniment != .phase)
        for v in [V.upper, V.middle, V.low] { seq.setMuted(voice: v, accompaniment != .harmony) }
        if accompaniment != .phase { seq.phase(V.phase, .hold); seq.phase(V.phase, .returnToUnison) }   // back in line when left
    }

    // --- the score ----------------------------------------------------------------------------------------
    /// What the voices with phrases play, written as MusicXML and as a MIDI file, ready to share.
    func exportScore(_ seq: Sequencer) -> [URL] {
        let s = seq.state
        var parts: [Score.Part] = []
        let names = ["First voice", "Second voice"]
        for (i, l) in lanes.enumerated() {
            guard let p = l.shown, i == 0 || accompaniment == .phrase, s.voices.indices.contains(l.voice) else { continue }
            parts.append(Score.Part(phrase: p, registerBase: s.voices[l.voice].registerBase, name: names[i], channel: s.voices[l.voice].channel))
        }
        if accompaniment == .harmony, let h = reading, s.voices.indices.contains(V.low) {
            for (p, name, v) in [(h.upper, "Harmony upper", V.upper), (h.middle, "Harmony middle", V.middle), (h.bass, "Harmony bass", V.low)] {
                parts.append(Score.Part(phrase: p, registerBase: s.voices[v].registerBase, name: name, channel: s.voices[v].channel))
            }
        }
        guard !parts.isEmpty else { return [] }
        let stamp = Date().formatted(.iso8601.year().month().day().time(includingFractionalSeconds: false).timeSeparator(.omitted).dateTimeSeparator(.space))
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("score", isDirectory: true)
        try? FileManager.default.removeItem(at: dir)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let xml = dir.appendingPathComponent("Numerus \(stamp).musicxml"), mid = dir.appendingPathComponent("Numerus \(stamp).mid")
        do {
            try Score.musicXML(parts, tonic: s.tonic, scale: s.scale, bpm: s.bpm).write(to: xml, atomically: true, encoding: .utf8)
            try Score.midiFile(parts, tonic: s.tonic, scale: s.scale, bpm: s.bpm).write(to: mid)
        } catch { return [] }
        return [xml, mid]
    }

    // --- the library --------------------------------------------------------------------------------------
    func keep(_ i: Int) {
        guard var p = lanes[i].shown else { return }
        if lanes[i].process.kind != .none { p.shape = 0; p.surface = 0 }     // a stage has no shape of its own
        let n = library.filter { $0.phrase.kind == p.kind }.count + 1
        library.insert(Kept(phrase: p, name: "\(p.kind.name) \(n)"), at: 0)
        save()
        lanes[i].status = "Kept in the library"
    }
    func use(_ k: Kept, in i: Int, _ seq: Sequencer) {
        if i == 1 && accompaniment != .phrase { setAccompaniment(.phrase, seq) }
        var p = k.phrase
        if i == 1 && p.kind == .motif { p.notes = p.notes.map { var n = $0; n.degree -= 7; return n } }
        adopt(i, p, "From the library: \(k.name)", seq)
    }
    func remove(_ k: Kept) { library.removeAll { $0.id == k.id }; save() }
    private func save() { if let d = try? JSONEncoder().encode(library) { UserDefaults.standard.set(d, forKey: "composeLibrary") } }
}

struct ComposeView: View {
    @State private var exported: [URL] = []
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                transport
                if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8) }
                LaneView(index: 0, title: "First voice").padding(.top, 26)
                accompaniment.padding(.top, 30)
                if model.accompaniment == .phase { PhasePanel().padding(.top, 18) }
                if model.accompaniment == .harmony { HarmonyPanel().padding(.top, 18) }
                if model.accompaniment == .phrase { LaneView(index: 1, title: "Second voice").padding(.top, 18) }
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
        .onChange(of: seq.state.bar) { _, _ in model.keyTick(seq) }
        .onChange(of: seq.state.voices.map(\.varPending)) { _, _ in model.tick(seq) }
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
            Button { exported = model.exportScore(seq) } label: {
                VStack(spacing: 3) {
                    Image(systemName: "square.and.arrow.up").font(.system(size: 16))
                    Text("Export score").font(Typeface.text(12))
                }
                .foregroundStyle(c.ink).frame(width: 96, height: 56)
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityLabel("Export score")
            Text("Nothing changes unless you ask. Changes land at the next bar line.")
                .font(Typeface.text(13)).foregroundStyle(c.quiet).multilineTextAlignment(.trailing).frame(maxWidth: 260, alignment: .trailing)
        }
    }

    private var accompaniment: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Second voice").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
            HStack(spacing: 8) {
                ForEach(ComposeModel.Accompaniment.allCases, id: \.self) { a in
                    Chip(text: a.name, on: model.accompaniment == a) { model.setAccompaniment(a, seq) }
                }
            }
            Text(model.accompaniment.about).font(Typeface.text(14)).foregroundStyle(c.quiet)
        }
    }

    private var library: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Library").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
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
                                    Button("First voice") { model.use(k, in: 0, seq) }.accessibilityLabel("\(k.name) to the first voice")
                                    Button("Second") { model.use(k, in: 1, seq) }.accessibilityLabel("\(k.name) to the second voice")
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

/// One voice's material: what it is made of, the phrase as it plays, and what can be asked of it.
private struct LaneView: View {
    let index: Int
    let title: String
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
                Text(title).font(Typeface.title(26)).foregroundStyle(c.ink)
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
            HStack(spacing: 18) {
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

            }
            Group {
                if notation == "roll" { Roll(phrase: lane.shown, playhead: playhead(lane), waiting: pending) }
                else { StaffView(staff: cache.staff(lane.shown, seq.state, lane.voice), playhead: playhead(lane), changed: lane.changed) }
            }
                .frame(height: 150)
                .overlay(Rectangle().strokeBorder(pending ? c.accent : c.rule, lineWidth: 1))
            HStack(spacing: 8) {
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
            }
            ProcessRow(index: index)
        }
    }

    private func playhead(_ lane: ComposeModel.Lane) -> Double? {
        guard seq.state.playing, seq.state.voices.indices.contains(lane.voice) else { return nil }
        let v = seq.state.voices[lane.voice]
        guard v.cycleLen > 0, !v.varPending || lane.process.kind == .none else { return nil }
        let frac = (seq.state.positionBeats * 4).truncatingRemainder(dividingBy: 1)   // through the sixteenth
        let at = (Double(v.cyclePos) - 1 + frac + Double(v.cycleLen)).truncatingRemainder(dividingBy: Double(v.cycleLen))
        return at / Double(v.cycleLen)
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
        .accessibilityIdentifier("lane\(index).\(name)")
    }
}

private struct Chip: View {
    let text: String
    let on: Bool
    let action: () -> Void
    @Environment(\.palette) private var c
    var body: some View {
        Button(action: action) {
            Text(text).font(Typeface.text(14, on ? .medium : .regular))
                .foregroundStyle(on ? c.ground : c.ink)
                .padding(.horizontal, 12).frame(minHeight: 40)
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
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    private static let drifts: [Double] = [0.5, 1, 2, 4, 8, 16]      // bars
    private static let holds: [Double] = [0, 0.5, 1, 2, 4, 8]        // bars

    var body: some View {
        let v = seq.state.voices.indices.contains(ComposeModel.V.phase) ? seq.state.voices[ComposeModel.V.phase] : EngineState.VoiceState()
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
                if v.phaseState == 2 { act("Hold", "pause.fill") { seq.phase(ComposeModel.V.phase, .hold) } }
                else { act("Go", "play.fill") { seq.phase(ComposeModel.V.phase, .go) } }
                act("Step ahead", "chevron.right") { seq.phase(ComposeModel.V.phase, .forward) }
                act("Step behind", "chevron.left") { seq.phase(ComposeModel.V.phase, .back) }
                act("Return", "arrow.uturn.backward") { seq.phase(ComposeModel.V.phase, .returnToUnison) }
                act("Reverse", "arrow.left.arrow.right") { seq.phase(ComposeModel.V.phase, .reverse) }
            }
            HStack(alignment: .top, spacing: 28) {
                group("Drift") {
                    Chip(text: "Gliding", on: !discrete) { seq.phase(ComposeModel.V.phase, .mode, 0) }
                    Chip(text: "By steps", on: discrete) { seq.phase(ComposeModel.V.phase, .mode, 1) }
                }
                group(discrete ? "Each step takes" : "Each step drifts over") {
                    stepper(v.phaseTransition / bpb, Self.drifts, "drift") { seq.phase(ComposeModel.V.phase, .transition, Int($0 * bpb * 96)) }
                }
                group("Then stays in place for") {
                    stepper(v.phaseHold / bpb, Self.holds, "hold") { seq.phase(ComposeModel.V.phase, .holdTime, Int($0 * bpb * 96)) }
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
        return "\(n) step\(q == 1 ? "" : "s") \(o > 0 ? "ahead" : "behind")"
    }
    static func state(_ v: EngineState.VoiceState) -> String {
        switch v.phaseState {
        case 1: return "moving one step"
        case 2: return v.phaseDirection < 0 ? "drifting behind by itself" : "drifting ahead by itself"
        case 3: return "returning to unison"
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
        .popover(isPresented: $shown) { KeyPanel().environmentObject(seq).environmentObject(model).padding(20).frame(width: 440) }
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
            }
            Toggle("Let it move by itself, every eight bars", isOn: Binding(get: { model.keyMoves }, set: {
                model.keyMoves = $0
                model.keyNote = $0 ? "Moving by itself every eight bars" : ""
            }))
            .font(Typeface.text(15)).tint(c.accent)
            .accessibilityIdentifier("key.moves")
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
}

/// Harmonize: the style of the reading, its texture and pace, another reading, and the chords as numerals.
private struct HarmonyPanel: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let h = model.harmony
        VStack(alignment: .leading, spacing: 12) {
            Text(model.chordNames(seq)).font(Typeface.text(22)).foregroundStyle(c.ink)
                .accessibilityIdentifier("harmony.chords")
            HStack(alignment: .top, spacing: 24) {
                group("Style") {
                    ForEach(ComposeModel.HarmonySettings.styles.indices, id: \.self) { i in
                        Chip(text: ComposeModel.HarmonySettings.styles[i], on: h.style == i) { model.setHarmony(seq) { $0.style = i } }
                    }
                }
                group("Texture") {
                    Chip(text: "Held", on: h.texture == 0) { model.setHarmony(seq) { $0.texture = 0 } }
                    Chip(text: "Pulsed", on: h.texture == 1) { model.setHarmony(seq) { $0.texture = 1 } }
                }
                group("A chord every") {
                    Chip(text: "Bar", on: !h.halfBar) { model.setHarmony(seq) { $0.halfBar = false } }
                    Chip(text: "Half bar", on: h.halfBar) { model.setHarmony(seq) { $0.halfBar = true } }
                }
                Spacer()
                Button { model.anotherReading(seq) } label: {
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
