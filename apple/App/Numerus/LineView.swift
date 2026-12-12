import SwiftUI
import Combine
import GenSeqKit

/// One voice's material: what it is made of, the phrase as it plays, and what can be asked of it.
struct LaneView: View {
    let index: Int
    let title: String
    var copy = false
    var process = true
    @AppStorage("composeNotation") private var notation = "staff"
    @State private var cache = StaffCache()
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c

    var body: some View {
        let lane = model.lanes[index]
        let s = seq.state
        let pending = s.voices.indices.contains(lane.voice) && s.voices[lane.voice].varPending
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text(title).font(copy ? Typeface.text(14, .medium) : Typeface.title(index == 0 ? 26 : 20)).foregroundStyle(copy ? c.quiet : c.ink)
                if let p = lane.phrase {
                    Text("\(p.kind.name) · \(p.character.name.lowercased()) · \(p.bars) bar\(p.bars == 1 ? "" : "s") · \(p.notes.count) notes")
                        .font(Typeface.text(14)).foregroundStyle(c.quiet)
                }
                Spacer()
                Text(lane.status).font(Typeface.text(14)).foregroundStyle(pending ? c.accent : c.quiet)
                    .accessibilityIdentifier("lane\(index).status")
                HStack(spacing: 4) {
                    Chip(text: "Staff", on: notation != "roll") { notation = "staff" }
                    Chip(text: "Roll", on: notation == "roll") { notation = "roll" }
                }
                .fixedSize()
                .padding(.leading, 10)
            }
            if !copy { HStack(spacing: 18) {
                Labelled(fixed: false, "Material") {
                    ForEach(Phrase.Kind.allCases, id: \.self) { k in
                        Chip(text: k.name, on: lane.kind == k) { model.lanes[index].kind = k }
                    }
                }
                Labelled(fixed: false, "Character") {
                    ForEach(Phrase.Character.allCases, id: \.self) { ch in
                        Chip(text: ch.name, on: lane.character == ch) { model.lanes[index].character = ch }
                    }
                }
                Labelled(fixed: false, "Length") {
                    ForEach([1, 2, 4], id: \.self) { b in
                        Chip(text: "\(b) bar\(b == 1 ? "" : "s")", on: lane.bars == b) { model.lanes[index].bars = b }
                    }
                }

            } }
            TimelineView(.animation(paused: !seq.state.playing)) { _ in              // the playhead drawn every frame
                let ph = playhead(lane, at: ProcessInfo.processInfo.systemUptime)
                if notation == "roll" { PhraseRoll(phrase: lane.shown, playhead: ph, waiting: pending) }
                else { StaffView(staff: cache.staff(lane.shown, seq.state, lane.voice), playhead: ph, changed: lane.changed) }
            }
                .frame(height: 150)
                .overlay(alignment: .bottom) { Rectangle().fill(pending ? c.accent : c.rule).frame(height: 1) }   // a rule, vermilion while a change waits
            if !copy { HStack(spacing: 8) {
                act("Generate", "sparkles") { model.generate(index, seq) }
                act("More like this", "arrow.triangle.2.circlepath") { model.more(index, seq) }
                act("Take from keyboard", "pianokeys") { Task { await model.take(index, seq) } }
                Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                act("Develop", "arrow.up.right") { model.develop(index, seq) }
                act("Simplify", "minus") { model.simplify(index, seq) }
                act("Answer", "arrowshape.turn.up.left") { model.answer(index, seq) }
                act("Augment", "arrow.left.and.right") { model.augment(index, seq) }
                act("Diminish", "arrow.right.and.line.vertical.and.arrow.left") { model.diminish(index, seq) }
                act("Hold", "pause") { model.hold(index, seq) }
                act("Undo", "arrow.uturn.backward") { model.undo(index, seq) }
                act("Keep", "tray.and.arrow.down") { model.keep(index) }
            } }
            if process { ProcessRow(index: index) }
        }
    }

    /// Where the lane's voice is in its pattern (0 … 1), at a moment: from where the pattern last began in the
    /// room and the time since, so it glides between the engine's reads rather than stepping with them.
    private func playhead(_ lane: ComposeModel.Lane, at uptime: TimeInterval) -> Double? { lanePlayhead(seq, lane, at: uptime) }
}

