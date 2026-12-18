# The Apple layer

The engine (C++, no Apple frameworks) runs in an iPad app and on the Mac.

**Built by part:**
- **Engine, host and C API:** CMake or Swift Package Manager, on any platform (CMake here on Linux).
- **GenSeqKit and `numerus-play`:** Swift Package Manager or Xcode, on a Mac.
- **iPad app:** Xcode, on a Mac.

```
core/ (C++20)                 the engine
  host.hpp / host.cpp         EngineHost: host time ↔ musical time, lookahead rendering, snapshots
  host_c.h                    the same as a plain C API: the only header Swift sees
  module.modulemap            exposes host_c.h to Swift as the module GenSeqCore
apple/GenSeqKit (Swift)       Core MIDI, the real-time thread, Sequencer (an ObservableObject)
apple/numerus-play (Swift)     a command-line player for the Mac, with a timing measurement
apple/App (Xcode project)     the iPad app, Numerus (SwiftUI), using GenSeqKit from the local package
Package.swift                 the Swift package (at the repository root, so it can reach core/)
```

The app's Compose code, by file (`apple/App/Numerus/`):

```
ComposeModel.swift    the model: players, lanes, the piece, form, direction, wear, passages, territory
ComposeView.swift     the Line and Arrange pages, and ComposeDriver (the ensemble's clock)
LineView.swift        a lane, its roll and staff, phase, process and key panels
ScoreSurface.swift    the Score surface, the phase ring, the growth field
ArrangeView.swift     the player index, Add, a player's panel and each technique's panel
PulseView.swift       the Pulse rings (docs/PULSE.md)
FormView.swift        Form, sections, arrangements, the 64-bar wear view
TerritoryView.swift   the territory, full screen (docs/TERRITORY.md)
InkStudies.swift      the ink studies (docs/INK.md)
Controls.swift        shared controls: Chip, Labelled, StepControl, BoxedAction, ShellWord
Brush.swift           the one ink: seeded noise and the one Catmull–Rom spline
Ensemble.swift        players and techniques written as a scene
```

## Timing

The real-time thread wakes every 2 ms, asking the scheduler for a real-time time-constraint policy.

- **Each wake-up:** `gs_host_process(now)` renders the engine up to now + lookahead (15 ms by default, settable from 2 to 100).
- **Timestamps:** every message goes to Core MIDI with its own timestamp, so Core MIDI delivers it on time. A late wake-up costs nothing as long as it is shorter than the lookahead.
- **Musical time:** follows host time linearly from an anchor.
  - **Play** sets the anchor a lookahead ahead, so the first beat is never late.
  - **A tempo change** moves the anchor to the point already rendered. It is never retroactive and takes effect within one lookahead.
- **Humanisation:** the engine delays every event by its humanisation reach so that notes can fall early. The host subtracts that delay again, so the beat stays on the clock.
- **Late messages:** a message rendered after its time is sent at once and counted. The count appears in the snapshot, and as a warning in the app.

**Threads and allocation:**
- **One SPSC queue per writer:** commands from the interface, and MIDI input from Core MIDI's thread.
- **Snapshots:** published about 60 times a second through a triple buffer.
- **No allocation in the real-time path.** A test runs two simulated minutes of process calls, commands, input, tempo changes, stop and play, and snapshot reads under an allocation counter.

**Loading scenes:**
- A scene is built on the interface thread while the transport is stopped.
- The real-time thread takes it at its next call.
- The engine it replaces is freed by the interface thread at the next load.

## Building on the Mac

**Command-line player:**

```
swift build -c release
.build/release/numerus-play presets/form_arc.json --seconds 60
.build/release/numerus-play presets/reich_phase.json --to "IAC" --measure
```

- **Listening:** to hear it, route the virtual source "Numerus" to a synth (GarageBand, Logic, a hardware synth), or name a destination with `--to`.
- **Measuring delivery:** `--measure` sends through the IAC Driver, receives the messages back, and reports how far from its timestamp each one arrived. Turn the IAC Driver on first, in Audio MIDI Setup → Window → Show MIDI Studio.
- **Wake-up lateness:** the player always reports the render thread's wake-up lateness and the count of late messages.

**The iPad app:**
- Open `apple/App/Numerus.xcodeproj`.
- To run on a device, choose a development team under Signing & Capabilities. The simulator needs no team.
- The app bundles the `presets` folder and lists every scene in it.
- It plays to the virtual source "Numerus" and to the destinations chosen in the Settings menu (network sessions and USB devices appear there).
- The audio background mode is on (`Info.plist`): iOS allows a virtual MIDI source only with it, and it keeps the sequencer playing when the app is in the background. iOS keeps a background-audio app running only while its audio runs, so the app's audio engine runs while the music plays, and while it follows clock in (waiting for Start), even with the preview sound off. It stops two seconds after the music does, so an idle app can be suspended.

