# Variation: architecture review and plan

This note answers the review questions from the brief "Interactive Variation and Musical Direction". It is
based on the engine as it stands (`core/include/genseq/pattern.hpp`, `voice.hpp`, `src/engines.cpp`,
`src/engine.cpp`, `src/host.cpp`). It ends with the design that builds on it and the order of work.

The brief names three ways the music changes:

| | Who | Today |
|---|---|---|
| **Evolution** | the engine, by itself | mutation (`MutationConfig`), Turing knob, Markov change, cellular generations, motif development |
| **Variation** | the musician, on demand | one button: "Mutate now" (one random step change) |
| **Editing** | the musician, by hand | the voice's definition in the editor; step and layer locks |

Variation is the part that is missing.

## 1. Transformations the engine already has

**Pattern memory, for every patterned voice** (`PatternMemory`):
- Five layers per pattern: pitch, rhythm, velocity, articulation (gate) and probability. Each layer has its own length.
- A lock for each step and a lock for each whole layer.
- `original` and `current` patterns.
- Undo: 256 deltas of at most 8 step changes each.
- Restore the original, which saves a snapshot first.
- Capture and recall of 32 snapshots.
- Every pitch is a scale degree relative to the harmony it was written in. Harmony therefore applies when a note plays, not when it is stored.

**Mutation** (`mutateVoice`): one random change to one unlocked step, weighted by `wPitch`, `wOctave`, `wRhythm` and `wVelocity`.
- *Pitch:* a neighbouring degree within `magnitude`. It is weighted by the voice's degree weights and by closeness, leans toward stable degrees under Resolution, and toward the anchor under Gravity.
- *Octave:* up or down, staying within the range.
- *Rhythm:* trigger ↔ rest.
- *Velocity:* ±4 to 16.
- It is musically informed, but there is no control over how much changes or where.

**Turing (as built):**
- one bit flipped (a flip log makes it undoable);
- rotate, invert, the knob, a lock for each bit;
- back to the first register.

**Engine-specific:**
- *Motif:* ten developments (Repeat, Transpose, Augment, Diminish, Extend, Fragment, Ornament, Invert, Modal, Reharmonize). It can return to the original at the next phrase, or be locked.
- *Canon:* interval, transposition, diatonic or chromatic inversion, retrograde, augmentation.
- *Euclidean:* pulses, changed at the cycle boundary.
- *Markov:* forget, clear, learn, listen.
- *Cellular:* reseed.
- *Additive:* stages.
- *Pendulum:* centre and amplitude.

**Helpers available to reuse:**
- `diatonicShift` and `diatonicMirror` (move and mirror within the scale);
- `rotateLayer`;
- `stabilityRankOfInterval`, `gravityLevel` and `gravityLogit`;
- `recordPatternWindow` (notes → pattern);
- `OrnamentCommit` (writes ornaments into steps).

**Missing:**
- Choosing how many events change, and how strongly.
- Choosing which lanes change, for more than one step at a time.
- Several operations: reverse, an inversion of the pattern itself, simplify, elaborate, accent displacement, answering phrases.
- Redo.
- Timing: "Mutate now" always lands on the next step.
- Separate histories: a musician's Undo currently also undoes the engine's own mutations, because both share one undo stack.

## 2. Engines with patterns that can be edited

The **pattern stays** in these engines; a variation written into it persists:

| Engine | Notes |
|---|---|
| Steps | all five layers |
| Euclidean | pitch, velocity, gate, probability; the rhythm comes from E(k, n) (vary pulses and rotation instead) |
| Isorhythm | color (pitch) and talea (rhythm) live in the pattern |
| Turing, pattern-memory mode | all layers |
| Markov with change = 0 | the loop is a pattern; with change > 0 it is redrawn, so vary the model instead (§3) |

The **pattern is rewritten by the process**, so a variation written into it would be overwritten:

| Engine | What rewrites it |
|---|---|
| Turing (as built) | the register, at every step; only locked steps keep their notes |
| Cellular | the generation |
| Additive | the stage |
| Motif | the phrase |
| Pendulum | the swing |
| Drone, Chords | the harmony |

## 3. Engines that need their rule or source varied

