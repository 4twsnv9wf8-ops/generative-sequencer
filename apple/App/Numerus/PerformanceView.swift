import SwiftUI
import GenSeqKit

/// Perform, the fourth stage: the piece made on Line and Arrange is played here, conducted and recorded, not
/// edited: tempo, meter, key, harmony, mute and solo, Record.
struct PerformanceView: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                StageHeading(page: .perform).padding(.bottom, 18)
                Header()
                if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8) }
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18)
                if !compose.form.isEmpty {
                    SectionStrip().padding(.top, 14)
                    Rectangle().fill(c.rule).frame(height: 1).padding(.top, 14)
                }
                HarmonyStrip().padding(.top, 18)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 22)
                DirectionStrip().tourAnchor("direction").padding(.top, 14)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 14)
                PlayerRolls().padding(.top, 14)
            }
            .padding(.horizontal, 48)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .onAppear { compose.prepare(app) }
    }
}

// MARK: Header

private struct Header: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var compose: ComposeModel
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c

    private static let numerals = ["I", "♭II", "II", "♭III", "III", "IV", "♯IV", "V", "♭VI", "VI", "♭VII", "VII"]

    @State private var exported: [URL] = []

    /// The tempo and the meter (drag either up or down, or − and +), the key (chosen outright or directed), the
    /// chord. Then the piece's name, Record and Export. Play and where the music is are in the shell.
    var body: some View {
        let s = seq.state
        let rec = s.recording
        return VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .center, spacing: 30) {
                // while Ableton Link leads, the tempo is the session's: changed here, it changes for everyone in it
                DragNumber(value: Int(s.bpm.rounded()), range: 30...240, points: 4,
                           unit: app.linkLeads ? "bpm · Link" : (s.clockFollowing ? "bpm · clock in" : "bpm"),
                           name: "Tempo", spoken: { "\($0) BPM" }, down: "Slower", up: "Faster",
                           disabled: s.clockFollowing && !app.linkLeads) { seq.setTempo(Double($0), byHand: true) }
                DragNumber(value: Meter.all.firstIndex(of: compose.meter) ?? 2, range: 0...(Meter.all.count - 1), points: 28, unit: "",
                           name: "Meter", spoken: { Meter.spoken(Meter.all[$0]) }, down: "Fewer beats", up: "More beats",
                           label: { Meter.all[$0].label }) { compose.setMeter(Meter.all[$0], seq) }
                KeyMenu()
                VStack(alignment: .leading, spacing: 3) {
                    Text("CHORD").font(Typeface.text(10)).tracking(2.2).foregroundStyle(c.quiet)
                    Text(chord(s)).font(Typeface.title(26)).foregroundStyle(c.ink)
                }
                Spacer()
                if s.lateEvents > 0 { Text("\(s.lateEvents) late").font(Typeface.text(13)).foregroundStyle(c.accent) }
            }
            Rectangle().fill(c.rule).frame(height: 1)
            HStack(alignment: .firstTextBaseline, spacing: 22) {
                Text(compose.piece ?? "Untitled piece").font(Typeface.title(34)).foregroundStyle(compose.piece == nil ? c.quiet : c.ink)
                    .lineLimit(1).minimumScaleFactor(0.6)
                    .accessibilityIdentifier("stage.piece")
                Spacer()
                Button { compose.record(seq) } label: {
                    HStack(spacing: 8) {
                        Circle().fill(rec == .off ? Color.clear : c.accent).overlay(Circle().strokeBorder(rec == .off ? c.ink : c.accent, lineWidth: 1.4))
                            .frame(width: 11, height: 11)
                        Text(rec == .off ? "Record" : rec == .waiting ? "From the bar" : rec == .full ? "Full" : "Recording").font(Typeface.text(16, rec == .off ? .regular : .semibold))
                    }
                    .foregroundStyle(rec == .off ? c.ink : c.accent).frame(minWidth: 64, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(rec == .off ? "Record" : "Stop recording")
                Button { exported = compose.exportScore(seq) } label: {
                    Text("Export").font(Typeface.text(16)).foregroundStyle(c.ink).frame(minWidth: 56, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Export score")
                Button { compose.keepPassage(seq) } label: {
                    Text(compose.keeping ? "Keeping at the bar line…" : "Keep this passage")
                        .font(Typeface.text(16)).foregroundStyle(s.playing && !compose.keeping ? c.ink : c.quiet)
                        .frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .disabled(!s.playing || compose.keeping)
                .accessibilityIdentifier("passage.keep")
            }
            if !compose.passageStatus.isEmpty {
                Text(compose.passageStatus).font(Typeface.text(13)).foregroundStyle(compose.passageStatus.hasPrefix("Not ") ? c.ink : c.quiet)
                    .accessibilityIdentifier("passage.status")
            }
        }
        .sheet(isPresented: Binding(get: { !exported.isEmpty }, set: { if !$0 { exported = [] } })) {
            ShareSheet(items: exported).ignoresSafeArea()
        }
    }

    /// The chord now, as a degree of the key: "♭VII", lower case when its third is minor.
    private func chord(_ s: EngineState) -> String {
        guard s.chordRoot >= 0 else { return "–" }
        let r = s.chordRoot % 12
        let has = { (i: Int) in (s.chordPitchClasses >> UInt16((r + i) % 12)) & 1 == 1 }
        var n = Self.numerals[(r - s.tonic % 12 + 12) % 12]
        if has(3) && !has(4) { n = n.lowercased() }
        return n
    }
}

/// A number set by dragging (up raises it, one for every `points` of travel) or by − and +: the tempo, the meter.
/// While dragging it shows in vermilion; the value is sent as it changes.
struct DragNumber: View {
    let value: Int
    let range: ClosedRange<Int>
    let points: CGFloat
    let unit: String
    let name: String
    let spoken: (Int) -> String
    let down: String
    let up: String
    var disabled = false
    /// How the value is written (nil: the number itself).
    var label: ((Int) -> String)? = nil
    let set: (Int) -> Void
    @Environment(\.palette) private var c
    @State private var start: Int?
    @State private var dragged: Int?

    var body: some View {
        let shown = dragged ?? value
        HStack(alignment: .center, spacing: 2) {
            Button { set(max(range.lowerBound, value - 1)) } label: { Image(systemName: "minus").font(.system(size: 14)).frame(width: 40, height: 44).contentShape(Rectangle()) }
                .accessibilityLabel(down)
            HStack(alignment: .firstTextBaseline, spacing: 5) {
                Text(label?(shown) ?? "\(shown)").font(Typeface.title(38)).monospacedDigit().foregroundStyle(dragged == nil ? c.ink : c.accent)
                if !unit.isEmpty { Text(unit).font(Typeface.text(13)).foregroundStyle(c.quiet) }
            }
            .frame(minHeight: 56)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 2)
                .onChanged { g in
                    let base = start ?? value
                    if start == nil { start = base }
                    let v = min(range.upperBound, max(range.lowerBound, base - Int((g.translation.height / points).rounded())))
                    if v != dragged { dragged = v; set(v) }
                }
                .onEnded { _ in start = nil; dragged = nil })
            .accessibilityElement(children: .combine)
            .accessibilityLabel(name)
            .accessibilityValue(spoken(shown))
            .accessibilityIdentifier("drag.\(name)")
            .accessibilityAdjustableAction { d in set(min(range.upperBound, max(range.lowerBound, value + (d == .increment ? 1 : -1)))) }
            Button { set(min(range.upperBound, value + 1)) } label: { Image(systemName: "plus").font(.system(size: 14)).frame(width: 40, height: 44).contentShape(Rectangle()) }
                .accessibilityLabel(up)
        }
        .buttonStyle(.plain).foregroundStyle(c.quiet)
        .disabled(disabled)
    }
}

