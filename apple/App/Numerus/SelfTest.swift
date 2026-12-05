import AVFoundation
import AudioToolbox
import Foundation
import GenSeqKit

/// --selftest: drives the app's own paths (open, play, mutate, save, reopen, form, voices, new scene) and
/// prints a line for each check, "SELFTEST ok …" or "SELFTEST FAIL …", then "SELFTEST DONE n failures".
/// For the simulator: `simctl launch --console-pty … --selftest`. It removes the scenes it saves.
@MainActor
enum SelfTest {
    static var wanted: Bool { ProcessInfo.processInfo.arguments.contains("--selftest") }

    static func run(_ app: AppModel) async {
        guard let seq = app.sequencer else { print("SELFTEST FAIL no sequencer"); return }
        var failures = 0
        func check(_ ok: Bool, _ what: String) {
            print("SELFTEST \(ok ? "ok  " : "FAIL") \(what)")
            if !ok { failures += 1 }
        }
        func wait(_ s: Double) async { try? await Task.sleep(for: .seconds(s)) }
        /// Edits made while playing arrive at the next bar line: wait for them (up to `s` seconds).
        func until(_ s: Double = 5, _ done: () -> Bool) async { var t = 0.0; while !done() && t < s { await wait(0.1); t += 0.1 } }
        let made = Set(app.presets.filter(\.mine).map(\.id))
        defer {
            for p in app.presets where p.mine && !made.contains(p.id) { app.delete(p) }
        }

        // 1. open and play
        guard let glass = app.presets.first(where: { $0.id == "glass_canon.json" }) else { check(false, "glass_canon.json bundled"); return }
        app.open(glass, show: false)
        seq.play()
        await wait(1.5)
        check(seq.state.playing, "plays")
        check(seq.voices.count == 4, "Glass Canon has 4 voices (\(seq.voices.count))")

        // 2. mutate the figure, save, and the file carries the pattern
        for _ in 0..<3 { seq.pattern(0, .mutate); await wait(0.2) }
        check(app.save(as: "Selftest A", replace: false), "save as")
        guard let saved = app.current, saved.mine else { check(false, "the saved scene is current and mine"); return }
        if let shared = PresetLibrary.sharedFolder?.appendingPathComponent(saved.url.lastPathComponent) {
            check((try? Data(contentsOf: shared)) == (try? Data(contentsOf: saved.url)), "shared with the plug-in (App Group)")
        } else { check(false, "the App Group container") }
        let text = (try? String(contentsOf: saved.url, encoding: .utf8)) ?? ""
        check(text.contains("\"pattern\""), "the saved file has the mutated pattern")

        // 3. reopen it
        app.open(saved, show: false)
        seq.play()
        await wait(0.8)
        check(seq.sceneName == "Selftest A", "reopened by name (\(seq.sceneName))")

        // 4. a form of two sections
        var form = FormModel()
        form.sections = [FormSection(name: "One", bars: 4), FormSection(name: "Two", bars: 8)]
        form.sections[1].mute = [seq.voices.last!.id]
        let formJSON = form.json
        let at = seq.state.positionBeats
        check(app.edit(goTo: 1) { Sequencer.scene($0, setting: "form", to: formJSON) }, "form applied")
        await until { seq.sections.count == 2 }
        check(seq.sections.count == 2 && seq.sections[1].bars == 8, "two sections (\(seq.sections.map(\.bars)))")
        await until { seq.state.formSection == 1 }
        check(seq.state.playing && seq.state.positionBeats > at + 1, "the edit came in without a restart (\(at) → \(seq.state.positionBeats))")
        check(seq.state.formSection == 1, "in section Two (\(seq.state.formSection))")
        app.undoEdit()
        await until { seq.sections.isEmpty }
        check(seq.sections.isEmpty && app.undoStack.isEmpty, "undone: no form again")
        check(app.edit(goTo: 1) { Sequencer.scene($0, setting: "form", to: formJSON) }, "form applied again")

        // 5. add a voice from the catalog (a Turing machine from another scene)
        let catalog = VoiceCatalog.load(app.presets)
        check(catalog.count > 50, "catalog of \(catalog.count) voices")
        let before = seq.voices.count
        if let tm = catalog.first(where: { $0.engine == "turing" && $0.follows.isEmpty }) {
            check(app.edit { Sequencer.scene($0, addingVoice: tm.voiceID, from: tm.sceneJSON) }, "add \(tm.name) from \(tm.sceneTitle)")
            await until { seq.voices.count == before + 1 }
            check(seq.voices.count == before + 1, "one more voice (\(seq.voices.count))")
            await wait(0.1)
            check(seq.state.voices.count == seq.voices.count, "the voice list is the engine's (\(seq.voices.count), \(seq.state.voices.count))")
        } else { check(false, "a Turing voice in the catalog") }

        // 6. edit its definition: a new name, then a new engine
        if let added = seq.voices.last, case .success(let scene) = seq.sceneWithLive(name: seq.sceneName),
           let defText = Sequencer.voiceDefinition(scene, added.id), var def = Def.parse(defText) {
            def["name"] = "Renamed"
            let t1 = Def.text(def)
            check(app.edit { Sequencer.scene($0, replacingVoice: added.id, with: t1) }, "definition applied")
            await until { seq.voices.last?.name == "Renamed" }
            check(seq.voices.last?.name == "Renamed", "renamed (\(seq.voices.last?.name ?? "-"))")
            let t2 = Def.text(Def.switching(def, to: "euclidean", source: nil))
            check(app.edit { Sequencer.scene($0, replacingVoice: added.id, with: t2) }, "engine changed")
            let i = seq.voices.count - 1
            await until { i < seq.state.voices.count && seq.state.voices[i].engine == "euclidean" }
            check(i < seq.state.voices.count && seq.state.voices[i].engine == "euclidean", "now euclidean (\(i < seq.state.voices.count ? seq.state.voices[i].engine : "-"))")
            let t3 = Def.text(Def.switching(def, to: "canon", source: seq.voices[0].id))
            check(app.edit { Sequencer.scene($0, replacingVoice: added.id, with: t3) }, "a canon following \(seq.voices[0].name)")
            // 7. and remove it
            let n = seq.voices.count
            check(app.edit { Sequencer.scene($0, removingVoice: added.id) }, "removed")
            await until { seq.voices.count == n - 1 }
            check(seq.voices.count == n - 1, "one fewer voice (\(seq.voices.count))")
        } else { check(false, "the added voice's definition") }

        // 8. a voice's page setting survives stop and play
        seq.setVoice(0, .density, 0.5)
        seq.setVoice(0, .octave, 1)
        await wait(0.3)
        seq.stop(); await wait(0.3); seq.play(); await wait(0.5)
        let v0 = seq.state.voices.first
        check(v0.map { abs($0.density - 0.5) < 0.01 && $0.octave == 1 } ?? false, "density and octave kept through stop and play (\(v0.map { "\($0.density), \($0.octave)" } ?? "-"))")

        // 9. save again over it: the edits are in the file
        check(app.save(as: "Selftest A", replace: true), "saved over")
        let again = app.current.flatMap { try? String(contentsOf: $0.url, encoding: .utf8) } ?? ""
        check(again.contains("\"form\"") && again.contains("\"octave\": 1"), "the file has the form and the octave")

        // 9b. a take playing is saved as the voice's take
        seq.take(0, bars: 1)
        await until(6) { seq.state.voices.first?.take == 2 }
        check(seq.state.voices.first?.take == 2, "a take playing")
        check(app.save(as: "Selftest A", replace: true), "saved with the take")
        let withTake = app.current.flatMap { try? String(contentsOf: $0.url, encoding: .utf8) } ?? ""
        check(withTake.contains("\"take\""), "the file has the take")
        seq.take(0, bars: 0)

        // 9c. another meter while playing: it starts afresh at the bar line, without stopping
        if !seq.state.playing { seq.play(); await wait(0.5) }
        check(app.edit { Sequencer.scene($0, setting: "beatsPerBar", to: "3") }, "three beats to the bar")
        await until(6) { seq.state.beatsPerBar == 3 }
        check(seq.state.playing && seq.state.beatsPerBar == 3, "playing on in 3 (\(seq.state.beatsPerBar), playing \(seq.state.playing))")

        // 9d. a recording: from the bar line, kept as a MIDI file
        if !seq.state.playing { seq.play(); await wait(0.5) }
        seq.record(true)
        await until(4) { seq.state.recording == .on }
        check(seq.state.recording == .on, "recording from the bar line")
        await wait(3)
        seq.record(false)
        if let f = app.keepRecording(), let d = try? Data(contentsOf: f.url) {
            let tracks = d.count > 12 ? Int(d[10]) << 8 | Int(d[11]) : 0
            check(d.starts(with: Array("MThd".utf8)) && tracks >= 2, "a MIDI file of \(d.count) bytes, \(tracks) tracks")
            try? FileManager.default.removeItem(at: f.url)
        } else { check(false, "the recording kept as a file") }

        // 10. a new scene from one voice, in E♭ minor at 72
        if let line = catalog.first(where: { $0.engine == "tintinnabuli" && !$0.follows.isEmpty }) {
            let minor = Sequencer.scales.first { $0.name.lowercased().contains("natural minor") }?.index ?? 0
            switch Sequencer.newScene(name: "Selftest B", bpm: 72, tonic: 3, scale: minor, beatsPerBar: 3, voice: line.voiceID, from: line.sceneJSON) {
            case .failure(let e): check(false, "new scene: \(e.message)")
            case .success(let json):
                check(app.create(json, name: "Selftest B"), "new scene created and opened")
                seq.play()
                await wait(0.8)
                check(seq.sceneName == "Selftest B" && seq.voices.count >= 2, "\(seq.sceneName): \(seq.voices.map(\.name))")
                check(seq.state.tonic % 12 == 3, "in E♭ (tonic \(seq.state.tonic))")
            }
        } else { check(false, "a tintinnabuli voice in the catalog") }

        // 11. a rhythm with longer steps reads and writes back as written
        let rt = RhythmText.steps("x*3.x-*2 3")
        check(rt.count == 5 && rt[0].len == 3 && rt[3].len == 2 && RhythmText.text(rt) == "x*3.x-*2 3", "rhythm steps with lengths (\(RhythmText.text(rt)))")

        seq.stop()

        // 11b. clock in on with no clock coming: Play plays at the scene's tempo, not following; clock out on and off
        let followed = seq.followsClock, sent = seq.sendsClock
        seq.followsClock = true; seq.sendsClock = true
        seq.play()
        await until(3) { seq.state.playing }
        check(seq.state.playing && !seq.state.clockFollowing, "following clock in with none coming: Play plays (\(seq.state.playing), following \(seq.state.clockFollowing))")
        seq.stop()
        await until(2) { !seq.state.playing }
        seq.followsClock = followed; seq.sendsClock = sent
        check(UserDefaults.standard.bool(forKey: "followsClock") == followed && UserDefaults.standard.bool(forKey: "sendsClock") == sent, "the clock switches remembered, and put back")

        // 11c. the preview sound: on, the music is heard; off, silence
        let heard = seq.previewSound
        seq.previewSound = true
        seq.midi.preview.resetMeter()
        let notesBefore = seq.midi.preview.notesPlayed
        seq.play()
        await until(6) { seq.midi.preview.notesPlayed > notesBefore + 4 && seq.midi.preview.peak > 0.01 }
        check(seq.midi.preview.running, "the audio engine runs while playing")
        check(seq.midi.preview.notesPlayed > notesBefore + 4 && seq.midi.preview.peak > 0.01,
              "the preview sound plays the notes (\(seq.midi.preview.notesPlayed - notesBefore) notes, peak \(String(format: "%.3f", seq.midi.preview.peak)))")
        check(seq.midi.preview.peak < 1, "and never clips")
        seq.midi.preview.resetMeter()                                  // the delay has settled: from here, none late
        let settled = seq.midi.preview.notesPlayed
        await wait(3)
        check(seq.midi.preview.lateCount == 0 && seq.midi.preview.notesPlayed > settled,
              "each note at its time (\(seq.midi.preview.notesPlayed - settled) notes, \(seq.midi.preview.lateCount) late; delay \(String(format: "%.1f", seq.midi.preview.delayMs)) ms, least lead \(seq.midi.preview.leastLeadMicros) µs)")
        seq.previewSound = false
        await wait(0.3)
        seq.midi.preview.resetMeter()
        let off = seq.midi.preview.notesPlayed
        await wait(1.5)
        check(seq.midi.preview.notesPlayed == off && seq.midi.preview.peak == 0, "off: silent (\(seq.midi.preview.notesPlayed - off) notes, peak \(seq.midi.preview.peak))")
        seq.stop()
        seq.followsClock = false
        await until(5) { !seq.midi.preview.running }
        check(!seq.midi.preview.running, "the audio engine stops after the music does")
        seq.followsClock = followed
        seq.previewSound = heard

        // 12. the plug-in: registered, loaded (out of process), playing on a host's beat through its MIDI output
        func fourCC(_ s: String) -> FourCharCode { s.utf8.reduce(0) { $0 << 8 | FourCharCode($1) } }
        let desc = AudioComponentDescription(componentType: kAudioUnitType_MIDIProcessor, componentSubType: fourCC("nmrs"),
                                             componentManufacturer: fourCC("Nmrs"), componentFlags: 0, componentFlagsMask: 0)
        let found = AVAudioUnitComponentManager.shared().components(matching: desc)
        check(!found.isEmpty, "the plug-in is registered (\(found.map(\.name)))")
        do {
            let au = try await AUAudioUnit.instantiate(with: desc, options: [])
            final class Got: @unchecked Sendable { var messages = 0, ons = 0, firstOn: AUEventSampleTime = -1; let lock = NSLock() }
            final class Beat: @unchecked Sendable { var beat = 0.0 }
            let got = Got(), clock = Beat()
            au.midiOutputEventBlock = { at, _, len, bytes in
                got.lock.lock()
                got.messages += 1
                if len == 3 && bytes[0] & 0xF0 == 0x90 && bytes[2] > 0 { got.ons += 1; if got.firstOn < 0 { got.firstOn = at } }
                got.lock.unlock()
                return noErr
            }
            au.musicalContextBlock = { tempo, _, _, beat, _, _ in tempo?.pointee = 120; beat?.pointee = clock.beat; return true }
            au.transportStateBlock = { flags, _, _, _ in flags?.pointee = .moving; return true }
            try au.allocateRenderResources()
            let frames: AUAudioFrameCount = 512, sr = au.outputBusses[0].format.sampleRate
            let buf = AVAudioPCMBuffer(pcmFormat: au.outputBusses[0].format, frameCapacity: frames)!
            buf.frameLength = frames
            let render = au.renderBlock
            var ts = AudioTimeStamp()
            ts.mFlags = .sampleTimeValid
            ts.mSampleTime = 4800                           // the host plays from beat 0.2: the song from there
            for _ in 0..<500 {
                clock.beat = ts.mSampleTime / sr * 2
                var flags = AudioUnitRenderActionFlags()
                _ = render(&flags, &ts, frames, 0, buf.mutableAudioBufferList, nil)
                ts.mSampleTime += Double(frames)
            }
            await wait(0.5)
            got.lock.lock()
            let ons = got.ons, messages = got.messages, first = got.firstOn
            got.lock.unlock()
            // the voices as a session gives them back: both muted, and after a bar or two, silence
            var st = au.fullState ?? [:]
            check(st["numerus.voices"] is [[Double]], "the session keeps the voices' settings")
            func restore(_ muted: Double) async -> Int {   // the voices set from a session, then the notes after a bar or two
                st["numerus.voices"] = [[muted, 1, 0], [muted, 1, 0]]
                au.fullState = st
                for i in 0..<600 {
                    if i == 300 { got.lock.lock(); got.ons = 0; got.lock.unlock() }
                    clock.beat = ts.mSampleTime / sr * 2
                    var flags = AudioUnitRenderActionFlags()
                    _ = render(&flags, &ts, frames, 0, buf.mutableAudioBufferList, nil)
                    ts.mSampleTime += Double(frames)
                }
                await wait(0.5)
                got.lock.lock(); defer { got.lock.unlock() }
                return got.ons
            }
            let playingOn = await restore(0)
            check(playingOn > 4, "a session restored while playing: it plays on (\(playingOn) notes)")
            let after = await restore(1)
            check(after == 0, "muted from the session: silent (\(after) notes)")
            let params = au.parameterTree?.allParameters ?? []
            check(params.count == 9, "nine macro parameters for the host (\(params.map(\.displayName)))")
            if let p = au.parameterTree?.parameter(withAddress: 0) {
                p.value = 0.9
                await wait(0.3)
                check(abs(p.value - 0.9) < 0.001, "a macro parameter set by the host reads back (\(p.value))")
            }
            au.deallocateRenderResources()

            check(ons > 4, "the plug-in played \(ons) notes through the host's MIDI output (\(messages) messages)")
            check(first >= 4800 && Double(first) < 4800 + sr / 2, "its first note within the beat the host started in (sample \(first), from 4800)")
        } catch { check(false, "the plug-in: \(error)") }

        print("SELFTEST DONE \(failures) failures")
    }
}
