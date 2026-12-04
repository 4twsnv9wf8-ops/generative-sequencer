# Satie addendum: Gravity, contextual chromaticism and the Satie modes

This is the working design for the "Composition engine / development addendum" (five pages: Satie-inspired composition, Contextual chromaticism, Harmonic Gravity, Integration and performance, Reference material). It records what is built, how each idea maps onto the engine, and what is still to come.

The modes, scores, control mappings and defaults here are software designs inspired by musical practice. They are not claims about how Satie composed.

## Sources

The addendum asks for its sources to be reviewed before coding: IMSLP scores, an ABC listening guide, a Birmingham thesis on the Gnossiennes, and Lerdahl's *Tonal Pitch Space*. This environment could not reach those sites (the request was refused), so nothing here is drawn from them yet. Where the design leans on general musical knowledge it says so, and every such default is a parameter that can be changed once the sources have been checked.

## Order of work

1. **Harmonic Gravity**: done (this step).
2. **Contextual chromaticism**: a shared transformation layer with chromatic annotations kept apart from the written pattern.
3. **Motif memory and development**, then the four modes (Gymnopédie, Gnossienne, Sarabande, Ogive) as presets with whatever engine support they need.
4. **Interface**: warm ivory, graphite and oxide; Gravity, Chromaticism, Tension and Resolution on the main page; Harmony and Composition pages.

Each step leaves the engine unchanged when the new feature is off. The golden renders of every existing preset are checked on each commit.

## Harmonic Gravity

### What it is

Gravity is how strongly lines and harmony are drawn back to an anchor. It is separate from:

- **tension**: the existing harmonic tension, and the melodic `tension` weight (desired instability);
- **resolution**: the existing melodic `resolution` (how strongly a line seeks the tonic the longer it is away);
- **chromaticism**: which comes next.

Gravity `none` removes the attraction term but keeps the scale, the voice's own weights and every rule. It does not enable chromatic notes.

### How a choice is made

For each candidate pitch *p* allowed by the scale, range and interval limits:

```
weight(p) = base(p) · e^(G · 0.693 · (level(p) − mean level) · time)
```

- **base(p)** is everything the engine already did: the voice's degree weights, chord following, step and leap preferences, and the existing tension and resolution shaping.
- **level(p)** is its stability against the anchor. It is a simplified stand-in for Lerdahl's basic space, not an implementation of it:

  | Level | Pitch |
  |---|---|
  | 4 | the anchor |
  | 3 | its fifth |
  | 2 | its triad (with the chord anchor, the chord's own tones) |
  | 1 | the scale |
  | 0 | outside the scale |

- **Centring on the mean** of the candidates makes Gravity act the same in a pentatonic scale, a diatonic mode or a chromatic set.
- **0.693 = ln 2**, so at full Gravity each level doubles the weight.
- **time** = 1 + 2 · pull · G · min(steps away, 12)/12. At strong Gravity a return becomes more likely the longer a line has been away. At weak Gravity the excursion can continue.
- The exponent is bounded to ±6, so Gravity never rules a candidate out.
- All the arithmetic is integer, so renders are identical on every platform.

This is the addendum's proposed score, written as a multiplicative prior: base(p) plays the part of the base, tension and resolution terms, and the voice's interval weights play the part of the voice-leading cost.

### Where it acts

| Part of the engine | Effect |
|---|---|
| Generated pitch patterns (steps, Euclidean pitch lines, isorhythm colours) and pitch mutations | weighted as above |
| Turing machines | the register's mapping to pitches is reweighted; the authentic mode's even spread becomes weighted while Gravity is on |
| The harmony in weighted and common-tone modes | chord roots ranked I 4, V 3, IV and vi 2, ii and iii 1, vii° 0, with the time term counting changes since the tonic chord |
| The harmony in modal drift | lingers in the home mode and leans back toward it |
| Strict tintinnabuli | not affected: the T-voice is calculated from the M-voice's actual pitch and its triad. A route to its `gravity` is refused by the strictness guard, with the reason. |
| Written patterns | not changed: Gravity acts on choices, never on notes already written or sounding |

Changes take effect on the next choice. A held note is never retuned.

### Anchors

- **tonic**: the key's tonic (the default).
- **chord**: the current chord's root and tones.
- **A note name**: a fixed pitch class, as a local centre.

A voice can have its own Gravity, anchor and pull. A bass can keep a strong tonic pull while the melody wanders under a weak scene setting.

### Scene file

```json
"gravity": 0.7
"gravity": "strong"                         // strong 0.85, moderate 0.55, weak 0.25, none 0
"gravity": { "amount": 0.7, "anchor": "chord", "pull": 0.5, "harmony": 0.4 }
```

The same field on a voice overrides the scene's for that voice. `harmony` gives the harmony its own amount; by default it uses `amount`.

### Live control

- `cmdGravity(0.0 … 1.0)`, or `cmdGravity(-1)` to return to the scene's value.
- Performance files: `{ "bar": 9, "do": "gravity", "value": 0.2 }`.
- Controller binding: `"to": "gravity"`. It can also be learned.
- Modulation: `gravity` (per voice) and `harmonyGravity` (the scene's).
- Saved state holds the live value and the harmony's count of changes since the tonic chord.

### Tests

`tests/unit/test_gravity.cpp`:

- Off and `none` both give exactly the output of the engine without Gravity.
- Strong against weak over six seeds: the tonic's share of a flat-weighted melody is 0.35 against 0.12.
- The harmony returns to I twice as often at full Gravity (0.42 against 0.21).
- A fixed anchor (E) draws toward E rather than C.
- A voice's own strong setting holds under a weak scene.
- A Turing line is drawn to D in D Dorian.
- A strict T-voice is unchanged.
- Live command, controller and exact resumption.

## Still to come (from the addendum)

- **Contextual chromaticism**:
  - target-first ornaments: passing, neighbour, appoggiatura, approach, enclosure, suspension, anticipation, escape;
  - six modes: strict, ornamental, expressive, modal, ambiguous, free;
  - an ensemble tension budget, and the choice of resolution;
  - annotations kept apart from scale-degree patterns until a mutation is committed.
- **Motif memory and development**: repetition, transposition, augmentation, diminution, extension, fragmentation, ornamentation; lockable motifs; a quick return to the original.
- **Four modes** as presets and engine support:
  - Gymnopédie: slow 3/4; bass on 1; chord on 2 held through 3; independent melody; two- or three-chord cycles of major sevenths.
  - Gnossienne: free or irregular phrases over a regular accompaniment, modal ambiguity, pedals, long rests.
  - Sarabande: sevenths and ninths, parallel motion, chromatic mediants, no required cadence.
  - Ogive: chant-like modal phrases answered by sustained chords in open fifths and octaves.
- **Satie-specific controls**: activity, harmonic movement, ambiguity, phrase length, silence, richness, expression.
- **Acceptance renders**: the same seed under each chromatic mode; strong against weak Gravity with chromaticism fixed.
