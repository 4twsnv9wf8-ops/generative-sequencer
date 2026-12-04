import SwiftUI
import GenSeqKit

struct ContentView: View {
    @EnvironmentObject var seq: Sequencer
    let presets: [Preset]
    @State private var selected: Preset.ID?

    var body: some View {
        NavigationSplitView {
            List(selection: $selected) {
                ForEach(Dictionary(grouping: presets, by: \.group).sorted { $0.key < $1.key }, id: \.key) { group, items in
                    Section(group) {
                        ForEach(items) { p in Text(p.name).foregroundStyle(Theme.ink).tag(p.id) }
                    }
                }
            }
            .scrollContentBackground(.hidden)
            .background(Theme.panel)
            .navigationTitle("Scenes")
        } detail: {
            PlayerView()
        }
        .onChange(of: selected) { _, id in
            if let p = presets.first(where: { $0.id == id }) {
                seq.load(url: p.url)
                if ProcessInfo.processInfo.arguments.contains("--autoplay") { seq.play() }   // for screenshots and tests
            }
        }
        .onAppear {
            if selected == nil { selected = presets.first(where: { $0.id.hasSuffix("form_arc.json") })?.id ?? presets.first?.id }
        }
    }
}

struct PlayerView: View {
    @EnvironmentObject var seq: Sequencer

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 18) {
                TransportBar()
                if let e = seq.lastError { Text(e).font(Theme.mono).foregroundStyle(Theme.record) }
                if !seq.sections.isEmpty { FormStrip() }
                MacroGrid()
                VoiceLanes()
            }
            .padding(20)
        }
        .background(Theme.ground)
        .navigationTitle(seq.sceneName)
        .navigationBarTitleDisplayMode(.inline)
        .toolbar { ToolbarItem(placement: .topBarTrailing) { MidiMenu() } }
    }
}

// MARK: Transport

struct TransportBar: View {
    @EnvironmentObject var seq: Sequencer
    private static let pcNames = ["C", "D♭", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]

    var body: some View {
        let s = seq.state
        HStack(spacing: 20) {
            Button { s.playing ? seq.stop() : seq.play() } label: {
                Image(systemName: s.playing ? "stop.fill" : "play.fill")
                    .font(.title2).frame(width: 56, height: 44)
                    .background(s.playing ? Theme.accent : Theme.panel, in: RoundedRectangle(cornerRadius: 10))
                    .foregroundStyle(s.playing ? Theme.ground : Theme.ink)
            }
            VStack(alignment: .leading, spacing: 2) {
                Text(String(format: "%d . %d", s.bar + 1, Int(s.beat) + 1)).font(.system(.title2, design: .monospaced)).foregroundStyle(Theme.ink)
                Text("bar . beat").font(.caption2).foregroundStyle(Theme.quiet)
            }
            .frame(width: 96, alignment: .leading)
            HStack(spacing: 6) {
                Button { seq.setTempo(max(20, s.bpm - 1)) } label: { Image(systemName: "minus") }
                TempoReadout(bpm: s.bpm)
                Button { seq.setTempo(min(300, s.bpm + 1)) } label: { Image(systemName: "plus") }
                Text("BPM").font(.caption2).foregroundStyle(Theme.quiet)
            }
            .foregroundStyle(Theme.ink)
            Spacer()
            VStack(alignment: .trailing, spacing: 2) {
                Text(s.chordRoot >= 0 ? Self.pcNames[s.chordRoot % 12] : "–").font(.title3).foregroundStyle(Theme.accent)
                Text("chord · key \(Self.pcNames[s.tonic % 12])").font(.caption2).foregroundStyle(Theme.quiet)
            }
            if s.lateEvents > 0 {
                Label("\(s.lateEvents) late", systemImage: "exclamationmark.triangle").font(.caption).foregroundStyle(Theme.record)
            }
        }
        .padding(14)
        .background(Theme.panel, in: RoundedRectangle(cornerRadius: 14))
    }
}

