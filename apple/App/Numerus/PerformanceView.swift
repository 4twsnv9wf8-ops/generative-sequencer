import SwiftUI
import GenSeqKit

/// Perform, the fourth stage: the piece made on Line and Arrange is played here, conducted and recorded, not
/// edited: tempo, meter, key, harmony, mute and solo, Record. A scene asked for at launch (`--scene`, for tests and
/// development) is still shown as before, with its voices and their sheets.
struct PerformanceView: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel

    static let launchedScene = ProcessInfo.processInfo.arguments.contains("--scene")
    /// The Compose piece is what plays (the usual case), rather than a scene asked for at launch.
    private var stage: Bool { app.current?.id.hasSuffix("compose.json") ?? true }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                if stage { StageHeading(page: .perform).padding(.bottom, 18) }
                Header(stage: stage)
                if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8) }
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 18)
                if stage && !compose.form.isEmpty {
                    SectionStrip().padding(.top, 14)
                    Rectangle().fill(c.rule).frame(height: 1).padding(.top, 14)
                }
                HarmonyStrip(showsKey: !stage).padding(.top, 18)
                Rectangle().fill(c.rule).frame(height: 1).padding(.top, 22)
                if stage {
                    DirectionStrip().padding(.top, 14)
                    Rectangle().fill(c.rule).frame(height: 1).padding(.top, 14)
                }
                if stage { PlayerRolls().padding(.top, 14) } else { VoiceRolls().padding(.top, 14) }
            }
            .padding(.horizontal, 48)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .onAppear { if !Self.launchedScene { compose.prepare(app) } }
    }
}

// MARK: Header

private struct Header: View {
    let stage: Bool
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var compose: ComposeModel
    @Environment(\.palette) private var c

    static let pcNames = ["C", "D♭", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]
    private static let numerals = ["I", "♭II", "II", "♭III", "III", "IV", "♯IV", "V", "♭VI", "VI", "♭VII", "VII"]

    @State private var saving = false
    @State private var saveName = ""
    @State private var recordedFile: RecordedFile?
    @State private var exported: [URL] = []

    var body: some View {
        if stage { stageHeader } else { sceneHeader }
    }

