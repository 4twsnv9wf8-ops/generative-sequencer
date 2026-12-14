import SwiftUI
import Combine
import GenSeqKit

// A harness for writing the listening examples, in debug builds only: release builds have none of it.
#if DEBUG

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
            _ = model.savePiece(e.name, seq)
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
            adoptNow(0, line, "Example", seq, remember: false, fresh: true)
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
            form[k].saved.unit = nil
            setSectionBars(k, s.bars)
            if let w = s.way { setWay(k, w) }
            setTransition(k, s.transition)
            if let w = s.way, s.transition > 0 { form[k].way = w == .crossfade ? nil : w }
        }
        return !form.isEmpty
    }
}


// MARK: - Compatibility fixtures (docs/STARTING_POINTS.md §12)

/// `-fixtures <dir> [-fixturePieces <dir>]`, for the simulator: pieces (the listening examples, built here, and two
/// small ensembles) are written to <dir> as `<name>.piece.json`, unless `-fixturePieces` names a folder of them kept
/// from before, which are opened instead. For each piece, and each of its sections, the scene is loaded as a fresh
/// engine would be and every call the app then makes to the engine is written to `<name>-<section>.tape`
/// (Sequencer.tape). The core test replays the tapes (tests/golden/ensemble); comparing tapes made before and after
/// a change is the scene-identity check. A piece's encoding round-trips: "FIXTURES FAIL" if not.
@MainActor
enum Fixtures {
    static var wanted: Bool { ProcessInfo.processInfo.arguments.contains("-fixtures") }

