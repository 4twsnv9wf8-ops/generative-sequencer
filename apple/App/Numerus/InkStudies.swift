import SwiftUI
import Combine
import GenSeqKit

// MARK: - Ink studies (docs/INK.md) ---------------------------------------------------------------------------------
//
// The musical geometry is computed exactly (time, pitch, emphasis, phase, stage); only its drawing passes through
// an Ink, which may vary width, taper ends, round forms a little off true and thin the ink a little. Every
// irregularity comes from a seed tied to the mark's musical identity, never from time: a mark keeps the same
// imperfections while the music plays, and they change only when the music does.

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

    func alpha(_ seed: UInt32) -> Double { 1 - density * Brush.unit(7, seed) }

    /// Points along a smooth curve through `pts`, with each one's width interpolated from `widths`.
    static func sampled(_ pts: [CGPoint], _ widths: [CGFloat], per: Int = 10) -> ([CGPoint], [CGFloat]) {
        Brush.sampled(pts, widths, per: per)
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
            let w = max(0.35, Double(widths[i]) * (1 + widthVar * Brush.smooth(s[i] / 38, seed, knots: 1)) * tip)
            let off = wobble * Brush.smooth(s[i] / 70, seed &+ 11, knots: 1)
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
        let p1 = Brush.unit(1, seed) * 2 * .pi, p2 = Brush.unit(2, seed) * 2 * .pi, p3 = Brush.unit(3, seed) * 2 * .pi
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
        let p1 = Brush.unit(4, seed) * 2 * .pi, p2 = Brush.unit(5, seed) * 2 * .pi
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
final class StudyHeard {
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

struct StudiesView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @AppStorage("studyKind") private var study = 0
    @AppStorage("studyInk") private var ink = 0              // one hand at a time; all three on asking
    @AppStorage("studyInverted") private var inverted = false
    @State private var heard = StudyHeard()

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
            // What was heard is gathered after each frame is drawn, not while it is drawn (a frame behind).
            TimelineView(.animation(paused: !seq.state.playing)) { ctx in
                let now = ProcessInfo.processInfo.systemUptime
                Group {
                    if ink == 3 {
                        VStack(spacing: 3) { ForEach(0..<3, id: \.self) { k in panel(k, height: 272, now) } }
                    } else {
                        panel(ink, height: 640, now)
                    }
                }
                .onChange(of: ctx.date) { heard.listen(seq, model, ProcessInfo.processInfo.systemUptime, window: window) }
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
        let n = 7                                                          // phrases are in seven degrees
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
        let pass = { (n: StudyHeard.Note) in n.start >= start && n.start < start + win }
        let all = all0.filter(pass)
        guard !all.isEmpty else { caption(g, "Press Play: the ensemble is drawn as it plays", CGPoint(x: 16, y: H / 2), pal); return }
        let lo = Double((all.map(\.midi).min() ?? 48) - 2), hi = Double((all.map(\.midi).max() ?? 72) + 2)
        let x0 = W * 0.05, x1 = W * 0.95, top = H * 0.1, bot = H * 0.84
        func x(_ b: Double) -> CGFloat { x0 + CGFloat(max(0, min(1, (b - start) / win))) * (x1 - x0) }
        func y(_ m: Int) -> CGFloat { bot - CGFloat((Double(m) - lo) / max(1, hi - lo)) * (bot - top) }
        func endX(_ n: StudyHeard.Note) -> CGFloat { x(min(n.end ?? pos, start + win)) }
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
                var groups: [[StudyHeard.Note]] = []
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
