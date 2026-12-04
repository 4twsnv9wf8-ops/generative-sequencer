# Tintinnabuli: rules, their evidence, and what the engine does

Each rule is tagged with one of four statuses:

| Tag | Meaning |
|---|---|
| **[S] source-supported** | Stated in the literature in general terms. |
| **[W] work-specific** | Documented for one or more particular pieces. It is not a general rule. |
| **[E] engineering convention** | A decision made by this engine. Pärt's practice neither confirms nor contradicts it. |
| **[U] unresolved** | The engine follows a provisional convention, and the historical practice has not been verified. |

A rule marked **(R)** rests on research you supplied on 4 December 2026 (second round), with references [3], [4] p. 34, [2] and [9]. Those pages could not be opened from the build environment: every host was blocked by its network policy. The rule is implemented as reported, and the citation is yours, not a reading of mine.

Creative extensions are listed in a separate section at the end. They are accepted only with `"extended": true`.

## What was actually checked

**Read directly:**
- the research briefing of 4 December 2026, which summarises [1]–[5];
- the Algo Pärt preprint source [5]: §2, and §3.2, §3.3, §4.1 and §4.2 (the companion repository contains the LaTeX, so arXiv itself was not needed);
- the `tintinnabulipy` code and tests [6].

**Not read directly:** Hillier [7], Kongwattananon [4], Tokun [1], Brauneiss [2], the Pärt Centre texts [3], Patrick [8] and ILLC DS-2024-02 [9]. Claims attributed to these sources come through the briefing, through your second-round research (marked (R)) or through Cornelissen's citations of them. They are marked "via [x]".

Arvo Pärt's scores were not consulted. No test reproduces a score. Every fixture is either from the briefing (original examples) or from Algo Pärt's own tests (MIT licence).

## 1. Voices and sets

1. **[S] Two voices.** The M-voice is mostly stepwise and diatonic, moving around a pitch centre. The T-voice takes its pitches only from a central triad. A strict procedure decides each T-note from the M-voice ([5] §2; via [1, 4]). In this engine, any voice's sounding notes can serve as an M-voice: `tintinnabuli-melody`, a Turing Machine, a step pattern, and later live MIDI input.
2. **[S] The triad and the M collection are separate.** In Fratres, the M-voices move in D harmonic minor, which contains C♯, against an A-minor triad that contains C ([5] §2). Each T-voice stores its own pitch-class set. The T-pitch is never passed through the M-voice's scale, quantiser, weights or remapping.
   - Test: *M collection is independent of the triad (Fratres-style)*.
3. **[S] Traditional triads are major or minor.** A strict T-voice accepts only `"triad": "major"` or `"minor"`.
4. **[E] The triad does not move.** In strict mode, `triadTonic` is fixed when the scene is prepared. If none is given, the scene's tonic is used. A later harmonic change moves the M-voice, but not the triad.
   - Test: *harmonic changes move M but never the strict T-triad*.

## 2. Pitch mapping

Each T-note is produced in five steps, in this order. The implementation is `tintinnabuliEmit` in `core/src/engines.cpp`.

1. **Rank selection.**
   - **[S] Rank counting.** Position +k is the k-th triad pitch strictly above *m*; −k is the k-th strictly below ([5] §4.2; via [4]). This is Cornelissen's recursive definition: T₁(n) = min{t ∈ T : t > n} and Tₚ = T₁∘Tₚ₋₁.
   - **[S] Unisons are excluded.** The search starts one semitone away from *m*, so a triad tone in the M-voice never counts as its own first position.
   - **[E] Signed arithmetic.** The result is a signed integer and may lie outside MIDI 0–127.
2. **[S] Octave displacement** (`"octave": n`, −4…4) is added after the rank is chosen. The logical position is unchanged. "Tintinnabuli positions do not change when transposing them octaves up or down" ([5] §2). Für Alina, for example, is first inferior, one octave lower ([5] §2, fig. 1).
   - Fixture: M = A4 (69) in first inferior with `octave: −1` gives 52 (E3).