| Engine | What a variation changes |
|---|---|
| Turing (as built) | the register: flip k bits (k from extent), rotate, invert, reverse the bits, a new register. Locked bits stay. |
| Motif | `motifCur`, by one of its own developments, chosen by extent and intensity; "original" already exists |
| Markov | the loop's events, drawn again from the model (k events); or regenerate all |
| Cellular | the current generation (flip k cells) or a reseed |
| Pendulum | centre, amplitude, envelope |
| Additive | the order, or the next stage |
| Tintinnabuli melody | the phrase lengths, the mode cycle |
| Chords, Drone | the voicing (spread, inversion), the shape, the tension |
| Counterpoint (own rhythm) | its choice stream (a new line under the same rules) |

The derived voices are described in §6.

## 4. Interaction with evolution, automation, modulation and harmony

**Evolution:**
- Mutation writes into the same pattern memory. A variation and an evolution step are both edits to `current`. The question is only what Undo means.
- Plan: the musician's history (variations, edits) is kept apart from the engine's evolution. Undo steps through what the musician did.
- Protection uses the existing step and layer locks, so evolution respects protected notes too. That is already the case.
- "Freeze evolution" is a live switch for each voice. While it is on, the mutation boundary is skipped and its random draw still advances, so un-freezing doesn't shift what follows.
- "Vary from a protected reference": a slot (§5) is marked as the reference. A variation then starts from it instead of from `current`, so variations don't drift by piling on top of each other.

**Automation and modulation:**
- These move performance values (`ModBase`: density, velocity, gate scale, swing, octave, knob, etc.), never the pattern.
- Variation changes the pattern, never `ModBase`. The two stack without interfering.
- The Turing knob's modulation still governs the register's own evolution after a variation.

