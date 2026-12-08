import SwiftUI
import GenSeqKit

// The Pulse surface (docs/PULSE.md, "Surface"): one ring per layer, a radial mark per pulse in the bar, the breath
// shown by the marks' lengths. Draw round a ring to shape its breath; pinch to lengthen or shorten the breath,
// turn to begin the layer later; tap to change its division. Back, Undo, Keep, as on the Territory.

/// Where the rings are on the page.
struct PulseLayout {
    let size: CGSize
    let count: Int
    var wide: Bool { size.width > size.height * 1.15 }
    var centre: CGPoint { CGPoint(x: wide ? size.width * 0.42 : size.width * 0.5, y: size.height * (wide ? 0.52 : 0.46)) }
    var outer: CGFloat { min(size.width, size.height) * (wide ? 0.36 : 0.32) }
    /// The band either side of a ring that belongs to it: what a stroke may move into.
    var band: CGFloat { outer * 0.1 }
    func radius(_ k: Int) -> CGFloat { outer * (1 - 0.27 * CGFloat(k)) }
    /// The ring nearest a point, if the point is near enough to one.
    func ring(at p: CGPoint) -> Int? {
        let d = hypot(p.x - centre.x, p.y - centre.y)
        let k = (0..<count).min { abs(radius($0) - d) < abs(radius($1) - d) }
        return k.flatMap { abs(radius($0) - d) < band * 1.4 ? $0 : nil }
    }
    /// A point's place round the ring: 0 at the top, going clockwise, to 1.
    func turn(_ p: CGPoint) -> Double {
        let a = atan2(Double(p.y - centre.y), Double(p.x - centre.x)) + .pi / 2
        let f = a / (2 * .pi)
        return f - floor(f)
    }
    func at(_ k: Int, _ f: Double, out: CGFloat = 0) -> CGPoint {
        let a = f * 2 * .pi - .pi / 2, r = radius(k) + out
        return CGPoint(x: centre.x + r * CGFloat(cos(a)), y: centre.y + r * CGFloat(sin(a)))
    }
}

extension Pulse {
    /// A layer's breath shape: drawn, or the chosen one (empty: none).
    static func points(_ l: PulseLayer) -> [[Double]] { l.drawn ?? breathShapes[min(breathShapes.count - 1, max(0, l.breath))].points }
    /// The breath at a place in its cycle (0 … 1), −1 … 1, as the engine's Drawn shape has it: straight lines, round
    /// from the last point to the first.
    static func breath(_ pts: [[Double]], _ phase: Double) -> Double {
        guard let first = pts.first, let last = pts.last else { return 0 }
        guard pts.count > 1 else { return first[1] }
        var x = phase - floor(phase)
        if x < first[0] { x += 1 }
        var a = last, b = [first[0] + 1, first[1]]
        for i in 0..<(pts.count - 1) where x >= pts[i][0] && x < pts[i + 1][0] { a = pts[i]; b = pts[i + 1] }
        let w = b[0] - a[0]
        return w > 0 ? a[1] + (b[1] - a[1]) * (x - a[0]) / w : a[1]
    }
    /// A pulse of a division, in quarter notes.
    static func beats(_ d: Division) -> Double { 4 * Double(d.num) / Double(d.den) }
    /// A stroke round a ring as breath points: its place round the ring, and how far in or out of the ring it went.
    /// At most 32 points, in order of place; nil if it covers too little of the ring to be a shape.
    static func shape(_ stroke: [(turn: Double, out: Double)]) -> [[Double]]? {
        var bins = [[Double]](repeating: [], count: kMaxPoints)
        for s in stroke { bins[min(kMaxPoints - 1, Int(s.turn * Double(kMaxPoints)))].append(max(-1, min(1, s.out))) }
        let pts = bins.indices.compactMap { i -> [Double]? in
            bins[i].isEmpty ? nil : [Double(i) / Double(kMaxPoints), (bins[i].reduce(0, +) / Double(bins[i].count) * 100).rounded() / 100]
        }
        return pts.count >= 2 ? pts : nil
    }
    static let kMaxPoints = 32
}