3. **[S] (R) Unisons and octaves are excluded.** Hillier's conventional definition excludes unisons and octaves between an M-voice and its T-voice (via [4] p. 34, [7]).
   - The default, `"octaves": "exclude"`, skips pitches of *m*'s pitch class while counting ranks. So no strict T-note ever doubles its M-note at the unison or an octave.
   - Only a triad-tone M-pitch at rank 3 or beyond is affected. Ranks ±1 and ±2 never reach *m*'s octave, which is why every earlier preset is unchanged.
   - Example: A minor, M = A4, +3 is C5 E5 [A5] **C6** (84), not A5.
   - The alternatives are kept as options:
     - [E] `"rest"` counts the octave as a position but does not play it.
     - [E] `"allow"` counts and plays it. This is Cornelissen's Tₚ, which counts octaves; Algo Pärt's fixtures are checked under this setting.
   - The stepwise process is Cornelissen's reconstruction and follows his definition. `exclude` does not alter its neighbour moves; `rest` still applies.
   - Tests: *octave displacement, MIDI bounds and octave equivalence*; the exhaustive property test covers all three policies.
4. **Register policy.** This decides what happens when the T-pitch falls outside the T-voice's `range`.
   - [E] `keep` (default): play the correct pitch anyway.
   - [E] `rest`: leave the note out.
   - [E] `reflect`: for that one note, use the mirror position with the same octave shift. If that is also out of range, rest. This changes the position, but only because you asked for it.
   - `fold` moves the pitch by octaves into range, which changes the result of the rule. It requires `extended`.
   - None of these policies ever re-ranks silently.
5. **[E] MIDI validation.** A pitch outside 0–127 rests under every policy. Validation happens after the shift, not before. For example, with A minor, `+1` from MIDI 127 is 129 (unplayable), but with `octave: −1` it is 117.
   - Test: *octave displacement, MIDI bounds and octave equivalence*.

**Positions.**
- **[S] ±1 and ±2** are the four positions Hillier names: first and second superior, first and second inferior. His fifth is the alternating position, described in §3 below ([5] §2, fig. 2; via [7]).
- **Rank ±3** is two different things in the sources, and the engine keeps rank selection and octave displacement as separate settings, so both can be expressed:
  - **[S] (R) Hillier: the apparent third superior is the first inferior displaced an octave up** (via [4] p. 34, [7]). Write it as `"positions": [-1], "octave": 1`.
  - **[W] (R) Summa: the Pärt Centre's study of Pärt's notebooks documents upper second and third positions for the soprano T-voice** ([3]). Write it as `"positions": [3]`. Strict mode accepts ±3 for this reason.
  - For any M-pitch outside the triad, the two notations give the same note. For a triad-tone M-pitch they differ: A4 gives E5 the first way and C6 the second, under octave exclusion. This is tested in *third superior equals first inferior an octave up, for non-triad M pitches*.
  - [E] Ranks beyond ±3 need `extended`, up to ±8. Cornelissen allows any integer *p*.

**Reference vectors.** These are checked in `tests/unit/test_engines.cpp`:
- the briefing's A-minor table: +1, +2, −1, −2 and alternating, over M = 69 71 72 74 76 77 79 81;
- rank 3 from B4: 81 above, 60 below;
- Algo Pärt's ConstantProcess and AlternatingProcess fixtures on C major (+1, +2, −3, ±1, ±2, ∓3);
- an exhaustive property test over:
  - all 12 transpositions × major and minor triads;
  - every MIDI pitch, including the signed intermediates below 0 and above 127;
  - positions ±1–3;
  - octave shifts −2…2.

## 3. Position processes

- **[S] A constant position** is `"positions": [k]`.
- **[S] The alternating position** is `"positions": [k, -k]` (via [7]; [5] §4.2).
  - Cornelissen defines alternation by flipping the sign of the previous note's actual position.
  - For a constant |k| this gives the same notes as the engine's counter.
  - It is checked against Algo Pärt's AlternatingProcess fixtures.