/// Where a lane's voice is in its pattern (0 … 1).
@MainActor func lanePlayhead(_ seq: Sequencer, _ lane: ComposeModel.Lane, at uptime: TimeInterval) -> Double? {
    do {
        let s = seq.state
        guard s.playing, s.voices.indices.contains(lane.voice) else { return nil }
        let v = s.voices[lane.voice]
        guard v.cycleLen > 0, !v.varPending || lane.process.kind == .none else { return nil }
        if v.cycleStart >= 0, v.cycleBeats > 0 {
            let x = (s.position(at: uptime) - v.cycleStart).truncatingRemainder(dividingBy: v.cycleBeats)
            return (x < 0 ? x + v.cycleBeats : x) / v.cycleBeats
        }
        let frac = (seq.state.positionBeats * 4).truncatingRemainder(dividingBy: 1)   // through the sixteenth
        let at = (Double(v.cyclePos) - 1 + frac + Double(v.cycleLen)).truncatingRemainder(dividingBy: Double(v.cycleLen))
        return at / Double(v.cycleLen)
    }
}

extension LaneView {

    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        BoxedAction(name: name, icon: icon, id: "lane\(index).\(name)", tall: true, f: f)
    }
}

/// The phrase drawn as it plays: time across (bar lines and beats), scale degrees up.
struct PhraseRoll: View {
    let phrase: Phrase?
    let playhead: Double?
    var waiting = false
    var echoes: [Phrase.Note] = []                                       // drawn faintly, as outlines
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
            for n in echoes {
                let r = CGRect(x: CGFloat(n.at) * w + 1, y: size.height - CGFloat(n.degree - lo + 1) * h, width: max(2, CGFloat(n.len) * w - 2), height: max(3, h * 0.8))
                g.stroke(Path(r.insetBy(dx: 0.5, dy: 0.5)), with: .color(c.ink.opacity(0.12 + 0.4 * Double(n.vel) / 127)), lineWidth: 1)
            }
            for n in p.notes {
                let r = CGRect(x: CGFloat(n.at) * w + 1, y: size.height - CGFloat(n.degree - lo + 1) * h, width: max(2, CGFloat(n.len) * w - 2), height: max(3, h * 0.8))
                g.fill(Path(r), with: .color(c.ink.opacity(0.35 + 0.65 * Double(n.vel) / 127)))
            }
            if let ph = playhead {
                g.fill(Path(CGRect(x: CGFloat(ph) * size.width, y: 0, width: 2, height: size.height)), with: .color(c.accent))
            }
        }
        .background(waiting ? c.surface.opacity(0.6) : Color.clear)          // ground, not a box; tinted only while a change waits
        .accessibilityElement()
        .accessibilityLabel(phrase.map { "\($0.notes.count) notes" } ?? "empty")
    }
}

/// Phasing directed by hand: the copy drifts ahead or behind the phrase, by gliding (continuous, Reich’s
/// Piano Phase) or by whole steps (discrete), on its own or one step at a time, and returns to unison.
struct PhasePanel: View {
    let voice: Int
    var settingsOnly = false
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    // bars a step, from a beat (in 4/4) to 256 bars: at 80 bpm, ¾ s to over 12 minutes a step
    static let paces: [Double] = [0.25, 0.5, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256]
    static let rests: [Double] = [0, 0.5, 1, 2, 4, 8, 16, 32]         // bars

