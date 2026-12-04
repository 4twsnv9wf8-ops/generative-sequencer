# Tintinnabuli: rules as implemented

**Verification status: not yet checked against the primary sources.** This build environment could not reach arvopart.ee, and Hillier's *Arvo Pärt* (OUP 1997) was not available. The rules below come from my understanding of the technique. Every point that might be disputed is a setting, so a correction changes a default rather than the architecture. Before calling the traditional mode "verified", check each numbered rule against:

- Arvo Pärt Centre: *Formal Algorithms of Tintinnabuli in Arvo Pärt's Music*
- Arvo Pärt Centre: *Characteristics of the Compositional Process in Arvo Pärt's Tintinnabuli Technique*
- Arvo Pärt Centre: *The Journey to the Formula of Summa*
- Paul Hillier, *Arvo Pärt*, chapters on tintinnabuli

Record each confirmation or correction (page or section) next to the rule it concerns.

## Definitions

- **M-voice:** a sequence of actual sounding pitches, taken from any voice (`engine: "tintinnabuli-melody"`, a Turing Machine, a step pattern, and later live MIDI input).
- **Triad:** a pitch-class set. In the **traditional** mode it is a major or minor triad that is fixed for the whole scene (`triadTonic` defaults to the scene tonic, and later harmonic changes do not move it).
- **Position k:** one of ±1, ±2, ±3. A positive k is *superior* (above the M-pitch), a negative k is *inferior* (below it).

## Rules (traditional mode)

1. **T-pitch.** For an M-pitch *m*, list every MIDI pitch whose pitch class belongs to the triad, in ascending order. Position +k is the k-th of those pitches strictly above *m*; position −k is the k-th strictly below *m*. (`tintinnabuliPitch` in `core/src/engines.cpp`.)
2. **Unisons are excluded by default.** When *m* is itself a triad tone, position ±1 skips it, so the T-voice never doubles the M-voice. `"unison": "allow"` counts *m* as the first position instead.
3. **Alternating and sequenced positions.** `"positions": [1, -1]` alternates superior and inferior on successive M-notes. Any sequence of up to 16 positions cycles independently of the melody.
4. **Strict derivation.** The T-pitch is calculated from the M-voice's sounding pitch at that moment. It is never quantised, weighted, mutated or remapped. Humanisation and probability never touch the T-pitch.
5. **No silent register adjustment.** If the T-pitch falls outside the T-voice's range, the `register` setting decides what happens:
   - `keep` (the default you chose): play the correct pitch anyway.
   - `rest`: leave the note out.
   - `reflect`: use the mirror position for that note only.
   - `fold`: move the note by octaves. This breaks the positional rule, so it requires `"extended": true`.
6. **Timing.** By default the T-voice sounds at the same moment as its M-note, including the M-voice's swing (`"timing": "performed"`). `"logical"` uses the unswung grid instead.
7. **Following.** `followEvery: n` harmonises every n-th M-note. `duration` sets note length:
   - `source`: same length as the M-note.
   - `gate`: the T-voice's own gate.
   - `until-next`: sustain until the T-voice's next note.

## M-voice generation (`tintinnabuli-melody`)

Phrase lengths come from a number sequence (`phrases`, default 1…7). The modes are:

| Mode | Phrase of length n (centre c, direction d) |
|---|---|
| `expand` | c+d·1, c+d·2, …, c+d·n, then back to c if `returnToCenter` |
| `toward` | c+d·n, …, c+d·1, c |
| `ascend` | c, c+1, …, c+n−1 |
| `descend` | c, c−1, …, c−n+1 |
| `sequence` | the explicit degree list given |

`alternate: true` reverses the direction after every phrase, so phrases swing above and below the centre. For contrary motion, run two melody voices with opposite directions.

All values are scale degrees of the voice's scale, which is diatonic in traditional use.

## Extended mode (modern extensions, clearly separate)

The following are accepted only when `"extended": true`; the scene loader refuses them otherwise:
- diminished, augmented, sus2 and sus4 triads;
- user pitch collections such as seventh chords;
- the `fold` register policy;
- a `triadTonic` that follows later harmonic changes.

## Tests

`tests/unit/test_engines.cpp` covers:
- worked examples on the A-minor triad;
- every MIDI pitch × position ±1..3 × unison policy × all 24 major and minor triads, checking that the result is a triad tone, that exactly |k|−1 triad tones lie between the M-pitch and the T-pitch, and that the direction is correct;
- every register policy.

`tests/unit/test_engine.cpp` checks that, in the Duet preset, every T-note equals the rule applied to the M-note sounding at the same moment.
