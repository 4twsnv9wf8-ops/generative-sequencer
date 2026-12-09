import SwiftUI
import CoreText
import GenSeqKit

/// Bravura (SMuFL, SIL Open Font License; Bravura-OFL.txt) as paths, one staff space to the unit.
@MainActor
final class Bravura {
    static let shared = Bravura()
    private let font: CTFont?
    private var paths: [UInt16: (CGPath, CGFloat)] = [:]

    private init() {
        if let url = Bundle.main.url(forResource: "Bravura", withExtension: "otf"),
           let provider = CGDataProvider(url: url as CFURL), let cg = CGFont(provider) {
            font = CTFontCreateWithGraphicsFont(cg, 4, nil, nil)          // an em is four staff spaces
        } else { font = nil }
    }
    var available: Bool { font != nil }

    /// The glyph's outline with its origin at (0, 0), y downward, and its advance, in staff spaces.
    func glyph(_ code: UInt16) -> (CGPath, CGFloat) {
        if let g = paths[code] { return g }
        guard let font else { return (CGMutablePath(), 1) }
        var ch = code
        var gl: CGGlyph = 0
        guard CTFontGetGlyphsForCharacters(font, &ch, &gl, 1) else { return (CGMutablePath(), 1) }
        var flip = CGAffineTransform(scaleX: 1, y: -1)
        let path = CTFontCreatePathForGlyph(font, gl, &flip) ?? CGMutablePath()
        var adv = CGSize.zero
        CTFontGetAdvancesForGlyphs(font, .horizontal, &gl, &adv, 1)
        paths[code] = (path, adv.width)
        return (path, adv.width)
    }
}

/// SMuFL code points (here and the score on Form).
enum G {
    static let gClef: UInt16 = 0xE050, fClef: UInt16 = 0xE062
    static let whole: UInt16 = 0xE0A2, half: UInt16 = 0xE0A3, black: UInt16 = 0xE0A4
    static let flat: UInt16 = 0xE260, natural: UInt16 = 0xE261, sharp: UInt16 = 0xE262, dsharp: UInt16 = 0xE263, dflat: UInt16 = 0xE264
    static let dot: UInt16 = 0xE1E7
    static func digit(_ d: Int) -> UInt16 { 0xE080 + UInt16(d) }
    static func rest(_ v: Staff.Value) -> UInt16 { 0xE4E3 + UInt16(v.rawValue) }          // whole … 64th
    static func flag(_ beams: Int, up: Bool) -> UInt16 { 0xE240 + UInt16(2 * (beams - 1)) + (up ? 0 : 1) }
    static func accidental(_ a: Int) -> UInt16 { [dflat, flat, natural, sharp, dsharp][max(-2, min(2, a)) + 2] }
}

/// A phrase on a staff, read only: clef, key and time signatures, values with ties and beams, and where the music is.
/// Notes that changed in the last change are drawn in the accent colour.
struct StaffView: View {
    let staff: Staff?
    let playhead: Double?             // 0 … 1 through the phrase
    var changed: Set<Int> = []        // the phrase notes to show as new
    @Environment(\.palette) private var c

    var body: some View {
        Canvas { ctx, size in
            guard let staff, Bravura.shared.available else { return }
            draw(staff, in: &ctx, size: size)
        }
        .accessibilityElement()
        .accessibilityLabel(staff.map(Self.describe) ?? "No phrase")
        .accessibilityIdentifier("staff")
    }

    static func describe(_ s: Staff) -> String {
        let notes = s.events.filter { !$0.rest && !$0.tieEnd }
        return "Staff: \(s.measures.count) measure\(s.measures.count == 1 ? "" : "s"), \(notes.count) notes, \(s.bass ? "bass" : "treble") clef"
    }

