import SwiftUI
import GenSeqKit

// Drift (docs/DRIFT.md), after Eno: a few notes, intervals or chords, each returning at its own unequal period,
// with silence between. Each element is one steady isorhythm voice: silence to its place, the sound, silence to the
// end of its period. The Arrange panel chooses what each sounds and its times; the orbits show where each is in its
// period, as the engine has it, and change its place, its length and its period by hand.

/// A scale degree as the musician reads it: its number in the scale (an arrow for the octave below or above) and its
/// note in the key now.
@MainActor func degreeLabel(_ d: Int, _ s: EngineState) -> String {
    let steps = Sequencer.scaleSteps(s.scale)
    let n = max(1, steps.count)
    let i = ((d % n) + n) % n, oct = d < 0 ? "↓" : (d >= n ? "↑" : "")
    let pc = s.tonic + (steps.isEmpty ? 0 : steps[i])
    return "\(i + 1)\(oct) \(ComposeModel.noteName(pc))"
}

extension Drift {
    /// An element in words: what it sounds, how often, for how long.
    @MainActor static func describe(_ e: DriftElement, _ s: EngineState) -> String {
        let x = valid(e), bpm = s.bpm > 0 ? s.bpm : 80
        return "\(x.notes.map { degreeLabel($0, s) }.joined(separator: " + ")) every \(time(seconds(x.period, bpm: bpm))), sounding \(time(seconds(x.length, bpm: bpm)))"
    }
    @MainActor static func summary(_ es: [DriftElement], _ s: EngineState) -> String {
        let bpm = s.bpm > 0 ? s.bpm : 80
        var parts = es.enumerated().map { "\($0.offset + 1): \(describe($0.element, s))" }
        if es.count > 1 { parts.append(together(es).map { "all together again after \(time(seconds($0, bpm: bpm)))" } ?? "never all together again") }
        return parts.joined(separator: " · ")
    }
}

