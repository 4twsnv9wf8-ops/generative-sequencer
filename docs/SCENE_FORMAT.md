# Scene file format (schema version 1)

A scene is a JSON file. Comments that start with `//` are allowed. Probabilities and fractions are written as decimals between 0 and 1. Notes can be written as names (`"D2"`, `"F#3"`, `"Bb1"`; C4 = 60) or as MIDI numbers. Durations are written as note values: `"1/16"`, `"1/8."` (dotted) or `"1/8t"` (triplet). Longer spans (delays, phasing times) may also be `"n bars"`, `"n beats"` or `"0"`.

See `presets/` for complete examples.

## Scene

| Field | Default | Meaning |
|---|---|---|
| `schemaVersion` | 1 | File-format version. Older versions are migrated automatically; newer ones are refused. |
| `name` | "untitled" | |
| `seed` | 1 | Number or `"0x…"` hex. Every random choice in the scene comes from this seed. |
| `tempo` | 100 | BPM |
| `beatsPerBar` | 4 | |
| `tonic` | "C" | Global tonal centre |
| `scale` | "major" | Global scale key; see `docs/SCALES.md` |
| `ports` | | `[{ "overlap": "retrigger" \| "merge" \| "steal" }, …]`: what happens when two notes of the same pitch overlap on one port |
| `voices` | (required) | Up to 16 voices |
| `connections` | | `[{ "from": id, "to": id, "kind": "mutate" }]`: every note of `from` triggers one mutation in `to` at that voice's next step |
| `harmony` | | A harmonic timeline (Phase 3; see below). Without it the key stays fixed and the "chord" is the tonic triad. |
| `chordFollow` | "root" | How voices follow the harmony unless they say otherwise: `root`, `tones`, `key` or `fixed` (see below) |

## Harmony (spec §8)

The `harmony` block changes the chord, and optionally the key or mode, at harmonic-rhythm boundaries. Changes fall on bar lines of the master clock.

| Field | Default | Meaning |
|---|---|---|
| `mode` | `progression` if `progression` is given, else `static` | `progression` \| `weighted` \| `fifths` \| `relative` \| `modal-drift` \| `common-tone` \| `static` |
| `rhythm` | "2 bars" | Harmonic rhythm: a span (`"1 bars"`, `"3 beats"`), or a list of spans used in turn |
| `progression` | | A list of chord symbols, or objects `{ "chord", "bars" or "duration", "key", "scale", "type", "pedal" }`. A key or scale change lasts until the next one (or the loop back to the start). |
| `loop` | true | Progression: start again after the last chord; otherwise stay on it |
| `chord` | "triad" | Shape of generated chords: `triad`, `seventh`, `ninth`, `sus2`, `sus4`, `add9`, `six`, `power`, `quartal`, `quartal4` |
| `tension` | 0 | Chance (0–1) that a generated chord carries its seventh |
| `start` | "I" | First chord of a generated progression (numeral or degree) |
| `pedal` | none | A scale degree (`"I"`, `"V"` or a number) held under every chord: drones in `bass` mode and chords with `"bass": "pedal"` sound it |
| `weights` | "functional" | `weighted`: `functional` (strong pulls toward IV, V and I, few retrogressions), `uniform`, or a 7 × 7 table of from-degree × to-degree weights |
| `commonTones` | 0.5 | `weighted`: extra weight per pitch shared with the current chord |
| `direction` | "down" | `fifths`: `down` (I IV vii° iii vi ii V, the cycle of descending fifths) or `up` |
| `move` | "chord" | `fifths`: move the chord root within the key (`chord`) or the key itself (`key`) |
| `modes` | lydian … phrygian | `modal-drift`: the modes in order, brightest first; the tonic stays and the mode moves one step at a time |
| `stay` | 0.5 | `modal-drift`: chance of staying at each boundary |
| `phrase` | 4 | Bars in a phrase, for live changes quantised to the phrase |

`relative` alternates between the key and its relative major or minor. `common-tone` moves to a different diatonic chord that shares at least one tone with the current one, chosen at random.

**Chord symbols.** Roman numerals take their quality from the scale: in C major `ii` is D minor, `V7` the dominant seventh, `viiø7` half-diminished. If the numeral's case or mark contradicts the scale, the chord is built as written: `iv` in a major key is the borrowed minor subdominant, `V` in a minor key the major dominant. An accidental (`bVII`, `#iv°`) does the same; accidentals are measured from the major scale, so `bVI` and `bVII` are A♭ and B♭ in both C major and C minor. Suffixes: `7`, `maj7`, `9`, `sus2`, `sus4`, `add9`, `6`, `°`, `ø`, `+`. Bare numbers (`"5"`) are diatonic degrees counted from 1.