    // --- layout -------------------------------------------------------------------------------------------
    private func draw(_ s: Staff, in ctx: inout GraphicsContext, size: CGSize) {
        let sp = min(size.height / 15, 10.0)                            // a staff space
        let top = (size.height - 4 * sp) / 2                            // the top line
        let ink = GraphicsContext.Shading.color(c.ink), quiet = GraphicsContext.Shading.color(c.quiet), accent = GraphicsContext.Shading.color(c.accent)
        func y(_ pos: Int) -> CGFloat { top + CGFloat(8 - pos) * sp / 2 }   // pos 0 the bottom line, 8 the top
        func posOf(_ e: Staff.Event) -> Int { e.step - (s.bass ? -10 : 2) }  // E4 (treble) or G2 (bass) on the bottom line
        func glyph(_ code: UInt16, _ x: CGFloat, _ yy: CGFloat, _ shade: GraphicsContext.Shading) {
            let (p, _) = Bravura.shared.glyph(code)
            ctx.fill(Path(p).applying(CGAffineTransform(a: sp, b: 0, c: 0, d: sp, tx: x, ty: yy)), with: shade)
        }
        func width(_ code: UInt16) -> CGFloat { Bravura.shared.glyph(code).1 * sp }
        func line(_ a: CGPoint, _ b: CGPoint, _ w: CGFloat, _ shade: GraphicsContext.Shading) {
            var p = Path(); p.move(to: a); p.addLine(to: b)
            ctx.stroke(p, with: shade, lineWidth: w)
        }

        // the staff
        for i in 0..<5 { line(CGPoint(x: 0, y: top + CGFloat(i) * sp), CGPoint(x: size.width, y: top + CGFloat(i) * sp), max(0.8, sp * 0.12), quiet) }
        var x = sp * 0.6
        glyph(s.bass ? G.fClef : G.gClef, x, y(s.bass ? 6 : 2), ink)
        x += width(s.bass ? G.fClef : G.gClef) + sp * 0.8
        let sharps = [8, 5, 9, 6, 3, 7, 4], flats = [4, 7, 3, 6, 2, 5, 1]
        for i in 0..<abs(s.fifths) {
            let p = (s.fifths > 0 ? sharps : flats)[i] - (s.bass ? 2 : 0)
            glyph(s.fifths > 0 ? G.sharp : G.flat, x, y(p), ink)
            x += width(s.fifths > 0 ? G.sharp : G.flat) + sp * 0.15
        }
        x += sp * 0.6
        func timeSignature(_ m: Staff.Measure, at x0: CGFloat) -> CGFloat {
            func number(_ n: Int, _ pos: Int) -> CGFloat {
                let ds = String(n).compactMap { $0.wholeNumberValue }
                let w = ds.reduce(0) { $0 + width(G.digit($1)) }
                var xx = x0
                for d in ds { glyph(G.digit(d), xx, y(pos), ink); xx += width(G.digit(d)) }
                return w
            }
            return max(number(m.num, 6), number(m.den, 2))
        }

        // horizontal room: a constant per event, more for longer values, so short notes are readable and long ones breathe
        let head = width(G.black)
        func room(_ e: Staff.Event) -> CGFloat {
            (e.accidental != nil ? sp * 1.3 : 0) + head + sp * 0.9 + CGFloat(e.dur) / CGFloat(Phrase.tpq) * sp * 2.6
        }
        let timeRoom: (Staff.Measure) -> CGFloat = { $0.showTime ? sp * 3.2 : 0 }
        let natural = s.events.reduce(0) { $0 + room($1) } + s.measures.reduce(0) { $0 + timeRoom($1) + sp * 1.2 }
        let scale = max(0.35, min(5, (size.width - x - sp) / max(1, natural)))

        // where each event begins, for the playhead
        var starts: [(tick: Int, x: CGFloat)] = []
        var heads: [Int: (x: CGFloat, y: CGFloat, pos: Int)] = [:]          // event index → notehead
        var e = 0
        for (mi, m) in s.measures.enumerated() {
            if m.showTime { x += timeSignature(m, at: x) + sp * 1.0 }
            x += sp * 0.6 * scale
            let mStart = x
            while e < s.events.count, s.events[e].measure == mi {
                let ev = s.events[e]
                let shade = ev.source.map { changed.contains($0) } == true ? accent : ink
                if ev.wholeRest {
                    let w = room(ev) * scale
                    glyph(G.rest(.whole), mStart + w / 2 - width(G.rest(.whole)) / 2, y(6), ink)
                    starts.append((ev.at, x)); x += w; e += 1; continue
                }
                var hx = x + (ev.accidental != nil ? sp * 1.3 : 0)
                if ev.rest {
                    glyph(G.rest(ev.value), hx, y(4), ink)
                } else {
                    let pos = posOf(ev)
                    if let a = ev.accidental { glyph(G.accidental(a), hx - sp * 1.2, y(pos), shade) }
                    // ledger lines
                    var lp = -2
                    while lp >= pos { line(CGPoint(x: hx - sp * 0.4, y: y(lp)), CGPoint(x: hx + head + sp * 0.4, y: y(lp)), max(0.8, sp * 0.14), ink); lp -= 2 }
                    lp = 10
                    while lp <= pos { line(CGPoint(x: hx - sp * 0.4, y: y(lp)), CGPoint(x: hx + head + sp * 0.4, y: y(lp)), max(0.8, sp * 0.14), ink); lp += 2 }
                    glyph(ev.value == .whole ? G.whole : ev.value == .half ? G.half : G.black, hx, y(pos), shade)
                    heads[e] = (hx, y(pos), pos)
                }
                for d in 0..<ev.dots {
                    let p = ev.rest ? 5 : (posOf(ev) % 2 == 0 ? posOf(ev) + 1 : posOf(ev))
                    glyph(G.dot, hx + head + sp * (0.35 + 0.5 * CGFloat(d)), y(p), ink)
                }
                hx += 0
                starts.append((ev.at, x))
                x += room(ev) * scale
                e += 1
            }
            x += sp * 0.6 * scale
            line(CGPoint(x: x, y: top), CGPoint(x: x, y: top + 4 * sp), max(1, sp * 0.16), ink)   // the bar line
        }
        let end = x

        // stems, flags and beams
        let stemW = max(1, sp * 0.12)
        func stemUp(_ positions: [Int]) -> Bool {
            let far = positions.max { abs($0 - 4) < abs($1 - 4) } ?? 4
            return far < 4
        }
        var i = 0
        while i < s.events.count {
            let ev = s.events[i]
            guard !ev.rest, ev.value != .whole, let h = heads[i] else { i += 1; continue }
            let shade = ev.source.map { changed.contains($0) } == true ? accent : ink
            if let b = ev.beam {
                var j = i
                while j + 1 < s.events.count, s.events[j + 1].beam == b { j += 1 }
                let idx = Array(i...j).filter { heads[$0] != nil }
                let up = stemUp(idx.map { heads[$0]!.pos })
                let xs = idx.map { up ? heads[$0]!.x + head - stemW / 2 : heads[$0]!.x + stemW / 2 }
                let ys = idx.map { heads[$0]!.y }
                let len = sp * 3.5
                var slope = xs.count > 1 && xs.last! != xs.first! ? (ys.last! - ys.first!) / (xs.last! - xs.first!) : 0
                slope = max(-0.12, min(0.12, slope))
                var y0 = (up ? ys.first! - len : ys.first! + len)
                for k in idx.indices {                                    // every stem at least 2½ spaces
                    let by = y0 + slope * (xs[k] - xs[0])
                    if up, ys[k] - by < sp * 2.5 { y0 -= sp * 2.5 - (ys[k] - by) }
                    if !up, by - ys[k] < sp * 2.5 { y0 += sp * 2.5 - (by - ys[k]) }
                }
                func beamY(_ xx: CGFloat, _ level: Int) -> CGFloat { y0 + slope * (xx - xs[0]) + (up ? 1 : -1) * CGFloat(level) * sp * 0.75 }
                for k in idx.indices { line(CGPoint(x: xs[k], y: ys[k]), CGPoint(x: xs[k], y: beamY(xs[k], 0)), stemW, ink) }
                let thick = sp * 0.5
                func beam(_ xa: CGFloat, _ xb: CGFloat, _ level: Int) {
                    var p = Path()
                    let a = beamY(xa, level), b = beamY(xb, level), t = up ? thick : -thick
                    p.move(to: CGPoint(x: xa, y: a)); p.addLine(to: CGPoint(x: xb, y: b))
                    p.addLine(to: CGPoint(x: xb, y: b + t)); p.addLine(to: CGPoint(x: xa, y: a + t)); p.closeSubpath()
                    ctx.fill(p, with: ink)
                }
                beam(xs.first!, xs.last!, 0)
                let levels = idx.map { s.events[$0].beams }
                for level in 1..<max(1, levels.max() ?? 1) {
                    var k = 0
                    while k < idx.count {
                        guard levels[k] > level else { k += 1; continue }
                        var l = k
                        while l + 1 < idx.count, levels[l + 1] > level { l += 1 }
                        if l > k { beam(xs[k], xs[l], level) }
                        else if k + 1 < idx.count { beam(xs[k], xs[k] + sp, level) }          // a hook toward the next
                        else { beam(xs[k] - sp, xs[k], level) }
                        k = l + 1
                    }
                }
                i = j + 1
                continue
            }
            let up = h.pos < 4
            let sx = up ? h.x + head - stemW / 2 : h.x + stemW / 2
            let ey = up ? h.y - sp * 3.5 : h.y + sp * 3.5
            line(CGPoint(x: sx, y: h.y), CGPoint(x: sx, y: ey), stemW, shade)
            if ev.beams > 0 { glyph(G.flag(min(ev.beams, 4), up: up), sx - stemW / 2, ey, shade) }
            i += 1
        }

        // ties
        for (k, ev) in s.events.enumerated() where ev.tieStart && !ev.rest {
            guard let a = heads[k], let b = heads[k + 1] else { continue }
            let below = a.pos >= 4
            let ya = a.y + (below ? sp * 0.7 : -sp * 0.7)
            var p = Path()
            let x0 = a.x + head * 0.8, x1 = b.x + head * 0.2, mid = (x0 + x1) / 2
            let bend = (below ? 1 : -1) * min(sp * 1.4, max(sp * 0.6, (x1 - x0) * 0.15))
            p.move(to: CGPoint(x: x0, y: ya))
            p.addQuadCurve(to: CGPoint(x: x1, y: ya), control: CGPoint(x: mid, y: ya + bend))
            p.addQuadCurve(to: CGPoint(x: x0, y: ya), control: CGPoint(x: mid, y: ya + bend * 0.7))
            ctx.fill(p, with: ink)
        }

        // where the music is
        if let ph = playhead, !starts.isEmpty, s.length > 0 {
            let t = Int(ph * Double(s.length))
            var px = end
            for (n, st) in starts.enumerated() where st.tick <= t {
                let nextTick = n + 1 < starts.count ? starts[n + 1].tick : s.length
                let nextX = n + 1 < starts.count ? starts[n + 1].x : end
                let f = nextTick > st.tick ? CGFloat(t - st.tick) / CGFloat(nextTick - st.tick) : 0
                px = st.x + (nextX - st.x) * f + head / 2
            }
            line(CGPoint(x: px, y: top - sp * 2), CGPoint(x: px, y: top + sp * 6), 1.5, accent)
        }
    }
}
