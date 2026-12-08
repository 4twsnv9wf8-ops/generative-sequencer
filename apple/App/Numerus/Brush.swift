import SwiftUI

// The app's one ink: seeded noise and the one smooth line, shared by the Territory, the Pulse rings, the Score
// surface and the ink studies (docs/INK_LINE.md).

/// Ink that behaves like ink: seeded, so a mark is the same every time it is drawn (no flicker), over exact geometry.
enum Brush {
    static func noise(_ i: Int, _ seed: UInt32) -> Double {
        var h = UInt64(bitPattern: Int64(i)) &* 0x9E3779B97F4A7C15 ^ (UInt64(seed) &* 0xBF58476D1CE4E5B9)
        h ^= h >> 31; h = h &* 0x94D049BB133111EB; h ^= h >> 29
        return Double(h % 20001) / 10000 - 1
    }
    /// The noise in 0 … 1.
    static func unit(_ i: Int, _ seed: UInt32) -> Double { (noise(i, seed) + 1) / 2 }
    /// Smooth noise along t (0 … 1), through `knots` random values (−1 … 1).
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
    /// The one Catmull–Rom spline (uniform): the point at t (0 … 1) between p1 and p2.
    static func spline(_ p0: CGPoint, _ p1: CGPoint, _ p2: CGPoint, _ p3: CGPoint, _ t: CGFloat) -> CGPoint {
        let t2 = t * t, t3 = t2 * t
        func f(_ a: CGFloat, _ b: CGFloat, _ c: CGFloat, _ d: CGFloat) -> CGFloat {
            0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3)
        }
        return CGPoint(x: f(p0.x, p1.x, p2.x, p3.x), y: f(p0.y, p1.y, p2.y, p3.y))
    }
    /// A line through points, sampled `per` times a span; with widths, each sample's width between its points'.
    static func sampled(_ p: [CGPoint], _ widths: [CGFloat]? = nil, per: Int = 16) -> ([CGPoint], [CGFloat]) {
        guard p.count > 2 else { return (p, widths ?? []) }
        var out: [CGPoint] = [], ws: [CGFloat] = []
        for i in 0..<(p.count - 1) {
            let p0 = p[max(0, i - 1)], p1 = p[i], p2 = p[i + 1], p3 = p[min(p.count - 1, i + 2)]
            for k in 0..<per {
                let t = CGFloat(k) / CGFloat(per)
                out.append(spline(p0, p1, p2, p3, t))
                if let w = widths { ws.append(w[i] + (w[i + 1] - w[i]) * t) }
            }
        }
        out.append(p[p.count - 1])
        if let w = widths { ws.append(w[w.count - 1]) }
        return (out, ws)
    }
    /// A line through points (Catmull–Rom), sampled.
    static func through(_ p: [CGPoint], _ per: Int = 16) -> [CGPoint] { sampled(p, per: per).0 }
    /// The same spline as a path of cubic curves (its Bézier form: controls a sixth of the neighbours' span away).
    static func path(through pts: [CGPoint]) -> Path {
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
