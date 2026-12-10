import SwiftUI
import GenSeqKit

// Drift (docs/DRIFT.md), after Eno: a few notes, intervals or chords, or the line from Line, whole or in parts, each
// returning at its own unequal period, with silence between. Each element is one steady isorhythm voice: silence to
// its place, the sound (a phrase element: the line's own notes and rests), silence to the end of its period. The
// Arrange panel chooses what each sounds and its times; the orbits show where each is in its period, as the engine
// has it, and change its place, its length (or a part's bars) and its period by hand.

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
    /// What an element sounds, in a few words: its notes, "the line", or "bars 2–3".
    @MainActor static func what(_ pl: Played, _ s: EngineState) -> String {
        switch pl.e.kind {
        case 0: return pl.e.notes.map { degreeLabel($0, s) }.joined(separator: " + ")
        case 1: return "the line"
        default:
            guard let b = pl.span else { return "part of the line" }
            return b.lowerBound == b.upperBound ? "bar \(b.lowerBound + 1)" : "bars \(b.lowerBound + 1)–\(b.upperBound + 1)"
        }
    }
    /// An element in words: what it sounds, how often, for how long.
    @MainActor static func describe(_ pl: Played, _ s: EngineState) -> String {
        let x = pl.e, bpm = s.bpm > 0 ? s.bpm : 80
        if pl.silent { return "\(what(pl, s)), silent: no line yet" }
        return "\(what(pl, s)) every \(time(seconds(x.period, bpm: bpm))), sounding \(time(seconds(x.length, bpm: bpm)))"
    }
    @MainActor static func summary(_ ps: [Played], _ s: EngineState) -> String {
        let bpm = s.bpm > 0 ? s.bpm : 80
        var parts = ps.enumerated().map { "\($0.offset + 1): \(describe($0.element, s))" }
        if ps.count > 1 { parts.append(together(ps.map(\.e)).map { "all together again after \(time(seconds($0, bpm: bpm)))" } ?? "never all together again") }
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
            let ps = model.driftPlayed(p)
            let k = min(element, es.count - 1)
            let pl = ps[k], e = pl.e
            let bpm = seq.state.bpm > 0 ? seq.state.bpm : 80
            let bars = Drift.bars(model.driftLine, beats: model.beatsPerBar)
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
                Text(Drift.summary(ps, seq.state)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .fixedSize(horizontal: false, vertical: true).accessibilityIdentifier("drift.summary")
                OrbitsEntry(played: ps) { model.driftOrbits(id) }
                row("Sounds") {
                    ForEach(Drift.soundsChoices.indices, id: \.self) { i in
                        Chip(text: Drift.soundsChoices[i], on: e.kind == i) {
                            edit(k) { x in
                                x.sounds = i
                                if i == 2 && x.fromBar == nil { x.fromBar = 0; x.toBar = 0 }
                            }
                        }
                        .accessibilityIdentifier("drift.sounds.\(i)")
                    }
                }
                if e.kind == 0 {
                    row("Which (one note, or several together)") {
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
                } else if pl.silent {
                    Text(bars == 0 ? "Silent until there is a line on Line." : "Silent: no note of the line begins in these bars.")
                        .font(Typeface.text(14)).foregroundStyle(c.accent).accessibilityIdentifier("drift.silent")
                }
                if e.kind == 2 && bars > 0, let b = pl.span {
                    row("From bar") {
                        ForEach(0..<bars, id: \.self) { i in
                            Chip(text: "\(i + 1)", on: b.lowerBound == i) { edit(k) { $0.fromBar = i; $0.toBar = max(i, b.upperBound) } }
                                .accessibilityIdentifier("drift.from.\(i)")
                        }
                    }
                    row("To bar") {
                        ForEach(b.lowerBound..<bars, id: \.self) { i in
                            Chip(text: "\(i + 1)", on: b.upperBound == i) { edit(k) { $0.fromBar = b.lowerBound; $0.toBar = i } }
                                .accessibilityIdentifier("drift.to.\(i)")
                        }
                    }
                }
                row("Returns every") {
                    ForEach(Drift.periods.indices, id: \.self) { i in
                        let steps = Int((Drift.periods[i] * Double(Drift.stepsPerBeat)).rounded())
                        Chip(text: Drift.time(Drift.seconds(steps, bpm: bpm)), on: es[k].period == steps) { edit(k) { $0.period = steps } }
                            .accessibilityIdentifier("drift.period.\(i)")
                    }
                }
                if pl.lengthened {
                    Text("The phrase is \(Drift.time(Drift.seconds(e.length, bpm: bpm))) long: its period is lengthened to \(Drift.time(Drift.seconds(e.period, bpm: bpm))), so that it fits.")
                        .font(Typeface.text(13)).foregroundStyle(c.accent).fixedSize(horizontal: false, vertical: true)
                        .accessibilityIdentifier("drift.lengthened")
                }
                if e.kind == 0 {
                    row("Sounds for") {
                        ForEach(Drift.lengths.indices, id: \.self) { i in
                            let steps = Int((Drift.lengths[i] * Double(Drift.stepsPerBeat)).rounded())
                            Chip(text: Drift.time(Drift.seconds(steps, bpm: bpm)), on: e.length == steps) { edit(k) { $0.length = steps } }
                                .accessibilityIdentifier("drift.length.\(i)")
                        }
                    }
                } else if pl.fragment != nil {
                    VStack(alignment: .leading, spacing: 6) {
                        RowLabel(name: "Sounds for")
                        Text("\(Drift.time(Drift.seconds(e.length, bpm: bpm))): the phrase’s own length")
                            .font(Typeface.text(14)).foregroundStyle(c.ink).accessibilityIdentifier("drift.phraseLength")
                        if let f = pl.fragment {
                            Text(f.notes.prefix(24).map { degreeLabel($0.degree, seq.state) }.joined(separator: "  ") + (f.notes.count > 24 ? " …" : ""))
                                .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                                .accessibilityIdentifier("drift.phraseNotes")
                        }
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

    /// A change to one element, from the element as it plays (a phrase element's times are the phrase's).
    private func edit(_ k: Int, _ f: @escaping (inout DriftElement) -> Void) {
        let line = model.driftLine, beats = model.beatsPerBar
        set { p in
            var x = p.elements
            guard x.indices.contains(k) else { return }
            let stored = x[k]
            var e = Drift.played(stored, line: line, beats: beats).e
            if stored.kind > 0 { e.length = Drift.valid(stored).length; e.period = max(stored.period, Drift.minPeriod) }
            f(&e)
            x[k] = model.driftValid(e)
            p.driftElements = x
        }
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
    let played: [Drift.Played]
    let action: () -> Void
    @Environment(\.palette) private var c
    var body: some View {
        Button(action: action) {
            HStack(spacing: 14) {
                Canvas { g, size in
                    let ctr = CGPoint(x: size.width / 2, y: size.height / 2)
                    let outer = min(size.width, size.height) / 2 - 3
                    for (k, pl) in played.enumerated() {
                        let e = pl.e
                        let r = outer * (1 - 0.2 * CGFloat(k))
                        g.stroke(Path(ellipseIn: CGRect(x: ctr.x - r, y: ctr.y - r, width: 2 * r, height: 2 * r)), with: .color(c.ink), lineWidth: 0.8)
                        guard !pl.silent else { continue }
                        let a0 = Double(e.offset) / Double(e.period), a1 = Double(e.offset + e.length) / Double(e.period)
                        var arc = Path()
                        arc.addArc(center: ctr, radius: r, startAngle: .radians(a0 * 2 * .pi - .pi / 2), endAngle: .radians(a1 * 2 * .pi - .pi / 2), clockwise: false)
                        g.stroke(arc, with: .color(c.ink), style: StrokeStyle(lineWidth: pl.fragment == nil ? 3 : 1.6, lineCap: .round, dash: pl.fragment == nil ? [] : [2, 2]))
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

/// The orbits (docs/DRIFT.md, "Surface"): one orbit per element, a whole turn its period; its sounding arc heavy (a
/// phrase element: its notes along the arc, higher notes further out); a body where the element is in its period
/// now, as the engine has it, filled while it sounds. Drag along an orbit to move where it sounds; drag the end of its
/// arc to make it longer or shorter (part of the line: a bar more or fewer; the whole line: nothing); pinch an orbit
/// for a longer or shorter period. A change shows in vermilion until it is written at the next bar line.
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

    /// An element as it plays (the one being dragged, as the drag would make it).
    private func played(_ es: [DriftElement], _ k: Int) -> Drift.Played {
        Drift.played(preview?.k == k ? preview!.e : es[k], line: model.driftLine, beats: model.beatsPerBar)
    }

    // --- the hand -------------------------------------------------------------------------------------------
    private func drag(_ L: DriftLayout, _ es: [DriftElement], _ start: CGPoint, _ now: CGPoint) {
        guard !pinching else { return }
        if grab == nil {
            guard let k = L.orbit(at: start), es.indices.contains(k) else { return }
            let pl = Drift.played(es[k], line: model.driftLine, beats: model.beatsPerBar), e = pl.e
            // near the arc's end: stretch it (the whole line cannot be); anywhere else on the orbit: move it
            let end = Double(e.offset + e.length) / Double(e.period)
            var d = abs(L.turn(start) - end); d = min(d, 1 - d)
            let stretchable = e.kind == 0 || (e.kind == 2 && pl.span != nil)
            var held = es[k]; held.offset = e.offset
            grab = (k, stretchable && d * 2 * .pi * Double(L.radius(k)) < 26, held)
        }
        guard let gr = grab else { return }
        let e = gr.e, pl = Drift.played(e, line: model.driftLine, beats: model.beatsPerBar), P = Double(pl.e.period)
        var x = e
        if gr.stretch {
            var f = L.turn(now) - Double(pl.e.offset) / P
            if f <= 0 { f += 1 }
            if e.kind == 0 {
                x.length = Int((f * P / 3).rounded()) * 3
            } else if let b = pl.span {                     // part of the line: as many whole bars as reach there
                let bar = Double(max(1, model.beatsPerBar) * Drift.stepsPerBeat)
                let n = max(1, Int((f * P / bar).rounded()))
                let last = max(0, Drift.bars(model.driftLine, beats: model.beatsPerBar) - 1)
                x.fromBar = b.lowerBound; x.toBar = min(last, b.lowerBound + n - 1)
            }
        } else {
            var f = L.turn(now) - L.turn(start)
            f -= (f / 1).rounded()
            x.offset = Int(((Double(pl.e.offset) + f * P) / 3).rounded()) * 3
        }
        preview = (gr.k, x.kind == 0 ? Drift.valid(x) : x)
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
        let now = Drift.played(es[k], line: model.driftLine, beats: model.beatsPerBar).e
        model.driftEdit(seq) { x in
            let p = Int((Double(now.period) * Double(scale) / 3).rounded()) * 3
            let at = Double(now.offset) / Double(now.period)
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
        for k in es.indices {
            let pl = played(es, k), shown = pl.e
            let pending = preview?.k == k || model.driftLanding(k, pos)
            let r = L.radius(k), P = Double(shown.period)
            let colour = pending ? accent : ink
            g.stroke(Path(ellipseIn: CGRect(x: L.centre.x - r, y: L.centre.y - r, width: 2 * r, height: 2 * r)), with: .color(ink.opacity(0.22)), lineWidth: 0.6)
            let a0 = Double(shown.offset) / P, a1 = Double(shown.offset + shown.length) / P
            if pl.silent {
                g.draw(Text("\(Drift.what(pl, s)): no line yet").font(Typeface.text(12)).foregroundStyle(ink.opacity(0.6)), at: L.at(k, a0, out: 20))
            } else if let f = pl.fragment {
                // its notes along the arc, each a short heavy stroke, higher notes further out
                let lo = f.notes.map(\.degree).min() ?? 0, hi = f.notes.map(\.degree).max() ?? 0
                let mid = Double(lo + hi) / 2, spread = min(4, 22 / Double(max(1, hi - lo)))
                for n in f.notes {
                    let b0 = Double(shown.offset + n.at) / P, b1 = Double(shown.offset + n.at + n.len) / P
                    let rr = r + CGFloat((Double(n.degree) - mid) * spread)
                    var arc = Path()
                    arc.addArc(center: L.centre, radius: rr, startAngle: .radians(b0 * 2 * .pi - .pi / 2),
                               endAngle: .radians(max(b0 + 0.002, b1 - 0.003) * 2 * .pi - .pi / 2), clockwise: false)
                    g.stroke(arc, with: .color(colour), style: StrokeStyle(lineWidth: 3.2, lineCap: .butt))
                }
                var bracket = Path()
                bracket.addArc(center: L.centre, radius: r, startAngle: .radians(a0 * 2 * .pi - .pi / 2), endAngle: .radians(a1 * 2 * .pi - .pi / 2), clockwise: false)
                g.stroke(bracket, with: .color(colour.opacity(0.35)), lineWidth: 0.8)
                if shown.kind == 2 {                               // part of the line: the tick at its end makes it a bar longer or shorter
                    var tick = Path(); tick.move(to: L.at(k, a1, out: -9)); tick.addLine(to: L.at(k, a1, out: 9))
                    g.stroke(tick, with: .color(pending ? accent : ink.opacity(0.7)), lineWidth: 1.2)
                }
                g.draw(Text(Drift.what(pl, s)).font(Typeface.text(12)).foregroundStyle(pending ? accent : ink.opacity(0.75)), at: L.at(k, a0, out: 24))
            } else {
                // the sounding arc, and a tick at its end (the handle that stretches it)
                var arc = Path()
                arc.addArc(center: L.centre, radius: r, startAngle: .radians(a0 * 2 * .pi - .pi / 2), endAngle: .radians(a1 * 2 * .pi - .pi / 2), clockwise: false)
                g.stroke(arc, with: .color(colour), style: StrokeStyle(lineWidth: 3.2, lineCap: .round))
                var tick = Path(); tick.move(to: L.at(k, a1, out: -9)); tick.addLine(to: L.at(k, a1, out: 9))
                g.stroke(tick, with: .color(pending ? accent : ink.opacity(0.7)), lineWidth: 1.2)
                g.draw(Text(Drift.what(pl, s)).font(Typeface.text(12)).foregroundStyle(pending ? accent : ink.opacity(0.75)), at: L.at(k, a0, out: 20))
            }
            // where it is in its period now, as the engine has it: filled while it sounds
            if vs.indices.contains(k), let f = voicePlayhead(seq, vs[k], at: uptime) {
                let q = L.at(k, f)
                let sounding = !pl.silent && f >= a0 && f < a1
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
                let pl = Drift.played(es[k], line: model.driftLine, beats: model.beatsPerBar)
                Color.clear.frame(width: 30, height: 30)
                    .position(L.at(k, Double(pl.e.offset) / Double(pl.e.period)))
                    .allowsHitTesting(false)
                    .accessibilityElement()
                    .accessibilityLabel("Element \(k + 1)")
                    .accessibilityValue(Drift.describe(pl, seq.state))
                    .accessibilityIdentifier("drift.orbit.\(k)")
            }
        }
    }

    private func shell(_ es: [DriftElement]) -> some View {
        let pos = seq.state.positionBeats
        let pending = preview != nil || es.indices.contains { model.driftLanding($0, pos) }
        let bpm = seq.state.bpm > 0 ? seq.state.bpm : 80
        let ps = es.indices.map { played(es, $0) }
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
                ForEach(ps.indices, id: \.self) { k in
                    let e = ps[k].e
                    let sounds = e.kind == 0 ? "sounds \(Drift.time(Drift.seconds(e.length, bpm: bpm)))"
                                             : "\(Drift.what(ps[k], seq.state)), \(Drift.time(Drift.seconds(e.length, bpm: bpm)))"
                    Text("\(k + 1)  every \(Drift.time(Drift.seconds(e.period, bpm: bpm)))  ·  \(sounds)  ·  at \(Drift.time(Drift.seconds(e.offset, bpm: bpm)))")
                        .font(Typeface.text(13)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("drift.line.\(k)")
                }
                if ps.count > 1 {
                    Text(Drift.together(ps.map(\.e)).map { "all together again after \(Drift.time(Drift.seconds($0, bpm: bpm)))" } ?? "never all together again")
                        .font(Typeface.text(12)).foregroundStyle(c.quiet)
                }
                Text("drag along an orbit to move where it sounds · drag the end of its arc for how long (a part of the line: a bar more or fewer) · pinch for its period")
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
