# Phase 5: MIDI in and out beyond notes

Phase 5 connects the engine to the rest of a MIDI setup: it sends controllers (5a), listens to a keyboard, pads and knobs (5b), and moves from one scene to another while playing (5c).

Field-by-field reference: `docs/SCENE_FORMAT.md`. Live control: `docs/LIVE_CONTROL.md`. Tests: `tests/unit/test_phase5.cpp` (output), `tests/unit/test_phase5b.cpp` (input) and `tests/unit/test_phase5c.cpp` (transitions).

## 5a: controller output

- Up to 32 lanes, each sending a modulation source or a macro as CC, 14-bit CC, pitch bend or channel pressure.
- A lane sends only when its value changes and at most `rate` values a second. Each port is limited to `ccRate` controller messages a second (room for notes on a DIN cable); lanes sharing a port take turns.
- At one instant controllers go out before notes. A lane bound to a voice uses its port and channel and is silent while the voice is muted.

## 5b: live input

### What it does

- **Live voices** play what comes in on a channel or keyboard range, optionally pulled to the scale or chord, and publish it to the voice graph. Tintinnabuli, counterpoint, canon and echo voices follow a player as they follow a generated voice.
- **Keyboard harmony** reads chords from held notes and sets the harmony (or the key) at the next quantise point.
- **Controller bindings** move macros, harmonic tension and rate, Turing knobs, or hold the harmony; with soft takeover; and can be learned.
- **Pads** advance, hold, sustain and resolve the harmony, and mutate, undo or capture a voice.

### Guarantees

**Timing and determinism**
- Input is read at the start of each render, sorted by time (stably), and acted on at its time before anything else at that instant. Input stamped in the past acts at once; nothing is ever placed before the current time.
- Given the same input at the same times, the output is identical. The engine's random streams are untouched by input except where input causes a generated event (a mutation from a pad, an echo's repeat probability), exactly as a generated note would.
- Render stays allocation-free with input, bindings, learning and pads in use (tested over 64 bars).

**Held notes**
- A played note is published with no end; its release is a separate event. A T-voice holding an answer lets go when that source note is released — not when an earlier note is released late in legato playing.
- A canon or echo of a played note uses its own voice's note length, since the played length is not known when it starts.
- Stop, panic and mute release every note sounding for a live voice; the note-off that later arrives from the keyboard does nothing.
- A test plays a 14-bar input performance with held and overlapping notes and checks that every note started on the live, T- and echo channels also ends.

**Chord recognition**
- Templates for triads, suspended and power chords, sixths, add9, all common sevenths and ninths; the lowest note is preferred as the root, a missing fifth is allowed.
- The result is a chord symbol in the current key, so diatonic chords stay diatonic (other voices see "ii7", not a chromatic set) and chromatic ones are named relative to the key (♭VII, VI in minor). A played seventh is kept even where the scale's own seventh differs.
- A played chord replaces the one waiting; a note arriving within the gather time after a chord took effect corrects it at once.
- The progression is not advanced by a played chord; with `holdTimeline` the timeline waits until resumed.

**Soft takeover**
- A bound controller is ignored until it comes within one step (1/64 of its range) of the target's current value or passes through it. After that it follows. Bindings written with `"pickup": false` act at once.

**Resumption**
- Notes held on the input (and what they sound as), input waiting for its time, the keyboard harmony's held notes and waiting chord, every binding (learned ones included, with its pickup state), and the learning state are saved. A test saves mid-performance with notes held, a chord waiting and a controller not yet caught, and checks that the resumed engine continues identically.

### Not in this phase

- Recording played material into a voice's pattern memory, and building Markov material from it (ARCHITECTURE §12.6). The input path is in place; these are additions on top of it.
- MIDI clock in and out, and MPE. They belong with the platform layer, which owns the transport.

### Demo

`presets/live_tintinnabuli.json` with `presets/performances/live_tintinnabuli_player.json` (a scripted right-hand melody and left-hand chords): the T-voice answers each melody note from the chord the left hand holds, the echo climbs through the scale, and the pad and bass follow the left hand's chords at the bar lines.

## 5c: scene transitions

### What it does

A transition takes the playing scene to another over a number of bars without stopping. Voices are paired by `id`:

| Voice is… | What happens |
|---|---|
| in both scenes, written identically | It plays on untouched: same pattern, same position, same random streams. Its note-for-note output is what it would have been with no transition. |
| in both scenes, written differently | Performance values (density, velocity offset, gate, swing, humanisation amount) move from the old values to the new ones over the whole transition, along the curve. Its pattern, engine, scale and other structure change once, at the switch point; a voice that runs its own pattern (steps, Turing, Euclidean, drone, tintinnabuli melody, pendulum, additive, chords, isorhythm with its own cycles) waits for the start of its own next cycle after the switch, so a phrase is never cut in half. Voices that follow another voice switch at the switch point. |
| only in the playing scene | Fades out between the start and the switch point (velocity and density together), then leaves. |
| only in the target scene | Arrives at the switch point and fades in until the end. |

The macros also move along the curve, from the switch point to the end. At the switch point the target's harmony (timeline, key, progression), modulation sources and routes, controller lanes, input bindings and voice graph take over. Every rewritten voice pushes its old pattern onto its snapshots, so nothing is lost.

### Timing

- **Start**: the next quantise point after the command (`now`, `beat`, `bar`, `chord`, `phrase`), or with `align` the next multiple of that many bars counted from the beginning.
- **Switch point**: `switch` (0–1) of the way through, rounded down to a bar. `switch: 0` changes structure at once; `switch: 1` at the very end.
- **End**: `bars` after the start (0–256). A voice still waiting for its cycle at the end switches there.
- **Curve**: `smooth` (eased at both ends) or `linear`.

### Limits

- The meter must be the same: a change of beats per bar needs a fresh start. The tempo belongs to the transport (the host or the platform layer), not to the scene, and is not changed by a transition.
- One transition at a time. A second can be prepared once the first has ended.
- The output latency stays as the first scene set it.

### For the platform layer

`Engine::prepareTransition(scene, config)` builds the target from a parsed scene. It allocates, so it runs on a worker thread, never the audio thread; the target's voices go into slots the playing scene is not using. The interface then sends `cmdBeginTransition()`. From then on the transition runs inside `render` without allocating, moving any voice or copying any pattern (tested over a whole transition). `transitionPhase()` reports 0 (none), 1 (fading out and interpolating), 2 (after the switch) and `transitionStart/Switch/End()` the times, for the interface to draw.

### Guarantees

- Deterministic: the same scenes, transition and input give identical output.
- Every note started is ended, including notes held by voices that leave and by live voices that switch.
- A transition saved at any point (before it starts, during the fade, at the switch, after it) resumes exactly, provided the same target scene has been prepared first. A test cuts at four points and compares the rest of the performance note for note.

### Demo

`presets/performances/breathing_ensemble_transitions.json` takes `presets/breathing_ensemble.json` to `presets/breathing_night.json` over eight bars starting at bar 9 and back over four starting at bar 33: kick and pulse fade out over bars 9–12, the bell fades in over bars 13–16, the bass and melody change at the start of their own cycles, and the chords, written identically in both, play straight through.