/// A Drift player's elements on Arrange.
struct DriftPanel: View {
    let id: Int
    @State private var element = 0
    @State private var more = false
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        if let p = model.player(id) {
            let es = p.elements
            let k = min(element, es.count - 1)
            let e = Drift.valid(es[k])
            let bpm = seq.state.bpm > 0 ? seq.state.bpm : 80
            VStack(alignment: .leading, spacing: 14) {
                HStack(spacing: 6) {
                    ForEach(es.indices, id: \.self) { i in
                        Chip(text: "\(i + 1)", on: i == k) { element = i }.accessibilityIdentifier("drift.element.\(i)")
                    }
                    if es.count < Drift.maxElements && Pulse.voicesUsed(model.players) < Pulse.voiceRoom {
                        Chip(text: "Add one", on: false) {
                            set {
                                var x = $0.elements
                                var n = Drift.valid(x[x.count - 1])
                                n.period = Drift.valid(DriftElement(period: n.period * 23 / 19)).period    // unequal to the last
                                n.offset = n.period / 3
                                n.notes = [(n.notes.first ?? 0) + 2]
                                x.append(n); $0.driftElements = x
                            }
                            element = es.count
                        }
                        .accessibilityIdentifier("drift.add")
                    }
                    if es.count > 1 {
                        Chip(text: "Remove \(k + 1)", on: false) { set { var x = $0.elements; x.remove(at: k); $0.driftElements = x }; element = max(0, k - 1) }
                            .accessibilityIdentifier("drift.remove")
                    }
                }
                .fixedSize()
                Text(Drift.summary(es, seq.state)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .fixedSize(horizontal: false, vertical: true).accessibilityIdentifier("drift.summary")
                OrbitsEntry(elements: es) { model.driftOrbits(id) }
                row("Sounds (one note, or several together)") {
                    ForEach(-7...7, id: \.self) { d in
                        let on = e.notes.contains(d)
                        Chip(text: degreeLabel(d, seq.state), on: on) {
                            edit(k) { x in
                                if on { if x.notes.count > 1 { x.notes.removeAll { $0 == d } } } else if x.notes.count < 8 { x.notes.append(d) }
                            }
                        }
                        .accessibilityIdentifier("drift.note.\(d)")
                    }
                }
                row("Returns every") {
                    ForEach(Drift.periods.indices, id: \.self) { i in
                        let steps = Int((Drift.periods[i] * Double(Drift.stepsPerBeat)).rounded())
                        Chip(text: Drift.time(Drift.seconds(steps, bpm: bpm)), on: e.period == steps) { edit(k) { $0.period = steps } }
                            .accessibilityIdentifier("drift.period.\(i)")
                    }
                }
                row("Sounds for") {
                    ForEach(Drift.lengths.indices, id: \.self) { i in
                        let steps = Int((Drift.lengths[i] * Double(Drift.stepsPerBeat)).rounded())
                        Chip(text: Drift.time(Drift.seconds(steps, bpm: bpm)), on: e.length == steps) { edit(k) { $0.length = steps } }
                            .accessibilityIdentifier("drift.length.\(i)")
                    }
                }
                row("Sounds at, in its period") {
                    ForEach(0..<4, id: \.self) { q in
                        let at = (e.period - e.length) * q / 3
                        Chip(text: ["The start", "A third in", "Two thirds in", "The end"][q], on: e.offset == at) { edit(k) { $0.offset = at } }
                            .accessibilityIdentifier("drift.at.\(q)")
                    }
                }
                Chip(text: more ? "Less" : "More", on: false) { more.toggle() }.fixedSize().accessibilityIdentifier("drift.more")
                if more {
                    HStack(alignment: .top, spacing: 24) {
                        row("Register") {
                            ForEach(-2...2, id: \.self) { o in
                                Chip(text: o == 0 ? "Middle" : (o < 0 ? "\(-o) down" : "\(o) up"), on: e.octave == o) { edit(k) { $0.octave = o } }
                            }
                        }
                        row("Level") {
                            ForEach(Drift.levels.indices, id: \.self) { i in
                                Chip(text: Drift.levels[i], on: e.level == i) { edit(k) { $0.level = i } }
                            }
                        }
                    }
                    row("Follows") {
                        ForEach(Drift.follows.indices, id: \.self) { i in
                            Chip(text: Drift.follows[i], on: e.follow == i) { edit(k) { $0.follow = i } }
                                .accessibilityIdentifier("drift.follow.\(i)")
                        }
                    }
                    row("Through the piece") {
                        Chip(text: "Held", on: p.heldThrough) { set { $0.pulseHeld = true } }
                        Chip(text: "This arrangement only", on: !p.heldThrough) { set { $0.pulseHeld = false } }
                    }
                }
            }
            .fullScreenCover(isPresented: Binding(get: { model.driftOpen == id }, set: { if !$0 && model.driftOpen == id { model.driftBack(seq) } })) {
                DriftView().environmentObject(seq).environmentObject(model)
            }
        }
    }

    private func edit(_ k: Int, _ f: @escaping (inout DriftElement) -> Void) {
        set { var x = $0.elements; guard x.indices.contains(k) else { return }; f(&x[k]); x[k] = Drift.valid(x[k]); $0.driftElements = x }
    }
    private func set(_ f: (inout Player) -> Void) { model.set(id, seq, f) }
    private func row<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            RowLabel(name: name)
            ScrollView(.horizontal, showsIndicators: false) { HStack(spacing: 6) { content() } }
        }
    }
}