    private var player: Player? { model.players.first { $0.technique == .phase && model.voices($0, seq).first == voice } }

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let bpb = seq.state.barQuarters
        let p = player
        let discrete = p?.bySteps ?? (v.phaseMode == 2)
        let pace = p?.pace ?? (discrete ? v.phaseHold : v.phaseTransition) / bpb
        let rest = p?.rest ?? v.phaseHold / bpb
        VStack(alignment: .leading, spacing: 14) {
            if !settingsOnly {
            HStack(alignment: .firstTextBaseline, spacing: 16) {
                Text(Self.offset(v.phaseOffset)).font(ink ? Typeface.title(28) : Typeface.number(28)).foregroundStyle(c.ink)
                    .accessibilityIdentifier("phase.offset")
                Text(Self.state(v)).font(Typeface.text(14)).foregroundStyle(c.quiet)
                    .accessibilityIdentifier("phase.state")
            }
            }
            HStack(alignment: .top, spacing: 28) {
                Labelled(fixed: false, "Drift") {
                    Chip(text: "Gliding", on: !discrete) { set { $0.phSteps = false } }
                    Chip(text: "By steps", on: discrete) { set { $0.phSteps = true } }
                }
                Labelled(fixed: false, discrete ? "A step every" : "Each step drifts over") {
                    VStack(alignment: .leading, spacing: 0) {
                        stepper(pace, Self.paces, "drift") { b in set { $0.phPace = b } }
                        Text(Self.seconds(pace * bpb * 60 / max(1, seq.state.bpm)) + " a step")
                            .font(Typeface.text(13)).foregroundStyle(c.quiet).padding(.leading, 44)
                            .accessibilityIdentifier("phase.drift.time")
                    }
                }
                if !discrete {
                    Labelled(fixed: false, "Then stays in place for") {
                        stepper(rest, Self.rests, "hold") { b in set { $0.phRest = b } }
                    }
                }
            }
        }
    }

    static func offset(_ o: Double) -> String {
        if abs(o) < 0.02 { return "In unison" }
        let q = (abs(o) * 4).rounded() / 4
        let whole = Int(q), frac = q - Double(whole)
        let f = frac == 0.25 ? "¼" : frac == 0.5 ? "½" : frac == 0.75 ? "¾" : ""
        let n = whole == 0 ? f : "\(whole)\(f)"
        return "\(n) step\(q <= 1 ? "" : "s") \(o > 0 ? "ahead" : "behind")"
    }
    static func state(_ v: EngineState.VoiceState) -> String {
        switch v.phaseState {
        case 1: return "moving one step"
        case 2: return v.phaseDirection < 0 ? "drifting behind by itself" : "drifting ahead by itself"
        case 3: return abs(v.phaseGoal) > 0.01 ? "gliding to " + offset(v.phaseGoal).lowercased() : "returning to unison"
        default: return "still"
        }
    }
    static func bars(_ b: Double) -> String {
        b == 0 ? "no time" : b == 0.25 ? "¼ bar" : b == 0.5 ? "½ bar" : b == 1 ? "1 bar" : "\(Int(b)) bars"
    }
    /// A length as it is heard: "1.5 s", "40 s", "6 min 24 s".
    static func seconds(_ s: Double) -> String {
        if s < 10 { return String(format: "%.1f s", s) }
        let n = Int(s.rounded())
        return n < 60 ? "\(n) s" : n % 60 == 0 ? "\(n / 60) min" : "\(n / 60) min \(n % 60) s"
    }
    /// The pace, kept with the player and heard at once.
    private func set(_ change: @escaping (inout Player) -> Void) {
        if let p = player { model.setPhase(p.id, seq, change) }
    }

    private func stepper(_ now: Double, _ choices: [Double], _ id: String, _ set: @escaping (Double) -> Void) -> some View {
        let i = choices.indices.min { abs(choices[$0] - now) < abs(choices[$1] - now) } ?? 0
        return HStack(spacing: 4) {
            Button { if i > 0 { set(choices[i - 1]) } } label: { Image(systemName: "minus").frame(width: 40, height: 40) }
                .accessibilityLabel("Shorter \(id)").disabled(i == 0)
            Text(Self.bars(choices[i])).font(Typeface.text(16)).foregroundStyle(c.ink).frame(minWidth: 64)
                .accessibilityIdentifier("phase.\(id)")
            Button { if i < choices.count - 1 { set(choices[i + 1]) } } label: { Image(systemName: "plus").frame(width: 40, height: 40) }
                .accessibilityLabel("Longer \(id)").disabled(i == choices.count - 1)
        }
        .buttonStyle(.plain).foregroundStyle(c.quiet)
    }
}

/// Phase, as an interior space: an inverted field with the ring at full size, the offset and where it is going,
/// the essential directions, and the drift settings a tap away. Done returns to the page.
struct PhaseSpace: View {
    let voice: Int
    let phrase: Phrase?
    let source: String
    let close: () -> Void
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var settings = false