/// The tempo: swipe up to raise it, down to lower it, one BPM for every 6 points of travel.
struct TempoReadout: View {
    @EnvironmentObject var seq: Sequencer
    let bpm: Double
    @State private var dragStart: Double?
    @State private var dragValue: Double?

    var body: some View {
        let shown = dragValue ?? bpm
        Text(String(format: "%.0f", shown))
            .font(.system(.title3, design: .monospaced))
            .foregroundStyle(dragValue == nil ? Theme.ink : Theme.accent)
            .frame(width: 56, height: 44)
            .background(dragValue == nil ? Color.clear : Theme.line, in: RoundedRectangle(cornerRadius: 8))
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
            .accessibilityAdjustableAction { d in
                seq.setTempo(min(300, max(20, bpm + (d == .increment ? 1 : -1))))
            }
    }
}

// MARK: Long form

struct FormStrip: View {
    @EnvironmentObject var seq: Sequencer

    var body: some View {
        let s = seq.state
        let total = max(1, seq.sections.map(\.bars).reduce(0, +))
        VStack(alignment: .leading, spacing: 6) {
            Text("FORM" + (s.formPasses > 0 ? "  · pass \(s.formPasses + 1)" : "")).font(.caption2.weight(.semibold)).foregroundStyle(Theme.quiet)
            GeometryReader { g in
                HStack(spacing: 3) {
                    ForEach(Array(seq.sections.enumerated()), id: \.offset) { i, sec in
                        let w = (g.size.width - CGFloat(seq.sections.count - 1) * 3) * CGFloat(sec.bars) / CGFloat(total)
                        let current = i == s.formSection
                        ZStack(alignment: .leading) {
                            RoundedRectangle(cornerRadius: 6).fill(current ? Theme.accent.opacity(0.28) : Theme.panel)
                            if current {
                                Rectangle().fill(Theme.accent).frame(width: 2)
                                    .offset(x: w * CGFloat(s.formBar) / CGFloat(max(1, sec.bars)))
                            }
                            Text(sec.name).font(.caption).foregroundStyle(current ? Theme.ink : Theme.quiet).padding(.leading, 8).lineLimit(1)
                        }
                        .frame(width: max(8, w))
                        .onTapGesture { seq.goToSection(i) }
                    }
                }
            }
            .frame(height: 36)
        }
    }
}

// MARK: Macros

struct MacroGrid: View {
    @EnvironmentObject var seq: Sequencer
    @State private var recordBars = 4
    @State private var editAll = false

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("MACROS").font(.caption2.weight(.semibold)).foregroundStyle(Theme.quiet)
                Spacer()
                Button { editAll = true } label: { Label("Modulate all", systemImage: "waveform.path") }
                    .foregroundStyle(Theme.accent)
                    .popover(isPresented: $editAll) { LFOEditor(macro: nil).environmentObject(seq) }
                Picker("Bars", selection: $recordBars) { ForEach([1, 2, 4, 8, 16], id: \.self) { Text("\($0) bars").tag($0) } }
                    .pickerStyle(.menu)
                Button { seq.recordAutomation(macro: nil, bars: recordBars) } label: { Label("Rec moves", systemImage: "record.circle") }
                    .foregroundStyle(Theme.record)
                Button("Clear all") { seq.automation(macro: nil, .clear) }.foregroundStyle(Theme.quiet)
            }
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 14), count: 5), spacing: 16) {
                ForEach(0..<Sequencer.macroNames.count, id: \.self) { k in
                    MacroKnob(index: k, recordBars: recordBars)
                }
            }
        }
        .padding(14)
        .background(Theme.panel, in: RoundedRectangle(cornerRadius: 14))
    }
}

