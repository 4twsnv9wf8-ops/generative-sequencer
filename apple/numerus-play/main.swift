// numerus-play: plays a scene in real time through Core MIDI (docs/APPLE.md).
//
//   swift run numerus-play presets/reich_phase.json --seconds 30
//   swift run numerus-play presets/form_arc.json --to "IAC" --measure
//
// The scene plays to a virtual source called "Numerus" (any app can listen to it) and to the
// destinations named with --to. --measure sends through a destination that loops back (the IAC
// Driver) and reports how far from its timestamp each message arrived.
import Foundation
import CoreMIDI
import GenSeqKit

func usage() -> Never {
    print("""
    usage: numerus-play scene.json [--seconds S] [--tempo BPM] [--lookahead MS] [--to NAME]… [--measure] [--clock] [--follow]
           numerus-play --list
    """)
    exit(2)
}

var args = Array(CommandLine.arguments.dropFirst())
if args.contains("--list") {
    let d = MidiIO.availableDestinations()
    print(d.isEmpty ? "no MIDI destinations" : d.map { "  \($0.name)" }.joined(separator: "\n"))
    exit(0)
}
guard let scenePath = args.first, !scenePath.hasPrefix("--") else { usage() }
args.removeFirst()
var seconds = 20.0, tempo: Double?, lookahead = 15.0, targets: [String] = [], measure = false, clock = false, follow = false
while !args.isEmpty {
    let a = args.removeFirst()
    func value() -> String { guard !args.isEmpty else { usage() }; return args.removeFirst() }
    switch a {
    case "--seconds": seconds = Double(value()) ?? seconds
    case "--tempo": tempo = Double(value())
    case "--lookahead": lookahead = Double(value()) ?? lookahead
    case "--to": targets.append(value())
    case "--measure": measure = true
    case "--clock": clock = true
    case "--follow": follow = true
    default: usage()
    }
}

MainActor.assumeIsolated {
    let seq: Sequencer
    do { seq = try Sequencer(lookaheadMs: lookahead) } catch { print("error: \(error)"); exit(1) }
    guard seq.load(url: URL(fileURLWithPath: scenePath)) else { print("error: \(seq.lastError ?? "?")"); exit(1) }
    if measure && targets.isEmpty { targets = ["IAC"] }
    let chosen = seq.destinations.filter { d in targets.contains { d.name.localizedCaseInsensitiveContains($0) } }
    if !targets.isEmpty && chosen.isEmpty {
        print("error: no destination matches \(targets). Destinations: \(seq.destinations.map(\.name))")
        if measure { print("(for --measure, enable the IAC Driver in Audio MIDI Setup → MIDI Studio)") }
        exit(1)
    }
    seq.selectedDestinations = Set(chosen.map(\.id))

    // --measure: what comes back through the loop, against when it was due
    final class Arrivals: @unchecked Sendable {
        let lock = NSLock()
        var errorsUs: [Int64] = []
        func add(_ v: Int64) { lock.lock(); errorsUs.append(v); lock.unlock() }
    }
    let arrivals = Arrivals()
    if measure {
        seq.midi.onInput = { ns, _ in
            let now = HostClock.nowNs
            arrivals.add((Int64(bitPattern: now) - Int64(bitPattern: ns)) / 1000)
        }
    }

    if let tempo { seq.setTempo(tempo) }
    if clock { seq.sendsClock = true }
    if follow { seq.followsClock = true }
    print("\(seq.sceneName): \(seq.voices.map(\.name).joined(separator: ", "))")
    print("playing \(Int(seconds)) s to the virtual source \"Numerus\"" + (chosen.isEmpty ? "" : " and \(chosen.map(\.name))") + ", lookahead \(lookahead) ms")
    if follow { print("following MIDI clock in: waiting for Start") } else { seq.play() }
    let end = Date().addingTimeInterval(seconds)
    var lastBar = -1
    while Date() < end {
        RunLoop.main.run(until: Date().addingTimeInterval(0.05))
        let s = seq.state
        if s.playing && s.bar != lastBar {
            lastBar = s.bar
            let sounding = s.voices.map { $0.notes.count }.reduce(0, +)
            let macros = zip(Sequencer.macroNames, s.macros).filter { abs($0.1 - 0.5) > 0.02 }.map { "\($0.0) \(String(format: "%.2f", $0.1))" }
            let form = s.formSection >= 0 ? "  section \(s.formSection + 1) bar \(s.formBar + 1)" : ""
            print(String(format: "bar %4d  %5.1f BPM%@  %2d notes sounding", s.bar + 1, s.bpm, s.clockFollowing ? " (clock in)" : "", sounding) + form + (macros.isEmpty ? "" : "  " + macros.joined(separator: ", ")))
        }
    }
    seq.stop()
    RunLoop.main.run(until: Date().addingTimeInterval(0.2))
    if clock { seq.sendsClock = false }                     // not remembered for the next run
    if follow { seq.followsClock = false }

    let wake = seq.wakeLateness()
    let total = wake.reduce(0, +)
    let policy = seq.realtimeGranted.map { $0 ? "granted" : "refused" } ?? "unknown"
    print("\nrender thread wake-ups: \(total) (real-time policy \(policy))")
    for (i, n) in wake.enumerated() where n > 0 {
        print(String(format: "  %@ %6d", i == 30 ? "≥ 3.0 ms late" : String(format: "%.1f–%.1f ms late", Double(i) / 10, Double(i + 1) / 10), n))
    }
    print("messages rendered after their time: \(seq.state.lateEvents)")
    if measure {
        let e = arrivals.lock.withLock { arrivals.errorsUs }.sorted()
        if e.isEmpty { print("nothing came back through the loop: is the IAC Driver online?") }
        else {
            func pct(_ p: Double) -> Int64 { e[min(e.count - 1, Int(Double(e.count) * p))] }
            print("delivery against timestamp (µs), \(e.count) messages: min \(e.first!)  median \(pct(0.5))  95% \(pct(0.95))  99% \(pct(0.99))  max \(e.last!)")
        }
    }
}