    /// The stage: the tempo and the meter (drag either up or down, or − and +), the key (chosen outright or
    /// directed), the chord. Then the piece's name, Record and Export. Play and where the music is are in the shell.
    private var stageHeader: some View {
        let s = seq.state
        let rec = s.recording
        return VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .center, spacing: 30) {
                DragNumber(value: Int(s.bpm.rounded()), range: 30...240, points: 4, unit: s.clockFollowing ? "bpm · clock in" : "bpm",
                           name: "Tempo", spoken: { "\($0) BPM" }, down: "Slower", up: "Faster", disabled: s.clockFollowing) { seq.setTempo(Double($0)) }
                DragNumber(value: compose.beatsPerBar, range: ComposeModel.meters, points: 28, unit: "/ 4",
                           name: "Meter", spoken: { "\($0) beats in a bar" }, down: "Fewer beats", up: "More beats") { compose.setMeter($0, seq) }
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
                Text(compose.passageStatus).font(Typeface.text(13)).foregroundStyle(c.quiet).accessibilityIdentifier("passage.status")
            }
        }
        .sheet(isPresented: Binding(get: { !exported.isEmpty }, set: { if !$0 { exported = [] } })) {
            ShareSheet(items: exported).ignoresSafeArea()
        }
    }

    private var sceneHeader: some View {
        let s = seq.state
        let preset = app.current
        let rec = s.recording
        return VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .center, spacing: 34) {
                Button { s.playing ? seq.stop() : seq.play() } label: {
                    ZStack {
                        Rectangle().fill(c.ink)
                        Image(systemName: s.playing ? "stop.fill" : "play.fill").font(.system(size: 19)).foregroundStyle(c.ground)
                    }
                    .frame(width: 56, height: 56)
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(s.playing ? "Stop" : "Play")
                HStack(alignment: .center, spacing: 2) {
                    Button { seq.setTempo(max(20, s.bpm - 4)) } label: { Image(systemName: "minus").font(.system(size: 14)).frame(width: 44, height: 44).contentShape(Rectangle()) }
                        .accessibilityLabel("Slower")
                    HStack(alignment: .firstTextBaseline, spacing: 5) {
                        Text("\(Int(s.bpm.rounded()))").font(Typeface.title(38)).monospacedDigit().foregroundStyle(c.ink).frame(minWidth: 62, alignment: .trailing)
                        Text(s.clockFollowing ? "bpm · clock in" : "bpm").font(Typeface.text(13)).foregroundStyle(c.quiet)
                    }
                    .accessibilityElement(children: .combine)
                    .accessibilityLabel("Tempo")
                    .accessibilityValue("\(Int(s.bpm.rounded())) BPM")
                    Button { seq.setTempo(min(300, s.bpm + 4)) } label: { Image(systemName: "plus").font(.system(size: 14)).frame(width: 44, height: 44).contentShape(Rectangle()) }
                        .accessibilityLabel("Faster")
                }
                .buttonStyle(.plain).foregroundStyle(c.quiet)
                .disabled(s.clockFollowing)
                Text(String(format: "%d : %d", s.bar + 1, Int(s.beat) + 1)).font(Typeface.title(38)).monospacedDigit().foregroundStyle(c.ink)
                    .frame(minWidth: 116, alignment: .leading)
                    .accessibilityLabel("Bar \(s.bar + 1), beat \(Int(s.beat) + 1)")
                VStack(alignment: .leading, spacing: 3) {
                    Text("CHORD").font(Typeface.text(11)).tracking(2.6).foregroundStyle(c.quiet)
                    HStack(alignment: .firstTextBaseline, spacing: 10) {
                        Text(chord(s)).font(Typeface.title(26)).foregroundStyle(c.ink)
                        Text(key(s)).font(Typeface.text(15)).foregroundStyle(c.quiet)
                    }
                }
                Spacer()
                if s.lateEvents > 0 { Text("\(s.lateEvents) late").font(Typeface.text(13)).foregroundStyle(c.accent) }
                Button {
                    if rec == .off { seq.record(true) }
                    else { seq.record(false); recordedFile = app.keepRecording() }
                } label: {
                    HStack(spacing: 8) {
                        Circle().fill(rec == .off ? Color.clear : c.accent).overlay(Circle().strokeBorder(rec == .off ? c.ink : c.accent, lineWidth: 1.4))
                            .frame(width: 11, height: 11)
                            .opacity(rec == .waiting ? 0.5 : 1)
                        Text(rec == .off ? "Record" : rec == .waiting ? "From the bar" : "Recording").font(Typeface.text(16, rec == .off ? .regular : .semibold))
                    }
                    .foregroundStyle(rec == .off ? c.ink : c.accent).frame(minWidth: 64, minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(rec == .off ? "Record" : "Stop recording")
                .accessibilityValue(rec == .waiting ? "from the next bar line" : rec == .off ? "" : "\(s.recorded) messages")
            }
            Rectangle().fill(c.rule).frame(height: 1)
            HStack(alignment: .firstTextBaseline, spacing: 22) {
                Text(preset?.title ?? seq.sceneName).font(Typeface.title(34)).foregroundStyle(c.ink).lineLimit(1).minimumScaleFactor(0.6)
                Button { saveName = preset.map { $0.mine ? $0.title : "\($0.title), mine" } ?? seq.sceneName; saving = true } label: {
                    Text(app.edited ? "Save… (changed)" : "Save…").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                if !app.undoStack.isEmpty {
                    Button { app.undoEdit() } label: {
                        Text(app.undoStack.count > 1 ? "Undo (\(app.undoStack.count))" : "Undo").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Undo the last change to the scene")
                }
                Spacer()
            }
        }
        .sheet(item: $recordedFile) { f in RecordingSheet(file: f).themed(c) }
        .ask($saving, palette: c) {
            Ask(title: "Save the scene",
                message: "With the key, tempo, the harmony and character controls, and each voice's settings as they are now.",
                field: $saveName,
                choices: preset?.mine == true
                    ? [.init(label: "Replace “\(preset!.title)”") { app.save(as: saveName, replace: true) },
                       .init(label: "Save as a new scene") { app.save(as: saveName, replace: false) }]
                    : [.init(label: "Save") { app.save(as: saveName, replace: false) }])
        }
    }

    private func readout<V: View>(_ label: String, @ViewBuilder _ v: () -> V) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            v()
            Text(label).font(Typeface.text(13)).foregroundStyle(c.quiet)
        }
    }

    private func key(_ s: EngineState) -> String {
        "\(Self.pcNames[s.tonic % 12]) \(Sequencer.scaleName(s.scale).lowercased())"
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
                Text("\(shown)").font(Typeface.title(38)).monospacedDigit().foregroundStyle(dragged == nil ? c.ink : c.accent)
                Text(unit).font(Typeface.text(13)).foregroundStyle(c.quiet)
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

/// The tempo: swipe up to raise it, down to lower it, one BPM for every 6 points of travel.
struct TempoReadout: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    let bpm: Double
    @State private var dragStart: Double?
    @State private var dragValue: Double?

    var body: some View {
        let shown = dragValue ?? bpm
        Text(String(format: "%.0f", shown))
            .font(Typeface.number(34))
            .foregroundStyle(dragValue == nil ? c.ink : c.accent)
            .frame(minWidth: 72, minHeight: 44, alignment: .leading)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 2)
                .onChanged { g in
                    let base = dragStart ?? bpm
                    if dragStart == nil { dragStart = base }
                    let v = min(300, max(20, (base - g.translation.height / 6).rounded()))
                    if v != dragValue { dragValue = v; seq.setTempo(v) }
                }
                .onEnded { _ in dragStart = nil; dragValue = nil })
            .accessibilityLabel("Tempo")
            .accessibilityValue("\(Int(shown)) BPM")
            .accessibilityAdjustableAction { d in seq.setTempo(min(300, max(20, bpm + (d == .increment ? 1 : -1)))) }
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
                             beatsPerBar: seq.state.beatsPerBar, muted: !audible)
                    }
                    .frame(height: 44)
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

