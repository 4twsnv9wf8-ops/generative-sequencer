import SwiftUI
import GenSeqKit

/// The performance page (docs/DESIGN.md): the composition, where the form is, what each voice is
/// playing, and the controls pinned for this scene.
struct PerformanceView: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var editForm = false
    @EnvironmentObject var app: AppModel

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                Header()
                if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8) }
                if !seq.sections.isEmpty { FormTimeline().padding(.top, 26) }
                else {
                    HStack {
                        Text("Form").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                        Text("none: the scene plays on as it is").font(Typeface.text(14)).foregroundStyle(c.quiet)
                        Spacer()
                        Button("Add a form") { editForm = true }.font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 44)
                    }
                    .padding(.top, 18)
                }
                HarmonyStrip().padding(.top, 22)
                VoiceRolls().padding(.top, 26)
                PerformancePanel().padding(.top, 30)
            }
            .padding(.horizontal, 36)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .sheet(isPresented: $editForm) { FormEditor(form: nil).themed(c).pageSized() }
        .sheet(item: $app.editVoice) { e in VoiceEditor(voiceID: e.id, definition: e.definition).themed(c).pageSized() }
        .task {
            guard Screenshot.wants("voice-editor") || Screenshot.wants("voice-pattern") else { return }
            try? await Task.sleep(for: .seconds(1))
            if let v = seq.voices.first, case .success(let s) = seq.sceneWithLive(name: seq.sceneName),
               let d = Sequencer.voiceDefinition(s, v.id) { app.editVoice = .init(id: v.id, definition: d) }
        }
    }
}

// MARK: Header

