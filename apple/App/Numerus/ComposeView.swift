import SwiftUI
import Combine
import GenSeqKit

/// The Line and Arrange stages (docs/UNIFIED.md): one page each, from the same ensemble.
struct ComposeView: View {
    var stage: AppModel.Page = .line          // .line or .arrange
    @AppStorage("composeSurface") private var surface = "controls"
    @State private var showVocabulary = false
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var app: AppModel
    @EnvironmentObject var model: ComposeModel
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                inkPage
            }
            .padding(.horizontal, ink ? 48 : 36)
            .padding(.top, 22)
            .padding(.bottom, 36)
        }
        .scrollIndicators(.hidden)
        .onAppear { model.prepare(app) }
    }

    // --- the page (docs/UNIFIED.md) ------------------------------------------------------------------------------------
    // One composed page: a score header, the surfaces named in words, the music as the largest thing on the page,
    // then a quiet index of the players and the chosen one's own form. Rules, not boxes; vermilion only for
    // intervention.

    @ViewBuilder private var inkPage: some View {
        StageHeading(page: stage)
        infoLine.padding(.top, 12)
        if let e = seq.lastError { Text(e).font(Typeface.text(14)).foregroundStyle(c.accent).padding(.top, 8).accessibilityIdentifier("compose.error") }
        Rectangle().fill(c.rule).frame(height: 1).padding(.top, 12)
        if stage == .line {
            if model.ownLines.count > 1 { whose.padding(.top, 10) }
            surfaceTabs.padding(.top, 6)
            Group {
                if surface == "controls" { LaneView(index: model.lineShown, title: model.laneTitle(model.lineShown), process: false).id(model.lineShown) }
                else if surface == "chords" { ChordsSurface() }
                else if surface == "studies" && Self.studies { StudiesView() }
                else { ScoreSurface() }
            }
            .padding(.top, 14)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 34)
            WearView().padding(.top, 16)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 20)
            library.padding(.top, 16)
        } else {
            if model.lanes.first?.phrase == nil {
                HStack(spacing: 14) {
                    // with chords or a pulse, the piece plays without a line: only the players that need one wait
                    let others = model.hasChords || model.players.contains { $0.technique == .pulse || $0.technique == .drift || $0.technique == .chords || $0.technique == .ostinato }
                    Text(others ? "No line: players that need one wait for a source." : "There is no line yet: the players have nothing to play.")
                        .font(Typeface.text(16)).foregroundStyle(c.ink)
                    Button { app.page = .line } label: {
                        Text("Make one on Line →").font(Typeface.text(16, .medium)).foregroundStyle(c.ink).frame(minHeight: 44).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                }
                .padding(.top, 16)
                .accessibilityIdentifier("arrange.needs")
            }
            ArrangementsRow().padding(.top, 8)
            Rectangle().fill(c.rule).frame(height: 1).padding(.top, 4)
            let open = model.player(model.selected ?? 0) != nil ? (model.selected ?? 0) : 0
            Group {
                if Self.side {             // to compare: the ensemble beside the open player (-arrangeSide YES)
                    HStack(alignment: .top, spacing: 28) {
                        PlayerIndex(columns: 1).frame(width: 230)
                        Rectangle().fill(c.rule).frame(width: 1)
                        PlayerPanel(id: open)
                    }
                    .padding(.top, 16)
                } else {
                    PlayerIndex().padding(.top, 16)
                    PlayerPanel(id: open).padding(.top, 24)
                }
            }
            .environment(\.trackedLabels, true)
        }
    }

    /// What the piece is now, quietly: its name, length and players; its key, tempo and meter (set on Perform:
    /// tapping them goes there); and whether it is being recorded.
    private var infoLine: some View {
        let s = seq.state
        let bars = model.lanes.first?.phrase?.bars ?? 0
        let n = model.players.count, k = model.chords?.count ?? 0
        let length = bars == 0 && k > 0 ? "\(k) chord\(k == 1 ? "" : "s")" : "\(bars) bar\(bars == 1 ? "" : "s")"
        return HStack(alignment: .firstTextBaseline, spacing: 22) {
            Text((model.piece ?? "Untitled piece") + "  ·  \(length)  ·  \(n) player\(n == 1 ? "" : "s")")
                .font(Typeface.text(15)).foregroundStyle(c.quiet)
                .accessibilityIdentifier("compose.piece")
            Button { app.page = .perform } label: {
                Text("\(ComposeModel.noteName(s.tonic)) \(Sequencer.scaleName(s.scale).lowercased())  ·  \(Int(s.bpm.rounded())) bpm  ·  \(model.meter.label)")
                    .font(Typeface.text(15)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityLabel("Key, tempo and meter: set on Perform")
            .accessibilityValue("\(ComposeModel.noteName(s.tonic)) \(Sequencer.scaleName(s.scale).lowercased()), \(Int(s.bpm.rounded())) bpm, \(model.meter.label)")
            .accessibilityIdentifier("compose.setting")
            if s.recording != .off {
                Text("Recording").font(Typeface.text(15, .semibold)).foregroundStyle(c.accent)
            }
            Spacer()
        }
    }

    /// Whose line is being made: the melody, or a second melody's own.
    private var whose: some View {
        HStack(alignment: .firstTextBaseline, spacing: 14) {
            Text("Whose line").font(Typeface.text(13)).foregroundStyle(c.quiet)
            HStack(spacing: 4) {
                ForEach(model.ownLines, id: \.self) { k in
                    Chip(text: model.laneTitle(k), on: k == model.lineShown, height: 44) { model.lineLane = k }
                        .accessibilityIdentifier("line.whose.\(k)")
                }
            }
            .fixedSize()
            Spacer()
        }
    }

    /// Arrange with the ensemble beside the open player, for comparison only: off unless launched with -arrangeSide YES.
    static let side = UserDefaults.standard.bool(forKey: "arrangeSide")

    /// The ink studies (docs/INK.md) were a design study: kept in debug builds, not in the app as shipped.
    #if DEBUG
    static let studies = true
    #else
    static let studies = false
    #endif
    private static let surfaces = [("score", "Score"), ("controls", "Controls"), ("chords", "Chords")] + (studies ? [("studies", "Studies")] : [])

    private var surfaceTabs: some View {
        HStack(alignment: .center, spacing: 22) {
            ForEach(Self.surfaces, id: \.0) { key, name in
                let on = surface == key || (key == "score" && !Self.surfaces.map(\.0).dropFirst().contains(surface))
                Button { surface = key } label: {
                    Text(name).font(Typeface.text(16, on ? .semibold : .regular)).foregroundStyle(on ? c.ink : c.quiet)
                        .frame(minHeight: 44)
                        .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).offset(y: -6) }
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(name)
                .accessibilityAddTraits(on ? .isSelected : [])
            }
            Spacer()
        }
    }

    private var library: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) {
                Text("Kept lines").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                Spacer()
                Text("New material leans").font(Typeface.text(12)).foregroundStyle(c.quiet)
                HStack(spacing: 4) {
                    ForEach(Array(ComposeModel.vocabularyNames.enumerated()), id: \.offset) { k, n in
                        Chip(text: n, on: model.vocabulary == k) { model.vocabulary = k }
                    }
                }
                .fixedSize()
                Button { showVocabulary = true } label: {
                    Text("What it has learned").font(Typeface.text(13)).foregroundStyle(c.ink).underline()
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("vocabulary.learned")
                .popover(isPresented: $showVocabulary) { VocabularyPanel().environmentObject(model).padding(20).frame(width: 460) }
            }
            if model.library.isEmpty {
                Text("Lines you keep (Keep) wait here, to come back to.").font(Typeface.text(14)).foregroundStyle(c.quiet)
            } else {
                ScrollView(.horizontal) {
                    HStack(spacing: 12) {
                        ForEach(model.library) { k in
                            VStack(alignment: .leading, spacing: 6) {
                                HStack {
                                    Text(k.name).font(Typeface.text(14, .medium)).foregroundStyle(c.ink)
                                    Spacer()
                                    Button { model.remove(k) } label: { Image(systemName: "xmark").font(.system(size: 12)).frame(width: 32, height: 32) }
                                        .buttonStyle(.plain).foregroundStyle(c.quiet).accessibilityLabel("Remove \(k.name)")
                                }
                                PhraseRoll(phrase: k.phrase, playhead: nil).frame(height: 44)
                                Text("\(k.phrase.character.name) · \(k.phrase.bars) bar\(k.phrase.bars == 1 ? "" : "s")").font(Typeface.text(12)).foregroundStyle(c.quiet)
                                HStack(spacing: 6) {
                                    Button("Melody") { model.use(k, second: false, seq) }.accessibilityLabel("\(k.name) to the melody")
                                    Button("Second") { model.use(k, second: true, seq) }.accessibilityLabel("\(k.name) to the second melody")
                                }
                                .buttonStyle(OutlineButtonStyle())
                            }
                            .padding(10)
                            .frame(width: 230)
                            .overlay(Rectangle().strokeBorder(ink ? Color.clear : c.rule, lineWidth: 1))
                            .overlay(alignment: .leading) { if ink { Rectangle().fill(c.rule).frame(width: 1) } }
                        }
                    }
                }
                .scrollIndicators(.hidden)
            }
        }
    }
}

