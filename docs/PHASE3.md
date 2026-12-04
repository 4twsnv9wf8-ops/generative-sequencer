# Phase 3: harmony, voice leading and counterpoint

Phase 3 covers these spec sections:
- harmonic progression (§8);
- rule-weighted counterpoint (§20);
- chordal voice leading (§21);
- extended tintinnabuli: chord-following T-voices and random positions.

Field-by-field reference: `docs/SCENE_FORMAT.md`. Tests: `tests/unit/test_phase3.cpp`.

## What each part guarantees

**Harmonic timeline.**
- A scene `harmony` block changes the current chord, and optionally the key or mode, at harmonic-rhythm boundaries on the master clock. Every voice sees the same chord at the same instant.
- Seven modes:
  - a written progression, with per-chord durations, key and scale changes, pedals and optional looping;
  - a weighted transition table (a functional default, or your own 7 × 7 table), with extra weight for shared tones;
  - the cycle of fifths, by chord within the key or by key;
  - alternation with the relative major or minor;
  - slow modal drift: the tonic stays and the mode moves one step at a time along lydian … phrygian, changing one note per step;
  - common-tone motion;
  - static.
- Roman numerals follow the scale unless the numeral says otherwise. `iv` in a major key is the borrowed minor subdominant and `V` in a minor key the major dominant, built chromatically; `bVII`, `viiø7`, `IVsus4` and `vi9` also work.
- Tension adds sevenths to generated chords at random. It takes one draw per chord change, so the stream position never depends on the chord chosen.
- A key change from the interface (`SetHarmony`) moves the key of a running progression. The numerals continue in the new key.
- The timeline is part of the saved state: position, key, generated root, rhythm counter and random stream. A scene resumed mid-progression continues exactly.

**Voices following the harmony.**
- With a harmony, pattern voices follow the chord root by default. A pattern written over I moves to IV by the nearer way (up a fourth) and to V by the nearer way (down a fourth), then folds by octaves into the voice's range.
- `"chordFollow": "tones"` also weights chord tones up whenever pitches are chosen, the Turing Machine's register mapping included. In a test with equal degree weights, 82% of Turing notes land on chord tones, against 46% with `root`.
- Drones gain `chord` mode (the current chord, in range) and `bass` mode (the pedal, or else the root, as the nearest note in range). Common tones keep sounding through changes.

**Chords and voice leading.**
- The `chords` engine voices the current chord in 1–8 parts. Each new chord is found by exhaustive search over the nearest candidates for every voice, so the result is deterministic and, in practice, exact. The search stops after 4,000 nodes, so a chord change has a fixed worst-case cost in the audio thread. In 8,000 random chord changes of 4–8 voices, all but one matched the unbounded search.
- The score weighs, in this order of importance:
  - total movement;
  - completeness of the chord;
  - sensible doubling;
  - the spacing rule (close, open, spread);
  - the requested inversion;
  - held common tones;
  - parallel fifths and octaves;
  - crossing.
- Shared tones are held, not struck again. I → vi in four parts keeps C and E sounding.
- Each chord voice can have its own rhythm (`parts`), so a held progression can become an ostinato in which each chord tone has its own pattern.
- Alternative collections: shapes on the harmony's root (`seventh`, `add9`, `quartal`, …) or a custom list of intervals.

**Counterpoint.**
- A line written note by note against one to four sounding voices, by weighted rules. Every pitch in range and in the current scale (or chord) is scored on:
  - vertical consonance;
  - motion against the primary source (contrary favoured);
  - melodic interval;
  - recovery after a leap;
  - parallel, consecutive and hidden fifths and octaves;
  - runs of parallel thirds or sixths;
  - crossing and spacing;
  - dissonance treatment;
  - chord tones.