/// The way into the orbits: a drawing of them (an orbit for each element, its sounding arc heavy), named in bold.
struct OrbitsEntry: View {
    let elements: [DriftElement]
    let action: () -> Void
    @Environment(\.palette) private var c
    var body: some View {
        Button(action: action) {
            HStack(spacing: 14) {
                Canvas { g, size in
                    let ctr = CGPoint(x: size.width / 2, y: size.height / 2)
                    let outer = min(size.width, size.height) / 2 - 3
                    for (k, e0) in elements.enumerated() {
                        let e = Drift.valid(e0)
                        let r = outer * (1 - 0.2 * CGFloat(k))
                        g.stroke(Path(ellipseIn: CGRect(x: ctr.x - r, y: ctr.y - r, width: 2 * r, height: 2 * r)), with: .color(c.ink), lineWidth: 0.8)
                        let a0 = Double(e.offset) / Double(e.period), a1 = Double(e.offset + e.length) / Double(e.period)
                        var arc = Path()
                        arc.addArc(center: ctr, radius: r, startAngle: .radians(a0 * 2 * .pi - .pi / 2), endAngle: .radians(a1 * 2 * .pi - .pi / 2), clockwise: false)
                        g.stroke(arc, with: .color(c.ink), style: StrokeStyle(lineWidth: 3, lineCap: .round))
                    }
                }
                .frame(width: 64, height: 64)
                VStack(alignment: .leading, spacing: 3) {
                    Text("The orbits").font(Typeface.text(18, .bold)).foregroundStyle(c.ink)
                    Text("Move where each sounds, stretch how long; pinch an orbit for its period.")
                        .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                }
                Text("→").font(Typeface.text(24)).foregroundStyle(c.ink)
            }
            .padding(.vertical, 10).padding(.horizontal, 12)
            .overlay(Rectangle().strokeBorder(c.ink, lineWidth: 1.5))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("The orbits")
        .accessibilityAddTraits(.isButton)
        .accessibilityIdentifier("drift.orbits")
        .frame(maxWidth: 460, alignment: .leading)
    }
}

/// Where the orbits are on the page: the first element outermost.
struct DriftLayout {
    let size: CGSize
    let count: Int
    var wide: Bool { size.width > size.height * 1.15 }
    var centre: CGPoint { CGPoint(x: wide ? size.width * 0.42 : size.width * 0.5, y: size.height * (wide ? 0.52 : 0.46)) }
    var outer: CGFloat { min(size.width, size.height) * (wide ? 0.38 : 0.34) }
    func radius(_ k: Int) -> CGFloat { outer * (1 - 0.2 * CGFloat(k)) }
    func orbit(at p: CGPoint) -> Int? {
        let d = hypot(p.x - centre.x, p.y - centre.y)
        let k = (0..<count).min { abs(radius($0) - d) < abs(radius($1) - d) }
        return k.flatMap { abs(radius($0) - d) < outer * 0.1 ? $0 : nil }
    }
    /// A point's place round the orbit: 0 at the top, clockwise, to 1.
    func turn(_ p: CGPoint) -> Double {
        let f = (atan2(Double(p.y - centre.y), Double(p.x - centre.x)) + .pi / 2) / (2 * .pi)
        return f - floor(f)
    }
    func at(_ k: Int, _ f: Double, out: CGFloat = 0) -> CGPoint {
        let a = f * 2 * .pi - .pi / 2, r = radius(k) + out
        return CGPoint(x: centre.x + r * CGFloat(cos(a)), y: centre.y + r * CGFloat(sin(a)))
    }
}

/// The orbits (docs/DRIFT.md, "Surface"): one orbit per element, a whole turn its period; its sounding arc heavy; a
/// body where the element is in its period now, as the engine has it, filled while it sounds. Drag along an orbit to
/// move where it sounds; drag the end of its arc to make it longer or shorter; pinch an orbit for a longer or shorter
/// period. A change shows in vermilion until it is written at the next bar line. Back, Undo, Keep.
struct DriftView: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @AppStorage("territoryInverted") private var inverted = false
    @State private var preview: (k: Int, e: DriftElement)?           // what a drag would make, before it is let go
    @State private var grab: (k: Int, stretch: Bool, e: DriftElement)?
    @State private var pinching = false                               // two fingers: no drag is taken meanwhile

    private var c: Palette { inverted ? .inkDark : .inkLight }

    var body: some View {
        GeometryReader { geo in
            let es = model.driftOpen.flatMap { model.player($0) }?.elements ?? []
            let L = DriftLayout(size: geo.size, count: es.count)
            ZStack(alignment: .topLeading) {
                c.ground
                TimelineView(.animation(minimumInterval: 1.0 / 60, paused: !seq.state.playing && preview == nil)) { tl in
                    Canvas { g, _ in draw(g, L, es, uptime: ProcessInfo.processInfo.systemUptime) }
                        .id(tl.date.timeIntervalSinceReferenceDate > 0)
                }
                .contentShape(Rectangle())
                .gesture(SimultaneousGesture(
                    DragGesture(minimumDistance: 4)
                        .onChanged { v in drag(L, es, v.startLocation, v.location) }
                        .onEnded { _ in letGo() },
                    MagnifyGesture()
                        .onChanged { _ in pinching = true; preview = nil; grab = nil }
                        .onEnded { v in pinch(L, es, v.magnification, at: v.startLocation); pinching = false }))
                marks(L, es)
                shell(es)
            }
        }
        .ignoresSafeArea()
        .environment(\.palette, c)
        .statusBarHidden()
    }