**Narrow windows:** the pages are laid out for a window at least 1024 points wide (a 13-inch iPad in portrait). In a narrower one, the same layout is scaled down to fit, taps included: 82% on an 11-inch iPad in portrait, 73% on an iPad mini. Below 60% (half of a Split View), it scrolls sideways instead of shrinking further (`FitWidth`). `--width N` draws the window N points wide, to check the layout on the simulator.

**Preview sound:** "Preview sound" in the Settings menu (on by default, remembered) plays the music on a small synth inside the app (`PreviewSynth` in GenSeqKit), so it can be heard with no other synth set up.
- **The sound:** a sine with a little FM for the attack, decaying like a piano; 32 voices; each MIDI channel has its own place in the stereo field.
- **Its input:** the render thread hands it the same timed messages it sends over MIDI, through a lock-free ring.
- **Timing:** the audio thread plays each message at its time, to the sample, a constant delay behind the MIDI. The messages come only the lookahead (15 ms) ahead of their time, less than the output's latency and buffer. The delay starts at two buffers' length and grows whenever a note would be late; on the simulator it settles at 20 ms.
- **Mixing:** the audio session mixes with other apps (`.playback`, `.mixWithOthers`).
- **Turning it off:** turn it off when the MIDI goes to a synth of its own. A keyboard set to be heard "on this iPad" still sounds through it.

**MIDI clock out:** "Send MIDI clock" in the Settings menu (remembered) sends 24 clocks a quarter note to every destination and the virtual source, with Start on play and Stop on stop, in time with the notes as heard; a tempo change moves the clock with it, and a change of meter keeps it running. `gs_host_clock_out` is the C API.

**MIDI clock in:** "Follow MIDI clock in" in the Settings menu (remembered) follows clock from every source. Start plays from the top at the next clock, which is the downbeat. Continue plays on from the Song Position the sender gave (or from where Stop left it), the music being what the song has there: the song is played through in silence up to that point. Stop stops. Each clock's time sets the tempo, averaged over about ten clocks, and pulls the beat a quarter of the way to where the clocks say it is, so the notes stay with the sender's even as the tempo moves. While it follows, the tempo shows "clock in" and cannot be dragged. When the clocks stop for half a second, the tempo set before returns. Only the first downbeat is late, by up to one period of the render thread, because Start gives no warning. Do not send the app's own clock back to it (for example through the IAC Driver) while following. `gs_host_clock_in` is the C API. `numerus-play --follow` waits for a Start from any source.

**Recording:** the round button beside Play records everything sent, from the next bar line (or from Play), until it is pressed again. The recording becomes a type 1 MIDI file: a conductor track with the tempo and meter (and their changes) and a named track per voice, notes still sounding ended. Files go to Documents/Recordings, shown in Files under Numerus, and the app offers each one to share. The host records into a buffer made before recording starts (about half a million messages), so the real-time thread allocates nothing; `gs_host_record` and `gs_host_record_smf` are the C API.

**AUv3 plug-in:** the app carries a MIDI processor audio unit (`aumi`, "Numerus", manufacturer `Nmrs`, subtype `nmrs`) for AUM, Logic, Cubasis and other hosts. Its view lists the bundled scenes; choosing one while the host plays brings it in at the next bar line, as an edit does in the app. The host leads: its transport plays and stops the plug-in, and the music's time is the host's beat. From wherever the host starts, jumps or loops to, the plug-in plays what the song has there: it plays the song through in silence up to that point (the same music each time from the same seed), form and automation included, which takes a moment of the render thread's time far into a long song. Before beat 0 (a count-in) it waits for 0. The MIDI goes out through the host's MIDI output, to the sample. A host without a transport gets Play and Stop in the view instead. The nine macros are the plug-in's parameters: the host shows them, records and plays back their automation, and the view has a bar for each. MIDI sent into the plug-in reaches the voices that listen (Markov). The scene and the macros set are saved with the host's session. Underneath, `gs_host_process_block` renders exactly each render block on the host's sample clock, with event times as sample offsets; `PluginEngine` in GenSeqKit wraps it.

**The musician's scenes in the plug-in:** the app copies Documents/Scenes (which stays the original) into the App Group `group.studio.numerus` whenever its library changes, and the plug-in lists those scenes first, marked "mine". The entitlement is on for every build (`CODE_SIGN_ENTITLEMENTS` on both targets): a device build needs the App Group registered and on both App IDs, so that their provisioning profiles carry it (Signing & Capabilities → App Groups in Xcode, or Identifiers → App Groups on the developer site). Without it, the plug-in lists the bundled scenes only.