**Following the harmony.** Each voice chooses how it follows the harmony. The scene's `chordFollow` is the default; a voice's own `chordFollow` overrides it, and the choice can be changed live.
- `root` (default): the pattern moves with the chord root by the nearer way (V from I is down a fourth, not up a fifth) and stays inside the voice's range by octaves.
- `tones`: as `root`, and chord tones are weighted up whenever pitches are chosen.
- `key` (older name: `none`): follows key and scale changes only; the chord is ignored. Use it for an ostinato that should keep its shape over changing chords.
- `fixed`: ignores the harmony entirely and keeps the voice's own tonic and scale, even through key changes. Use it for pedal tones and independent layers.
- `auto` (voices only): the scene's default.
- `chordToneWeight` (default 6): the multiplier for chord tones under `tones`.

Voices whose pitches come from elsewhere (tintinnabuli T-voices, canons, chords, counterpoint) follow the key, or nothing with `fixed`. A strict tintinnabuli T-voice keeps its triad on the scene's tonic whatever the harmony does; `"triad": "chord"` (extended) makes it follow.

## Voice: common fields

| Field | Default | Meaning |
|---|---|---|
| `id` | (required) | Stable identifier. It also identifies the voice's random streams, so renaming a voice changes its random choices. |
| `name` | id | |
| `engine` | "steps" | `steps`, `turing`, `euclidean`, `drone`, `tintinnabuli-melody`, `tintinnabuli`, `isorhythm`, `pendulum`, `additive`, `canon`, `chords` or `counterpoint` |
| `copyOf` | | The id of another voice to duplicate. Keys given here override the original's. The copy shares the original's random streams, so it generates identical material; `"streams": "own"` gives it its own. `phasing` is never copied. |
| `port`, `channel` | 0, 1 | MIDI destination; channel is 1–16 |
| `step` | "1/16" | Length of one step |
| `rate` | [1, 1] | Clock ratio against the master clock. [3, 2] is faster; [401, 400] drifts slowly ahead for continuous phasing. |
| `register` | "C3" | The voice's tonic is placed nearest this note |
| `range` | register −5 … +19 | `[low, high]` notes for generated pitches |
| `tonic`, `scale` | scene | Per-voice override |
| `weights` | "root-fifth" | A preset (`root-anchored`, `root-fifth`, `triadic`, `stepwise`, `modal`, `pentatonic`, `adventurous`, `equal`) or an array of per-degree weights |
| `melodic` | | `maxInterval` in semitones. `repeat`, `step`, `leap`, `octave`, `up` and `down` are multipliers (1 = neutral). `tension` and `resolution` run 0–1. |
| `remap` | "auto" | How stored patterns follow harmonic changes: `auto`, `degree`, `nearest`, `proportional`, `chord-relative`, `absolute` |
| `velocity` | [70, 100] | Range |
| `gate`, `gateVariation` | 0.5, 0 | Fraction of the step (gate up to 2.0 for legato overlap) |
| `swing` | 0.5 | 0.5 is straight, about 0.67 is triplet feel. Swing moves when notes sound, never which notes are chosen. |
| `microOffsetTicks` | 0 | Constant delay in ticks (6720 per quarter note) |
| `muted` | false | A muted voice keeps running, so other voices that follow it still hear it |
| `mutation` | never | `every`: `never` \| `step` \| `cycle` \| `bars` \| `external`. `bars`: N. `probability`, `maxPerCycle`, `count`, `magnitude` (largest pitch move in scale degrees). `weights`: `{pitch, octave, rhythm, velocity}`. |
| `exceptions` | | Deliberate note-specific changes: `[{ "note": n }` or `{ "bar": b, "beat": x }`, then `"pitch"`, `"velocity"` or `"rest": true }]`. What sounds changes; the rules underneath continue unchanged. Up to 32 per voice. |
| `pattern` | | Hand-written layers that replace the generated ones: `pitch` (degrees, note names, `null` for a rest, `[…]` for a chord), `rhythm` (a string: `x` = note, `.` = rest, `-` = tie), `velocity` [ints], `gate` [fractions]. Layers may have different lengths. |

## Engine-specific blocks

**`steps`**: `pitchLength`, `rhythmLength`, `velocityLength`, `gateLength` (independent cycle lengths), `density` (0–1), `anchorFirst` (step 1 always plays).

