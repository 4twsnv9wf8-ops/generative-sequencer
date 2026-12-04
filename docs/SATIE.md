# Satie addendum: Gravity, contextual chromaticism and the Satie modes

This is the working design for the "Composition engine / development addendum" (five pages: Satie-inspired composition, Contextual chromaticism, Harmonic Gravity, Integration and performance, Reference material). It records what is built, how each idea maps onto the engine, and what is still to come.

The modes, scores, control mappings and defaults here are software designs inspired by musical practice. They are not claims about how Satie composed.

## Sources

The addendum asks for its sources to be reviewed before coding: IMSLP scores, an ABC listening guide, a Birmingham thesis on the Gnossiennes, and Lerdahl's *Tonal Pitch Space*. This environment could not reach those sites (the request was refused), so nothing here is drawn from them yet. Where the design leans on general musical knowledge it says so, and every such default is a parameter that can be changed once the sources have been checked.

## Order of work

1. **Harmonic Gravity**: done (this step).
2. **Contextual chromaticism**: done (see below).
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

## Contextual chromaticism

### What it is

A layer over what a voice plays. It picks the stable target first, then shapes the note or the approach to the next note. Nothing is written into the voice's patterns.

### The note functions

| Function | Where it sits | Example (C major) |
|---|---|---|
| passing | the tail of a note, leading to the next | C–C♯–D (chromatic) or C–D–E (diatonic) |
| neighbour | inside the note: the note, neighbour, the note again | G–A♭–G or G–A–G |
| appoggiatura | on the note's onset, resolving into it (accented) | D♯ → E, or F → E |
| approach | the tail, a step from the side the line comes from | E♭–E |
| enclosure | the tail: above, then below the next note | F–E♭–E |
| suspension | the previous note held over a change of chord, resolving down a step | F over C, then E |
| anticipation | the next note sounded early in the tail | |
| escape tone | a step away from the next note, then a leap to it | |
| borrowed | the parallel mode's third, sixth or seventh | E → E♭ in C major |
| colour | a non-chord scale tone in place of a chord tone, left or resolved by the resolution setting | |

### Modes

| Mode | Functions allowed |
|---|---|
| strict | passing, neighbour, anticipation; the scale only, at any chromaticism |
| ornamental | passing, neighbour, approach, mostly resolving |
| expressive | appoggiatura, suspension, approach, enclosure, escape, and a little passing and neighbour |
| modal | borrowing, with diatonic passing and neighbours |
| ambiguous | colour tones and suspensions |
| free | everything |

### Resolution

| Setting | What happens to the dissonance |
|---|---|
| immediate | it resolves at once |
| delayed | appoggiaturas and suspensions hold half or two thirds of the note |
| phrase | colour may stand inside a phrase but not on the note before a new phrase |
| harmony | it resolves as the chord changes |
| none | colour and suspensions may stand unresolved |

### Chromaticism

The chance that a chromatic form is used wherever one exists. At 0 every ornament stays in the scale, which is still useful: diatonic passing notes and neighbours.

It is set for the scene, and a voice can have its own. It is live and can be modulated. "Chromaticism" never means wrong notes: every chromatic pitch has a function and a target.

### Timing

- Written onsets keep their time.
- Neighbours sit inside the note's own length.
- Passing notes, approaches, enclosures, anticipations and escape tones take the tail of the note before their target. The note is shortened, never moved.
- Appoggiaturas and suspensions sound on the onset and delay the written pitch within the note. Only expressive, ambiguous and free modes use them.
- In ornamental and strict modes every written note sounds at its own time and pitch (tested).

### The next note

Tail ornaments need the next note. They are used only by voices whose line is written ahead: steps, Euclidean, isorhythm with its own layers, and additive. The next note must fall in the same cycle and before the next chord change.

Once an ornament aims at a note, that note is honoured: if the step would have been thinned out by density or probability, or a mutation rewrote it meanwhile, the planned target still sounds once.

Voices with no known future (Turing machines, live playing) use only ornaments inside the note: neighbours, appoggiaturas, suspensions, borrowed notes and colour. This is the addendum's "causal transformations".

### The tension budget

An optional ensemble budget. Each ornament note outside the chord costs:

```
length in beats × roughness × accent × register
```

- Roughness is 3 for a semitone from a chord tone, 2 for a whole tone, 1 otherwise.
- Accented notes cost 1.5 times as much.
- Notes below middle C cost 1.5 times as much.

The budget drains one beat's worth per beat. An ornament that would overdraw it is not used. It can be relaxed, tightened or switched off live.

### What followers hear

Voices that follow (tintinnabuli, canon, echo, counterpoint) hear the written line, not the ornaments. Each can have its own ornaments: the addendum's "independent variants". A strict T-voice is therefore never asked to answer a chromatic note.

### Scene file

```json
"chromaticism": 0.4,                                       // or { "amount": 0.4, "budget": 0.5 }
"ornament": "expressive",                                  // on a voice; or:
"ornament": { "mode": "expressive", "rate": 0.3, "length": "1/16", "resolution": "delayed", "chromaticism": 0.6 }
```

### Live control

- Commands: `cmdChromaticism(x)` and `cmdTensionBudget(x)`. `-1` returns to the scene's value; `-2` switches the budget off.
- Performance files: `"do": "chromaticism"` and `"do": "tensionBudget"`.
- Controller target: `"to": "chromaticism"`.
- Modulation target: `chromaticism` (per voice).

### Saved state

Saved state holds each voice's ornament stream, the last note that sounded, the harmony at that note, a planned resolution that is still waiting, and the budget.

### Tests

`tests/unit/test_ornament.cpp`:

- The addendum's examples: C–C♯–D, G–A♭–G, E♭–E, F–E♭–E, a suspension, and E → E♭.
- Over 7,000 plans across all modes: every pitch is in range and every ornament fits its time; strict and chromaticism 0 never leave the scale.
- In a voice: every written note keeps its time and pitch, and some notes are chromatic.
- The T-voice is identical with and without ornaments.
- No stuck notes.
- The budget cuts ornaments: 178 → 105 notes at a budget of 0.05.
- Live control, and exact resumption at three points, including one with a resolution waiting.

### Not done

Committing ornaments into a pattern as a mutation ("unless the user commits a mutation"). The plans are kept apart for this; writing them in needs a sub-step pattern format, which the motif work will bring.

## Still to come (from the addendum)

- **Motif memory and development**: repetition, transposition, augmentation, diminution, extension, fragmentation, ornamentation; lockable motifs; a quick return to the original.
- **Four modes** as presets and engine support:
  - Gymnopédie: slow 3/4; bass on 1; chord on 2 held through 3; independent melody; two- or three-chord cycles of major sevenths.
  - Gnossienne: free or irregular phrases over a regular accompaniment, modal ambiguity, pedals, long rests.
  - Sarabande: sevenths and ninths, parallel motion, chromatic mediants, no required cadence.
  - Ogive: chant-like modal phrases answered by sustained chords in open fifths and octaves.
- **Satie-specific controls**: activity, harmonic movement, ambiguity, phrase length, silence, richness, expression.
- **Acceptance renders**: the same seed under each chromatic mode; strong against weak Gravity with chromaticism fixed.