// MARK: Players

/// The piece's players as they play: each one's notes scrolling past, with solo and mute; under a player whose
/// technique is a process (phasing, growing cells or building up, an ostinato's development), the conductor's
/// controls (docs/DIRECTION.md §2.2.2): Back, Hold or Go, Ahead, Reverse, Return, landing as they do on Compose.
private struct PlayerRolls: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let conducted = compose.players.filter { Conduct.of($0, compose, seq) != nil }
        VStack(alignment: .leading, spacing: 0) {
            HStack(spacing: 22) {
                Text("Players").font(Typeface.text(17, .medium)).foregroundStyle(c.ink)
                Spacer()
                if !conducted.isEmpty {
                    Text("Every process").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    word("Hold all") { for p in conducted { Conduct.of(p, compose, seq)?.go(false) } }
                    word("Go all") { for p in conducted { Conduct.of(p, compose, seq)?.go(true) } }
                    word("Return all") { for p in conducted { Conduct.of(p, compose, seq)?.ret() } }
                }
            }
            .frame(minHeight: 44)
            ForEach(compose.players) { p in
                let vs = compose.voices(p, seq)
                let audible = compose.audible(p)
                let solo = compose.solo == p.id
                HStack(spacing: 16) {
                    VStack(alignment: .leading, spacing: 1) {
                        HStack(alignment: .firstTextBaseline, spacing: 8) {
                            Text(p.name).font(Typeface.text(16)).foregroundStyle(audible ? c.ink : c.quiet).lineLimit(1)
                            if let m = compose.motion(p, seq) { MotionMark(motion: m, size: 11) }
                        }
                        Text(p.technique.name.lowercased() + String(format: " · ch %02d", p.channel))
                            .font(Typeface.text(12)).foregroundStyle(c.quiet).lineLimit(1)
                    }
                    .frame(width: 200, height: 44, alignment: .leading)
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("stage.\(p.name)")
                    TimelineView(.animation(paused: !seq.state.playing)) { _ in
                        Roll(spans: vs.flatMap { $0 < seq.history.count ? seq.history[$0] : [] },
                             now: seq.state.position(at: ProcessInfo.processInfo.systemUptime),
                             beatsPerBar: seq.state.barQuarters, muted: !audible)
                    }
                    .frame(height: 44)
                    GateBar(value: p.gate, name: p.name, width: 120, reset: false) { g in compose.live(p.id, seq) { $0.gate = g } }
                    Button { compose.toggleSolo(p.id, seq) } label: {
                        Text("Solo").font(Typeface.text(15, solo ? .semibold : .regular))
                            .frame(width: 60, height: 44)
                            .modifier(InkChoice(on: solo))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(solo ? "End the solo" : "Solo \(p.name)")
                    Button { compose.live(p.id, seq) { $0.muted.toggle() } } label: {
                        Text(p.muted ? "Muted" : "Mute").font(Typeface.text(15, p.muted ? .semibold : .regular))
                            .frame(width: 72, height: 44)
                            .modifier(InkChoice(on: p.muted))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(p.muted ? "Unmute \(p.name)" : "Mute \(p.name)")
                }
                .padding(.vertical, 6)
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
                if let k = Conduct.of(p, compose, seq) {
                    HStack(spacing: 20) {
                        word("Back", "\(p.name): back") { k.step(-1) }
                        word(k.going ? "Hold" : "Go", "\(p.name): " + (k.going ? "hold" : "go")) { k.go(!k.going) }
                        word("Ahead", "\(p.name): ahead") { k.step(1) }
                        word("Reverse", "\(p.name): reverse") { k.reverse() }
                        word("Return", "\(p.name): return") { k.ret() }
                        Text(k.status).font(Typeface.text(13)).foregroundStyle(k.going ? c.ink : c.quiet).lineLimit(1)
                            .accessibilityIdentifier("conduct.\(p.name)")
                        Spacer()
                    }
                    .padding(.leading, 216)
                    .padding(.bottom, 6)
                }
            }
        }
    }

    private func word(_ s: String, _ label: String? = nil, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(s).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 40).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(label ?? s)
    }
}