/// A macro: drag up or down to turn it. The outer ring shows its automation lane: red while recording,
/// the accent with a running dot while playing, a hand while the hand holds it. With a modulator, a band
/// shows the range it swings over and a dot where it is now; the wave button below opens its modulator.
struct MacroKnob: View {
    @EnvironmentObject var seq: Sequencer
    let index: Int
    let recordBars: Int
    @State private var dragStart: Double?
    @State private var dragValue: Double?
    @State private var editLFO = false

    var body: some View {
        let s = seq.state
        let lane = s.automation[index]
        let value = dragValue ?? s.macros[index]
        VStack(spacing: 6) {
            ZStack {
                Circle().trim(from: 0, to: 0.75).rotation(.degrees(135))
                    .stroke(Theme.line, style: StrokeStyle(lineWidth: 6, lineCap: .round))
                Circle().trim(from: 0, to: value * 0.75).rotation(.degrees(135))
                    .stroke(Theme.ink, style: StrokeStyle(lineWidth: 6, lineCap: .round))
                let lfo = s.lfos[index]
                if lfo.active {
                    let lo = max(0, value - abs(lfo.depth) / 2), hi = min(1, value + abs(lfo.depth) / 2)
                    Circle().trim(from: lo * 0.75, to: hi * 0.75).rotation(.degrees(135))
                        .stroke(Theme.accent.opacity(0.35), style: StrokeStyle(lineWidth: 6, lineCap: .round))
                    Circle().fill(Theme.accent).frame(width: 9, height: 9)
                        .offset(x: 37).rotationEffect(.degrees(135 + 270 * s.macrosLive[index]))
                }
                laneRing(lane)
                if lane.held { Image(systemName: "hand.raised.fill").font(.caption2).foregroundStyle(Theme.accent).offset(y: 22) }
                Text(String(format: "%.2f", value)).font(Theme.mono).foregroundStyle(Theme.ink)
            }
            .frame(width: 74, height: 74)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 1)
                .onChanged { g in
                    let base = dragStart ?? s.macros[index]
                    if dragStart == nil { dragStart = base }
                    let v = min(1, max(0, base - g.translation.height / 220))
                    dragValue = v
                    seq.setMacro(index, v)
                }
                .onEnded { _ in dragStart = nil; dragValue = nil })
            .contextMenu {
                Button { seq.recordAutomation(macro: index, bars: recordBars) } label: { Label("Record \(recordBars) bars", systemImage: "record.circle") }
                Button { seq.automation(macro: index, .play) } label: { Label("Play lane", systemImage: "play") }
                Button { seq.automation(macro: index, .stop) } label: { Label("Stop lane", systemImage: "pause") }
                Button(role: .destructive) { seq.automation(macro: index, .clear) } label: { Label("Clear lane", systemImage: "trash") }
            }
            Button { editLFO = true } label: {
                HStack(spacing: 4) {
                    Text(Sequencer.macroNames[index]).lineLimit(1)
                    Image(systemName: "waveform.path").font(.caption2)
                        .foregroundStyle(s.lfos[index].active ? Theme.accent : Theme.quiet.opacity(0.6))
                }
                .font(.caption).foregroundStyle(Theme.quiet)
            }
            .buttonStyle(.plain)
            .popover(isPresented: $editLFO) { LFOEditor(macro: index).environmentObject(seq) }
        }
    }

    @ViewBuilder private func laneRing(_ lane: EngineState.AutomationLane) -> some View {
        switch lane.state {
        case .recording:
            Circle().trim(from: 0, to: lane.position).rotation(.degrees(-90)).stroke(Theme.record, lineWidth: 2).padding(-7)
        case .armed:
            Circle().stroke(Theme.record.opacity(0.5), style: StrokeStyle(lineWidth: 2, dash: [3, 4])).padding(-7)
        case .playing, .stopped:
            Circle().stroke(Theme.accent.opacity(lane.state == .playing ? 0.45 : 0.2), lineWidth: 2).padding(-7)
            if lane.state == .playing {
                Circle().fill(Theme.accent).frame(width: 6, height: 6)
                    .offset(y: -44).rotationEffect(.degrees(360 * lane.position))
            }
        case .empty:
            EmptyView()
        }
    }
}