**Harmony:**
- Patterns hold scale degrees, which are realized against the current chord as each note plays. A varied pattern therefore follows key changes, chord following and Fixed exactly like the original.
- Pitch variation uses `mutatePitch`'s weighting, extended with:
  - chord tones on strong beats (from the voice's current `ctx`);
  - Gravity, Resolution and degree weights;
  - the voice's range.
- Chromaticism stays a performance layer (ornaments over what plays). Variation of ornaments goes through the written-ornament field (`WrittenOrn`).

## 5. Capturing and restoring state

- **Pattern:** a `Pattern` is fixed-size (FixedVector and std::array; about 12 KB), so it is copied without allocating. A whole-pattern snapshot is the simplest undo unit for a variation that changes many steps. The 8-entry `Delta` is too small for "all".
- **Random streams:** `Rng` is counter-based (`key_`, `counter_`). Copying it captures it exactly; restoring it replays the same future.
- **Engine state** that must be captured besides the pattern:
  - Turing: `reg`, `regInitial`, the flip log;
  - Motif: `motifCur`, `motifPhrase`, `motifVariant`;
  - Markov: `mkGen` history;
  - Cellular: `caRows` and `caGen`;
  - Pendulum: centre and amplitude.
- Plan: one `VarState` per voice holding the Pattern plus a small union of these. It holds:
  - an undo and redo ring (16 deep);
  - four slots (A–D) for temporary keeping;
  - the reference slot.
  All are preallocated in the voice: about 16 voices × 22 × 12 KB ≈ 4 MB, allocated when the scene loads.
- **Restarts:**
  - Today, Stop then Play rebuilds every pattern from the scene, so any variation or mutation is lost.
  - Plan: the host keeps the voice's varied pattern, as it keeps the hand's knob settings (`EngineHost::remember` and `reapply`), and writes it back after a restart.
  - "Capture permanently" writes it into the scene on Save, through the existing `withPattern`.

## 6. Dependent voices

These voices derive their notes from a source as it plays:
- Tintinnabuli;
- Canon (events);
- Echo;
- Counterpoint against a source;
- Isorhythm with `colorFrom` / `taleaFrom` (it reads the source's current pattern at every step);
- Markov learning from a source.

So when the source is varied, they recalculate automatically. Nothing is needed there.

Canon in pattern mode copies the source's pattern:
- with `live` on, it refreshes at every cycle;
- with `live` off, it must be derived again when its source is varied. The engine does that when the variation lands.

A Variation button on a derived voice:
- varies the rule (tintinnabuli position, canon interval and delay, echo transposition, counterpoint choice);
- with "Vary the source", it forwards to the source, and the derived voice follows.

## 7. Real-time safety

- Everything runs on the engine's real-time thread, through the existing command queue:
  - no allocation (states preallocated);
  - no strings, no locks;
  - each operation is O(steps), at most 128.
- **Timing:** a variation is scheduled like a harmony action (`hactions_`). The command stores the operation and an apply time:
  - the next step;
  - the next beat;
  - the next bar;
  - the end of the voice's cycle;
  - the next phrase (the scene's phrase length).
- **Applying a variation:**
  - It lands between steps.
  - Notes already sounding keep their note-off, so nothing hangs.
  - Play positions don't move, so the voice continues where it was.
- **Pending variations:** each is shown in the state the interface already reads every frame (a "pending" flag and its time).
- **Random stream:** a variation draws from its own stream (`rVary`), never from evolution's, so pressing Vary doesn't shift what evolution would do.

## The design

**One command:** `Vary`, with:
- **operation:** vary, regenerate, rotate, reverse, invert, transpose, simplify, elaborate, displace accents;
- **targets:** a mask of pitch, rhythm, velocity, gate, octave, probability;
- **extent:** one, a few, half, most, all;
- **intensity:** 0–1000;
- **when:** step, beat, bar, cycle or phrase.

Each engine supplies a `vary(Voice&, const VarySpec&)`. Patterned engines share one implementation over the layers. Rule engines (Turing as built, Motif, Markov, Cellular) have their own.

**Memory commands:**
- undo, redo, original;
- store slot n, recall slot n (quantized);
- set reference, clear reference;
- freeze evolution on or off.

**Interface:**
- A **Vary** button per voice, on the Performance page's voice row and on the voice page. A tap applies the voice's last settings at the next bar.
- On the voice page, a Variation section:
  - an Extent row and an Intensity slider;
  - target chips and the operation;
  - When;
  - Undo, Redo, Original;
  - Freeze;
  - slots A–D.
- The button shows a ring while a variation is pending.
- A global Vary comes later.

## Order of work

1. **Engine core:**
   - `VarySpec`, the per-voice `VarState`, and the commands;
   - patterned engines (Steps, Euclidean, Isorhythm, Turing pattern-memory) and the Turing register;
   - quantized timing, undo, redo, original, slots, freeze;
   - unit tests;
   - the C API.
2. **Interface:** the Vary button on the Performance and voice pages; the Variation section; the pending indicator.
3. **Persistence:** keep variations through Stop and Play; Capture writes the pattern into the scene.
4. **Rule engines:** Motif, Markov, Cellular, Pendulum, Chords; then derived voices' rules and "vary the source".
5. **Further operations:** answering phrases and motif development across voices; a global Variation button.

## Status

Done (phases 1 and 2):

**Engine:** `core/include/genseq/variation.hpp` and `core/src/variation.cpp`.
- Nine operations, six lanes, five extents, intensity.
- Landing at the next step, beat, bar, cycle or phrase.
- The musician's own undo and redo (12 deep), back to the original, slots A–D, the reference, freezing.
- Protected steps and lanes are respected.
- A Turing Machine's register is varied in place. When it is put back, it resumes in time.
- A canon in pattern mode follows its varied source.
- Tests: `tests/unit/test_variation.cpp`.

**C API:** `gs_host_voice_vary`, `gs_host_voice_vary_memory`, and new `gs_voice_state` fields.

**App:**
- A **Vary** button on each voice row of the Performance page. It fills while a variation waits. A long press offers undo, original and the settings.
- The voice page's **Variation** section; it replaces the old "Mutate now" row.
- UI test: `testVariation`.

Freezing covers mutation and the Turing register. Markov redraws, cellular generations and motif development are not frozen yet.

Not yet:
- Variations do not survive Stop then Play (the scene is rebuilt), nor a session save.
- Saving a scene does not write varied patterns into it.
- Rule engines (Motif, Markov model, Cellular, Pendulum, Chords) and derived voices' rules.
- A global Vary.
