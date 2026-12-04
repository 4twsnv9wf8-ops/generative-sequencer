# Phase 2: process engines

Phase 2 covers the following spec sections:
- isorhythm (§10);
- phasing (§11);
- additive and subtractive minimalism (§12);
- canon (§15);
- pendulum (§17).

Field-by-field reference: `docs/SCENE_FORMAT.md`. Tests: `tests/unit/test_phase2.cpp`.

## What each engine guarantees

**Isorhythm.**
- Color, talea and accents are three separate counters. Each advances only on what concerns it: color on sounding notes, talea on every event, accents on sounding notes.
- A rest in the talea therefore never consumes a color pitch.
- Accents are either on/off (`"x..x."`) or graded velocities (`[100, 60, 75, 60, 85]`).
- The texture realigns after the least common multiple of the cycle lengths. With 7 colors, a talea of 11 events (9 sounding) and 5 accents, the alignment period is long by design.

**Pendulum.**
- The state is a handful of integers: position, direction, hold count, amplitude, centre and swing count. It is saved and resumed exactly.
- The amplitude envelope and centre motion advance once per full period by default, or at every return to the centre with `"swing": "half"`.
- The swing stays inside the voice's range: turning points move in rather than folding notes by octaves.
- With `"timing": "pendulum"`, the time spent on a note grows with the square of its distance from the centre. This is integer arithmetic, so it is exact.

**Additive / subtractive.**
- Each stage is a whole pass of the phrase, repeated `repeats` times.
- The engine rebuilds the phrase from per-element counts, so every mode and order is a rule about those counts:
  - `expand` leaves absent elements out;
  - `reveal` keeps their time as rests;
  - `extend` raises repetition counts round by round (every element twice before any three times);
  - `fill` turns rests into copies of earlier notes.
- With `loop`, the complete phrase is heard for its full number of repeats before the process starts again.

**Canon.**
- Events mode imitates what the source actually played, including notes that a mutation, a Turing flip or an exception produced. It runs after the source within the same instant, so a delay of 0 is a true unison canon.
- Pattern mode realises one full period of the source pattern, from the point where both its pitch and rhythm cycles have wrapped (up to 128 steps). It reverses and scales that period, then plays it on its own clock. Retrograde and augmentation need the whole phrase in advance, so they exist only in this mode.
- Pitch transformation order: inversion, then diatonic interval, then transposition. Diatonic operations carry chromatic alterations: C♯ up a third in C major is E♯ (F), and C♯ mirrored about C is B.
- Every imitation carries a lineage count. Canons of canons are allowed, including cycles through delayed canons, and stop after 8 generations. A cycle of immediate (zero-delay) canons is refused when the scene loads.
- By default a canon follows the leader's performed timing, as a second player would by ear. Swing and timing offsets are therefore copied; humanisation will be too, once it exists. `"timing": "logical"` follows the written grid instead.
- Pending imitations (up to 256 per voice) are part of the saved state.

**Phasing.**
- Continuous phasing changes the voice clock's ratio from 1 to (D + s) / D for a transition of length D and shift s. The clock is re-anchored at each change, with no jump.
- Because time is integer, the voice arrives exactly s ahead at the end of the transition. Twelve transitions of one step on a twelve-step pattern return it to exact unison, not approximately.
- Smooth phasing (`"curve": "smooth"`) splits a transition into 32 constant-rate segments whose tempo difference follows a raised cosine: zero at both ends, greatest in the middle. The displacement table is integer, so the result is identical on every platform, and the segments' displacements add up to the shift exactly.
- Discrete phasing moves the play positions by whole steps without sounding them. Skipped steps are silent; their pattern positions advance as if played. A rewind (direction `behind`) moves them back.
- `copyOf` creates an identical second player. It shares the original's random streams, so even generated material is identical. The copy's own `phasing` is its only difference.

## Differences from the specification, and why

- **Discrete phasing shifts by whole steps.** A displacement of half a step has no position in the pattern to jump to. Use continuous phasing for sub-step offsets, or a finer `step`.
- **Retrograde and augmentation canons use pattern mode.** A canon that reverses notes as they happen would need to know the future. Pattern mode is refused for sources whose output is not a pattern (tintinnabuli, pendulum, other canons); use events mode for those.

## Presets

All are original material, written to demonstrate the principle rather than quote a work:
- `reich_phase`;
- `additive_motion`;
- `isorhythmic_study`;
- `glass_canon`;
- `modal_pendulum`;
- `euclidean_counterpoint`;
- `autonomous_chamber_ensemble`.

Five-minute renders are in `renders/`. Every preset is covered by the golden-hash, save/resume and determinism tests.