// MARK: Macro modulation

/// A macro's modulator (or every macro's): on or off, shape, rate and depth. Each change is heard at once.
struct LFOEditor: View {
    @EnvironmentObject var seq: Sequencer
    let macro: Int?
    @State private var on = true
    @State private var shape = EngineState.MacroLFO.Shape.sine
    @State private var beats = 16.0
    @State private var depth = 0.5

    /// A binding that sends the modulator when the hand changes it (not when the editor opens).
    private func sending<T>(_ v: Binding<T>) -> Binding<T> {
        Binding(get: { v.wrappedValue }, set: { v.wrappedValue = $0; send() })
    }

    private static let shapeNames: [(EngineState.MacroLFO.Shape, String)] = [
        (.sine, "Sine"), (.triangle, "Tri"), (.rampUp, "Ramp ↑"), (.rampDown, "Ramp ↓"), (.square, "Square"), (.random, "Random"), (.smooth, "Smooth")]

    private var rates: [(String, Double)] {
        let bpb = Double(max(1, seq.state.beatsPerBar))
        var r: [(String, Double)] = [("1/16", 0.25), ("1/8", 0.5), ("1/4", 1), ("1/2", 2)]
        for b in [1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 32, 64] { r.append(("\(b) bar" + (b == 1 ? "" : "s"), Double(b) * bpb)) }
        if !r.contains(where: { abs($0.1 - beats) < 1e-6 }) {
            r.append((beats.truncatingRemainder(dividingBy: bpb) == 0 ? "\(Int(beats / bpb)) bars" : String(format: "%g beats", beats), beats))
            r.sort { $0.1 < $1.1 }
        }
        return r
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                Text(macro.map { Sequencer.macroNames[$0].uppercased() } ?? "EVERY MACRO").font(.caption.weight(.semibold)).foregroundStyle(Theme.quiet)
                Spacer()
                Toggle("Modulate", isOn: Binding(get: { on }, set: { on = $0; send(force: true) })).labelsHidden().tint(Theme.accent)
            }
            Picker("Shape", selection: sending($shape)) {
                ForEach(Self.shapeNames, id: \.0) { Text($0.1).tag($0.0) }
            }
            .pickerStyle(.segmented)
            HStack {
                Text("Rate").foregroundStyle(Theme.quiet)
                Spacer()
                Picker("Rate", selection: sending($beats)) {
                    ForEach(rates, id: \.1) { Text($0.0).tag($0.1) }
                }
                .pickerStyle(.menu)
            }
            VStack(alignment: .leading, spacing: 4) {
                HStack {
                    Text("Depth").foregroundStyle(Theme.quiet)
                    Spacer()
                    Text(String(format: "%+.2f", depth)).font(Theme.mono).foregroundStyle(Theme.ink)
                }
                Slider(value: sending($depth), in: -1...1).tint(Theme.accent)
                HStack {
                    Text("inverted").font(.caption2)
                    Spacer()
                    Button("0") { depth = 0; send() }.font(.caption2)
                    Spacer()
                    Text("full").font(.caption2)
                }
                .foregroundStyle(Theme.quiet)
            }
            .opacity(on ? 1 : 0.4)
            if macro == nil {
                Button(role: .destructive) { on = false; send(force: true) } label: { Label("Turn every modulator off", systemImage: "xmark.circle") }
                    .font(.callout)
            }
        }
        .padding(20)
        .frame(width: 440)
        .background(Theme.panel)
        .preferredColorScheme(.dark)
        .onAppear(perform: load)
    }

    private func load() {
        let all = seq.state.lfos
        let current = macro.map { all[$0] } ?? all.first(where: \.active) ?? EngineState.MacroLFO()
        if current.active {
            shape = current.shape; beats = current.beats; depth = current.depth; on = true
        } else {
            beats = 4 * Double(max(1, seq.state.beatsPerBar)); depth = 0.5; on = false
        }
    }

    /// For every macro, a change sends the whole setting to all nine.
    /// While the switch is off, changing the shape, rate or depth sends nothing: for every macro that would
    /// otherwise wipe their own modulators. The switch itself, and "turn off", always send.
    private func send(force: Bool = false) {
        guard on || force else { return }
        seq.setLFO(macro: macro, EngineState.MacroLFO(shape: shape, beats: beats, depth: on ? depth : 0))
    }
}