    static func run(_ app: AppModel, _ model: ComposeModel) async {
        try? await Task.sleep(for: .seconds(2))
        guard let seq = app.sequencer, let out = Listening.arg("-fixtures") else { print("FIXTURES FAIL no sequencer or folder"); return }
        let dir = URL(fileURLWithPath: out, isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        enc.dateEncodingStrategy = .iso8601
        let dec = JSONDecoder()
        dec.dateDecodingStrategy = .iso8601
        var failures = 0, tapes = 0
        if seq.state.playing { seq.stop() }

        var pieces: [(String, ComposeModel.Piece)] = []
        if let from = Listening.arg("-fixturePieces") {
            let files = (try? FileManager.default.contentsOfDirectory(at: URL(fileURLWithPath: from), includingPropertiesForKeys: nil)) ?? []
            for f in files.filter({ $0.lastPathComponent.hasSuffix(".piece.json") }).sorted(by: { $0.lastPathComponent < $1.lastPathComponent }) {
                guard let d = try? Data(contentsOf: f), let p = try? dec.decode(ComposeModel.Piece.self, from: d) else {
                    print("FIXTURES FAIL \(f.lastPathComponent) does not decode"); failures += 1; continue
                }
                pieces.append((String(f.lastPathComponent.dropLast(".piece.json".count)), p))
            }
        } else {
            // -fixtureOnly <name>: only that one is built (the others, kept, are not made again)
            let only = Listening.arg("-fixtureOnly")
            if only == nil {
            for e in Listening.all {
                guard model.buildExample(e, app) else { print("FIXTURES FAIL \(e.slug) not built"); failures += 1; continue }
                pieces.append((e.slug, model.fixturePiece(e.name, seq)))
            }
            let theme = Phrase.generate(.motif, .contemplative, bars: 2, beatsPerBar: 4, shape: 7, surface: 8)
            model.newPiece(app)
            model.adoptNow(0, theme, "Fixture", seq, remember: false, fresh: true)
            model.add(.pulse, seq)
            pieces.append(("7-pulse", model.fixturePiece("Pulse", seq)))
            model.newPiece(app)
            model.adoptNow(0, theme, "Fixture", seq, remember: false, fresh: true)
            model.add(.harmony, seq)
            model.add(.ostinato, seq)
            model.add(.canon, seq)
            pieces.append(("8-harmonized", model.fixturePiece("Harmonized", seq)))
            model.newPiece(app, from: .chords)                 // chords written, voiced, followed (docs/STARTING_POINTS.md)
            model.add(.ostinato, seq)
            model.add(.pulse, seq) { $0.pulseLayers = [{ var l = PulseLayer(); l.pitches = 2; return l }()] }
            model.editChord(1, seq) { $0.inversion = 1 }
            model.editChord(2, seq) { $0.bass = 0; $0.shape = "seventh" }
            pieces.append(("9-chords", model.fixturePiece("Chords", seq)))
            }
            if only == nil || only == "10-sections" {      // harmony by section (docs/SECTION_HARMONY.md): A, B own, C a pedal, A again
                model.newPiece(app, from: .chords)
                model.add(.ostinato, seq)
                model.add(.pulse, seq) { $0.pulseLayers = [{ var l = PulseLayer(); l.pitches = 2; return l }()] }
                model.deriveFromChords(seq)
                model.add(.phase, seq)
                model.keepArrangement("A")
                model.useOwnChords(seq)
                model.setChords(ComposeModel.startingProgressions[1].chords(.common), seq)
                model.keepArrangement("B")
                model.setChords([ChordSpan(symbol: "1", beats: 16, bass: 0)], seq)
                model.keepArrangement("C")
                model.usePieceChords(seq)
                for n in ["A", "B", "C", "A"] { if let a = model.arrangements.first(where: { $0.name == n }) { model.addSection(from: a) } }
                pieces.append(("10-sections", model.fixturePiece("Sections", seq)))
            }
            for (name, p) in pieces {
                if let d = try? enc.encode(p) { try? d.write(to: dir.appendingPathComponent("\(name).piece.json")) }
            }
        }

        for (name, p) in pieces {
            // the structure round-trips: arrangements, sections, sources, relations, direction
            if let d = try? enc.encode(p), let back = try? dec.decode(ComposeModel.Piece.self, from: d) {
                let again = try? enc.encode(back)
                if again != d { print("FIXTURES FAIL \(name) encodes differently when read back"); failures += 1 }
                if back != p {
                    let a = p.saved, b = back.saved
                    let parts = [("players", a.players == b.players), ("lanes", a.lanes == b.lanes), ("form", a.form == b.form),
                                 ("arrangements", a.arrangements == b.arrangements), ("relations", a.relations == b.relations),
                                 ("direction", a.direction == b.direction), ("keyMotion", a.keyMotion == b.keyMotion)]
                    print("FIXTURES NOTE \(name) reads back unequal in: \(parts.filter { !$0.1 }.map(\.0).joined(separator: ", "))")
                    if let i = a.lanes.indices.first(where: { a.lanes[$0] != b.lanes[$0] }) { print("  lane \(i):\n  \(a.lanes[i])\n  \(b.lanes[i])") }
                }
            } else { print("FIXTURES FAIL \(name) does not encode"); failures += 1 }
            app.page = .line
            model.open(p, app)
            model.prepare(app)
            let sections = model.form.isEmpty ? [nil] : model.form.indices.map { Optional($0) }
            for k in sections {
                if let k { model.goToSection(k, seq) }
                seq.tape = []
                _ = seq.load(json: model.ensembleJSON())
                model.restore(seq)
                let t = (seq.tape ?? []).joined(separator: "\n") + "\n"
                seq.tape = nil
                let file = "\(name)-\(k.map { "\($0 + 1)" } ?? "0").tape"
                do { try t.write(to: dir.appendingPathComponent(file), atomically: true, encoding: .utf8); tapes += 1 }
                catch { print("FIXTURES FAIL \(file) not written"); failures += 1 }
            }
        }
        print("FIXTURES DONE \(pieces.count) pieces, \(tapes) tapes, \(failures) failures")
    }
}

// MARK: - Continuity across sections (docs/SECTION_HARMONY.md §14)

/// `-continuity <dir> -fixturePieces <dir>`, for the simulator: the kept 10-sections piece (A, B with chords of its own,
/// C a pedal, A again: the same players and lines throughout) is played straight through its form, in real time, with
/// sections of 5, 3, 7 and 5 bars (not a multiple of any line's or ostinato's cycle), and recorded; then played again
/// as one section of A, unbroken, for as long. Both recordings are written to <dir> (form.mid, ref.mid) with the bars
/// at which sections arrive; tools/check-continuity.sh compares them voice by voice.
@MainActor
enum Continuity {
    static var wanted: Bool { ProcessInfo.processInfo.arguments.contains("-continuity") }
    static let bars = [5, 3, 7, 5]

