# Numerus

Numerus is a generative MIDI instrument for iPad (`docs/ARCHITECTURE.md`). This repository holds its platform-independent C++20 engine, `genseq`, and the Apple layer: the app, and a player for the Mac (`docs/APPLE.md`). The engine itself contains no interface code and no Apple-specific code. It builds and runs its tests on Linux, macOS, and later the iPad app and dedicated hardware.

![The Performance page on iPad, scene "An Arc"](docs/screenshots/performance.jpg)

## Status: automation, long form, Markov chains, cellular automata, recording and preset variants complete; Satie addendum (Gravity, chromaticism, motifs, Satie modes) complete; Phase 5c (scene transitions) complete; earlier phases tagged `v0.1.0-phase1`, `v0.2.1-phase2`, `v0.3.1-phase3`, `v0.4.0-phase4`, `v0.5.0-phase5a`, `v0.5.1-phase5b`

| Area | State |
|---|---|
| Exact musical time, per-voice clock ratios (continuous phasing), tempo map | done |
| Reproducible randomness with a separate stream per voice and purpose | done |
| 55 scales, including all 7 Messiaen modes (2/3/4/6/6/6/6 transpositions), custom scales | done |
| Weighting presets by function, tension, resolution, melodic constraints | done |
| Pattern references to scale degrees with five harmonic remapping policies | done |
| Layered patterns with independent lengths; pattern memory with undo, restore and snapshots; step and layer locks | done |
| Mutation scheduling (step, cycle, every N bars, or triggered by another voice) | done |
| Engines: step patterns, Turing Machine (authentic and pattern-memory modes), Euclidean, drone, tintinnabuli melody and tintinnabuli voice | done |
| Voice dependency graph: ordering, loop rejection, mutation connections | done |
| Note ownership (retrigger, merge, steal), panic, voice flush, harmonic changes quantised to the bar | done |
| Scene files, runtime save and exact resume, Standard MIDI File export | done |
| Command queue for the future interface | done |
| Isorhythm: independent color, talea and accent cycles; rotation; Euclidean taleas; borrowed layers; augmentation | done |
| Pendulum: sides, stride, holds, five amplitude envelopes, moving centre, pendulum timing | done |
| Additive and subtractive processes: expand, reveal, extend, fill; six orders; four processes; per-stage repeats | done |
| Canon: delayed imitation (transposition, diatonic interval, chromatic and diatonic inversion, event offset, partial, probability); pattern canons with retrograde and augmentation; bounded cycles | done |
| Phasing: exact continuous and discrete displacement with stabilise, continue, return and cycle | done |
| Harmonic timeline: written progressions (borrowed and chromatic chords, key changes, pedals), weighted functional transitions, cycle of fifths, relative major/minor, modal drift, common-tone motion | done |
| Voices following the harmony (chord root, chord tones), chord and bass drones | done |
| Chords engine: exact voice leading in up to 8 parts, inversions, spacing, held common tones, per-voice rhythms | done |
| Counterpoint engine: rule-weighted lines against up to 4 voices, four strictness levels, first/second/third species ratios or own rhythm (not full historical species counterpoint; see `docs/PHASE3.md`) | done |
| Extended tintinnabuli: chord-following T-voice, random positions | done |
| Live harmony: advance, select, hold, resume, resolve, tension, rate, key; quantised to now, beat, bar, chord or phrase; per-voice follow modes (root, tones, key, fixed). See `docs/LIVE_CONTROL.md` | done |
| Humanisation (timing with drift, velocity, gate) on its own random stream; output latency so notes may fall early | done |
| Ratchets: written in the rhythm (2–8) or generated, with spacing and velocity ramp | done |
| Modulation: LFO, random and envelope sources as functions of time; 64-slot matrix; parameters applied at step, bar, cycle or chord; strictness guard | done |
| Nine macros (Memory, Density, Complexity, Evolution, Tension, Space, Motion; Phrase length and Resolution for Satie), live | done |
| Delay model and occupancy map; delay-aware density and pitch; MIDI echo voices (decay, scale transposition, probability, marked echoes). See `docs/PHASE4.md` | done |
| Controller output: CC, 14-bit CC, pitch bend and channel pressure from any modulation source or macro, with per-lane and per-port rate limits. See `docs/SCENE_FORMAT.md` | done |
| Live MIDI input: live voices followed by tintinnabuli, counterpoint, canon and echo voices; chords and keys from the keyboard; controller bindings with soft takeover; CC learn; pads and pedal. See `docs/PHASE5.md` | done |
| Scene transitions: voices paired by id; performance values interpolated along a curve; structure switched at each voice's own cycle; voices only in one scene fade out or in; identical voices play on untouched; exact resume mid-transition. See `docs/PHASE5.md` | done |
| Satie addendum: Harmonic Gravity; contextual chromaticism (target-first ornaments, six modes, tension budget); motif engine (memory, eight developments, return, lock, answering chords); Gymnopédie, Gnossienne, Sarabande and Ogive presets; acceptance renders; motif forms, intros and textures; stable extensions; calibration against the source reference pack (`docs/SATIE_CALIBRATION.md`). See `docs/SATIE.md` | done |
| Markov chains: pitch (order 1–2) and rhythm learned from written phrases, a MIDI file, or a voice as it plays (a live keyboard included); change and novelty; live learn, listen, forget. See `docs/MARKOV.md` | done |
| Cellular automata: elementary (Wolfram rules, neighbourhood → degree) and Life-like grids (columns as chords); generations per cycle; reseeding when the world dies or repeats. See `docs/CELLULAR.md` | done |
| Recording into pattern memory: what a voice sounded (a take, a live voice) becomes a step pattern with chords, ties and alterations; recall undoes it | done |
| Long form: sections that move macros along a curve, bring voices in and out and change key; loop, hold or stop; the hand overrides a macro until the next section. See `docs/FORM.md` | done |
| Apple layer: real-time host (host time ↔ musical time, lookahead, snapshots) with a C API; Swift package with Core MIDI output and input and a real-time thread; `numerus-play` for the Mac; the iPad app, Numerus (SwiftUI): a piece made stage by stage (Line, Arrange, Form, Perform), its changes applied at the bar line, saving pieces, recording to MIDI files, MIDI clock out and in, and an AUv3 MIDI plug-in. See `docs/APPLE.md` | runs on the iPad; checked by a self-test and UI tests on the simulator |
| Pulse: a steady player of up to three layers, each on its own division of the beat (eighths to septuplets, quarters to halves), with a figure, accent cycle and breath (a drawn modulation shape on loudness, length or a controller: CC 11, CC 2, CC 7 or pressure); layers offset by pulses or interlocked; a full-screen surface of rings to draw the breath on; held through every section unless switched off; steady voices that density, swing, humanising and mutation never reach. See `docs/PULSE.md` | done |
| Automation: record the hand's macro moves for N bars and loop them; written lanes of different lengths; the hand overrides until the loop comes round. See `docs/AUTOMATION.md` | done |
| Macro modulation: an LFO or random modulator on every macro, around where the hand, automation or form sets it. See `docs/MACRO_MODULATION.md` | done |
| Preset variants (`basedOn` + merge patch), saving a variant, adding one scene's voices to another (`docs/SCENE_FORMAT.md`) | done |
| Tintinnabuli rules classified by evidence (source-supported, work-specific, engine convention, unresolved), with independent fixtures from the research briefing and Algo Pärt | done; open historical questions listed in `docs/TINTINNABULI.md` |