private struct Header: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var library: SceneLibrary
    @Environment(\.palette) private var c

    static let pcNames = ["C", "D♭", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]
    private static let numerals = ["I", "♭II", "II", "♭III", "III", "IV", "♯IV", "V", "♭VI", "VI", "♭VII", "VII"]

    @State private var saving = false
    @State private var saveName = ""
    @State private var recordedFile: RecordedFile?

    var body: some View {
        let s = seq.state
        let preset = app.current
        HStack(alignment: .bottom, spacing: 0) {
            VStack(alignment: .leading, spacing: 6) {
                HStack(alignment: .firstTextBaseline, spacing: 14) {
                    Text(preset?.title ?? seq.sceneName).font(Typeface.title(34)).foregroundStyle(c.ink).lineLimit(1).minimumScaleFactor(0.6)
                    if let p = preset {
                        Button { library.toggleFavourite(p.id) } label: {
                            Image(systemName: library.isFavourite(p.id) ? "star.fill" : "star")
                                .font(.system(size: 18)).foregroundStyle(library.isFavourite(p.id) ? c.accent : c.quiet)
                                .frame(width: 44, height: 44)
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel(library.isFavourite(p.id) ? "Remove from favourites" : "Add to favourites")
                    }
                    Button { saveName = preset.map { $0.mine ? $0.title : "\($0.title), mine" } ?? seq.sceneName; saving = true } label: {
                        Text(app.edited ? "Save… (changed)" : "Save…").font(Typeface.text(15)).foregroundStyle(c.accent).frame(minHeight: 44)
                    }
                    .buttonStyle(.plain)
                    if !app.undoStack.isEmpty {
                        Button { app.undoEdit() } label: {
                            Text(app.undoStack.count > 1 ? "Undo (\(app.undoStack.count))" : "Undo").font(Typeface.text(15)).foregroundStyle(c.accent).frame(minHeight: 44)
                        }
                        .buttonStyle(.plain).padding(.leading, 6)
                        .accessibilityLabel("Undo the last change to the scene")
                    }
                }
                if let p = preset {
                    Text((p.tags + library.tags(p.id)).joined(separator: " · ")).font(Typeface.text(14)).foregroundStyle(c.quiet).lineLimit(1)
                }
            }
            Spacer(minLength: 24)
            HStack(alignment: .bottom, spacing: 30) {
                Button {
                    if s.recording == .off { seq.record(true) }
                    else { seq.record(false); recordedFile = app.keepRecording() }
                } label: {
                    ZStack {
                        Rectangle().strokeBorder(s.recording == .off ? c.rule : c.accent, lineWidth: 1.5)
                        Circle().fill(s.recording == .on || s.recording == .full ? c.accent : Color.clear)
                            .overlay(Circle().strokeBorder(c.accent, lineWidth: 1.5)).frame(width: 18, height: 18)
                            .opacity(s.recording == .waiting ? 0.5 : 1)
                    }
                    .frame(width: 56, height: 56)
                    .contentShape(Rectangle())                   // the whole square, not only what is drawn
                }
                .buttonStyle(.plain)
                .accessibilityLabel(s.recording == .off ? "Record" : "Stop recording")
                .accessibilityValue(s.recording == .waiting ? "from the next bar line" : s.recording == .off ? "" : "\(s.recorded) messages")
                Button { s.playing ? seq.stop() : seq.play() } label: {
                    ZStack {
                        Rectangle().fill(s.playing ? c.ink : Color.clear)
                        Rectangle().strokeBorder(c.ink, lineWidth: 1.5)
                        Image(systemName: s.playing ? "stop.fill" : "play.fill").font(.system(size: 20))
                            .foregroundStyle(s.playing ? c.ground : c.ink)
                    }
                    .frame(width: 56, height: 56)
                }
                .buttonStyle(.plain)
                .accessibilityLabel(s.playing ? "Stop" : "Play")
                readout(s.clockFollowing ? "tempo · clock in" : "tempo") { TempoReadout(bpm: s.bpm).allowsHitTesting(!s.clockFollowing) }
                readout("bar · beat") {
                    Text(String(format: "%d·%d", s.bar + 1, Int(s.beat) + 1)).font(Typeface.number(34)).foregroundStyle(c.ink)
                        .frame(minWidth: 96, alignment: .leading)
                }
                readout(key(s)) {
                    Text(chord(s)).font(Typeface.number(34)).foregroundStyle(c.accent).frame(minWidth: 70, alignment: .leading)
                }
                if s.lateEvents > 0 {
                    Text("\(s.lateEvents) late").font(Typeface.text(13)).foregroundStyle(c.accent)
                }
            }
        }
        .sheet(item: $recordedFile) { f in RecordingSheet(file: f).themed(c) }
        .alert("Save the scene", isPresented: $saving) {
            TextField("Name", text: $saveName)
            if preset?.mine == true {
                Button("Replace “\(preset!.title)”") { app.save(as: saveName, replace: true) }
                Button("Save as a new scene") { app.save(as: saveName, replace: false) }
            } else {
                Button("Save") { app.save(as: saveName, replace: false) }
            }
            Button("Cancel", role: .cancel) {}
        } message: {
            Text("With the key, tempo, macros and their modulation, the harmony and character controls, and each voice's settings as they are now.")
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

// MARK: Form

/// The scene's sections in proportion, with where the music is. Tap a section to go to it.
private struct FormTimeline: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var editing = false

    var body: some View {
        let s = seq.state
        let total = max(1, seq.sections.map(\.bars).reduce(0, +))
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text("Form").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Text(status(s)).font(Typeface.text(14)).foregroundStyle(c.quiet).padding(.leading, 8)
                Spacer()
                Button("Edit") { editing = true }.font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 32)
            }
            GeometryReader { g in
                HStack(spacing: 0) {
                    ForEach(Array(seq.sections.enumerated()), id: \.offset) { i, sec in
                        let w = g.size.width * CGFloat(sec.bars) / CGFloat(total)
                        let current = i == s.formSection
                        ZStack(alignment: .topLeading) {
                            Rectangle().fill(current ? c.faint : Color.clear)
                            Rectangle().fill(c.rule).frame(width: 1)
                            Text(sec.name).font(Typeface.text(14, current ? .medium : .regular))
                                .foregroundStyle(current ? c.ink : c.quiet).lineLimit(1).padding(.leading, 8).padding(.top, 8)
                            if current {                         // below the name, so it never crosses it
                                Rectangle().fill(c.accent).frame(width: 2, height: 16)
                                    .offset(x: w * CGFloat(s.formBar) / CGFloat(max(1, sec.bars)), y: 28)
                            }
                        }
                        .frame(width: w)
                        .contentShape(Rectangle())
                        .onTapGesture { seq.goToSection(i) }
                        .accessibilityElement(children: .ignore)
                        .accessibilityLabel("\(sec.name), \(sec.bars) bars")
                        .accessibilityAddTraits(.isButton)
                    }
                }
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
                .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
                .overlay(alignment: .trailing) { Rectangle().fill(c.rule).frame(width: 1) }
            }
            .frame(height: 44)
        }
        .sheet(isPresented: $editing) { FormEditor(form: FormModel.of(seq.sceneJSON)).themed(c).pageSized() }
        .onAppear { if Screenshot.wants("form") { editing = true } }
    }

    private func status(_ s: EngineState) -> String {
        if s.formEnded { return "Ended" }
        guard s.formSection >= 0, s.formSection < seq.sections.count else { return "" }
        let sec = seq.sections[s.formSection]
        var t = "\(sec.name), bar \(s.formBar + 1) of \(sec.bars)"
        if s.formPasses > 0 { t += " · pass \(s.formPasses + 1)" }
        return t
    }
}