    var body: some View {
        let v = seq.state.voices.indices.contains(voice) ? seq.state.voices[voice] : EngineState.VoiceState()
        let moving = v.phaseState == 1 || v.phaseState == 3
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .firstTextBaseline) {
                VStack(alignment: .leading, spacing: 8) {
                    Text("Phase").font(Typeface.title(64)).tracking(Typeface.tight(64)).foregroundStyle(c.ink)
                    Text("SOURCE / \(source.uppercased())").font(Typeface.text(11)).tracking(2.6).foregroundStyle(c.quiet)
                }
                Spacer()
                Button(action: close) {
                    Text("Done").font(Typeface.text(18, .medium)).foregroundStyle(c.ink).frame(minWidth: 64, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("phase.done")
            }
            Spacer(minLength: 20)
            // one prominent value beside the ring, what it means beneath, the motion in vermilion only while it moves
            let (value, meaning) = Self.split(PhasePanel.offset(v.phaseOffset))
            HStack(alignment: .center, spacing: 56) {
                PhaseRing(voice: voice, phrase: phrase, size: 540, readout: false)
                VStack(alignment: .leading, spacing: 10) {
                    Text(value).font(Typeface.title(120)).tracking(Typeface.tight(120)).foregroundStyle(c.ink)
                    Text(meaning).font(Typeface.text(26)).foregroundStyle(c.ink)
                    Text(PhasePanel.state(v).prefix(1).uppercased() + PhasePanel.state(v).dropFirst()).font(Typeface.text(17))
                        .foregroundStyle(moving ? c.accent : c.quiet)
                        .accessibilityIdentifier("space.state")
                }
                .accessibilityElement(children: .combine)
                .accessibilityLabel(PhasePanel.offset(v.phaseOffset))
                .accessibilityIdentifier("space.offset")
                Spacer(minLength: 0)
            }
            Spacer(minLength: 20)
            Rectangle().fill(c.rule).frame(height: 1)
            HStack(spacing: 0) {
                if v.phaseState == 2 { act("Hold") { seq.phase(voice, .hold) } } else { act("Drift") { seq.phase(voice, .go) } }
                Spacer()
                act("Step behind") { seq.phase(voice, .back) }
                Spacer()
                act("Step ahead") { seq.phase(voice, .forward) }
                Spacer()
                act("Return") { seq.phase(voice, .returnToUnison) }
                Spacer()
                act("Reverse") { seq.phase(voice, .reverse) }
            }
            .padding(.top, 6)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 6)
            HStack {
                Spacer()
                Button { withAnimation(.easeOut(duration: 0.2)) { settings.toggle() } } label: {
                    Text(settings ? "Hide drift settings" : "Drift settings").font(Typeface.text(15)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("space.settings")
            }
            if settings { PhasePanel(voice: voice, settingsOnly: true).padding(.top, 6) }
        }
        .padding(.horizontal, 56).padding(.vertical, 44)
        .background(c.ground.ignoresSafeArea())
        .preferredColorScheme(.dark)
        .accessibilityAction(.escape, close)
    }

    /// "1¾ steps ahead" → ("1¾", "steps ahead"); "In unison" → ("0", "in unison").
    static func split(_ s: String) -> (String, String) {
        guard let f = s.first, f.isNumber || "¼½¾".contains(f), let sp = s.firstIndex(of: " ") else { return ("0", s.lowercased()) }
        return (String(s[..<sp]), String(s[s.index(after: sp)...]))
    }

    private func act(_ name: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(17, .medium)).foregroundStyle(c.ink).padding(.horizontal, 4).frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("space.\(name)")
    }
}

/// A process on the lane's phrase: which one, where it is, and how it is directed.
struct ProcessRow: View {
    let index: Int
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let repeats = [1, 2, 3, 4, 6, 8]

