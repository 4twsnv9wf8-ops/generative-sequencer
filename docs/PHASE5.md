# Phase 5: MIDI in and out beyond notes

Phase 5 connects the engine to the rest of a MIDI setup: it sends controllers (5a) and listens to a keyboard, pads and knobs (5b).

Field-by-field reference: `docs/SCENE_FORMAT.md`. Live control: `docs/LIVE_CONTROL.md`. Tests: `tests/unit/test_phase5.cpp` (output) and `tests/unit/test_phase5b.cpp` (input).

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