// MARK: Form

/// The scene's sections in proportion, with where the music is. Tap a section to go to it.
private struct VoiceRolls: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var open: VoiceRef?

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("Voices").font(Typeface.text(17, .medium)).foregroundStyle(c.ink)
                Spacer()
            }
            .frame(minHeight: 44)
            ForEach(seq.voices) { v in
                let st = v.index < seq.state.voices.count ? seq.state.voices[v.index] : EngineState.VoiceState()
                HStack(spacing: 16) {
                    Button { open = VoiceRef(id: v.index) } label: {
                        VStack(alignment: .leading, spacing: 1) {
                            HStack(spacing: 6) {
                                Text(v.name).font(Typeface.text(16)).foregroundStyle(st.muted ? c.quiet : c.ink).lineLimit(1)
                                Image(systemName: "chevron.right").font(.system(size: 10, weight: .semibold)).foregroundStyle(c.quiet)
                            }
                            Text(st.take == 2 ? "take playing · ch \(st.channel)" : VoiceSheet.engineName(st.engine).lowercased() + " · ch \(st.channel)")
                                .font(Typeface.text(12)).foregroundStyle(st.take == 2 ? c.accent : c.quiet).lineLimit(1)
                        }
                        .frame(width: 150, height: 44, alignment: .leading)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("\(v.name): open the voice")
                    TimelineView(.animation(paused: !seq.state.playing)) { _ in            // scrolls every frame
                        Roll(spans: v.index < seq.history.count ? seq.history[v.index] : [],
                             now: seq.state.position(at: ProcessInfo.processInfo.systemUptime),
                             beatsPerBar: seq.state.beatsPerBar, muted: st.muted, mark: st.varAt.flatMap { $0 >= 0 ? $0 : nil })
                    }
                        .frame(height: 44)
                    if st.varies {
                        Button { seq.vary(v.index) } label: {
                            Text(st.varPending ? "Waiting" : "Vary").font(Typeface.text(15, .medium))
                                .foregroundStyle(st.varPending ? c.accent : c.ink)
                                .frame(width: 72, height: 44).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel("Vary \(v.name)")
                        .accessibilityValue(st.varPending ? "waiting to land" : "")
                        .contextMenu {
                            Button("Keep this as the reference") { seq.varyMemory(v.index, .promote) }.disabled(!st.varDiffers)
                            Button("Back to the reference") { seq.varyMemory(v.index, .reference) }.disabled(!st.varDiffers)
                            Button("Undo the last variation") { seq.varyMemory(v.index, .undo) }.disabled(st.varUndo == 0)
                            Button("Back to the original") { seq.varyMemory(v.index, .original) }
                            Button("Variation settings…") { open = VoiceRef(id: v.index) }
                        }
                        Button { seq.varyMemory(v.index, .promote) } label: {
                            Text("Keep").font(Typeface.text(15, .medium)).foregroundStyle(st.varDiffers ? c.ink : c.rule)
                                .frame(width: 60, height: 44)
                        }
                        .buttonStyle(.plain).disabled(!st.varDiffers)
                        .accessibilityLabel("Keep \(v.name)'s variation")
                    } else {
                        Color.clear.frame(width: 72 + 60 + 16, height: 44)
                    }
                    Button { seq.setMuted(voice: v.index, !st.muted) } label: {
                        Text(st.muted ? "Muted" : "Mute").font(Typeface.text(15, st.muted ? .semibold : .regular))
                            .frame(width: 72, height: 44)
                            .modifier(InkChoice(on: st.muted))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(st.muted ? "Unmute \(v.name)" : "Mute \(v.name)")
                }
                .padding(.vertical, 6)
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
            }
        }
        .sheet(item: $open) { r in VoiceSheet(index: r.id).themed(c) }
        .onAppear { if Screenshot.wants("voice") { open = VoiceRef(id: 0) } }
    }
}