    var body: some View {
        let lane = model.lanes[index]
        let pr = lane.process
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline, spacing: 14) {
                Text("Process").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                ForEach(ComposeModel.ProcessKind.allCases, id: \.self) { k in
                    Chip(text: k.name, on: pr.kind == k) { model.setProcess(index, k, seq) }
                        .accessibilityIdentifier("lane\(index).process.\(k.name)")
                }
                Spacer()
                if pr.kind != .none, let p = lane.phrase {
                    Text(pr.describe(p) + (pr.auto ? (pr.direction > 0 ? " · growing" : " · shrinking") : " · staying"))
                        .font(Typeface.text(14)).foregroundStyle(c.ink)
                        .accessibilityIdentifier("lane\(index).process.state")
                }
            }
            if pr.kind == .none {
                Text(ComposeModel.ProcessKind.cells.about + " " + ComposeModel.ProcessKind.build.about)
                    .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            } else {
                HStack(spacing: 8) {
                    if pr.kind == .build {
                        act("Another order", "shuffle") { model.processOrder(index, seq) }
                        Rectangle().fill(c.rule).frame(width: 1, height: 36).padding(.horizontal, 6)
                    }
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Each stage plays").font(Typeface.text(12)).foregroundStyle(c.quiet)
                        HStack(spacing: 4) {
                            let i = Self.repeats.firstIndex(of: pr.repeats) ?? 1
                            Button { if i > 0 { model.lanes[index].process.repeats = Self.repeats[i - 1] } } label: { Image(systemName: "minus").frame(width: 36, height: 36) }
                                .accessibilityLabel("Fewer repeats").disabled(i == 0)
                            Text("\(pr.repeats)×").font(Typeface.number(20)).foregroundStyle(c.ink).frame(minWidth: 36)
                                .accessibilityIdentifier("lane\(index).process.repeats")
                            Button { if i < Self.repeats.count - 1 { model.lanes[index].process.repeats = Self.repeats[i + 1] } } label: { Image(systemName: "plus").frame(width: 36, height: 36) }
                                .accessibilityLabel("More repeats").disabled(i == Self.repeats.count - 1)
                        }
                        .buttonStyle(.plain).foregroundStyle(c.quiet)
                    }
                    VStack(alignment: .leading, spacing: 2) {
                        Text("At the end").font(Typeface.text(12)).foregroundStyle(c.quiet)
                        HStack(spacing: 4) {
                            Chip(text: "Turn back", on: pr.turnBack) { model.lanes[index].process.turnBack = true }
                            Chip(text: "Stop", on: !pr.turnBack) { model.lanes[index].process.turnBack = false }
                        }
                        .fixedSize()
                    }
                }
            }
        }
    }

    private func act(_ name: String, _ icon: String, _ f: @escaping () -> Void) -> some View {
        BoxedAction(name: name, icon: icon, id: "lane\(index).process.\(name)", f: f)
    }
}

/// The last staff written for a lane, kept while the phrase, key and register stay the same.
@MainActor
final class StaffCache {
    private var key: (Phrase, Int, Int, Int)?
    private var value: Staff?
    func staff(_ p: Phrase?, _ s: EngineState, _ v: Int) -> Staff? {
        guard let p else { return nil }
        let reg = s.voices.indices.contains(v) ? s.voices[v].registerBase : 60
        if let k = key, k.0 == p, k.1 == s.tonic, k.2 == s.scale, k.3 == reg { return value }
        key = (p, s.tonic, s.scale, reg)
        value = Staff(p, tonic: s.tonic, scale: s.scale, registerBase: reg)
        return value
    }
}

/// The system share sheet: save to Files, AirDrop, or open in a notation app.
struct ShareSheet: UIViewControllerRepresentable {
    let items: [URL]
    func makeUIViewController(context: Context) -> UIActivityViewController { UIActivityViewController(activityItems: items, applicationActivities: nil) }
    func updateUIViewController(_ vc: UIActivityViewController, context: Context) {}
}