/// One player's process, directed the same way whatever it is: a phasing copy, a phrase growing in cells or
/// building up, an ostinato developing. Nil for a player with no process running.
private struct Conduct {
    let going: Bool
    let status: String
    let go: (Bool) -> Void
    let step: (Int) -> Void
    let reverse: () -> Void
    let ret: () -> Void

    @MainActor static func of(_ p: Player, _ m: ComposeModel, _ seq: Sequencer) -> Conduct? {
        switch p.technique {
        case .phase:
            guard let v = m.voices(p, seq).first, seq.state.voices.indices.contains(v) else { return nil }
            let s = seq.state.voices[v]
            return Conduct(going: s.phaseState == 2, status: PhasePanel.offset(s.phaseOffset) + " · " + PhasePanel.state(s),
                           go: { seq.phase(v, $0 ? .go : .hold) },
                           step: { seq.phase(v, $0 > 0 ? .forward : .back) },
                           reverse: { seq.phase(v, .reverse) },
                           ret: { seq.phase(v, .returnToUnison) })
        case .ostinato:
            return Conduct(going: p.ostAuto, status: p.ostStatus.isEmpty ? "Stage \(p.ostStage)" : p.ostStatus,
                           go: { m.ostGo(p.id, $0) },
                           step: { m.ostStep(p.id, $0, seq) },
                           reverse: { m.ostReverse(p.id) },
                           ret: { m.ostReturn(p.id, seq) })
        default:
            guard let i = m.lanes.firstIndex(where: { $0.player == p.id }), m.lanes[i].process.kind != .none,
                  let phrase = m.lanes[i].phrase else { return nil }
            let pr = m.lanes[i].process
            return Conduct(going: pr.auto, status: pr.kind.name + " · " + pr.describe(phrase)
                                + (pr.auto ? (pr.direction > 0 ? " · growing" : " · shrinking") : " · staying"),
                           go: { m.processGo(i, $0) },
                           step: { m.processStep(i, $0, seq) },
                           reverse: { m.processReverse(i) },
                           ret: { m.processReturn(i, seq) })
        }
    }
}