    // --- the hand -------------------------------------------------------------------------------------------
    private func drag(_ L: DriftLayout, _ es: [DriftElement], _ start: CGPoint, _ now: CGPoint) {
        guard !pinching else { return }
        if grab == nil {
            guard let k = L.orbit(at: start), es.indices.contains(k) else { return }
            let e = Drift.valid(es[k])
            // near the arc's end: stretch it; anywhere else on the orbit: move it
            let end = Double(e.offset + e.length) / Double(e.period)
            var d = abs(L.turn(start) - end); d = min(d, 1 - d)
            grab = (k, d * 2 * .pi * Double(L.radius(k)) < 26, e)
        }
        guard let gr = grab else { return }
        let e = gr.e, P = Double(e.period)
        var x = e
        if gr.stretch {
            var f = L.turn(now) - Double(e.offset) / P
            if f <= 0 { f += 1 }
            x.length = Int((f * P / 3).rounded()) * 3
        } else {
            var f = L.turn(now) - L.turn(start)
            f -= (f / 1).rounded()
            x.offset = Int(((Double(e.offset) + f * P) / 3).rounded()) * 3
        }
        preview = (gr.k, Drift.valid(x))
    }
    private func letGo() {
        defer { grab = nil; preview = nil }
        guard !pinching, let p = preview else { return }
        model.driftEdit(seq) { es in if es.indices.contains(p.k) { es[p.k] = p.e } }
    }
    /// Two fingers on an orbit: spread for a longer period, pinch for a shorter, its sound keeping its place.
    private func pinch(_ L: DriftLayout, _ es: [DriftElement], _ scale: CGFloat, at: CGPoint) {
        let k = L.orbit(at: at) ?? 0
        guard es.indices.contains(k), abs(scale - 1) > 0.04 else { return }
        model.driftEdit(seq) { x in
            let e = x[k], p = Int((Double(e.period) * Double(scale) / 3).rounded()) * 3
            let at = Double(e.offset) / Double(e.period)
            x[k].period = p
            x[k].offset = Int((at * Double(p) / 3).rounded()) * 3
        }
    }

    // --- what is drawn ----------------------------------------------------------------------------------------
    private func draw(_ g: GraphicsContext, _ L: DriftLayout, _ es: [DriftElement], uptime: TimeInterval) {
        let s = seq.state, pos = s.position(at: uptime)
        let ink = c.ink, accent = c.accent
        let player = model.driftOpen.flatMap { model.player($0) }
        let vs = player.map { model.voices($0, seq) } ?? []
        for (k, e0) in es.enumerated() {
            let shown = preview?.k == k ? preview!.e : Drift.valid(e0)
            let pending = preview?.k == k || model.driftLanding(k, pos)
            let r = L.radius(k), P = Double(shown.period)
            g.stroke(Path(ellipseIn: CGRect(x: L.centre.x - r, y: L.centre.y - r, width: 2 * r, height: 2 * r)), with: .color(ink.opacity(0.22)), lineWidth: 0.6)
            // the sounding arc, and a tick at its end (the handle that stretches it)
            let a0 = Double(shown.offset) / P, a1 = Double(shown.offset + shown.length) / P
            var arc = Path()
            arc.addArc(center: L.centre, radius: r, startAngle: .radians(a0 * 2 * .pi - .pi / 2), endAngle: .radians(a1 * 2 * .pi - .pi / 2), clockwise: false)
            g.stroke(arc, with: .color(pending ? accent : ink), style: StrokeStyle(lineWidth: 3.2, lineCap: .round))
            var tick = Path(); tick.move(to: L.at(k, a1, out: -9)); tick.addLine(to: L.at(k, a1, out: 9))
            g.stroke(tick, with: .color(pending ? accent : ink.opacity(0.7)), lineWidth: 1.2)
            // what it sounds, at the arc's start
            let label = Text(shown.notes.map { degreeLabel($0, s) }.joined(separator: " + ")).font(Typeface.text(12)).foregroundStyle(pending ? accent : ink.opacity(0.75))
            g.draw(label, at: L.at(k, a0, out: 20))
            // where it is in its period now, as the engine has it: filled while it sounds
            if vs.indices.contains(k), let f = voicePlayhead(seq, vs[k], at: uptime) {
                let q = L.at(k, f)
                let sounding = f >= a0 && f < a1
                let rect = CGRect(x: q.x - 5, y: q.y - 5, width: 10, height: 10)
                if sounding { g.fill(Path(ellipseIn: rect), with: .color(ink)) }
                else { g.stroke(Path(ellipseIn: rect.insetBy(dx: 1, dy: 1)), with: .color(ink), lineWidth: 1.2) }
            }
        }
    }

