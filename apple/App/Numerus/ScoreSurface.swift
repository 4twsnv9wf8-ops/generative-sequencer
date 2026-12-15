import SwiftUI
import Combine
import GenSeqKit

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
@MainActor func voicePlayhead(_ seq: Sequencer, _ voice: Int, at uptime: TimeInterval) -> Double? {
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

/// The size of a note's point: its velocity, with the contrast of scale kept wide.
func emphasis(_ vel: Int) -> CGFloat { 2.5 + 15 * CGFloat(pow(Double(max(1, min(127, vel))) / 127, 2.2)) }
/// Its emphasis in the phrase: the velocity, weighed by where it falls (the bar's start most, a passing note least).
func emphasis(_ n: Phrase.Note, bar: Int) -> CGFloat {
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
struct ScoreSurface: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @AppStorage("scoreOthers") private var others = false
    @State private var cache = StaffCache()
    @State private var details = false
    @State private var span: Range<Int>?
    @State private var stroke: [CGPoint] = []
    @State private var lastStroke: [CGPoint] = []
    @State private var taps: [CGPoint] = []
    @State private var tapToken = 0
    @State private var picked: Int?                 // a note held (its index in the phrase)
    @State private var lift = 0                     // how many degrees up (+) or down
    @State private var focus = 0                    // the note chosen, for the buttons
    @State private var hand = Hand.none             // what the gesture under way is, read from where it began
    @State private var lastTap: (note: Int, at: TimeInterval)?
    @State private var since = Since()

    final class Since { var phrase: Phrase?; var cycles = 0 }   // when the phrase heard now began

    /// One field, every gesture: what the hand does says what it means.
    enum Hand { case none, strip, note, draw }
    static let hint = "Drag a note up or down · draw through the space for a shape · tap for a note, three or more in time for a rhythm · double-tap a note to remove it · drag along the bar numbers to choose a part"
    /// The strip under the field, where the bars are numbered: dragging along it chooses a part.
    static let strip: CGFloat = 34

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

    enum Ink { case established, muted, faint, proposed, anticipated, other, home, rest }

    var body: some View {
        let i = model.lineShown
        let lane = model.lanes[i]
        let s = seq.state
        let pending = s.voices.indices.contains(lane.voice) && s.voices[lane.voice].varPending
        let trying = model.trial?.lane == i
        VStack(alignment: .leading, spacing: 0) {
            header(i, lane, pending)
            TimelineView(.animation(paused: !s.playing)) { _ in                  // one clock, one playhead, for both
                let ph = lanePlayhead(seq, lane, at: ProcessInfo.processInfo.systemUptime)
                VStack(spacing: 0) {
                    StaffView(staff: cache.staff(lane.shown, s, lane.voice), playhead: ph, changed: lane.changed)
                        .frame(height: 112)
                        .padding(.top, 10)
                    field(i, lane, pending: pending, trying: trying, playhead: ph)
                        .frame(height: 340)
                        .padding(.top, 6)
                }
            }
            // when the phrase heard now began: noted here, as it changes, not while drawing
            .onChange(of: lane.shown, initial: true) { _, p in
                since.phrase = p
                let v = seq.state.voices
                since.cycles = v.indices.contains(lane.voice) ? v[lane.voice].cycles : 0
            }
            gestures(lane).padding(.top, 8)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 10)
            rail(i, trying).padding(.top, 4).tourAnchor("rail")
            moveByButtons(i, lane).padding(.top, 6)
            noteActions(i, lane).tourAnchor("note")
            if details {
                LaneView(index: i, title: model.laneTitle(i), process: false).padding(.top, 22)
                    .accessibilityElement(children: .contain).accessibilityIdentifier("score.detailsPanel")
            }
        }
        .onChange(of: lane.phrase) { _, p in focus = max(0, min(focus, (p?.notes.count ?? 0) - 1)) }   // the note chosen stays chosen through an edit
        .onChange(of: model.lineShown) { _, _ in span = nil; taps = []; lastStroke = []; picked = nil; focus = 0; lastTap = nil }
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
        let n = 7                                                          // phrases are in seven degrees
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
            let f = layout(geo.size, [shown, base, before, homeShown(lane, trying), rested(lane)].compactMap { $0 })
            Canvas { g, size in
                composition(g, f, i, lane, shown: shown, base: base, before: before, pending: pending, trying: trying, playhead: playhead)
            }
            .contentShape(Rectangle())
            .highPriorityGesture(DragGesture(minimumDistance: 0)
                .onChanged { v in changed(v, f, lane) }
                .onEnded { v in ended(v, f, i, lane) })
            .accessibilityElement()
            .accessibilityLabel("Score")
            .accessibilityHint(Self.hint)
            .accessibilityValue(shown.map { "\($0.notes.count) notes, \($0.bars) bar\($0.bars == 1 ? "" : "s")" + (trying ? ", trying a change" : "") } ?? "empty")
            .accessibilityIdentifier("score.field")
            .tourAnchor("score")
        }
    }

    private func composition(_ g: GraphicsContext, _ f: Frame, _ i: Int, _ lane: ComposeModel.Lane, shown: Phrase?, base: Phrase?, before: Phrase?,
                             pending: Bool, trying: Bool, playhead: Double?) {
        let h = f.size.height
        // the strip along the bottom, where the bars are numbered: drag along it to choose a part
        g.fill(Path(CGRect(x: f.left, y: h - Self.strip, width: f.right - f.left, height: Self.strip)), with: .color(c.ink.opacity(0.035)))
        g.fill(Path(CGRect(x: f.left, y: h - Self.strip, width: f.right - f.left, height: 0.5)), with: .color(c.rule))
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
        if let h = homeShown(lane, trying) { draw(g, f, h, .home) }
        if let r = rested(lane) { draw(g, f, r, .rest) }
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
            g.stroke(Brush.path(through: points), with: .color(c.accent.opacity(alpha)), style: StrokeStyle(lineWidth: 2.5, lineCap: .round, lineJoin: .round))
        }
        for tp in taps {
            let r = emphasis(Self.tapVel(tp.y, h))
            let x = f.x((f.tick(tp.x) / Double(Phrase.tpq / 4)).rounded() * Double(Phrase.tpq / 4))
            g.fill(Path(ellipseIn: CGRect(x: x - r, y: f.axisY - r, width: 2 * r, height: 2 * r)), with: .color(c.accent))
            g.fill(Path(CGRect(x: x - 0.25, y: 8, width: 0.5, height: h - 16)), with: .color(c.accent.opacity(0.35)))
        }
        if let p = lane.phrase, lane.process.kind == .none {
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
        let rounds = since.phrase == lane.shown ? max(0, cycles - since.cycles) : 0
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

    /// A chord's root as a degree of the key, read from its numeral ("4", "IV", "bVII", "V7"), and its alteration.
    static func chordRoot(_ symbol: String) -> (degree: Int, alter: Int)? {
        var t = Substring(symbol), alter = 0
        while let ch = t.first, "b♭#♯".contains(ch) { alter += (ch == "b" || ch == "♭") ? -1 : 1; t = t.dropFirst() }
        if let d = t.first?.wholeNumberValue, (1...7).contains(d) { return (d - 1, alter) }
        let romans = ["VII", "III", "VI", "IV", "II", "V", "I"], values = [7, 3, 6, 4, 2, 5, 1]
        let up = t.uppercased()
        for (k, r) in romans.enumerated() where up.hasPrefix(r) { return (values[k] - 1, alter) }
        return nil
    }
    /// The chords written on Line, faint, under the other voices: each a stack of root, third and fifth, as long as
    /// it lasts, the progression begun with the phrase and gone round as often as the phrase is long.
    private func chords(_ g: GraphicsContext, _ f: Frame) {
        guard let cs = model.chords, !cs.isEmpty else { return }
        let total = cs.reduce(0.0) { $0 + $1.quarters }
        guard total > 0 else { return }
        var t = 0.0, k = 0
        let mid = Double(f.lo) + Double(f.rows) / 2
        while t < Double(f.length) && k < 512 {
            let span = cs[k % cs.count], len = span.quarters * Double(Phrase.tpq)
            if let r = Self.chordRoot(span.symbol) {
                // the octave that sets the stack's middle nearest the middle of the field
                let third = Double(r.degree + 2) + Double(r.alter) * 0.5
                let shift = ((mid - third) / 7).rounded() * 7
                let x0 = f.x(t) + 1, x1 = f.x(min(Double(f.length), t + len)) - 1
                for d in [0.0, 2, 4] {
                    let y = f.y(Double(r.degree) + Double(r.alter) * 0.5 + d + shift)
                    g.fill(Path(roundedRect: CGRect(x: x0, y: y - f.rowH * 0.3, width: max(1, x1 - x0), height: f.rowH * 0.6), cornerRadius: f.rowH * 0.3),
                           with: .color(c.cells.opacity(d == 0 ? 0.22 : 0.12)))
                }
                g.draw(Text(span.symbol).font(Typeface.text(10)).foregroundStyle(c.cells.opacity(0.7)), at: CGPoint(x: x0 + 2, y: f.top - 8), anchor: .leading)
            }
            t += len; k += 1
        }
    }
    private func otherVoices(_ g: GraphicsContext, _ f: Frame, _ i: Int, _ lane: ComposeModel.Lane) {
        chords(g, f)
        for k in model.lanes.indices where k != i {
            if let p = model.lanes[k].shown { draw(g, f, p, .other) }
        }
        guard let me = lane.shown else { return }
        let s = seq.state
        for p in model.players where p.technique == .phase && p.source == lane.player {
            guard let v = model.voices(p, seq).first, s.voices.indices.contains(v) else { continue }
            let shift = s.voices[v].phaseOffset * Double(Phrase.tpq / 4)
            draw(g, f, me, .other, shift: shift)
            // where the copy and the phrase meet in time: a fine ring at the meeting (the copy's onsets found once,
            // in order, and each note's nearest looked up, so a long phrase costs n log n a frame, not n²)
            let len = Double(max(1, me.length)), near = Double(Phrase.tpq) / 16
            let ats = me.notes.map { n -> Double in let a = (Double(n.at) + shift).truncatingRemainder(dividingBy: len); return a < 0 ? a + len : a }.sorted()
            func meets(_ t: Double) -> Bool {
                var lo = 0, hi = ats.count
                while lo < hi { let m = (lo + hi) / 2; if ats[m] < t { lo = m + 1 } else { hi = m } }
                return (lo < ats.count && abs(ats[lo] - t) < near) || (lo > 0 && abs(ats[lo - 1] - t) < near)
            }
            for n in me.notes {
                if meets(Double(n.at)) {
                    let x = f.x(Double(n.at)), y = f.y(Double(n.degree) + Double(n.alter) * 0.5), r = emphasis(n.vel) + 3.5
                    g.stroke(Path(ellipseIn: CGRect(x: x - r, y: y - r, width: 2 * r, height: 2 * r)), with: .color(c.cells), lineWidth: 0.9)
                }
            }
        }
    }

    /// Home, drawn as a thin outline while the line has moved from it.
    private func homeShown(_ lane: ComposeModel.Lane, _ trying: Bool) -> Phrase? {
        guard !trying, lane.process.kind == .none, let h = lane.home, h != lane.phrase else { return nil }
        return h
    }
    /// The notes rested by hand, as a phrase to draw: hollow, where they were.
    private func rested(_ lane: ComposeModel.Lane) -> Phrase? {
        guard lane.process.kind == .none, !lane.rests.isEmpty, var p = lane.phrase else { return nil }
        p.notes = lane.rests
        return p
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
        let colour: Color = ink == .proposed || ink == .home ? c.accent : (ink == .other ? c.cells : c.ink)
        let alpha: Double = ink == .faint ? 0.13 : (ink == .muted ? 0.4 : 1)
        // the contour: a fine line through the points, broken where the music rests a beat or more
        var run: [CGPoint] = []
        var lastEnd = -Double.infinity
        func flush() {
            guard run.count > 1, ink != .rest else { run = []; return }
            let width: CGFloat = ink == .proposed ? 1.4 : (ink == .other ? 1 : 0.8)
            let style = ink == .anticipated || ink == .home ? StrokeStyle(lineWidth: width, dash: ink == .home ? [2, 3] : [3, 4]) : StrokeStyle(lineWidth: width, lineCap: .round)
            let a = ink == .established ? 0.55 : (ink == .anticipated ? 0.45 : (ink == .other ? 0.75 : (ink == .home ? 0.5 : alpha * 0.9)))
            g.stroke(Brush.path(through: run), with: .color(colour.opacity(a)), style: style)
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
            case .home: break
            case .rest: g.stroke(Path(band), with: .color(colour.opacity(0.45)), style: StrokeStyle(lineWidth: 0.6, dash: [2, 2]))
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
            case .home:
                g.stroke(Path(ellipseIn: dot), with: .color(colour.opacity(0.5)), lineWidth: 0.8)
            case .rest:
                g.fill(Path(ellipseIn: dot), with: .color(c.ground))
                g.stroke(Path(ellipseIn: dot), with: .color(colour.opacity(0.6)), style: StrokeStyle(lineWidth: 1, dash: [2, 2]))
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
        if hand == .none {                                                    // read once, from where the hand came down
            if v.startLocation.y >= f.size.height - Self.strip { hand = .strip }
            else if lane.process.kind == .none, let k = nearest(p, f, v.startLocation, within: 28) { hand = .note; picked = k; focus = k }
            else { hand = .draw }
        }
        switch hand {
        case .strip:
            guard abs(v.translation.width) > 8 else { return }
            let a = grid(f.tick(min(v.startLocation.x, v.location.x)), Phrase.tpq, .down)
            let b = grid(f.tick(max(v.startLocation.x, v.location.x)), Phrase.tpq, .up)
            span = a..<min(p.length, max(b, a + Phrase.tpq))
        case .note:
            lift = Int((-v.translation.height / max(1, f.rowH)).rounded())
        case .draw:
            stroke.append(v.location)
        case .none: break
        }
    }

    private func ended(_ v: DragGesture.Value, _ f: Frame, _ i: Int, _ lane: ComposeModel.Lane) {
        let was = hand
        hand = .none
        defer { picked = nil; lift = 0 }
        guard let p = lane.phrase else { stroke = []; return }
        let moved = hypot(v.translation.width, v.translation.height)
        switch was {
        case .strip:
            if moved <= 8 { span = nil }                                       // a tap on the strip: the whole phrase again
        case .note:
            if moved > 12 {
                if let k = picked, lift != 0 { editMove(i, p, k, lift) }
                return
            }
            guard let k = picked else { return }                              // a tap on a note: chosen; twice quickly: gone
            let now = ProcessInfo.processInfo.systemUptime
            if let t = lastTap, t.note == k, now - t.at < 0.4 { lastTap = nil; editRemove(i, p, k) }
            else { lastTap = (k, now); focus = k }
        case .draw:
            let pts = stroke
            stroke = []
            if moved <= 12 { tapped(v.location, f, i, p); return }
            guard pts.count >= 3, let x0 = pts.map(\.x).min(), let x1 = pts.map(\.x).max(), x1 - x0 >= 24 else { return }
            lastStroke = pts
            let a = grid(f.tick(x0), Phrase.tpq / 4, .down)
            let range = span ?? a..<max(grid(f.tick(x1), Phrase.tpq / 4, .up), a + Phrase.tpq / 4)
            let inner = f.size.height - f.top - Self.strip
            let curve: [Float] = (0..<16).map { k in
                let x = x0 + (x1 - x0) * CGFloat(k) / 15
                let near = pts.sorted { abs($0.x - x) < abs($1.x - x) }.prefix(3)
                let y = near.map(\.y).reduce(0, +) / CGFloat(max(1, near.count))
                return Float(max(0, min(1, 1 - (y - f.top) / max(1, inner))))
            }
            let name = PhraseGesture.shapeName(curve)
            model.tryOut(i, "\(name) contour", seq) { $0.contour(from: range.lowerBound, to: range.upperBound, curve: curve, seed: $1) }
        case .none:
            stroke = []
        }
    }

    /// A tap in a space. Alone (or two), a note there; three or more in time, a rhythm. The taps are gathered until
    /// the hand rests, so a rhythm never leaves single notes behind it.
    private func tapped(_ pt: CGPoint, _ f: Frame, _ i: Int, _ p: Phrase) {
        taps.append(pt)
        tapToken += 1
        let token = tapToken
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.tapRest) {
            guard token == tapToken else { return }
            if taps.count >= 3 { commitTaps(f, i, p); return }
            let marks = taps
            taps = []
            guard lane(i).process.kind == .none else { model.lanes[i].status = "Notes are added to the line as written: set its process to As it is"; return }
            for m in marks {
                if let r = restNear(i, f, m) { model.bringBack(i, r, seq) }
                else if let q = model.lanes[i].phrase { editAdd(i, q, f, m) }
            }
        }
    }
    /// How long the hand rests before the taps are read: a note, or a rhythm.
    /// (A test can lengthen it with the launch argument -tapRest, for a simulator that taps slowly.)
    static let tapRest: Double = { let v = UserDefaults.standard.double(forKey: "tapRest"); return v > 0 ? v : 1.1 }()
    private func lane(_ i: Int) -> ComposeModel.Lane { model.lanes[i] }

    // --- Edit: the line changed by hand, at once (Undo brings back the line before) ---------------------------------

    private func nearest(_ p: Phrase, _ f: Frame, _ at: CGPoint, within r: CGFloat) -> Int? {
        func dist(_ k: Int) -> CGFloat {
            let n = p.notes[k]
            return hypot(f.x(Double(n.at)) - at.x, f.y(Double(n.degree) + Double(n.alter) * 0.5) - at.y)
        }
        guard let k = p.notes.indices.min(by: { dist($0) < dist($1) }), dist(k) < r else { return nil }
        return k
    }

    /// A note rested by hand, near where the hand touched.
    private func restNear(_ i: Int, _ f: Frame, _ at: CGPoint) -> Phrase.Note? {
        func dist(_ n: Phrase.Note) -> CGFloat { hypot(f.x(Double(n.at)) - at.x, f.y(Double(n.degree) + Double(n.alter) * 0.5) - at.y) }
        guard let r = lane(i).rests.min(by: { dist($0) < dist($1) }), dist(r) < 24 else { return nil }
        return r
    }

    /// Accented: played at 100 or more, as the engine reads an accent. Again: back under it.
    static func accented(_ vel: Int) -> Bool { vel >= 100 }
    private func editAccent(_ i: Int, _ p: Phrase, _ k: Int) {
        guard p.notes.indices.contains(k) else { return }
        let at = p.notes[k].at, d = p.notes[k].degree, on = !Self.accented(p.notes[k].vel)
        model.editLine(i, on ? "a note accented" : "an accent taken off", seq) { q in
            guard let j = q.notes.firstIndex(where: { $0.at == at && $0.degree == d }) else { return false }
            q.notes[j].vel = on ? max(104, min(127, q.notes[j].vel + 24)) : min(96, max(30, q.notes[j].vel - 24))
            return true
        }
    }

    private func editOctave(_ i: Int, _ p: Phrase, _ k: Int, _ up: Bool) {
        guard p.notes.indices.contains(k) else { return }
        let at = p.notes[k].at, d = p.notes[k].degree
        model.editLine(i, up ? "a note an octave higher" : "a note an octave lower", seq) { q in
            guard let j = q.notes.firstIndex(where: { $0.at == at && $0.degree == d }) else { return false }
            q.notes[j].degree += up ? 7 : -7                               // phrases are in seven degrees
            return true
        }
    }

    /// A rest: the note out of the line, kept (drawn hollow) to be brought back.
    private func editRest(_ i: Int, _ p: Phrase, _ k: Int) {
        guard p.notes.indices.contains(k) else { return }
        guard p.notes.count > 1 else { model.lanes[i].status = "A line keeps at least one note"; return }
        let n = p.notes[k]
        model.editLine(i, "a note rested", seq, rest: n) { q in
            guard let j = q.notes.firstIndex(where: { $0.at == n.at && $0.degree == n.degree }) else { return false }
            q.notes.remove(at: j)
            return true
        }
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

    private func gestures(_ lane: ComposeModel.Lane) -> some View {
        HStack(spacing: 10) {
            Text(Self.hint).font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(2).fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("score.hint")
            Spacer(minLength: 8)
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
                word("Home") { model.home(i, seq) }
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
            word("Higher") { if let p = lane.phrase, lane.process.kind == .none { editMove(i, p, min(focus, n - 1), 1) } }
            word("Lower") { if let p = lane.phrase, lane.process.kind == .none { editMove(i, p, min(focus, n - 1), -1) } }
            word("Remove") { if let p = lane.phrase, lane.process.kind == .none { editRemove(i, p, min(focus, n - 1)) } }
            Spacer()
        }
    }

    /// What the chosen note does: accented, an octave up or down, rested (and brought back).
    private func noteActions(_ i: Int, _ lane: ComposeModel.Lane) -> some View {
        let n = lane.phrase?.notes.count ?? 0
        let k = min(focus, max(0, n - 1))
        let accented = lane.phrase.map { $0.notes.indices.contains(k) && Self.accented($0.notes[k].vel) } ?? false
        let editable = lane.process.kind == .none
        return HStack(spacing: 18) {
            word(accented ? "Unaccent" : "Accent") { if let p = lane.phrase, editable { editAccent(i, p, k) } }
            word("Octave up") { if let p = lane.phrase, editable { editOctave(i, p, k, true) } }
            word("Octave down") { if let p = lane.phrase, editable { editOctave(i, p, k, false) } }
            word("Rest") { if let p = lane.phrase, editable { editRest(i, p, k) } }
            if editable, let r = lane.rests.last {
                word("Bring back") { model.bringBack(i, r, seq) }
                Text(lane.rests.count == 1 ? "1 note resting" : "\(lane.rests.count) notes resting").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("score.resting")
            }
            Spacer()
        }
    }
}

/// The phase ring: the phrase on the outer circle, its copy on the inner one, turned by how far ahead it is. Turn the
/// inner ring by hand (hold, then drag round) and the copy glides to where you leave it; the exact place is read out.
/// Where a note of the copy meets a note of the phrase, a fine line joins them across the rings.
struct PhaseRing: View {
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
struct GrowthField: View {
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