/// A player's notes scrolling past the play position.
private struct Roll: View {
    @Environment(\.palette) private var c
    let spans: [NoteSpan]
    let now: Double
    let beatsPerBar: Double              // a bar in quarter notes
    let muted: Bool

    var body: some View {
        Canvas { ctx, size in
            let bpb = max(1, beatsPerBar)
            let window = 4 * bpb, lead = 0.7
            let start = now - window * lead
            let x = { (b: Double) in CGFloat((b - start) / window) * size.width }
            let px = x(now)
            ctx.fill(Path(CGRect(x: px, y: size.height - 1, width: size.width - px, height: 1)), with: .color(c.rule))   // what is to come: a rule, not a box
            var b = (start / bpb).rounded(.up) * bpb
            while b < start + window {
                ctx.fill(Path(CGRect(x: x(b), y: 0, width: 1, height: size.height)), with: .color(c.faint))
                b += bpb
            }
            let visible = spans.filter { ($0.end ?? now) >= start }
            if let lo = visible.map(\.note).min(), let hi = visible.map(\.note).max() {
                let low = Double(lo) - 1, range = max(10, Double(hi) - low + 1)
                let rowH = max(2, min(5, (size.height - 4) / CGFloat(range)))
                for sp in visible {
                    let y = size.height - 2 - CGFloat((Double(sp.note) - low) / range) * (size.height - 4) - rowH / 2
                    let x0 = max(0, x(sp.start)), x1 = min(px, x(sp.end ?? now))
                    let sounding = sp.end == nil
                    ctx.fill(Path(CGRect(x: x0, y: y, width: max(2, x1 - x0), height: rowH)),
                             with: .color(muted ? c.track : (sounding ? c.accent : c.cells)))
                }
            }
            ctx.fill(Path(CGRect(x: px - 0.75, y: 0, width: 1.5, height: size.height)), with: .color(c.accent))
        }
        .accessibilityHidden(true)
    }
}

extension View {
    /// Sheets and popovers are new presentations: they take the palette, objects and scheme again.
    func themed(_ c: Palette) -> some View {
        self.environment(\.palette, c).preferredColorScheme(c.scheme).tint(c.accent)
    }
}

/// Launch arguments for screenshots and layout checks: --show plugin, --width N.
enum Screenshot {
    /// `--width N`: the window drawn N points wide, as Split View or a resized window would make it.
    static var narrowWidth: CGFloat? {
        let a = ProcessInfo.processInfo.arguments
        guard let i = a.firstIndex(of: "--width"), i + 1 < a.count, let w = Double(a[i + 1]) else { return nil }
        return CGFloat(w)
    }
    static func wants(_ name: String) -> Bool {
        let a = ProcessInfo.processInfo.arguments
        guard let i = a.firstIndex(of: "--show"), i + 1 < a.count else { return false }
        return a[i + 1] == name
    }
}

// MARK: Direction

