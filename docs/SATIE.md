# Satie addendum: Gravity, contextual chromaticism and the Satie modes

This is the working design for the "Composition engine / development addendum" (five pages: Satie-inspired composition, Contextual chromaticism, Harmonic Gravity, Integration and performance, Reference material). It records what is built, how each idea maps onto the engine, and what is still to come.

The modes, scores, control mappings and defaults here are software designs inspired by musical practice. They are not claims about how Satie composed.

## Sources

The addendum asks for its sources to be reviewed before coding: IMSLP scores, an ABC listening guide, a Birmingham thesis on the Gnossiennes, and Lerdahl's *Tonal Pitch Space*. This environment could not reach those sites (the request was refused), so nothing here is drawn from them yet. Where the design leans on general musical knowledge it says so, and every such default is a parameter that can be changed once the sources have been checked.

## Order of work

1. **Harmonic Gravity**: done (this step).
2. **Contextual chromaticism**: done (see below).
3. **Motif memory and development**, and the four modes: done (see below).
4. **Interface**: mockups done in the design canvas (warm ivory, graphite and oxide); the app itself comes with Phase 6.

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

### Levels and stable extensions

The levels are Lerdahl's basic space for the anchor, less one:

| Level | Pitch classes |
|---|---|
| 4 | the anchor |
| 3 | its fifth |
| 2 | its triad (the chord's tones, for the chord anchor) |
| 1 | the scale |
| 0 | chromatic tones |

The source reference pack's weights are these plus one.

`gravity.stable` raises named extensions to level 2, so a line may rest on them as on the triad. The Gymnopédie and Sarabande presets use `["maj7", "9"]`.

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

## Motif memory and development

### The engine

`"engine": "motif"`. A motif voice states a short motif phrase by phrase. Each phrase is one of:

- the motif as it stands;
- one development of it;
- the original, when it is due back.

Each phrase is followed by silence and, if asked, a sustained chord in answer.

### The developments

| Development | What it does |
|---|---|
| repetition | the motif as it stands |
| transposition | every note moved by up to `transpose` scale steps either way |
| augmentation | every duration doubled |
| diminution | every duration of two steps or more halved |
| extension | the last two notes again, a step further in the direction the motif travels (a sequence) |
| fragmentation | the first or the last half of the motif, at least two notes |
| ornamentation | a written passing note between two notes a third apart, else a written appoggiatura from above; each takes half of a note of two steps or more |
| inversion | mirrored about the first note (off unless weighted) |
| modal | the line as it stands, in another mode on the same tonic, chosen from `modes` (off unless weighted). The contour and rhythm are kept; only the scale changes, chords included |
| reharmonization | the line as it stands, untouched; with textures, each note's chord is re-read with the note as its root, third or fifth (`readings`). Harmonic Gravity weights the readings toward stable chord roots, so it shapes the harmony without moving the line (off unless weighted) |

Reharmonization, Ogive, 128 bars, every statement developed: with Gravity at 0, 23% of chords are rooted on the tonic; at Gravity 1, 40%. The chant above is the same note for note in both.

### Several motifs and a form

A voice can hold up to four motifs, written (`motifs`) or generated (`count`), and a `form` that orders their statements, e.g. `A A B B A' A' C C B' B'`.

- **Plain statement:** the motif as it stands.
- **Primed statement:** one development of it.
- **Primed run:** two primed statements of the same motif in a row are the same variant. This gives the pack's "repeated in pairs, with varied returns".
- **Fresh variant:** a new one is drawn each time round the form.

Other options:

- **`intro`:** delays the first phrase only, so the other voices play alone first.
- **`finalHold`:** makes a generated motif's last note long.
- **`textures`:** scores each phrase in turn. Each note becomes a chord of degrees under it, at a fixed velocity. The Ogive restates its chant in octaves, full chords, thin chords and full chords again.

### Memory

The voice keeps, for each motif, the original and the motif as it stands, plus the phrase playing and the current variant.

- **`develop`**: the chance a phrase is developed.
- **`drift`**: the chance a development becomes the motif from then on. At 0, every development starts again from the same motif.
- **`returnEvery`**: brings back the original every n phrases.
- **Return**: the original can also be brought back live, at the next phrase.
- **`locked`**: a locked motif is always stated as it stands. Its range is enforced by octave.

### Phrasing

- **`silence`**: steps of rest after each phrase, drawn between a shortest and a longest value.
- **Velocity**: rises toward two thirds of the phrase and falls away.
- **`response`**: a chord built on the phrase's last note (or on the tonic), held for `length` steps or for the whole silence, then silence.

### Interactions

**Gravity.** The written degrees of a motif are not choices, so Gravity does not move them. It acts on the transpositions, which become a weighted choice. The weighting draws the phrase's last note toward the anchor, more strongly the more phrases in a row have ended away from it.

- Tested: with drift, at full Gravity 36% of phrases end on the tonic; at weak Gravity, 15%.
- Contextual chromaticism applies over the written line as for any voice written ahead.
- The next note is known within a phrase, so tail ornaments work.

### Live and saved

- **Modulation targets:**
  - `development` (the develop chance);
  - `silence` (as written × 0 … 3).
- **Macros:** Evolution reaches Development; Space reaches Silence.
- **Commands:**
  - `cmdMotifLock(voice, on)`;
  - `cmdMotifReturn(voice)`, which is also the voice's Restore.
- **Performance files:** `motifLock`, `motifFree`, `motifReturn`.
- **Saved state:**
  - the stream and the phrase count;
  - every motif, original and as it stands;
  - the phrase and the variant;
  - the slot in the form;
  - lock, return, and the Gravity count.

## The four Satie modes

These are presets (`presets/satie_*.json`) built from the engines, not separate engines. Each is a reading of a way of writing, with its own motifs, keys and chords. None is a copy of a piece.

| Mode | How it is made |
|---|---|
| **Gymnopédie** (`satie_gymnopedie`) | 3/4 at 72, D major. Chords with per-part rhythms: the bass `x--` on the first beat, held; three upper parts `.x-` on the second, held through the third. IVmaj7 and Imaj7 rock for twelve bars, then ii7 vi7 iii7 Imaj7. Four bars alone, then a melody of two motifs in the form A A′ B A, each phrase ending on a note held about two bars. Gravity 0.45 with major sevenths and ninths stable; light ornaments. |
| **Gnossienne** (`satie_gnossienne`) | 4/4 at 64. Harmony in F minor, only i and iv. The bass is on 1 and the chord on 2, held. The melody uses the F-centred collection F G A♭ B C D♭ E♭ (scale `gnossienne`): three generated motifs in pairs, A A B B A′ A′ C C B′ B′. Short rests between statements and held endings. Modal ornaments, chromaticism 0.45 with a budget, Gravity 0.5. The harmony is free of the melody's collection: B♭ minor sounds under the melody's B natural. `"fit": "strict"` holds the chords to the collection instead (B♭ minor becomes B D♭ F); an amount between fits some chords only. |
| **Sarabande** (`satie_sarabande`) | 3/4 at 54, A♭ major: A♭maj7 Fm9 D♭maj7 Emaj7, two bars each. Five parts alternate a bar of quarter attacks with a bar of attack-and-held-half. Each four-chord phrase ends with a beat of silence. Common tones held, inner voices by half step. A stepped source moves the loudness every two bars. |
| **Ogive** (`satie_ogive`) | D Dorian at 50. A chant of two clauses (9 and 10 events, each ending long), restated exactly. Each statement is scored differently in turn: octaves at 42, full chords at 94, thin chords at 30, full chords at 94. Short silences, no development, no ornaments. Exact repetition is the default; variation is prepared but off: with `develop` raised, a statement may be transposed, restated in Aeolian or Mixolydian on D, augmented, or reharmonized (the chant unchanged, Gravity drawing its chords toward D). |

The calibration of these four against the source reference pack is in `docs/SATIE_CALIBRATION.md`.

The Gymnopédie's meter is tested: without humanisation, every bass note is on the first beat and every chord note is on the second.

## Score profiles

`tools/satie/score_profile.py` measures what the presets are tuned to (voicing, rhythmic spacing, silence, melodic contour, harmonic vocabulary, phrase construction) from MIDI or MusicXML, scores and renders alike. Round-2 findings and changes: `docs/SATIE_CALIBRATION.md`.

## Harmony beyond the melody's collection

Strict scale membership is not imposed on the harmony. A chords voice may sound tones outside the melody's collection, and by default it does: the Gnossienne's B♭ minor under an F collection that holds B natural, not B♭. `chords.fit` makes the collection binding as an option, all the time (`strict`) or for a share of the chords (an amount).

`tools/satie/metrics.py` measures the result: the share of melody time outside the chord under it, and the share that makes a semitone (or major seventh) against a chord tone. Gnossienne, 48 bars:

| fit | outside the chord | semitone clash | chord pitch classes |
|---|---|---|---|
| free (default) | 0.59 | 0.29 | C D♭ F A♭ B♭ |
| strict | 0.56 | 0.26 | C D♭ F A♭ B |

Most of the clash is diatonic to the collection (G against A♭, D♭ against C); free adds the melody's B natural against B♭; whether it convinces is a matter for listening, and either setting is one switch.

## Satie controls

The addendum's character controls reuse the existing macros wherever the musical function is the same. Two macros are new, because nothing already did their job: **Phrase length** and **Resolution**. The Satie names appear only on the Composition page, as labels for the shared controls; there is one control behind each, never two.

| On the Composition page | Control behind it | What it moves |
|---|---|---|
| Activity | `evolution` (macro) | mutation chance, harmonic rhythm, motif development |
| Harmonic movement | `harmonyRate` (the Harmony page's rate) | how often the chord changes |
| Ambiguity | Chromaticism and Gravity (Home) | chromatic colour up, the pull home down |
| Silence | `space` (macro) | shorter notes, lower density, longer silence after motif phrases |
| Richness | `tension` (macro) | harmonic tension, added sevenths in chords voices, velocity |
| Expression | `motion` (macro) | humanisation, swing, ornament rate |
| Phrase length | `phraseLength` (new macro) | motif developments tilted toward extension and augmentation, or toward fragmentation and diminution |
| Resolution | `resolution` (new macro) | the three parts below |

### Resolution in three parts

Resolution is three parameters, each adjustable on its own, with the `resolution` macro moving all three together.

| Part | Parameter | What it does | Where it lives |
|---|---|---|---|
| Melodic | `melodicResolution` (a voice's `melodic.resolution`) | lines drawn toward the tonic and other stable pitches: steps toward a more stable degree are weighted up, in new notes and in mutations | each melodic voice |
| Harmonic | `harmonicResolution` (the harmony's `resolution`) | in `weighted` and `common-tone` harmony, moves down a fifth or to a more stable chord are weighted up, and sevenths become rarer | the harmony |
| Ornamental | `ornamentResolution` (a voice's `ornament.resolution`) | how soon a chromatic or dissonant ornament resolves: immediate, delayed, at the next harmony, at the phrase end, or not at all | each ornamented voice |

- **The macro** at 0.5 leaves all three as written. Toward 1 it raises each; toward 0 it lowers each.
- **Overrides** (the advanced page): `cmdResolution(ResolutionPart::Melodic | Harmonic | Ornamental, 0 … 1, voice)` sets one part, for one voice or all, and the macro then moves around that value. `-1` returns to the scene's own value. In a performance: `{ "bar": 9, "do": "resolution", "part": "harmonic", "value": 0.2 }`.
- **Unresolved dissonance stays valid.** At ornamental resolution 0 a colour tone or suspension can stand without resolving; at melodic 0 nothing pulls a line home; at harmonic 0 the harmony is left to its own weights. None of the three forbids anything at any setting; they only weight.

Tested on a generated line over weighted harmony (6 seeds, 32 bars each):

| | Melody on the tonic | Chord moves that resolve | Ornaments left unresolved |
|---|---|---|---|
| as written | 11.9% | 63% | |
| melodic 1 | 18.1% | 63% (unchanged) | |
| harmonic 1 | (±3%) | 86% | |
| ornamental 0 / 1 | | | 197 / 0 |
| macro 1 / 0 | 17.4% / 13.1% | 81% / | |

Tension stays as it was. Resolution is not its mirror: Tension asks for instability in the harmony; Resolution asks lines, harmony and ornaments to land. Both can be high at once.

## Ornaments written into the pattern

Ornaments are chosen live. `cmdOrnamentCommit(voice, true)` writes the ones last heard into the pattern.

- **What a step keeps:** each pitch step keeps what was last played there, an ornament or none.
- **How it is stored:** pitches are relative to the note, and times are relative to the note's span. A written ornament therefore follows its note when the harmony moves it.
- **Replay:** written steps sound the same each cycle and draw nothing.
- **Free:** `false` removes them.
- **Recall:** both take a snapshot first, so Recall restores the pattern as it was.
- **Saved state:** written ornaments are saved with the pattern; what was last heard is saved with the voice.

There is no sub-step grid. An ornament stays attached to its step rather than becoming steps of its own, so the pattern's length, its locks and its mutations are unchanged. A mutation that rewrites a note drops that note's ornament with it.

## Takes: keeping a phrase exactly

Ornaments stay nondestructive unless committed. To keep a phrase exactly as it sounded, everything included, capture a **take**.

- **What is kept:** each voice keeps a rolling record of the last 256 notes it sounded. Times are performed times at the engine's full resolution (6720 ticks a quarter, and finer), after ornaments, humanisation, ratchets and velocity. This is the finer event representation: a take is a list of notes, not steps.
- **Capture:** `cmdTake(voice, bars)` takes the last `bars` complete bars (1–64). A note humanised slightly before the first bar line still belongs, and a note still held is cut at the end. From the next bar line the take loops in the voice's place.
- **Underneath:** the voice's own generation runs on silently. Its patterns, mutations and harmony following carry on unheard.
- **Release:** `cmdTake(voice, 0)` returns to the live voice at once, exactly where it would have been. `cmdTake(voice, -1)` plays the kept take again from the next bar line.
- **For good:** `takeJson(engine, voice)` gives the take as a scene `take` block. Written into the scene, it plays from the start, and the voice generates silently beneath it as before. Saved state keeps the record, the take and its place in the loop.
- **Tested** on the Gnossienne melody: two bars captured mid-bar loop for six cycles with every onset, length, pitch and velocity identical to what was heard. After release the voice matches an uncaptured run note for note, and the other voices are untouched throughout.
- **Limitation:** voices that follow this one (canon, echo, counterpoint) follow its silent generation, not the take.

## Acceptance renders

`python3 tools/satie/acceptance.py` writes `renders/satie/`. Each scene file sits next to its `.mid` and `.txt` (the `.txt` logs are made there, not kept in the repository).

### Chromatic modes

`chromatic_{off,strict,ornamental,expressive,modal,ambiguous}`: the Gnossienne, seed 1890, chromaticism 0.6, ornament rate 0.45. Only the ornament mode differs. Distinct pitches in 32 bars:

| off | strict | ornamental | expressive | modal | ambiguous |
|---|---|---|---|---|---|
| 10 | 11 | 17 | 18 | 16 | 14 |

Ornaments by function in the same renders (`genseq-render` prints them):

| Mode | Ornaments |
|---|---|
| strict | anticipation 21, neighbour 13, passing 6 |
| ornamental | neighbour 18, approach 16, passing 7 |
| expressive | approach 20, appoggiatura 12, escape 6, neighbour 3, passing 2 |
| modal | borrowed 20, passing 17, neighbour 8 |
| ambiguous | neighbour 10, colour 6 |

### Gravity

`gravity_{strong,weak}`: Gravity 0.9 against 0.1, with chromaticism fixed at 0.4 (ornamental).

- A motif voice gives Gravity only its transpositions, so this pair uses a generated melody that rewrites itself every cycle, over weighted harmony with a tonic pedal.
- The tonic F sounds in the melody 46 times under strong Gravity and 17 times under weak.
- The five-point sweep the reference pack asks for is in `docs/SATIE_CALIBRATION.md`.

## Still to come

- The interface itself (Phase 6, Apple layer). Mockups exist in the design canvas: Home with Gravity, Chromaticism, Tension and Resolution; a Harmony page (timeline, the Gravity stability ladder, chromatic modes, resolution, tension budget); a Composition page (motif memory, developments, the character controls, labelled in Satie terms but bound to the shared controls above). The three Resolution parts go on an advanced page.
- The mode defaults have been checked against the source reference pack (`docs/SATIE_CALIBRATION.md`). They have not been checked against the scores themselves.