**The musician's pieces in the plug-in:** the app mirrors Documents/Pieces into the group's "Pieces" folder whenever its pieces change (`ComposeModel.sharePiecesWithPlugIn`), and the Library lists them first. Chosen, a piece is played whole: `ComposeModel.swift` and `Ensemble.swift` are compiled into the plug-in with `NUMERUS_PLUGIN` (which leaves out opening, saving and the app's model), and a `PiecePlayer` drives a `ComposeModel` against a hosted `Sequencer` (`Sequencer(hostedBy:)`: no CoreMIDI, no render thread of its own) as the app's Compose page does — players, sections, transitions, direction. The host's render thread only calls `Sequencer.renderBlock`, which gives the host's transport and sample clock to `gs_host_process_block` and sends the MIDI through the host's output; the main thread stays the engine's one command producer. The piece's file is saved with the host's session (`numerus.piece` in `fullState`), so a session reopens with the piece even if the app's copy has changed or gone. The view's Piece page shows the piece, tempo, bar and beat, key, the form in proportion (tap a section to go to it), Perform's four direction axes (Activity, Independence, Stability, Pace, as in the app; "As written" sets them back) and the players. Where the axes stand is saved with the session too (`numerus.direction`).

A new instance opens with a piece, not a scene: the piece last played in any instance (its name in the group's defaults, `plugin.lastPiece`), else the newest. With no pieces it shows the Library. A session's own state (a scene or a piece) replaces that when the host restores it, and a scene chosen in the Library takes the piece's place.

The view looks like the app: it shares the app's palette and type (`Theme.swift`) and its scene library (`PresetLibrary.swift`, which reads the scene files' comments as the app does). It has two pages:
- **Piece**, or **Scene** while a scene plays: for a scene, the app's header (scene, tempo from the host, bar and beat, key and chord), the form in proportion (tap a section to go to it), each voice's roll of what it played with its Mute button (tap its name for density and octave), and the nine macros as the app's faders (a handle for the setting, a dot for what the music hears, a ring for where the form takes it).
- **Library:** the musician's pieces, their own scenes and the bundled scenes, with key and tempo, and a search.

It is laid out 900 points wide and scaled to the host's window (down to 55%, then it scrolls sideways). What is set for the voices is saved with the host's session. `--show plugin` opens the app as a host of the plug-in (out of process, a transport at 100 BPM) showing its view, to check it on the simulator; `testPluginViewShots` takes its screenshots when `NUMERUS_SHOTS` is set. The view's requests are carried out by the render thread at its next block, so the engine's command queue keeps one producer. The macros the host sets (from its parameter thread or from automation on the render thread) are shared through atomic loads and stores (`genseq/atomic_c.h`), never locks.

Not yet in the plug-in: editing a scene or a piece (its players, its form), as the app does. `testPluginPlaysPiece` saves a piece in the app; the plug-in opens with it, plays it following the preview host's transport, moves an axis, and gives way to a scene chosen in the Library.

**Testing the app** (on a Mac, with an iPad simulator; `<sim>` is its id from `xcrun simctl list devices`):
- **Self-test:** `xcrun simctl launch --console-pty <sim> studio.numerus.Numerus --selftest | grep SELFTEST` runs the app's own functions below the interface (open a scene and play it, a voice's settings kept through stop and play, a recording as a MIDI file, the clock switches) and prints a line per check, then the preview sound (it plays the notes, at their time, unclipped; off, silent; the audio engine stops after the music), ending with the plug-in: found, loaded, rendered against a host's transport started mid-beat, its first note in that beat, its macro parameters.
- **UI test:** `xcodebuild test -project apple/App/Numerus.xcodeproj -scheme NumerusUITests -destination 'id=<sim>'` taps through the app stage by stage (Line, Arrange, Form, Perform, Library) from a fresh ensemble, checking after each edit that the music is still playing.

## Ableton Link (the app, from 1.1)

From Soniforma (commits e0d65bf, ae7a4d3), on Ableton's LinkKit 4.1.3 (`vendor/LinkKit`, Ableton Link SDK License
v2.0: not to be redistributed, never an in-app purchase, Ableton's UI guidelines followed).
- **The engine:** `gs_host_process_follow` puts the music's beat where a shared beat says (core/src/host.cpp;
  tests/unit/test_link_follow.cpp). `GenSeqKit/SharedBeat.swift`: `LinkFollower`, written against a `LinkSession`,
  is the render thread's leader (`Sequencer.lead(by:)`); while Link is enabled, Play, Stop and the tempo go to the
  session. Nine Swift tests against a simulated session (`swift test --filter AbletonLinkTests`).
- **The app:** `Numerus/AbletonLink.swift` over `ABLLink.h` (bridging header `Numerus/Numerus-Bridging-Header.h`),
  linked into the app target only; the plug-in follows its host, which is the Link peer. `AppModel` makes it with the
  sequencer. Settings → Ableton Link opens Ableton's pane. Perform's Tempo (`bpm · Link`) changes the session's
  tempo; a piece's or a section's tempo goes to the session only while no other app is in it. With Start Stop Sync
  the audio stays on in the background, so another app can start Numerus. UI test `testAbletonLink`.
- **On a device** it needs the multicast entitlement (`docs/MULTICAST_REQUEST.md`); the 1.1 steps are in
  `docs/APPSTORE.md`.

## Not yet

- **App Store:** see `docs/APPSTORE.md` (what is ready, what needs the developer account, a draft listing).