// MARK: Voices

struct VoiceLanes: View {
    @EnvironmentObject var seq: Sequencer

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("VOICES").font(.caption2.weight(.semibold)).foregroundStyle(Theme.quiet)
            ForEach(seq.voices) { v in
                let st = v.index < seq.state.voices.count ? seq.state.voices[v.index] : EngineState.VoiceState()
                HStack(spacing: 12) {
                    Button { seq.setMuted(voice: v.index, !st.muted) } label: {
                        Image(systemName: st.muted ? "speaker.slash" : "speaker.wave.2").frame(width: 28)
                    }
                    .foregroundStyle(st.muted ? Theme.quiet : Theme.ink)
                    VStack(alignment: .leading, spacing: 1) {
                        Text(v.name).foregroundStyle(st.muted ? Theme.quiet : Theme.ink)
                        Text("ch \(st.channel) · step \(st.step)").font(Theme.mono).foregroundStyle(Theme.quiet)
                    }
                    .frame(width: 150, alignment: .leading)
                    KeyStrip(notes: st.notes, dim: st.muted)
                }
                .padding(.vertical, 6).padding(.horizontal, 10)
                .background(Theme.panel, in: RoundedRectangle(cornerRadius: 10))
            }
        }
    }
}

/// The notes a voice is sounding, on a keyboard from C1 to C8.
struct KeyStrip: View {
    let notes: [UInt8]
    let dim: Bool

    var body: some View {
        Canvas { ctx, size in
            let lo = 24, hi = 108
            let w = size.width / CGFloat(hi - lo + 1)
            for n in lo...hi {
                let black = [1, 3, 6, 8, 10].contains(n % 12)
                let r = CGRect(x: CGFloat(n - lo) * w, y: 0, width: w - 0.5, height: size.height)
                ctx.fill(Path(r), with: .color(black ? Color.white.opacity(0.04) : Color.white.opacity(0.08)))
                if n % 12 == 0 { ctx.fill(Path(CGRect(x: r.minX, y: 0, width: 0.5, height: size.height)), with: .color(.white.opacity(0.15))) }
            }
            for n in notes where Int(n) >= lo && Int(n) <= hi {
                let r = CGRect(x: CGFloat(Int(n) - lo) * w, y: 0, width: w - 0.5, height: size.height)
                ctx.fill(Path(r), with: .color(dim ? Theme.quiet : Theme.accent))
            }
        }
        .frame(height: 26)
    }
}

// MARK: MIDI

struct MidiMenu: View {
    @EnvironmentObject var seq: Sequencer

    var body: some View {
        Menu {
            Text("Always: the virtual source “Numerus”")
            if seq.destinations.isEmpty { Text("No MIDI destinations") }
            ForEach(seq.destinations) { d in
                Button {
                    if seq.selectedDestinations.contains(d.id) { seq.selectedDestinations.remove(d.id) } else { seq.selectedDestinations.insert(d.id) }
                } label: {
                    Label(d.name, systemImage: seq.selectedDestinations.contains(d.id) ? "checkmark" : "")
                }
            }
            Button("Refresh") { seq.refreshDestinations() }
        } label: {
            Label("MIDI", systemImage: "cable.connector")
        }
    }
}