// MARK: Voices

/// Each voice as a roll of what it played over the last bars, the playhead two thirds across.
private struct VoiceRolls: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @State private var open: VoiceRef?
    @State private var adding = false

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("Voices").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Spacer()
                Button("Add a voice") { adding = true }.font(Typeface.text(14)).foregroundStyle(c.accent).frame(minHeight: 44)
            }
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
                            Text("Vary").font(Typeface.text(14))
                                .foregroundStyle(c.ink)
                                .frame(width: 72, height: 44)
                                .overlay(Rectangle().strokeBorder(st.varPending ? c.accent : c.rule, lineWidth: st.varPending ? 3 : 1))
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
                            Text("Keep").font(Typeface.text(14)).foregroundStyle(st.varDiffers ? c.accent : c.faint)
                                .frame(width: 60, height: 44)
                        }
                        .buttonStyle(.plain).disabled(!st.varDiffers)
                        .accessibilityLabel("Keep \(v.name)'s variation")
                    } else {
                        Color.clear.frame(width: 72 + 60 + 16, height: 44)
                    }
                    Button { seq.setMuted(voice: v.index, !st.muted) } label: {
                        Text(st.muted ? "Muted" : "Mute").font(Typeface.text(14))
                            .foregroundStyle(st.muted ? c.ground : c.quiet)
                            .frame(width: 72, height: 44)
                            .background(st.muted ? c.ink : Color.clear)
                            .overlay(Rectangle().strokeBorder(st.muted ? c.ink : c.rule, lineWidth: 1))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel(st.muted ? "Unmute \(v.name)" : "Mute \(v.name)")
                }
                .padding(.vertical, 6)
                .overlay(alignment: .top) { Rectangle().fill(c.rule).frame(height: 1) }
            }
        }
        .sheet(item: $open) { r in VoiceSheet(index: r.id).themed(c) }
        .sheet(isPresented: $adding) { AddVoiceSheet().themed(c).pageSized() }
        .onAppear {
            if Screenshot.wants("voice") { open = VoiceRef(id: 0) }
            if Screenshot.wants("add-voice") { adding = true }
        }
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
            ctx.fill(Path(CGRect(x: px, y: 0, width: size.width - px, height: size.height)), with: .color(c.after))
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

// MARK: Controls