## Build and test

```sh
cmake -S . -B build -G Ninja      # or omit -G Ninja
cmake --build build
./build/genseq-tests              # 354 test cases
```

The tests have been run with GCC 13 and 14, with Apple clang 21, and under GCC's AddressSanitizer and UBSan. All produce identical output.

## Listen to a scene

```sh
./build/genseq-render presets/frahm_ostinato.json --minutes 5 -o out.mid --log out.txt
```

Options:

| Option | Effect |
|---|---|
| `--bars N` | Render N bars instead of a duration in minutes |
| `--seed S` | Override the scene's seed |
| `--state file.json` | Write the runtime state at the end |
| `--ppq 6720` | Export at the engine's exact resolution (default 960) |
| `--performance file.json` | Send commands, and play input notes and controllers, at given times (see `docs/LIVE_CONTROL.md`). A played scene such as `live_tintinnabuli` is silent without one. |

The `.mid` file has one track per voice, each on its configured channel. Open it in any DAW and assign instruments. The `.txt` log lists every event by bar and beat.

Pre-rendered five-minute examples are in `renders/` (MIDI only). `tools/render-all.sh [build/genseq-render]` renders them all again from their scenes, with an event log beside each; run it after a change to the engine. The logs are not kept in the repository.

To hear a render without a DAW, `python3 tools/render-audio/render_audio.py renders/reich_phase.mid -o reich_phase.m4a` makes an audio file with a simple preview synthesiser (needs numpy and ffmpeg). It is a listening aid only; the instrument's own sound is whatever the MIDI drives. For a scene with a `delay` block, add the delay to the preview so its echoes can be heard: `--delay 468.75 --feedback 0.45 --level 0.65 --delay-channels 1,2` (delay time in ms).

## Layout

```
core/include/genseq/   public headers   (util, time, random, pitch, pattern, voice, midi, engine, json, scene)
core/src/              implementation
tools/genseq-render/   offline renderer
tools/render-audio/    preview synthesiser: .mid → .m4a / .wav
tools/render-all.sh    renders every example in renders/ again (MIDI and event logs)
tools/satie/           Satie measurements: metrics (render logs), score_profile (MIDI / MusicXML scores and renders), acceptance renders
tests/unit/            test suite; tests/golden/ holds reference hashes of preset output
presets/               factory scenes
docs/                  ARCHITECTURE, SCENE_FORMAT, SCALES, TINTINNABULI, PHASE2–5, SATIE, MARKOV, CELLULAR, LIVE_CONTROL
```

When an intentional change alters what a preset generates, run `GENSEQ_UPDATE_GOLDEN=1 ./build/genseq-tests golden` to accept the new reference output.
