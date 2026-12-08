import SwiftUI
import GenSeqKit

/// The chords, played live (the key is in Perform's header). Every change waits for the moment chosen at the
/// right (the next bar by default), so it lands in time.
struct HarmonyStrip: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c
    @AppStorage("harmonyQuantize") private var quantizeRaw = Int(Sequencer.Quantize.bar.rawValue)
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
            Text(title).font(Typeface.text(15, on ? .semibold : .medium)).foregroundStyle(c.ink)
                .padding(.horizontal, 9).frame(minHeight: 44)
                .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).padding(.horizontal, 9).offset(y: -6) }
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }

    private func chord(_ ch: Chords.Chord, quiet: Bool = false) -> some View {
        Button { if seq.selectChord(ch.symbol, q) { note(ch.label) } } label: {
            Text(ch.label).font(Typeface.title(22)).foregroundStyle(quiet ? c.quiet : c.ink)
                .frame(minWidth: 50, minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Chord \(ch.label)")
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