    static func run(_ app: AppModel, _ model: ComposeModel) async {
        try? await Task.sleep(for: .seconds(2))
        guard let seq = app.sequencer, let out = Listening.arg("-continuity"), let from = Listening.arg("-fixturePieces") else {
            print("CONTINUITY FAIL no sequencer or folder"); return
        }
        let dir = URL(fileURLWithPath: out, isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let dec = JSONDecoder()
        dec.dateDecodingStrategy = .iso8601
        guard let d = try? Data(contentsOf: URL(fileURLWithPath: from).appendingPathComponent("10-sections.piece.json")),
              var piece = try? dec.decode(ComposeModel.Piece.self, from: d), var form = piece.saved.form, form.count == bars.count else {
            print("CONTINUITY FAIL 10-sections.piece.json not read"); return
        }
        let tempo = 240.0
        piece.saved.tempo = tempo
        // the ostinato's cycle three beats long, across the bar lines: a cycle begun again shows in when its notes fall
        func across(_ s: inout ComposeModel.Saved) {
            for i in s.players.indices where s.players[i].technique == .ostinato { s.players[i].ost.steps = 12; s.players[i].ost.pulses = 5 }
        }
        across(&piece.saved)
        for k in form.indices { form[k].bars = bars[k]; form[k].saved.tempo = tempo; across(&form[k].saved) }
        piece.saved.form = form
        var ref = piece
        var one = form[0]
        one.bars = 999
        ref.saved.form = [one]
        // the same form with a line of its own in B: new material, which must still come in
        var changed = piece
        var other = form
        other[1].saved.lanes[0].phrase = Phrase.generate(.motif, .driving, bars: 2, beatsPerBar: 4, shape: 3, surface: 12)
        changed.saved.form = other
        let total = bars.reduce(0, +) + 3
        if !(app.current?.id.hasSuffix("compose.json") ?? false), let p = app.presets.first(where: { $0.id.hasSuffix("compose.json") }) {
            app.open(p)
        }
        // one run a launch (`-continuityRun form`, `ref` or `changed`), so that each starts from the same fresh app
        let run = Listening.arg("-continuityRun") ?? "form"
        for (name, p) in [("form", piece), ("ref", ref), ("changed", changed)] where name == run {
            if seq.state.playing { seq.stop() }
            app.page = .line
            model.open(p, app)
            model.prepare(app)
            try? await Task.sleep(for: .milliseconds(500))
            seq.record(true)
            model.playForm(seq)
            var waited = 0
            while !(seq.state.playing && seq.state.bar < 2) && waited < 100 { try? await Task.sleep(for: .milliseconds(50)); waited += 1 }   // the last run's bar gone
            while seq.state.bar < total && waited < 1200 { try? await Task.sleep(for: .milliseconds(50)); waited += 1 }
            seq.stop()
            seq.record(false)
            guard let midi = seq.recordingMIDI() else { print("CONTINUITY FAIL \(name): nothing recorded"); return }
            do { try midi.write(to: dir.appendingPathComponent("\(name).mid")) }
            catch { print("CONTINUITY FAIL \(name).mid not written"); return }
            print("CONTINUITY RECORDED \(name) \(seq.state.bar) bars")
        }
        let arrivals = bars.dropLast().reduce(into: [0]) { $0.append($0.last! + $1) }.dropFirst()
        try? arrivals.map(String.init).joined(separator: " ").write(to: dir.appendingPathComponent("arrivals.txt"), atomically: true, encoding: .utf8)
        print("CONTINUITY DONE arrivals at bars \(arrivals.map(String.init).joined(separator: ", ")) (from 0)")
    }
}

extension ComposeModel {
    /// The piece as it stands, as a saved piece is (a fixed date, so the files compare).
    fileprivate func fixturePiece(_ name: String, _ seq: Sequencer) -> Piece {
        _ = savePiece(name, seq)
        var p = pieces.first { $0.name == name }!
        p.date = Date(timeIntervalSince1970: 0)
        p.id = UUID(uuidString: "00000000-0000-0000-0000-000000000000")!
        return p
    }
}

#endif