- `strictness` turns the rules from prohibitions (`strict`) into lighter and lighter preferences (`moderate`, `loose`, `free`). If no pitch satisfies the rules, they are relaxed in steps rather than dropped, so a note is always found.
- Rhythm:
  - against the source, one to four notes per source note (first, second and third species ratios);
  - or the voice's own rhythm, choosing each note against whatever the sources are sounding.
- Measured over 768 notes of strict first species against a random cantus:
  - one dissonance, where no consonance was reachable;
  - no parallel perfect intervals;
  - no forbidden leaps;
  - three crossings, all fallbacks.
- Strict third species: 251 passing tones in 1,520 notes, every one approached and left by step.
- Dissonance rises with each strictness level: 0, 13, 149 and 399 per thousand notes.
- `choice` 0 always takes the best-scoring note, so the same cantus gives the same line under any seed.

**Extended tintinnabuli** (not Pärt's practice; requires `"extended": true`):
- `"triad": "chord"`: the T-voice takes its pitches from the harmony's current chord.
- `"order": "random"`: each T-note takes a position at random from the list instead of cycling.

The strict tintinnabuli engine is unchanged.

## What the counterpoint engine is not

The spec asks not to claim comprehensive historical species counterpoint unless a sufficiently complete rule system exists. This engine does not have one, and these are not implemented:
- **Suspensions (fourth species):** preparation, dissonant suspension, resolution down by step.
- **Cambiata, nota cambiata, échappée and other figures:** only passing and neighbour motion by step.
- **Cadence formulas:** the engine does not know where a phrase will end.
- **Planning a whole line:** each note is chosen from what has already sounded. A real contrapuntist plans the climax, the range and the approach to the final.
- **Passing tones before an unknown note:** a weak-beat note just before the next source note cannot know what that note will be. Strict writing therefore allows dissonance only between notes against the same source note (third species). Moderate and loose accept the risk, and occasionally leave such a passing tone by leap.

It is a stylistic generator that keeps the main rules of two-voice writing, not a teaching tool that guarantees textbook exercises.

## Phase 3.1: performance controls (v0.3.1)

- **Counterpoint opening:** `opening` chooses where the line must open on a perfect consonance: `composition` (default, the first note only), `cycle`, or `none`. Where it applies it is enforced, not just preferred.
- **Following the harmony:** global and per voice. `root` (default), `tones`, `key` (keeps its shape over changing chords) and `fixed` (keeps its own tonal centre through everything, for pedals and independent layers). It can be changed live. Making `root` the universal default changed no existing preset's output.
- **Live harmony:** advance, select a chord, hold, resume, resolve (V7–I), tension, rate and key/scale, quantised to now, beat, bar, chord change or phrase. See `docs/LIVE_CONTROL.md`.
- **Chord symbols:** accidentals are now measured from the major scale, as is conventional, so `bVII` in E minor is D, not C♯.

## Also fixed in this phase

- A mutation of velocity drew two random numbers in one expression. C++ does not fix the order of those draws, so GCC and Clang could produce different music from the same seed. The draws are now sequenced, and GCC and Clang give identical results.
- The test binary's allocation counter now also replaces the nothrow `operator new`, which AddressSanitizer flagged.

## Presets

All are original material, written to demonstrate the principle rather than quote a work:
- `chorale_progression`: a written progression in four voice-led parts, with a borrowed iv, a dominant pedal, a turn to D minor and back; a root bass; a descant on chord tones;
- `functional_drift`: weighted functional harmony as a felted-piano ostinato, each chord tone with its own rhythm;
- `species_counterpoint`: a cantus firmus in D dorian with a strict first-species line above and a third-species line below;
- `modal_drift_chorale`: a G tonic drifting through the modes under spread chords, an isorhythmic tenor and a free counterpoint with its own rhythm;
- `tintinnabuli_harmony`: extended tintinnabuli on a common-tone progression over a tonic pedal.

Five-minute renders are in `renders/`. Every preset is covered by the golden-hash, save/resume and determinism tests.