/// The pinned faders, the controls that are moving but not pinned, and the ways in to the rest.
private struct PerformancePanel: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var layout: PerformanceLayout
    @Environment(\.palette) private var c
    @State private var customize = false
    @State private var all = false
    @State private var modulateAll = false

    var body: some View {
        let scene = seq.sceneName
        let pinned = layout.pinned(scene)
        let moving = layout.showMoving(scene) ? ControlID.allCases.filter { !pinned.contains($0) && $0.reading(seq.state).moving } : []
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("Performance").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Spacer()
            }
            .padding(.bottom, 14)
            HStack(alignment: .top, spacing: 30) {
                HStack(alignment: .top, spacing: 6) {
                    ForEach(pinned) { id in Fader(id: id).frame(width: 96) }
                }
                VStack(alignment: .leading, spacing: 0) {
                    if !moving.isEmpty {
                        Text("Also moving").font(Typeface.text(14, .medium)).foregroundStyle(c.accent).padding(.bottom, 6)
                        ForEach(moving) { id in MovingRow(id: id) }
                    }
                    Spacer(minLength: 16)
                    VStack(spacing: 8) {
                        StableMenu {
                            Section("Every macro, from the next bar") {
                                ForEach([1, 2, 4, 8, 16], id: \.self) { b in
                                    Button("\(b) bar\(b == 1 ? "" : "s")") { seq.recordAutomation(macro: nil, bars: b) }
                                }
                            }
                            Button { seq.automation(macro: nil, .play) } label: { Label("Play every loop", systemImage: "play") }
                            Button { seq.automation(macro: nil, .stop) } label: { Label("Stop every loop", systemImage: "pause") }
                            Button(role: .destructive) { seq.automation(macro: nil, .clear) } label: { Label("Clear every loop", systemImage: "trash") }
                        } label: { Text("Record moves").frame(maxWidth: .infinity) }
                        .equatable()
                        .buttonStyle(OutlineButtonStyle())
                        Button("Modulate…") { modulateAll = true }.buttonStyle(OutlineButtonStyle())
                            .popover(isPresented: $modulateAll) { LFOEditor(macro: nil).environmentObject(seq).environment(\.palette, c) }
                        HStack(spacing: 8) {
                            Button("Customize") { customize = true }.buttonStyle(OutlineButtonStyle())
                            Button("All controls") { all = true }.buttonStyle(OutlineButtonStyle())
                        }
                    }
                }
                .frame(minWidth: 300, maxWidth: 420, minHeight: 300, alignment: .topLeading)
            }
        }
        .sheet(isPresented: $customize) { CustomizeSheet().themed(c) }
        .sheet(isPresented: $all) { AllControlsSheet().themed(c) }
    }
}

private struct MovingRow: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var layout: PerformanceLayout
    @Environment(\.palette) private var c
    let id: ControlID

    var body: some View {
        let r = id.reading(seq.state)
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 1) {
                Text(id.name).font(Typeface.text(15)).foregroundStyle(c.ink).lineLimit(1)
                Text(r.caption).font(Typeface.text(12)).foregroundStyle(c.accent).lineLimit(1)
            }
            Spacer(minLength: 8)
            MiniMeter(r: r)
            Button("Pin") { layout.pin(id, seq.sceneName) }
                .font(Typeface.text(14)).foregroundStyle(c.accent).frame(width: 48, height: 44)
                .buttonStyle(.plain)
                .disabled(layout.pinned(seq.sceneName).count >= ControlID.maxPinned)
        }
        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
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

/// Launch arguments that open a sheet, for screenshots: --show form|voice|add-voice|new-scene.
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
        NavigationStack {
            VStack(alignment: .leading, spacing: 16) {
                Text(file.url.deletingPathExtension().lastPathComponent).font(Typeface.title(26)).foregroundStyle(c.ink)
                Text("A MIDI file: a track for each voice, with the tempo and the meter, from the bar line where recording began. It is kept in Files › On My iPad › Numerus › Recordings.")
                    .font(Typeface.text(15)).foregroundStyle(c.quiet)
                ShareLink(item: file.url) { Text("Share…").frame(maxWidth: .infinity) }
                    .buttonStyle(OutlineButtonStyle()).padding(.top, 8)
                Spacer()
            }
            .padding(28)
            .background(c.ground)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { dismiss() }.font(Typeface.text(16, .semibold)) } }
        }
        .tint(c.accent)
        .presentationDetents([.medium])
    }
}