    /// The orbits as the accessibility tree sees them: a place at the start of each sounding arc.
    private func marks(_ L: DriftLayout, _ es: [DriftElement]) -> some View {
        ZStack(alignment: .topLeading) {
            Color.clear.frame(width: 2, height: 2).position(L.centre).allowsHitTesting(false)
                .accessibilityElement().accessibilityIdentifier("drift.centre")
            ForEach(es.indices, id: \.self) { k in
                let e = Drift.valid(es[k])
                Color.clear.frame(width: 30, height: 30)
                    .position(L.at(k, Double(e.offset) / Double(e.period)))
                    .allowsHitTesting(false)
                    .accessibilityElement()
                    .accessibilityLabel("Element \(k + 1)")
                    .accessibilityValue(Drift.describe(e, seq.state))
                    .accessibilityIdentifier("drift.orbit.\(k)")
            }
        }
    }

    private func shell(_ es: [DriftElement]) -> some View {
        let pos = seq.state.positionBeats
        let pending = preview != nil || es.indices.contains { model.driftLanding($0, pos) }
        let bpm = seq.state.bpm > 0 ? seq.state.bpm : 80
        return ZStack(alignment: .topLeading) {
            VStack(alignment: .leading, spacing: 8) {
                Text("DRIFT").font(Typeface.text(14, .medium)).tracking(5).foregroundStyle(c.ink)
                Text(model.driftOpen.flatMap { model.player($0) }.map { $0.heldThrough ? "held through the piece" : "this arrangement only" } ?? "")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet)
            }
            .padding(.leading, 48).padding(.top, 40)
            HStack {
                Spacer()
                Button { inverted.toggle() } label: {
                    Text(inverted ? "Light" : "Inverted").font(Typeface.text(13)).foregroundStyle(c.quiet)
                        .frame(minWidth: 44, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain).accessibilityIdentifier("drift.invert")
            }
            .padding(.trailing, 118).padding(.top, 52)
            VStack(alignment: .trailing, spacing: 6) {
                Spacer()
                ForEach(es.indices, id: \.self) { k in
                    let e = preview?.k == k ? preview!.e : Drift.valid(es[k])
                    Text("\(k + 1)  every \(Drift.time(Drift.seconds(e.period, bpm: bpm)))  ·  sounds \(Drift.time(Drift.seconds(e.length, bpm: bpm)))  ·  at \(Drift.time(Drift.seconds(e.offset, bpm: bpm)))")
                        .font(Typeface.text(13)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("drift.line.\(k)")
                }
                if es.count > 1 {
                    Text(Drift.together(es).map { "all together again after \(Drift.time(Drift.seconds($0, bpm: bpm)))" } ?? "never all together again")
                        .font(Typeface.text(12)).foregroundStyle(c.quiet)
                }
                Text("drag along an orbit to move where it sounds · drag the end of its arc for how long · pinch for its period")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).multilineTextAlignment(.trailing)
                    .frame(maxWidth: 380, alignment: .trailing)
                Text(pending ? "from the next bar line" : "sounding").font(Typeface.text(12, .medium))
                    .foregroundStyle(pending ? c.accent : c.quiet).accessibilityIdentifier("drift.state")
                HStack(spacing: 26) {
                    ShellWord("Back", "drift.back") { model.driftBack(seq) }
                    ShellWord("Undo", "drift.undo") { model.driftUndoEdit(seq) }.disabled(model.driftUndo.isEmpty)
                    ShellWord("Keep", "drift.keep", strong: true) { model.driftKeep() }
                }
                .padding(.top, 10)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing)
            .padding(.trailing, 48).padding(.bottom, 30)
        }
    }
}