/// The key, directed: brighter or darker, by fifths, to the relative, home; left to move by itself; or open.
struct KeyMenu: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    @State private var shown = false

    var body: some View {
        let s = seq.state
        Button { shown = true } label: {
            VStack(alignment: .leading, spacing: 2) {
                Text(ink ? "KEY" : "key").font(Typeface.text(ink ? 10 : 12)).tracking(ink ? 2.2 : 0).foregroundStyle(c.quiet)
                HStack(spacing: 6) {
                    let k = model.keyShown(s)
                    Text("\(ComposeModel.noteName(k.tonic)) \(Sequencer.scaleName(k.scale))").font(Typeface.text(20)).foregroundStyle(c.ink)
                    Image(systemName: "chevron.down").font(.system(size: 12)).foregroundStyle(c.quiet)
                }
                Text(model.keyNote).font(Typeface.text(12)).foregroundStyle(model.keyMoves ? c.accent : c.quiet).lineLimit(1)
                    .accessibilityIdentifier("key.note")
            }
            .frame(minWidth: 170, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("key")
        .popover(isPresented: $shown) { KeyPanel().environmentObject(seq).environmentObject(model).padding(20).frame(width: 560) }
    }
}

/// Every scale the engine knows, by family, each with its notes drawn on twelve places from the tonic (filled: in
/// the scale), so a collection is seen before it is heard: the Messiaen modes' repeating shapes, a pentatonic's gaps.
struct ScaleSheet: View {
    let chosen: Int
    let tonic: Int
    let choose: (String) -> Void
    let close: () -> Void
    @Environment(\.palette) private var c
    static let families = ["Traditional", "Modes", "Modes of melodic minor", "Modes of harmonic minor",
                           "Pentatonic and others", "Symmetric and synthetic", "Messiaen: modes of limited transposition", "Your own"]

    var body: some View {
        VStack(spacing: 0) {
            SheetBar(title: "Scales", trailing: [.init(label: "Done", strong: true, run: close)])
            ScrollView {
                VStack(alignment: .leading, spacing: 22) {
                    Text("From \(ComposeModel.noteName(tonic)). A filled place is a note of the scale; the first is the tonic. The phrases keep their degrees: in a scale of more or fewer than seven notes, each plays at the nearest note of it.")
                        .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                    ForEach(Array(Self.families.enumerated()), id: \.offset) { f, name in
                        let members = Sequencer.scales.filter { $0.family == f }
                        if !members.isEmpty {
                            VStack(alignment: .leading, spacing: 4) {
                                Text(name).font(Typeface.text(16, .semibold)).foregroundStyle(c.ink)
                                Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 2) {
                                    ForEach(Array(stride(from: 0, to: members.count, by: 2)), id: \.self) { k in
                                        GridRow {
                                            row(members[k].index, members[k].name)
                                            if k + 1 < members.count { row(members[k + 1].index, members[k + 1].name) } else { Color.clear.gridCellUnsizedAxes([.horizontal, .vertical]) }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                .padding(24)
            }
            .accessibilityIdentifier("scales")
        }
        .background(c.ground.ignoresSafeArea())
    }

    private func row(_ i: Int, _ name: String) -> some View {
        let on = Sequencer.canonicalScale(chosen) == Sequencer.canonicalScale(i)
        return Button { choose(Sequencer.scaleKey(i)) } label: {
            HStack(spacing: 12) {
                ScaleStrip(steps: Sequencer.scaleSteps(i)).frame(width: 132, height: 12)
                Text(name).font(Typeface.text(15, on ? .semibold : .regular)).foregroundStyle(c.ink).lineLimit(2).fixedSize(horizontal: false, vertical: true)
                Spacer(minLength: 0)
            }
            .frame(minHeight: 44)
            .overlay(alignment: .bottomLeading) { Rectangle().fill(on ? c.ink : .clear).frame(height: 1.5).padding(.leading, 144) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier("scale.\(Sequencer.scaleKey(i))")
        .accessibilityAddTraits(on ? .isSelected : [])
    }
}

/// The twelve keys round the circle of fifths: the piece's home ringed, the key now filled, and the way between
/// them along the circle, so a move to a near key reads as a short step and a far one as a long way round.
struct FifthsCircle: View {
    let home: Int
    let now: Int
    @Environment(\.palette) private var c

    var body: some View {
        Canvas { g, size in
            let r = min(size.width, size.height) / 2 - 12, o = CGPoint(x: size.width / 2, y: size.height / 2)
            func at(_ t: Int) -> CGPoint {
                let k = (t * 7) % 12, a = Double(k) / 12 * 2 * .pi - .pi / 2
                return CGPoint(x: o.x + r * cos(a), y: o.y + r * sin(a))
            }
            var ring = Path(); ring.addEllipse(in: CGRect(x: o.x - r, y: o.y - r, width: 2 * r, height: 2 * r))
            g.stroke(ring, with: .color(c.rule), lineWidth: 1)
            if home != now {
                let kh = (home * 7) % 12, kn = (now * 7) % 12
                var d = (kn - kh + 12) % 12; if d > 6 { d -= 12 }
                let a0 = Double(kh) / 12 * 2 * .pi - .pi / 2, a1 = a0 + Double(d) / 12 * 2 * .pi
                var arc = Path(); arc.addArc(center: o, radius: r, startAngle: .radians(a0), endAngle: .radians(a1), clockwise: d < 0)
                g.stroke(arc, with: .color(c.ink), lineWidth: 2)
            }
            for t in 0..<12 {
                let p = at(t), big = t == home || t == now, d: CGFloat = big ? 9 : 4
                let e = Path(ellipseIn: CGRect(x: p.x - d / 2, y: p.y - d / 2, width: d, height: d))
                if t == now { g.fill(e, with: .color(c.ink)) } else if t == home { g.fill(e, with: .color(c.ground)); g.stroke(e, with: .color(c.ink), lineWidth: 1.2) } else { g.fill(e, with: .color(c.rule)) }
                if big {
                    let out = CGPoint(x: o.x + (p.x - o.x) * (r + 10) / r, y: o.y + (p.y - o.y) * (r + 10) / r)
                    g.draw(Text(ComposeModel.noteName(t)).font(Typeface.text(10, t == now ? .semibold : .regular)).foregroundStyle(c.ink), at: out)
                }
            }
        }
        .accessibilityElement()
        .accessibilityLabel(home == now ? "Circle of fifths: at home, \(ComposeModel.noteName(now))" : "Circle of fifths: home \(ComposeModel.noteName(home)), now \(ComposeModel.noteName(now))")
        .accessibilityIdentifier("key.fifths")
    }
}

/// A scale as twelve places from its tonic: filled where it has a note. The tonic is a little larger.
struct ScaleStrip: View {
    let steps: [Int]
    @Environment(\.palette) private var c
    var body: some View {
        Canvas { g, size in
            let w = size.width / 12, r = min(w, size.height) * 0.32
            for k in 0..<12 {
                let p = CGPoint(x: w * (CGFloat(k) + 0.5), y: size.height / 2)
                let rr = k == 0 ? r * 1.25 : r
                let path = Path(ellipseIn: CGRect(x: p.x - rr, y: p.y - rr, width: 2 * rr, height: 2 * rr))
                if steps.contains(k) { g.fill(path, with: .color(c.ink)) }
                else { g.stroke(path, with: .color(c.rule), lineWidth: 1) }
            }
        }
        .accessibilityHidden(true)
    }
}

struct KeyPanel: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    private static let open = [("major-pentatonic", "Pentatonic"), ("whole-tone", "Whole tone"), ("half-whole-dim", "Octatonic")]
    private static let modes = [("ionian", "Major"), ("dorian", "Dorian"), ("phrygian", "Phrygian"), ("lydian", "Lydian"),
                                ("mixolydian", "Mixolydian"), ("aeolian", "Minor"), ("locrian", "Locrian")]
    private static let modes2 = [("harmonic-minor", "Harmonic minor"), ("melodic-minor", "Melodic minor"),
                                 ("major-pentatonic", "Major pentatonic"), ("minor-pentatonic", "Minor pentatonic")]
    @State private var more = false

    var body: some View {
        let s = seq.state
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .top, spacing: 16) {
                VStack(alignment: .leading, spacing: 14) {
                    Text("\(ComposeModel.noteName(model.keyShown(s).tonic)) \(Sequencer.scaleName(model.keyShown(s).scale))").font(Typeface.title(24)).foregroundStyle(c.ink)
                    Text("Changes land at the next bar line. The phrases keep their degrees, so they follow.")
                        .font(Typeface.text(13)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 0)
                FifthsCircle(home: model.home.tonic, now: model.keyShown(s).tonic).frame(width: 92, height: 92)
            }
            let shown = model.keyShown(s)
            section("Choose the key") {
                HStack(spacing: 4) {
                    ForEach(0..<12, id: \.self) { t in
                        chip(ComposeModel.noteName(t), shown.tonic == t, "key.tonic.\(t)") { model.keyChoose(seq, tonic: t, scale: nil) }
                    }
                }
                HStack(spacing: 4) {
                    ForEach(Self.modes, id: \.0) { k, n in
                        if let i = ComposeModel.scaleIndex(k) {
                            chip(n, shown.scale == i, "key.mode.\(k)") { model.keyChoose(seq, tonic: nil, scale: k) }
                        }
                    }
                }
                HStack(spacing: 4) {
                    ForEach(Self.modes2, id: \.0) { k, n in
                        if let i = ComposeModel.scaleIndex(k) {
                            chip(n, shown.scale == i, "key.mode.\(k)") { model.keyChoose(seq, tonic: nil, scale: k) }
                        }
                    }
                }
                HStack(spacing: 4) {
                    let common = Set((Self.modes + Self.modes2).compactMap { ComposeModel.scaleIndex($0.0) }.map(Sequencer.canonicalScale))
                    if !common.contains(Sequencer.canonicalScale(shown.scale)) {        // one chosen from the rest: shown as chosen
                        chip(Sequencer.scaleName(shown.scale), true, "key.mode.other") {}
                    }
                    Button { more = true } label: {
                        Text("More scales…").font(Typeface.text(14, .medium)).foregroundStyle(c.ink)
                            .padding(.horizontal, 10).frame(minHeight: 36).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("key.more")
                }
            }
            .sheet(isPresented: $more) {
                let sheet = ScaleSheet(chosen: shown.scale, tonic: shown.tonic) { k in model.keyChoose(seq, tonic: nil, scale: k); more = false } close: { more = false }
                    .environment(\.palette, c)
                if #available(iOS 18.0, *) { sheet.presentationSizing(.page) } else { sheet }
            }
            section("Direct it") {
                HStack(spacing: 6) {
                    button("Brighter") { model.keyBrighter(seq) }
                    button("Darker") { model.keyDarker(seq) }
                    button("Up a fifth") { model.keyFifth(seq, up: true) }
                    button("Down a fifth") { model.keyFifth(seq, up: false) }
                }
                HStack(spacing: 6) {
                    button("Relative") { model.keyRelative(seq) }
                    button("Home: \(ComposeModel.noteName(model.home.tonic)) \(Sequencer.scaleName(model.home.scale))") { model.keyHome(seq) }
                }
                HStack(spacing: 6) {
                    button("Move key") { model.keyMove(.transpose, seq) }
                    button("Rehear") { model.keyMove(.reinterpret, seq) }
                }
                Text("Move key carries the music into another key, as far as the distance below. Rehear keeps the melody's notes and finds another key that holds them; the harmony, bass, ostinato and T-voice change under it.")
                    .font(Typeface.text(12)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            }
            Toggle("Let it move by itself", isOn: Binding(get: { model.keyMoves }, set: {
                model.keyMoves = $0
                model.keyNote = $0 ? "Moving by itself" : ""
            }))
            .font(Typeface.text(15)).tint(c.accent)
            .accessibilityIdentifier("key.moves")
            section("Every") {
                HStack(spacing: 6) {
                    ForEach([2, 4, 8, 16, 32], id: \.self) { n in chip("\(n)", model.keyRate == n, "key.rate.\(n)") { model.keyRate = n } }
                    chip("Melody", model.keyRate == 0, "key.rate.melody") { model.keyRate = 0 }
                    chip("Irregular", model.keyRate < 0, "key.rate.irregular") { model.keyRate = -1 }
                }
            }
            HStack(alignment: .top, spacing: 18) {
                section("How far") {
                    HStack(spacing: 6) {
                        ForEach(Array(["Near", "Middle", "Far"].enumerated()), id: \.offset) { k, n in
                            chip(n, model.keyMotion.distance == k, "key.distance.\(n)") { model.keyMotion.distance = k }
                        }
                    }
                }
                section("Drawn home") {
                    HStack(spacing: 6) {
                        ForEach([("Free", 0), ("Some", 40), ("Strongly", 75), ("Always", 100)], id: \.1) { n, v in
                            chip(n, model.keyMotion.pull == v, "key.pull.\(n)") { model.keyMotion.pull = v }
                        }
                    }
                }
            }
            HStack(alignment: .top, spacing: 18) {
                section("Arrivals") {
                    HStack(spacing: 6) {
                        ForEach([("Clear", 0), ("Veiled", 100)], id: \.1) { n, v in
                            chip(n, model.keyMotion.ambiguity == v, "key.ambiguity.\(n)") { model.setAmbiguity(v, seq) }
                        }
                    }
                }
                section("Moves") {
                    HStack(spacing: 6) {
                        ForEach([("Carried", 0), ("Either", 50), ("Reheard", 100)], id: \.1) { n, v in
                            chip(n, model.keyMotion.rehear == v, "key.rehear.\(n)") { model.keyMotion.rehear = v }
                        }
                    }
                }
            }
            section("Through an arrival, the Harmonize bass holds") {
                HStack(spacing: 6) {
                    ForEach(Array(["Nothing", "A shared note", "The new fifth"].enumerated()), id: \.offset) { k, n in
                        chip(n, model.keyPedal == k, "key.pedal.\(k)") { model.keyPedal = k }
                    }
                }
            }
            section("Open: no home note") {
                HStack(spacing: 6) { ForEach(Self.open, id: \.0) { k in button(k.1) { model.openCollection(seq, k.0, k.1) } } }
            }
        }
    }

    private func section<Content: View>(_ name: String, @ViewBuilder _ content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
            content()
        }
    }
    private func button(_ name: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(14)).foregroundStyle(c.ink).lineLimit(1)
                .padding(.horizontal, 10).frame(minHeight: 40)
                .modifier(Boxed())
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
    }
    private func chip(_ name: String, _ on: Bool, _ id: String, _ f: @escaping () -> Void) -> some View {
        Button(action: f) {
            Text(name).font(Typeface.text(14)).foregroundStyle(on ? c.ground : c.ink).lineLimit(1)
                .padding(.horizontal, 10).frame(minHeight: 36)
                .background(on ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
        .accessibilityAddTraits(on ? .isSelected : [])
    }
}