- **[E] Longer position sequences** of up to 16 entries cycle the same way.
- **[W] The stepwise process** (`"process": "step"`) is how Cornelissen reconstructs the T-voices of Summa ([5] §4.2, Algo Pärt `StepProcess`).
  - For p ≥ 0: take the triad note below the previous T-note if it is still at least in position p above *m*; otherwise take the triad note above the previous T-note. For p < 0 it is mirrored.
  - The first note is Tₚ(m).
  - The state is the previous *logical* T-pitch, before octave shift and register policy. It is saved with the runtime state.
  - Checked against Algo Pärt's StepProcess unit tests, and against invariants: the T-note always stays at least in position p, and always moves to a neighbouring triad note.
  - **[U] p < 0.** The paper's formula for p < 0 refers to m₍ᵢ₊₁₎, but the reference code uses mᵢ. The engine follows the code, because a real-time engine cannot see the next note.
- **[U] Alternation across rests and phrases.** No universal historical rule is established, so every choice is a setting:

  | Setting | Values | Default |
  |---|---|---|
  | `advance` | `notes`: only sounding M-notes advance the sequence. `events`: every rhythmic event of the source does, rests included. | `notes`, pending historical verification |
  | `alternation` | `continuous`: run on across phrase boundaries. `phrase`: restart the sequence, and the stepwise process, at each M-phrase start. | `continuous` |
  | `start` | `superior` or `inferior`: the sign of the first position. The whole sequence is flipped if needed, so `[1, -1]` with `start: inferior` plays −1, +1, … | the sign written first |

  - [E] A "rhythmic event" is a rhythm step that triggers or rests. Ties are not events. A trigger that does not sound (because of probability, or a rest exception) counts as a rest.
  - [E] A `tintinnabuli-melody` voice marks its own phrase starts. For any other source, a phrase start is the start of its pitch-layer cycle.
- **[E] The position advances *before* the register policy.** A note the policy rests still uses up its position, so the alternation keeps its phase.
- **[E] Each T-voice has its own counter.** Adding a second T-voice on the same M-voice never changes the first. The counter is saved, so a resumed scene continues the alternation exactly.
  - Tests:
    - *alternation runs on continuously or restarts with each M-phrase*;
    - *alternation advances on notes or on every rhythmic event; the first sign is settable*;
    - *rests, register rests and a second T-voice do not disturb the alternation*;
    - *stepwise process … survives save/resume*.

## 4. M-voice generation (`tintinnabuli-melody`)

**[S] Hillier's four melodic modes** (via [4, 7]; [5] §2 fig. 3, where they appear as `mode1`–`mode4` in tintinnabulipy). Each phrase of length *n* spans *n* scale steps and includes the centre once, so it has *n* + 1 notes:

| `mode` | Phrase (centre c) | Example (A4, A minor, n = 3) |
|---|---|---|
| `ascend-away` | c, c+1, …, c+n | A4 B4 C5 D5 |
| `descend-away` | c, c−1, …, c−n | A4 G4 F4 E4 |
| `descend-toward` | c+n, …, c+1, c | D5 C5 B4 A4 |
| `ascend-toward` | c−n, …, c−1, c | E4 F4 G4 A4 |

**Combining phrases:**
- `"mode": [ … ]` assigns one mode to each phrase, cycling through the list. This is [E]; Fratres combines all four modes in this way ([5] §2).
- `phrases` gives the phrase lengths. A length of 0 is the centre alone. It is either your own list, such as `[2, 0, 5]`, or a numerical structure [E]:

  | `phrases` | Lengths |
  |---|---|
  | `{ "shape": "arch", "max": 4 }` | 1 2 3 4 3 2 1 |
  | `{ "shape": "ascending", "max": 7 }` | 1 2 3 4 5 6 7 |
  | `{ "shape": "descending", "max": 3 }` | 3 2 1 |
  | `{ "shape": "fibonacci", "count": 6 }` | 1 1 2 3 5 8 |

  [S] Numerical rules governing a whole composition are documented (via [1, 5]). For example, Für Alina adds a quarter note to each bar until midway, then shortens again ([5] §2). The particular shapes offered here are the engine's own.

