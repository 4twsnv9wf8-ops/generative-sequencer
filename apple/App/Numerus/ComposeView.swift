import SwiftUI
import GenSeqKit

/// The prototype instrument (docs/DIRECTION.md §5): material made with one touch or taken from the keyboard,
/// adopted, repeated exactly, accompanied, and developed only when asked. Everything lands at the next bar line.
@MainActor
final class ComposeModel: ObservableObject {
    /// The Compose scene's voices (presets/compose.json).
    enum V { static let phrase = 0, tint = 1, counter = 2, canon = 3, second = 4, keys = 5, take = 6 }

    enum Accompaniment: Int, CaseIterable, Codable {
        case tvoice, counter, canon, phrase, none
        var name: String { ["T-voice", "Counter-line", "Canon", "Its own phrase", "None"][rawValue] }
        var about: String {
            ["Pärt’s tintinnabuli: each note answered by the nearest tone of the triad below it.",
             "A second line below, moving against the phrase by the rules of counterpoint.",
             "The phrase itself, an octave lower and two beats later.",
             "A phrase of its own: a bass line or an ostinato under the first.",
             "The phrase alone."][rawValue]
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
        var landedTick = 0.0              // where in the music (phrase ticks) the phrase last began
    }

    struct Kept: Codable, Identifiable, Equatable {
        var id = UUID()
        var phrase: Phrase
        var name: String
    }

    @Published var lanes = [Lane(voice: V.phrase, kind: .motif), Lane(voice: V.second, kind: .bass)]
    @Published var accompaniment = Accompaniment.tvoice
    @Published var library: [Kept] = []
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
        if remember, let old = lanes[i].phrase { lanes[i].history.append(old); if lanes[i].history.count > 64 { lanes[i].history.removeFirst() } }
        lanes[i].phrase = p
        let ok = seq.setPhrase(lanes[i].voice, p, when: 2)
        lanes[i].status = ok ? (seq.state.playing ? "\(what) · at the next bar line" : what) : "Not taken: try again"
    }

    func generate(_ i: Int, _ seq: Sequencer) {
        let l = lanes[i]
        let p = Phrase.generate(l.kind, l.character, bars: l.bars, beatsPerBar: max(2, seq.state.beatsPerBar))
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

    // --- the second voice -------------------------------------------------------------------------------
    func setAccompaniment(_ a: Accompaniment, _ seq: Sequencer) {
        accompaniment = a
        applyAccompaniment(seq)
        if a == .phrase && lanes[1].phrase == nil { generate(1, seq) }
    }
    private func applyAccompaniment(_ seq: Sequencer) {
        seq.setMuted(voice: V.tint, accompaniment != .tvoice)
        seq.setMuted(voice: V.counter, accompaniment != .counter)
        seq.setMuted(voice: V.canon, accompaniment != .canon)
        seq.setMuted(voice: V.second, accompaniment != .phrase)
    }

    // --- the library --------------------------------------------------------------------------------------
    func keep(_ i: Int) {
        guard let p = lanes[i].phrase else { return }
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
                if model.accompaniment == .phrase { LaneView(index: 1, title: "Second voice").padding(.top, 18) }
                library.padding(.top, 30)
            }
            .padding(.horizontal, 36)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .onAppear { model.prepare(app) }
        .onChange(of: seq.state.playing) { _, on in if on { for i in model.lanes.indices { model.lanes[i].landedTick = 0 } } }
        .onChange(of: seq.state.voices.map(\.varPending)) { was, now in
            for i in model.lanes.indices {
                let v = model.lanes[i].voice
                guard was.indices.contains(v), now.indices.contains(v), was[v], !now[v] else { continue }
                let bar = Double(Phrase.tpq * max(1, seq.state.beatsPerBar))
                model.lanes[i].landedTick = (seq.state.positionBeats * Double(Phrase.tpq) / bar).rounded(.down) * bar   // it landed on this bar line
            }
        }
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
            VStack(alignment: .leading, spacing: 2) {
                Text("key").font(Typeface.text(12)).foregroundStyle(c.quiet)
                Text("\(Self.noteName(s.tonic)) \(Sequencer.scaleName(s.scale))").font(Typeface.text(20)).foregroundStyle(c.ink)
            }
            Spacer()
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
            Roll(phrase: lane.phrase, playhead: playhead(lane), waiting: pending)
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
        }
    }

    private func playhead(_ lane: ComposeModel.Lane) -> Double? {
        guard seq.state.playing, let p = lane.phrase, p.length > 0 else { return nil }
        let at = seq.state.positionBeats * Double(Phrase.tpq) - lane.landedTick
        guard at >= 0 else { return nil }
        return at.truncatingRemainder(dividingBy: Double(p.length)) / Double(p.length)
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
