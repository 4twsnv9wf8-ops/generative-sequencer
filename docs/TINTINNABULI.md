# Tintinnabuli: rules, their evidence, and what the engine does

Each rule is tagged with one of four statuses:

| Tag | Meaning |
|---|---|
| **[S] source-supported** | Stated in the literature in general terms. |
| **[W] work-specific** | Documented for one or more particular pieces. It is not a general rule. |
| **[E] engineering convention** | A decision made by this engine. Pärt's practice neither confirms nor contradicts it. |
| **[U] unresolved** | The engine follows a provisional convention, and the historical practice has not been verified. |

Creative extensions are listed in a separate section at the end. They are accepted only with `"extended": true`.

## What was actually checked

**Read directly:**
- the research briefing of 4 December 2026, which summarises [1]–[5];
- the Algo Pärt preprint source [5]: §2, and §3.2, §3.3, §4.1 and §4.2 (the companion repository contains the LaTeX, so arXiv itself was not needed);
- the `tintinnabulipy` code and tests [6].

**Not read directly:** Hillier [7], Kongwattananon [4], Tokun [1], Brauneiss [2], the Pärt Centre texts [3], and Patrick [8]. Claims attributed to these sources come through the briefing or through Cornelissen's citations of them. They are marked "via [x]".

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
3. **[U] Octave equivalence.** With `"octaves": "rest"`, a T-pitch with the same pitch class as *m* (an octave doubling) is not played.
   - This affects only what is emitted. It never affects how candidates are counted.
   - The default is `allow`: an octave doubling is played as ranked.
   - How Pärt treats octave-equivalent candidates in every context is not established (briefing §3, §9).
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
- **[E] ±3 is this engine's own convention.** It is not a universal category. The Pärt Centre describes second/third and first/second upper positions in Summa. Kongwattananon reads a purported third position as first inferior displaced by an octave (via [3, 4]). Strict mode allows ±1 to ±3. Wider ranks need `extended`, up to ±8; Cornelissen allows any integer *p*.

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
- **[E] When the position advances.**
  - It advances once for each M note-on the T-voice accepts (see `followEvery`).
  - It does not advance on rests or scheduler steps (briefing §7).
  - It advances *before* the register policy. A note the policy rests still uses up its position, so the alternation keeps its phase.
- **[U] Alternation across rests and phrases.** The historical practice is unverified (briefing §9). The default, `"alternation": "continuous"`, runs straight across rests and phrase boundaries. `"phrase"` restarts the sequence, and the stepwise process, at each M-phrase start.
  - A `tintinnabuli-melody` voice marks its own phrase starts.
  - For any other source, a phrase start is the start of its pitch-layer cycle.
- **[E] Each T-voice has its own counter.** Adding a second T-voice on the same M-voice never changes the first. The counter is saved, so a resumed scene continues the alternation exactly.
  - Tests: *alternation runs on continuously or restarts with each M-phrase*; *rests, register rests and a second T-voice do not disturb the alternation*; *stepwise process … survives save/resume*.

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
- `phrases` gives the phrase lengths. A length of 0 is the centre alone.
- The expanding and contracting preset `1 2 3 4 3 2 1` is in `presets/tintinnabuli_modes.json`.
- **[U] Repeated centre.** When a "toward" phrase is followed by an "away" phrase, the centre is heard twice in a row. Pärt usually separates phrases by rests or by text structure, and the engine does not model that yet. A rhythm layer with rests is the current workaround.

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
- *Tintinnabuli Modes* preset (golden hash).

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
- the octave shift;
- the register policy.

Humanisation, probability, mutation and weighting never touch the T-pitch.

**Extensions** require `"extended": true`; the scene loader refuses them otherwise. They are not properties of historical tintinnabuli:
- diminished, augmented, sus2 and sus4 triads, and arbitrary pitch collections such as seventh chords;
- `"unison": "allow"`, which counts *m* itself as rank ±1;
- ranks beyond ±3, up to ±8;
- the `fold` register policy;
- a `triadTonic` that follows later harmonic changes.

## 7. Open questions

These are for someone with access to Hillier and the scores:
- unison and octave-equivalence conventions;
- what "third position" means in Summa;
- alternation across rests;
- exceptional voice-leading adjustments. Für Alina has one deliberate exception, bar 11 ([5] §2). The engine never produces exceptions.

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