**`turing`**: `length` (2–64). `knob` runs from −1 to 1: 1 is locked, 0 is fully random, and −1 is locked with inversion, which doubles the loop length. `extended` (pattern-memory mode). `pitchBits`. `mapping`: `weighted` or `linear`. `density` (0–8). `initial` (register value as hex). `lockedBits` (cycle positions whose bit never flips).

**`euclid`**: `steps`, `pulses`, `rotation`, `accents`, `accentRotation`, `accentBoost`, `controlOnly` (sends no notes; only drives `mutate` connections), `pitchLength` (1 = a single `degree`).

**`drone`**: `mode`: `tonic` \| `tonic-fifth` \| `triad` \| `pedal` (with a `pedal` list of degrees) \| `chord` (the harmony's current chord, voiced in the voice's range) \| `bass` (the harmony's pedal if there is one, else the chord root, as the nearest note within the range). `retriggerBars` (0 = hold). `followHarmony` (common tones keep sounding through harmonic changes).

**`melody`** (for `tintinnabuli-melody`):
- `mode`: `ascend-away` | `descend-away` | `descend-toward` | `ascend-toward` (Hillier's four modes; a phrase of length n has n + 1 notes, centre included), or the engine's own `expand` | `toward` | `ascend` | `descend` | `sequence`. An array of modes assigns one mode per phrase, cycling.
- `center` (a degree).
- `phrases`: an array of lengths (0–64), or `{ "shape": "arch" | "ascending" | "descending", "max": n }` or `{ "shape": "fibonacci", "count": n }`.
- `phrasing`: `{ "final", "rest", "boundary" }`. `final` and `rest` are in steps or note values. `boundary` is `retrigger` | `rest` | `tie` | `merge` | `omit` | `extend`. With `phrasing`, the melody generates its own rhythm, so `pattern.rhythm` is not allowed.
- `direction` (±1) and `alternate`: for `expand` and `toward` only.
- `returnToCenter`.
- `sequence` [degrees].

**`tintinnabuli`**:
- `source`: the M-voice's id.
- `positions`: e.g. [-1] or [1, -1]. Strict mode allows ±1 to ±3; `extended` allows up to ±8.
- `process`: `positions` (default) or `step` (the stepwise process of Summa).
- `alternation`: `continuous` (default) or `phrase` (restart at each M-phrase).
- `advance`: `notes` (default; only sounding M-notes advance the position sequence) or `events` (rests too).
- `start`: `superior` or `inferior`, the sign of the first position.
- `octave`: an octave shift applied after the rank is chosen, −4 to 4.
- `octaves`: `exclude` (default; Hillier's convention: pitches of the M-note's pitch class are not counted), `rest` (counted, not played) or `allow`.
- `triad`: `major` or `minor`. Any other quality, or an array of pitch classes, requires `extended`.
- `triadTonic`: default is the scene tonic, fixed when the scene is prepared.
- `unison`: `exclude` (default). `allow` requires `extended`.
- `register`: `keep`, `rest` or `reflect`; `fold` requires `extended`.
- `followEvery`.
- Extensions (`extended`: true; not part of Pärt's practice): `"triad": "chord"` takes the T-pitches from the current chord of the scene's `harmony`; `"order": "random"` chooses each T-note's position at random from `positions` instead of cycling through them.
- `duration`: `source`, `gate` or `until-next`.
- `velocity`: a fraction of the M-note's velocity.
- `timing`: `performed` or `logical`.
- `extended`.

See `docs/TINTINNABULI.md` for the rules themselves.

**`isorhythm`** (spec §10): a pitch cycle (color) and a rhythm cycle (talea) of independent lengths.
- `color`: a list of pitches (degrees, note names, `null`, chords). Alternatively `{ "generate": n }` generates n pitches from the voice's weights, or `{ "from": id }` borrows another voice's pitch layer, live.
- `talea`: a list of durations in steps or note values. An `"r"` prefix makes a rest, e.g. `"r2"`. Rests take no color. Alternatively `{ "euclid": [pulses, steps], "rotation": r }` or `{ "from": id }` (another voice's rhythm layer).
- `accents`: a third independent cycle. As a string, e.g. `"x..x."`, accented notes take the top of `velocity` and the others the bottom. As a list of velocities, e.g. `[100, 60, 75, 60, 85]`, the accents are graded.
- `colorRotation`, `taleaRotation`: start offsets.
- `scale`: `[num, den]`, rhythmic augmentation (`[2, 1]`) or diminution (`[1, 2]`) of the whole voice.

**`pendulum`** (spec §17): one note per step, swinging around a centre in scale degrees.
- `center` (a degree), `amplitude` (degrees), `side`: `both` | `above` | `below`, `start`: `up` | `down`, `stride` (degrees per step).
- `envelope`: `constant` | `expand` | `contract` | `breathe` | `damped`. It changes once per swing. Related settings:
  - `swing`: `period` (default) or `half`. A period is the full back-and-forth (centre, top, centre, bottom, centre); a one-sided pendulum completes a period with each excursion. `half` counts every return to the centre. Centre motion counts swings in the same unit;
  - `growth` (degrees per swing);
  - `min` and `max`;
  - `damping` (the fraction kept per swing);
  - `restart` (true: expand and contract start over at the limit; false: they stay there).
- `holdCenter` and `repeatExtremes`: extra steps spent at the centre and at each turning point.
- `centerMotion`: `{ "every": swings, "step": degrees }` or `{ "every": swings, "path": [degrees…] }`.
- `timing`: `even` (default) or `pendulum`. With `pendulum`, notes near the extremes last longer, up to `slowest` steps.
- The pendulum stays inside `range`: if a swing would cross it, the turning point moves in, so the shape of the swing is kept.

**`additive`** (spec §12): additive and subtractive processes on a phrase.
- `phrase`: elements are pitches; `null` is a rest. Optional `durations` cycle, in steps.
- `mode`:
  - `expand`: absent elements are left out, so the phrase grows;
  - `reveal`: absent elements are rests, so the frame is fixed;
  - `extend`: each element repeats 1 to `maxRepeat` times;
  - `fill`: rests are filled with the nearest note at least `fillOffset` places earlier.
- `order`: `start` | `end` | `center` | `random` (a seeded permutation) | `probability` (each absent element joins with `probability` at each stage), or a list of element indices.
- `process`: `add` | `subtract` | `add-subtract` | `subtract-add`. With `subtractOrder` set to `reverse` (default), removal runs in the reverse of `order`; with `same`, in the same order.
- `repeats`: how many passes each stage is played. A number, or a list cycled per stage. Default 2.
- `perStage`: elements added or removed per stage. `minimum`: elements always present (`expand`/`reveal`). `loop`: start the process again once it completes. Without `loop`, the final stage repeats indefinitely.

**`canon`** (spec §15): imitation of another voice.
- `source`: the voice imitated. `mode`:
  - `events` (default) imitates what the source actually plays, note by note;
  - `pattern` derives one full period of the source's pattern and plays it transformed on its own clock.
- `delay`: e.g. `"1 bars"`, `"2 beats"`, `"1/8"`, `"0"`.
- Pitch, applied in this order:
  1. `inversion`: `none` | `chromatic` | `diatonic`, about `axis` (a note, default C4);
  2. `interval`: a diatonic interval in scale steps (2 = a third), keeping chromatic alterations;
  3. `transpose`: in semitones;
  4. `octave`.
- `retrograde` and `scale` (`[num, den]`, augmentation or diminution) need `pattern` mode. In events mode the canon cannot see notes that have not happened yet.
- `eventOffset` (events mode): imitates the pitch of the source event n places earlier, at the time of the current one.
- `partial`: a mask over source events, e.g. `"x.x"`. `probability`: chance of imitating each event (seeded).
- `register`: `keep` | `fold` (by octaves into `range`) | `rest` (skip notes out of range).
- `timing`: `performed` (default) or `logical`. `performed` follows the leader as heard, swing and timing offsets included, as a second player would by ear. `logical` follows the written grid.
- `follow`: `live` (default; a pattern-mode canon re-derives when the source changes) or `snapshot`.
- A delayed canon may imitate a voice that imitates it, so cycles are possible. Every event carries a lineage count, and imitation stops after 8 generations. An immediate (`"0"`) cycle is refused.

**`chords`** (spec §21): voice-led chords on the harmony's current chord. The chord sounds as long as it lasts, unless a rhythm is given.
- `voices` (1–8, default 4), including the bass. The upper voices use the voice's `range`.
- `bass`: `root` (default) \| `pedal` (the harmony's pedal when there is one) \| `free` (any chord tone) \| `none` (all voices in the upper range). `bassRange`: [low, high], default a tenth below the range.
- `spacing`: `close` (upper voices within an octave) \| `open` \| `spread`. `inversion`: `any` \| `root` \| `first` \| `second` \| `third`.
- `maxMove` (semitones, default 7): the largest step of one upper voice between chords. `commonTones` (0–1, default 0.8): how strongly a shared tone stays in its voice. `parallels` (0–1, default 0.6): how strongly parallel fifths and octaves are avoided. `crossing` (default false).
- `chord`: `harmony` (default: the harmony's chord), a shape (`seventh`, `add9`, `quartal` … built on the harmony's root), or a list of semitones above the root. `tension` (0–1): chance of adding the seventh to each triad.
- `retriggerBars`: strike a held chord again every n bars. `parts`: one rhythm string per chord voice, bottom to top, on the voice's `step` (`x` strike, `.` rest, `-` hold), so each chord tone has its own ostinato.
- Voice leading searches the combinations of the nearest candidate pitches, scoring movement, completeness, doubling, spacing, common tones, parallels and crossing, and takes the best. It is deterministic, and its search is bounded so a chord change has a fixed worst-case cost.

**`counterpoint`** (spec §20): a line written note by note against one or more sounding voices, by weighted rules. In the spirit of species counterpoint, not a complete historical rule system: no suspensions (fourth species), no cambiata, no cadence formulas, no planning ahead. See `docs/PHASE3.md`.
- `source` (the primary voice), and/or `sources` (up to 4 in all; the first listed is primary). The line is consonant against all of them; motion rules apply against the primary.
- `rhythm`: `against` (default; notes start with the primary source's notes) or `own` (the voice's own rhythm: `pattern.rhythm`, or a generated one; each note is chosen against what the sources are sounding).
- `ratio` (1–4, `against` only): notes per source note, on the voice's `step`. 1 is first species, 2 second, 4 third.
- `strictness`: `strict` \| `moderate` (default) \| `loose` \| `free`. Strict forbids dissonance except passing tones between notes against the same source note, parallel and consecutive fifths and octaves, hidden fifths and octaves, unisons (except at the opening), crossing, tritone and seventh leaps and leaps beyond an octave. Moderate allows rare accented passing tones and the risk of a passing tone just before the next source note. Loose and free turn the prohibitions into ever lighter preferences.
- `position`: `auto` (above or below the primary source by register) \| `above` \| `below` \| `either`. `spacing` (semitones, default 19): wider distance from the sources is discouraged. `maxLeap` (default 12).
- `chordTones` (default 2 with a harmony, 1 without): weight of the current chord's tones.
- `choice` (0–1, default 0.7): 0 always takes the best-scoring note (the same line under any seed); 1 chooses in proportion to the scores.
- `duration` (`source` \| `gate`), `timing` (`performed` \| `logical`), `velocity` (relative to the source), `opening`: where the line opens on a perfect consonance (octave, fifth or unison): `composition` (default; the first note only), `cycle` (the first note of every cycle of the primary source, or of the line's own rhythm), or `none`.

**`phasing`** (spec §11): available on any clocked voice.
- `mode`:
  - `continuous`: the voice's clock runs fast or slow for `transition` until it has gained or lost exactly `shift`, then returns to the original rate;
  - `discrete`: the voice jumps by `shift` at once, then holds for `hold`.
- `shift`: steps (a number) or a note value. Default one step. In discrete mode it must be a whole number of steps.
- `curve` (continuous only): `linear` (default; a constant faster or slower tempo) or `smooth` (eases into the new tempo and back out). Both arrive exactly `shift` ahead.
- `direction`: `ahead` | `behind`. A backward drift needs `transition` longer than the shift (twice the shift with `smooth`). `offset`: a starting displacement in steps.
- `start`: when the first transition begins. `hold`: time spent at each new alignment.
- `transitions`: how many shifts before `after` takes effect:
  - `stabilize`: stop at the new alignment;
  - `continue`: keep shifting indefinitely;
  - `return`: the same number of shifts back to the start, then stop;
  - `cycle`: out and back, forever.
- Displacement is exact: the drift is integer arithmetic on the voice clock, so after n transitions the voice is exactly n × `shift` ahead, with no accumulated error.


## Runtime state

`genseq-render --state state.json` writes the engine's complete runtime state:
- pattern memory, including undo history and snapshots;
- random-stream counters;
- clocks and play positions;
- Turing registers;
- the harmonic timeline (position, key, generated chord and its random stream), chord voicings and counterpoint memory;
- held notes and scheduled notes.

`loadRuntimeState` restores it onto an engine prepared from the same scene, and playback then continues exactly where it stopped. This is how "resume" works; "recall from the beginning" is a plain `prepare`.
