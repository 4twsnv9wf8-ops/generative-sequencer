import SwiftUI
import Combine
import GenSeqKit

// MARK: - The territory, full screen (docs/TERRITORY.md, "The field")

/// Where everything is: Home at the centre of the page, the unit step (one terrace), the score, the loop's dial.
struct TerritoryLayout {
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
enum Terrain {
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
struct TerritoryGround: View, Equatable {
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
final class TerritoryFeel {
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
        let at = ProcessInfo.processInfo.systemUptime
        feel.lifted = at
        feel.two = false
        feel.ringShown = nil
        // the fade ends this stroke only: a later stroke, lifted since, keeps its own full fade
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.8) { if feel.lifted == at { moving = false } }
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
        let r = t.map { ComposeModel.realized($0, $0.x, $0.y) }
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
                    ShellWord("Back", "territory.back") { model.territoryBack(seq) }
                    ShellWord("Home", "territory.home") { model.territoryHome(seq) }
                    ShellWord("Undo", "territory.undo") { model.territoryUndoMove(seq) }.disabled(model.territoryUndo.isEmpty)
                    ShellWord("Keep", "territory.keep", strong: true) { model.territoryKeep(seq) }
                }
                .padding(.top, 10)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing)
            .padding(.trailing, 48).padding(.bottom, 30)
        }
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
        let now = ComposeModel.realized(t, sx, sy).line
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