struct PulseView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @AppStorage("territoryInverted") private var inverted = false
    @State private var stroke: [CGPoint] = []
    @State private var strokeRing: Int?
    @State private var lastStroke: (ring: Int, path: [CGPoint])?

    private var c: Palette { inverted ? .inkDark : .inkLight }

    var body: some View {
        GeometryReader { geo in
            let layers = model.pulseOpen.flatMap { model.player($0) }?.layers ?? []
            let L = PulseLayout(size: geo.size, count: layers.count)
            ZStack(alignment: .topLeading) {
                c.ground
                TimelineView(.animation(minimumInterval: 1.0 / 60, paused: !seq.state.playing && stroke.isEmpty)) { tl in
                    Canvas { g, _ in draw(g, L, layers, uptime: ProcessInfo.processInfo.systemUptime) }
                        .id(tl.date.timeIntervalSinceReferenceDate > 0)
                }
                .contentShape(Rectangle())
                .gesture(SimultaneousGesture(
                    DragGesture(minimumDistance: 0)
                        .onChanged { v in pen(L, v.startLocation, v.location) }
                        .onEnded { v in lift(L, v.startLocation, v.location) },
                    SimultaneousGesture(MagnifyGesture(), RotateGesture())
                        .onEnded { v in twoFingers(L, scale: v.first?.magnification, turn: v.second?.rotation, at: v.first?.startLocation) }))
                rings(L, layers)
                shell(L, layers)
            }
        }
        .ignoresSafeArea()
        .environment(\.palette, c)
        .statusBarHidden()
    }

    // --- the hand -------------------------------------------------------------------------------------------
    private func pen(_ L: PulseLayout, _ start: CGPoint, _ p: CGPoint) {
        if stroke.isEmpty { strokeRing = L.ring(at: start); lastStroke = nil }
        guard strokeRing != nil else { return }
        stroke.append(p)
    }
    /// A stroke round a ring shapes its breath; a tap on a ring moves it to the next division.
    private func lift(_ L: PulseLayout, _ start: CGPoint, _ end: CGPoint) {
        defer { stroke = []; strokeRing = nil }
        guard let k = strokeRing else { return }
        if hypot(end.x - start.x, end.y - start.y) < 10 {
            model.pulseEdit(seq) { ls in ls[k].division = (ls[k].division + 1) % Pulse.divisions.count }
            return
        }
        let r = L.radius(k)
        let samples = stroke.map { p in (turn: L.turn(p), out: Double((hypot(p.x - L.centre.x, p.y - L.centre.y) - r) / L.band)) }
        guard let pts = Pulse.shape(samples) else { return }
        lastStroke = (k, stroke)
        model.pulseEdit(seq, landing: k) { ls in ls[k].drawn = pts }
    }
    /// Two fingers on a ring: spread for a longer breath, pinch for a shorter; turn to begin the layer later or
    /// sooner, a pulse at a time.
    private func twoFingers(_ L: PulseLayout, scale: CGFloat?, turn: Angle?, at: CGPoint?) {
        guard let layers = model.pulseOpen.flatMap({ model.player($0) })?.layers, !layers.isEmpty else { return }
        let k = at.flatMap { L.ring(at: $0) } ?? 0
        guard layers.indices.contains(k) else { return }
        let l = layers[k]
        let lengths = Pulse.breathLengths
        let i = lengths.firstIndex(of: l.breathPulses) ?? lengths.count / 2
        let steps = scale.map { Int((log(max(0.05, Double($0))) / log(1.35)).rounded()) } ?? 0
        let d = Pulse.divisions[min(Pulse.divisions.count - 1, max(0, l.division))]
        let perBar = max(1, Int((Double(max(1, seq.state.beatsPerBar)) / Pulse.beats(d)).rounded(.down)))
        let turns = turn.map { Int(($0.radians / (2 * .pi / Double(perBar))).rounded()) } ?? 0
        guard steps != 0 || turns != 0 else { return }
        model.pulseEdit(seq) { ls in
            if steps != 0 { ls[k].breathPulses = lengths[min(lengths.count - 1, max(0, i + steps))] }
            if turns != 0 { ls[k].offset = ((ls[k].offset + turns) % 8 + 8) % 8 }
        }
    }

    // --- what is drawn ----------------------------------------------------------------------------------------
    private func draw(_ g: GraphicsContext, _ L: PulseLayout, _ layers: [PulseLayer], uptime: TimeInterval) {
        let s = seq.state
        let bpb = Double(max(1, s.beatsPerBar))
        let pos = s.position(at: uptime)
        let barStart = floor(pos / bpb) * bpb
        let ink = c.ink, accent = c.accent
        for (k, l) in layers.enumerated() {
            let r = L.radius(k)
            let d = Pulse.divisions[min(Pulse.divisions.count - 1, max(0, l.division))]
            let step = Pulse.beats(d)
            let cells = Pulse.figures[min(Pulse.figures.count - 1, max(0, l.figure))].cells
            let pts = Pulse.points(l)
            let period = Double(l.breathPulses) * step
            let pending = model.pulseLanding(k, pos)
            // the ring itself, a hairline
            g.stroke(Path(ellipseIn: CGRect(x: L.centre.x - r, y: L.centre.y - r, width: 2 * r, height: 2 * r)), with: .color(ink.opacity(0.22)), lineWidth: 0.6)
            // a mark per pulse in this bar, as long as the breath is full when it sounds
            let n = Int((bpb / step).rounded(.up))
            for j in 0..<n {
                let t = barStart + Double(j) * step
                guard t < barStart + bpb - 1e-9 else { break }
                let at = Int((t / step).rounded())
                let plays = cells[((at - l.offset) % cells.count + cells.count) % cells.count] != 0
                let f = (t - barStart) / bpb
                guard plays else {
                    let q = L.at(k, f)
                    g.fill(Path(ellipseIn: CGRect(x: q.x - 1.2, y: q.y - 1.2, width: 2.4, height: 2.4)), with: .color(ink.opacity(0.35)))
                    continue
                }
                let b = pts.isEmpty ? 0 : Pulse.breath(pts, t / period)
                let len = L.band * (0.35 + 0.65 * CGFloat((b + 1) / 2))
                let strong = l.accent >= 2 && at % l.accent == 0
                var m = Path(); m.move(to: L.at(k, f, out: -len * 0.5)); m.addLine(to: L.at(k, f, out: len * 0.5))
                let near = t <= pos && pos < t + step
                g.stroke(m, with: .color(near ? ink : ink.opacity(0.62)), lineWidth: strong ? 2.2 : 1.1)
            }
            // the breath's shape, round the outside of the ring: a whole turn is the whole breath
            if !pts.isEmpty {
                var p = Path()
                for i in 0...96 {
                    let f = Double(i) / 96
                    let q = L.at(k, f, out: L.band * (1.05 + 0.35 * CGFloat(Pulse.breath(pts, f))))
                    if i == 0 { p.move(to: q) } else { p.addLine(to: q) }
                }
                g.stroke(p, with: .color(pending ? accent : ink.opacity(0.3)), lineWidth: pending ? 1.4 : 0.7)
                // where the breath is now
                let now = (pos / period).truncatingRemainder(dividingBy: 1)
                let here = L.at(k, now, out: L.band * (1.05 + 0.35 * CGFloat(Pulse.breath(pts, now))))
                g.fill(Path(ellipseIn: CGRect(x: here.x - 2.4, y: here.y - 2.4, width: 4.8, height: 4.8)), with: .color(pending ? accent : ink))
            }
        }
        // the stroke being drawn, and the last one while it waits to land, in vermilion
        for path in [stroke, lastStroke.flatMap { model.pulseLanding($0.ring, pos) ? $0.path : nil } ?? []] where path.count > 1 {
            var p = Path(); p.addLines(path)
            g.stroke(p, with: .color(accent), style: StrokeStyle(lineWidth: 1.6, lineCap: .round, lineJoin: .round))
        }
        // the bar's hand
        if s.playing, !layers.isEmpty {
            let f = (pos - barStart) / bpb
            var h = Path()
            h.move(to: L.at(layers.count - 1, f, out: -L.band * 1.6)); h.addLine(to: L.at(0, f, out: L.band * 1.6))
            g.stroke(h, with: .color(ink.opacity(0.4)), lineWidth: 0.6)
        }
    }

    /// The rings as the accessibility tree sees them: a place at the top of each (the field takes the touches).
    private func rings(_ L: PulseLayout, _ layers: [PulseLayer]) -> some View {
        ZStack(alignment: .topLeading) {
            Color.clear.frame(width: 2, height: 2).position(L.centre).allowsHitTesting(false)
                .accessibilityElement().accessibilityIdentifier("pulse.centre")
            ForEach(layers.indices, id: \.self) { k in
                let l = layers[k]
                Color.clear.frame(width: 30, height: 30)
                    .position(L.at(k, 0))
                    .allowsHitTesting(false)
                    .accessibilityElement()
                    .accessibilityLabel("Layer \(k + 1)")
                    .accessibilityValue("\(Pulse.divisions[min(Pulse.divisions.count - 1, max(0, l.division))].name), a breath of \(l.breathPulses) pulses\(l.drawn == nil ? "" : ", drawn"), begun \(l.offset) later")
                    .accessibilityAddTraits(.isButton)
                    .accessibilityIdentifier("pulse.ring.\(k)")
            }
        }
    }

    // --- the shell: the layers in words, and Back, Undo, Keep --------------------------------------------------
    private func shell(_ L: PulseLayout, _ layers: [PulseLayer]) -> some View {
        let pending = layers.indices.contains { model.pulseLanding($0, seq.state.positionBeats) }
        return ZStack(alignment: .topLeading) {
            VStack(alignment: .leading, spacing: 8) {
                Text("PULSE").font(Typeface.text(14, .medium)).tracking(5).foregroundStyle(c.ink)
                Text(model.pulseOpen.flatMap { model.player($0) }.map { $0.heldThrough ? "held through the piece" : "this arrangement only" } ?? "")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet)
            }
            .padding(.leading, 48).padding(.top, 40)
            HStack {
                Spacer()
                Button { inverted.toggle() } label: {
                    Text(inverted ? "Light" : "Inverted").font(Typeface.text(13)).foregroundStyle(c.quiet)
                        .frame(minWidth: 44, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("pulse.invert")
            }
            .padding(.trailing, 118).padding(.top, 52)
            VStack(alignment: .trailing, spacing: 6) {
                Spacer()
                ForEach(layers.indices, id: \.self) { k in
                    let l = layers[k], d = Pulse.divisions[min(Pulse.divisions.count - 1, max(0, l.division))]
                    Text("\(k + 1)  \(d.name.lowercased())  ·  breath \(l.breathPulses)\(l.drawn == nil ? "" : ", drawn")\(l.offset == 0 ? "" : "  ·  \(l.offset) later")")
                        .font(Typeface.text(13)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("pulse.layer.\(k)")
                }
                Text("tap a ring for its division · draw round it for its breath · pinch for its length · turn to begin it later")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).multilineTextAlignment(.trailing)
                    .frame(maxWidth: L.size.width * 0.4, alignment: .trailing)
                Text(pending ? "from the next bar line" : "sounding").font(Typeface.text(12, .medium))
                    .foregroundStyle(pending ? c.accent : c.quiet).accessibilityIdentifier("pulse.state")
                HStack(spacing: 26) {
                    word("Back", "pulse.back") { model.pulseBack(seq) }
                    word("Undo", "pulse.undo") { model.pulseUndoEdit(seq) }.disabled(model.pulseUndo.isEmpty)
                    word("Keep", "pulse.keep", strong: true) { model.pulseKeep() }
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
}