/// The conductor's axes (docs/UNIFIED.md, "Direction"): Activity, Independence, Stability and Pace, each a line to
/// drag along, its mark where the music now stands (a recorded movement moves it). Recall brings every player back
/// to its beginning. A movement can be recorded over some bars and loops from then on, kept with the piece.
private struct DirectionStrip: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c
    @State private var dragging: DirectionAxis?

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(spacing: 20) {
                Text("Direction").font(Typeface.text(17, .medium)).foregroundStyle(c.ink)
                Text("How the players' playing moves: drag along a line; double-tap it to go back.")
                    .font(Typeface.text(13)).foregroundStyle(c.quiet).lineLimit(1)
                Spacer()
                word("Recall", "direction.recall") { recall() }
                word("As written", "direction.reset") { compose.directionAsWritten(seq) }
            }
            .frame(minHeight: 44)
            ForEach(DirectionAxis.allCases, id: \.self) { a in row(a) }
            HStack(spacing: 16) {
                Text("Record a movement").font(Typeface.text(13)).foregroundStyle(c.quiet)
                ForEach([4, 8, 16], id: \.self) { n in
                    word("\(n) bars", "direction.record.\(n)") { compose.recordDirection(bars: n, seq) }
                        .disabled(!seq.state.playing || compose.directionRec != nil)
                        .opacity(seq.state.playing && compose.directionRec == nil ? 1 : 0.4)
                }
                if compose.directionRec != nil { word("Cancel", "direction.cancel") { compose.cancelDirectionRecording() } }
                if !compose.direction.lanes.isEmpty && compose.directionRec == nil {
                    word("Forget the movement", "direction.forget") { compose.forgetMovement(seq) }
                }
                Text(status).font(Typeface.text(13)).foregroundStyle(compose.directionRec?.start != nil ? c.accent : c.quiet)
                    .lineLimit(1)
                    .accessibilityIdentifier("direction.status")
                Spacer()
            }
            .frame(minHeight: 44)
        }
    }

    private var status: String {
        if let r = compose.directionRec {
            return r.start == nil ? "Recording from the next bar line" : "Recording: bar \(r.bar + 1) of \(r.bars)"
        }
        let moving = compose.direction.lanes.compactMap { l in DirectionAxis(rawValue: l.axis).map { "\($0.name) (\(l.bars) bars)" } }
        if !seq.state.playing && moving.isEmpty { return "Play to record a movement" }
        return moving.isEmpty ? "No movement recorded" : "Moving by itself: " + moving.joined(separator: ", ") + ". A hand on it holds it until its loop comes round."
    }

    private func row(_ a: DirectionAxis) -> some View {
        let heard = a.heard(seq.state.macrosLive)
        let hand = compose.direction.value(a)
        let shown = dragging == a ? hand : heard
        return HStack(spacing: 14) {
            Text(a.name).font(Typeface.text(16)).foregroundStyle(c.ink).frame(width: 130, alignment: .leading)
            Text(a.low).font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 82, alignment: .trailing)
            GeometryReader { g in
                ZStack(alignment: .leading) {
                    Rectangle().fill(c.rule).frame(height: 1).frame(maxHeight: .infinity)
                    Rectangle().fill(c.quiet).frame(width: 1, height: 12).offset(x: g.size.width / 2)
                    Circle().fill(dragging == a ? c.accent : c.ink).frame(width: 12, height: 12)
                        .offset(x: max(0, min(g.size.width, shown * g.size.width)) - 6)
                }
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0)
                    .onChanged { v in dragging = a; compose.setAxis(a, v.location.x / max(1, g.size.width), seq) }
                    .onEnded { _ in dragging = nil })
                .simultaneousGesture(TapGesture(count: 2).onEnded { compose.setAxis(a, 0.5, seq) })
            }
            .frame(height: 44)
            .accessibilityElement()
            .accessibilityLabel(a.name)
            .accessibilityValue(a.word(heard))
            .accessibilityHint(a.about)
            .accessibilityAdjustableAction { d in
                compose.setAxis(a, hand + (d == .increment ? 0.1 : -0.1), seq)
            }
            .accessibilityIdentifier("direction.\(a.name)")
            Text(a.high).font(Typeface.text(13)).foregroundStyle(c.quiet).frame(width: 82, alignment: .leading)
            Text(a.word(heard) + (compose.direction.lane(a) != nil ? " · moving" : ""))
                .font(Typeface.text(13)).foregroundStyle(abs(heard - 0.5) < 0.04 ? c.quiet : c.ink)
                .frame(width: 170, alignment: .leading).lineLimit(1)
                .accessibilityIdentifier("direction.\(a.name).word")
        }
    }

    /// Every player back to its beginning: each process returned, each Satie player's motif stated as first written.
    private func recall() {
        for p in compose.players {
            Conduct.of(p, compose, seq)?.ret()
            if p.technique == .satie, let v = compose.voices(p, seq).first { seq.pattern(v, .original) }
        }
    }

    private func word(_ s: String, _ id: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(s).font(Typeface.text(15, .medium)).foregroundStyle(c.ink).frame(minHeight: 40).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
    }
}