private struct Roll: View {
    @Environment(\.palette) private var c
    let spans: [NoteSpan]
    let now: Double
    let beatsPerBar: Int
    let muted: Bool
    var mark: Double? = nil      // where a waiting variation lands, in beats

    var body: some View {
        Canvas { ctx, size in
            let bpb = Double(max(1, beatsPerBar))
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
            if let m = mark, m >= now, m < start + window {
                let mx = x(m)
                var tri = Path(); tri.move(to: CGPoint(x: mx - 5, y: 0)); tri.addLine(to: CGPoint(x: mx + 5, y: 0)); tri.addLine(to: CGPoint(x: mx, y: 7)); tri.closeSubpath()
                ctx.fill(tri, with: .color(c.accent))
                ctx.fill(Path(CGRect(x: mx - 0.5, y: 0, width: 1, height: size.height)), with: .color(c.accent.opacity(0.6)))
            }
        }
        .accessibilityHidden(true)
    }
}

extension View {
    /// Sheets and popovers are new presentations: they take the palette, objects and scheme again.
    /// A sheet as large as a page (the editors and catalogs need the width), where the system offers it.
    @ViewBuilder func pageSized() -> some View {
        if #available(iOS 18.0, *) { self.presentationSizing(.page) } else { self.presentationDetents([.large]) }
    }

    func themed(_ c: Palette) -> some View {
        self.environment(\.palette, c).preferredColorScheme(c.scheme).tint(c.accent)
    }
}

/// Launch arguments that open a sheet, for screenshots: --show voice.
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

struct RecordedFile: Identifiable { let url: URL; var id: URL { url } }

/// A recording just made: where it is, and sharing it (to a DAW, Files, AirDrop).
struct RecordingSheet: View {
    let file: RecordedFile
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(spacing: 0) {
            SheetBar(title: "", trailing: [SheetBar.Action(label: "Done", strong: true) { dismiss() }])
            VStack(alignment: .leading, spacing: 16) {
                Text(file.url.deletingPathExtension().lastPathComponent).font(Typeface.title(26)).foregroundStyle(c.ink)
                Text("A MIDI file: a track for each voice, with the tempo and the meter, from the bar line where recording began. It is kept in Files › On My iPad › Numerus › Recordings.")
                    .font(Typeface.text(15)).foregroundStyle(c.quiet)
                ShareLink(item: file.url) { Text("Share…").frame(maxWidth: .infinity) }
                    .buttonStyle(OutlineButtonStyle()).padding(.top, 8)
                Spacer()
            }
            .padding(28)
        }
        .background(c.ground)
        .tint(c.accent)
        .presentationDetents([.medium])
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
    @State private var dragging: Axis?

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
            ForEach(Axis.allCases, id: \.self) { a in row(a) }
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
        let moving = compose.direction.lanes.compactMap { l in Axis(rawValue: l.axis).map { "\($0.name) (\(l.bars) bars)" } }
        if !seq.state.playing && moving.isEmpty { return "Play to record a movement" }
        return moving.isEmpty ? "No movement recorded" : "Moving by itself: " + moving.joined(separator: ", ") + ". A hand on it holds it until its loop comes round."
    }

    private func row(_ a: Axis) -> some View {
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
