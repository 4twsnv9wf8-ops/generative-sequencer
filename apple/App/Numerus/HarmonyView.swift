import SwiftUI
import GenSeqKit

/// Key, mode and the chords, played live. Every change waits for the moment chosen at the right
/// (the next bar by default), so it lands in time.
struct HarmonyStrip: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @AppStorage("harmonyQuantize") private var quantizeRaw = Int(Sequencer.Quantize.bar.rawValue)
    @State private var pickKey = false
    @State private var pending: String?

    private var q: Sequencer.Quantize { Sequencer.Quantize(rawValue: Int32(quantizeRaw)) ?? .bar }

    var body: some View {
        let s = seq.state
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("Harmony").font(Typeface.text(14, .medium)).foregroundStyle(c.quiet)
                if let p = pending { Text(p).font(Typeface.text(14)).foregroundStyle(c.accent) }
                Spacer()
                StableMenu(key: quantizeRaw) {
                    Picker("Changes take effect", selection: $quantizeRaw) {
                        ForEach(Sequencer.Quantize.allCases, id: \.self) { Text(Self.when($0)).tag(Int($0.rawValue)) }
                    }
                } label: {
                    Text("Changes: \(Self.when(q).lowercased())").font(Typeface.text(14)).foregroundStyle(c.quiet).frame(minHeight: 44)
                }
                .equatable()
            }
            HStack(spacing: 8) {
                Button { pickKey = true } label: {
                    HStack(spacing: 8) {
                        Text(KeyName.of(s.tonic, s.scale)).font(Typeface.text(16, .medium))
                        Image(systemName: "chevron.down").font(.system(size: 11, weight: .semibold))
                    }
                    .foregroundStyle(c.ink).padding(.horizontal, 14).frame(minWidth: 170, minHeight: 44, alignment: .leading)
                    .overlay(Rectangle().strokeBorder(c.ink, lineWidth: 1))
                }
                .buttonStyle(.plain)
                .popover(isPresented: $pickKey) {
                    KeyPicker(quantize: q) { pending = $0 }.environmentObject(seq).themed(c)
                }
                .accessibilityLabel("Key: \(KeyName.of(s.tonic, s.scale))")
                if s.harmonyMoves {
                    action("Next chord") { seq.harmony(.next, q); note("Next chord") }
                    action(s.harmonyHold ? "Resume" : "Hold", on: s.harmonyHold) {
                        seq.harmony(s.harmonyHold ? .resume : .hold, q); note(s.harmonyHold ? "Resume" : "Hold")
                    }
                }
                action("Resolve") { seq.harmony(.resolve, q); note("Resolve") }
                Spacer(minLength: 0)
            }
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 6) {
                    ForEach(Chords.diatonic(scale: s.scale), id: \.symbol) { ch in chord(ch) }
                    Rectangle().fill(c.rule).frame(width: 1, height: 28).padding(.horizontal, 6)
                    ForEach(Chords.borrowed, id: \.symbol) { ch in chord(ch, quiet: true) }
                }
            }
        }
        .onChange(of: s.tonic) { _, _ in pending = nil }
        .onChange(of: s.scale) { _, _ in pending = nil }
        .onChange(of: s.chordRoot) { _, _ in pending = nil }
        .onChange(of: s.harmonyHold) { _, _ in pending = nil }
    }

    static func when(_ q: Sequencer.Quantize) -> String {
        switch q {
        case .now: "At once"; case .beat: "On the next beat"; case .bar: "On the next bar"
        case .chord: "When the chord changes"; case .phrase: "On the next phrase"
        }
    }

    private func note(_ what: String) {
        guard q != .now, seq.state.playing else { pending = nil; return }
        pending = "\(what), \(Self.when(q).lowercased())"
    }

    private func action(_ title: String, on: Bool = false, _ act: @escaping () -> Void) -> some View {
        Button(action: act) {
            Text(title).font(Typeface.text(15)).foregroundStyle(on ? c.ground : c.ink)
                .padding(.horizontal, 14).frame(minHeight: 44)
                .background(on ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
        }
        .buttonStyle(.plain)
    }

    private func chord(_ ch: Chords.Chord, quiet: Bool = false) -> some View {
        Button { if seq.selectChord(ch.symbol, q) { note(ch.label) } } label: {
            Text(ch.label).font(Typeface.title(19)).foregroundStyle(quiet ? c.quiet : c.ink)
                .frame(minWidth: 54, minHeight: 44)
                .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Chord \(ch.label)")
    }
}

enum KeyName {
    static let pcNames = ["C", "D♭", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]
    static func of(_ tonic: Int, _ scale: Int) -> String {
        "\(pcNames[((tonic % 12) + 12) % 12]) \(Sequencer.scaleName(scale).lowercased())"
    }
}

/// Chords to play by hand: the scale's own triads, and a few borrowed from outside it.
enum Chords {
    struct Chord { let symbol: String; let label: String }
    private static let numerals = ["I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X", "XI", "XII"]

    static func diatonic(scale: Int) -> [Chord] {
        let st = Sequencer.scaleSteps(scale)
        guard st.count >= 3 else { return [] }
        let n = st.count
        return (0..<n).map { d in
            let at = { (k: Int) in st[(d + k) % n] + 12 * ((d + k) / n) }
            let third = at(2) - at(0), fifth = at(4) - at(0)
            var label = numerals[d]
            if n == 7 {
                if third == 3 { label = label.lowercased() }
                if third == 3 && fifth == 6 { label += "°" } else if third == 4 && fifth == 8 { label += "+" }
            }
            return Chord(symbol: "\(d + 1)", label: label)
        }
    }

    static let borrowed: [Chord] = [("bII", "♭II"), ("bIII", "♭III"), ("iv", "iv"), ("bVI", "♭VI"), ("bVII", "♭VII"), ("V7", "V⁷")]
        .map { Chord(symbol: $0.0, label: $0.1) }
}

/// The key: a tonic, and a scale or mode from the library, by family.
struct KeyPicker: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    let quantize: Sequencer.Quantize
    let pending: (String?) -> Void

    private static let families = ["Common", "Modes of the major scale", "Modes of melodic minor", "Modes of harmonic minor",
                                   "Pentatonic and blues", "Symmetric and other", "Messiaen"]

    var body: some View {
        let s = seq.state
        let current = Sequencer.canonicalScale(s.scale)
        VStack(alignment: .leading, spacing: 14) {
            HStack {
                Text("Key").font(Typeface.text(17, .semibold)).foregroundStyle(c.ink)
                Spacer()
                Text(HarmonyStrip.when(quantize)).font(Typeface.text(13)).foregroundStyle(c.quiet)
            }
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 6), spacing: 6) {
                ForEach(0..<12, id: \.self) { pc in
                    let on = s.tonic % 12 == pc
                    Button { set(pc, s.scale) } label: {
                        Text(KeyName.pcNames[pc]).font(Typeface.text(17, on ? .semibold : .regular))
                            .foregroundStyle(on ? c.ground : c.ink)
                            .frame(maxWidth: .infinity, minHeight: 44)
                            .background(on ? c.ink : Color.clear)
                            .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                    }
                    .buttonStyle(.plain)
                }
            }
            ScrollView {
                VStack(alignment: .leading, spacing: 0) {
                    ForEach(Array(Self.families.enumerated()), id: \.offset) { f, name in
                        let items = f == 0 ? Self.common : Sequencer.scales.filter { $0.family == f - 1 && !Self.commonIDs.contains($0.index) }
                        if !items.isEmpty {
                            Text(name).font(Typeface.text(13, .medium)).foregroundStyle(c.quiet).padding(.top, f == 0 ? 0 : 16).padding(.bottom, 4)
                            ForEach(items, id: \.index) { sc in
                                let on = sc.index == current
                                Button { set(s.tonic, sc.index) } label: {
                                    HStack {
                                        Text(sc.name).font(Typeface.text(16, on ? .medium : .regular)).foregroundStyle(c.ink)
                                        Spacer()
                                        Text(steps(sc.index)).font(Typeface.number(12)).foregroundStyle(c.quiet)
                                    }
                                    .padding(.horizontal, 10).frame(minHeight: 44)
                                    .background(on ? c.faint : Color.clear)
                                    .overlay(alignment: .leading) { if on { Rectangle().fill(c.accent).frame(width: 2) } }
                                    .contentShape(Rectangle())
                                }
                                .buttonStyle(.plain)
                            }
                        }
                    }
                }
            }
            .frame(height: 380)
            Button("Back to the scene's key, \(KeyName.of(s.sceneTonic, s.sceneScale))") {
                seq.setKey(tonic: nil, scale: nil, quantize)
                pending(quantize == .now || !s.playing ? nil : "Scene's key, \(HarmonyStrip.when(quantize).lowercased())")
            }
            .font(Typeface.text(15)).foregroundStyle(c.accent).frame(minHeight: 44)
            .disabled(s.tonic == s.sceneTonic && Sequencer.canonicalScale(s.scale) == Sequencer.canonicalScale(s.sceneScale))
        }
        .padding(22)
        .frame(width: 440)
        .background(c.surface)
    }

    static let commonNames = ["Major", "Natural minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian", "Harmonic minor", "Melodic minor"]
    static var common: [(index: Int, name: String, family: Int)] {
        commonNames.compactMap { n in Sequencer.scales.first { $0.name == n } }
    }
    private static var commonIDs: Set<Int> { Set(common.map(\.index)) }

    /// The scale's steps as intervals: "2 1 2 2 2 1 2".
    private func steps(_ i: Int) -> String {
        let st = Sequencer.scaleSteps(i)
        return zip(st, st.dropFirst() + [12]).map { String($1 - $0) }.joined(separator: " ")
    }

    private func set(_ tonic: Int, _ scale: Int) {
        seq.setKey(tonic: tonic, scale: scale, quantize)
        pending(quantize == .now || !seq.state.playing ? nil : "\(KeyName.of(tonic, scale)), \(HarmonyStrip.when(quantize).lowercased())")
    }
}