/// The ensemble's clock: processes moving by themselves, the key's motion, players coming in, voices found again
/// when the scene changes. It runs under every page (Compose and Performance alike) while the Compose piece plays.
struct ComposeDriver: View {
    @EnvironmentObject var seq: Sequencer
    @EnvironmentObject var model: ComposeModel
    @EnvironmentObject var app: AppModel
    private var on: Bool { app.current?.id.hasSuffix("compose.json") ?? false }

    var body: some View {
        Color.clear.frame(width: 0, height: 0)
            .accessibilityHidden(true)
            // one trigger each for tick and sync: when two of their causes change in the same read, they run once
            .onChange(of: Ticks(cycles: seq.state.voices.map(\.cycles), pending: seq.state.voices.map(\.varPending))) { _, _ in if on { model.tick(seq) } }
            .onChange(of: seq.state.bar) { _, _ in if on { model.barTick(seq) } }
            .onChange(of: seq.state.playing) { _, p in if on && !p { model.endTransit(seq) } }
            .onChange(of: Syncs(generation: seq.state.sceneGeneration, ids: seq.voices.map(\.id))) { _, _ in if on { model.sync(seq) } }
    }
    private struct Ticks: Equatable { let cycles: [Int]; let pending: [Bool] }
    private struct Syncs<G: Equatable>: Equatable { let generation: G; let ids: [String] }
}