### Phrase articulation

`"phrasing"` makes phrase structure part of the composition, instead of leaving it to the independent rhythm layer. These are all [E]: the sources describe phrases separated by rests and by text structure, but give no single rule. With `phrasing`, the melody generates its own rhythm, so `pattern.rhythm` is refused.

| Field | Meaning | Default |
|---|---|---|
| `final` | Length of each phrase's final note, in steps or as a note value (a whole number of steps) | 1 step |
| `rest` | Rest after each phrase, in steps or as a note value | 0 |
| `boundary` | What happens where one phrase ends on a pitch and the next begins on the same pitch, as when a "toward" phrase is followed by an "away" phrase | `retrigger` |

The three settings are independent. Boundary treatments, shown for B4 A4 | A4 B4 with `final: 2`, `rest: 1` (beats from the start):

| `boundary` | Result | Where the second phrase starts |
|---|---|---|
| `retrigger` | A4 (2) · rest · A4 again | the second A4 |
| `rest` | as `retrigger`, but a rest of at least one step is always inserted | the second A4 |
| `tie` | one A4, sustained through the rest and the second A4's slot (4) | the shared A4 |
| `merge` | one A4 of one step, with no final lengthening and no rest: a pivot that ends one phrase and begins the next | the shared A4 |
| `omit` | the repeated A4 is left out; the first phrase ends normally | B4 |
| `extend` | the repeated A4 is left out and the final A4 is lengthened by its slot (3), then the rest | B4 |

- The junction from the last phrase back to the first, when the pattern repeats, is always `retrigger`. Otherwise the opening note of the piece would be lost.
- Phrase-start marks follow the table, so `alternation: "phrase"` restarts where the second phrase starts.
- Tests: *phrasing: final-note length, phrase rests and every boundary treatment*; *phrasing: phrase-length structures*.

**[E] Engine conventions,** kept for existing scenes:

| `mode` | Phrase of length n (centre c, direction d) |
|---|---|
| `expand` | c+d·1 … c+d·n, then c if `returnToCenter` |
| `toward` | c+d·n … c+d·1, c |
| `ascend` / `descend` | n notes from c, centre included |
| `sequence` | an explicit list of degrees |

`alternate` flips d on each phrase. It applies only to `expand` and `toward`.

**Not yet implemented:**
- **[W] Summa's M-voices** ([5] §4.1): a 16-note pattern with a *tail rotation* each section, and the bass as a mirror and transposition of the alto. These are candidates for the Phase 2 pattern operations.
- **[W] Summa's ornament processes.**

**Tests:**
- *the four modes include the centre once*, including a mode cycle and a zero-length phrase;
- the *Tintinnabuli Modes* preset (golden hash): arch phrases with a tied centre;
- the *Tintinnabuli Paired* preset (golden hash): Fibonacci phrases, first inferior an octave down, and one marked exception.

## 4a. Deliberate exceptions

**[W] (R) Für Alina** has a C♯ in the T-voice at bar 11, outside the governing B-minor triad. Pärt marks it in the score with a flower ([5] §2). Exceptions are therefore a musical decision, not a breach of strictness.

**[E] Implementation.** Any voice may list `exceptions`:

```json
"exceptions": [ { "note": 20, "pitch": "C#4" },
                { "bar": 11, "beat": 2.5, "rest": true },
                { "note": 7, "velocity": 40 } ]
```

- **Matching.** `note` is the voice's n-th note event, counted from the start (1-based). `bar` and `beat` give a logical position (beats are quarter notes; `beat` defaults to 1).
- **Effect.** An exception sets `pitch`, `velocity` or `rest`. It is written into the scene by hand. Nothing random ever creates one.
- **The rules underneath are untouched.** Rank selection, the alternation counter, the stepwise process, and an M-voice's melodic state all run as if the exception were not there. The notes after an exception are identical to those of a scene without it.
- **An exception in an M-voice is heard by its T-voices**, because a T-voice follows what sounds.
- The note counter is saved with the runtime state.
- Test: *exceptions: a deliberate note changes what sounds, never the rules underneath*.

## 5. Timing and duration

These are all [E]. The literature describes paired, homophonic M/T rhythm, which is the default here. Independent T rhythms are a creative extension that this engine does not generate.

- **`timing`.** `performed` (default) sounds the T-note with its M-note, including the M-voice's swing. `logical` uses the unswung grid.
- **`followEvery`.** `followEvery: n` follows every n-th M-note.
- **`duration`.**
  - `source`: the same length as the M-note.
  - `gate`: the T-voice's own gate.
  - `until-next`: sustain until the T-voice's next note.
- **Same-pitch overlaps** with other voices are resolved by the port's note-ownership rule (retrigger by default).

## 6. Strict mode and extensions

**Strict mode** (the default) is fully deterministic. Its T-pitch depends only on:
- the M-pitch;
- the triad;
- the position process and its saved state;
- the octave shift and octave policy;
- the register policy;
- any explicitly written exceptions.

Humanisation, probability, mutation and weighting never touch the T-pitch.

**Extensions** require `"extended": true`; the scene loader refuses them otherwise. They are not properties of historical tintinnabuli:
- diminished, augmented, sus2 and sus4 triads, and arbitrary pitch collections such as seventh chords;
- `"unison": "allow"`, which counts *m* itself as rank ±1;
- ranks beyond ±3, up to ±8;
- the `fold` register policy;
- a `triadTonic` that follows later harmonic changes.

## 7. Open questions

The second-round research settled four questions, and each is implemented as reported:
- unisons and octaves are excluded by default;
- third position has two readings, and both can be expressed;
- alternation across rests is configurable;
- exceptions are deliberate and written by hand.

Still open:
- Is the octave exclusion applied in counting (as implemented) or only on emission (the `rest` option)? Both are available, and the default follows the reading "the T-voice never forms a unison or octave with its M-voice".
- How alternation behaves across rests and phrases in specific works. The default (`notes`, `continuous`) is provisional.
- How Pärt's phrase rests and final-note lengths relate to text and numbers in specific works. The engine offers the controls, not a historical rule.

Rest counters, register fallback, MIDI note ownership and scene serialisation are software decisions. They are not Pärt rules (briefing §9).

## References

1. J. Tokun, *Formal algorithms of tintinnabuli in Arvo Pärt's music* (2011), Arvo Pärt Centre excerpt.
2. L. Brauneiss, *Characteristics of the Compositional Process in Arvo Pärt's Tintinnabuli Technique*, Arvo Pärt Centre.
3. Arvo Pärt Centre, *The journey to the formula of Summa*.
4. O. Kongwattananon, *Arvo Pärt and Three Types of His Tintinnabuli Technique*, University of North Texas thesis (2013), printed pp. 10–13.
5. B. Cornelissen, *Algo Pärt* (preprint, 2026), arXiv:2603.26989. Source read from the companion repository: `tex/preprint/algo-part-preprint.tex`.
6. Algo Pärt companion code, github.com/bacor/algo-part. MIT licence for code; CC BY 4.0 for text.
7. P. Hillier, *Arvo Pärt*, Oxford University Press (1997), chapter 5, pp. 92–96.
8. D. Patrick, *Analysis of Summa by Arvo Pärt*, University of Cape Town thesis (2011).
9. ILLC Dissertation Series DS-2024-02, University of Amsterdam, eprints.illc.uva.nl/id/eprint/2288. Supplied by you; not accessed, so its title and author are not given here.

Links supplied with the second-round research:
- arvopart.ee/en/the-journey-to-the-formula-of-summa/ [3];
- digital.library.unt.edu/ark:/67531/metadc271844/ and its page m1/34 [4];
- eprints.illc.uva.nl/id/eprint/2288/1/DS-2024-02.text.pdf [9];
- arvopart.ee/en/characteristics-of-the-compositional-process-in-arvo-parts-tintinnabuli-technique/ [2].
