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
| `beatsPerBar` | 4 | The meter's count, of `beatUnit` |
| `beatUnit` | 4 | 4 (quarters) or 8 (eighths). 6/8 is a bar of three quarters heard as two beats of three eighths; eighths fall in threes, the last group or two of two (7/8 is 3+2+2). Tempo and `"n beats"` stay in quarters. A transition keeps both. |
| `tonic` | "C" | Global tonal centre |
| `scale` | "major" | Global scale key; see `docs/SCALES.md` |
| `ports` | | `[{ "overlap": "retrigger" \| "merge" \| "steal" }, …]`: what happens when two notes of the same pitch overlap on one port |
| `voices` | (required) | Up to 16 voices |
| `connections` | | `[{ "from": id, "to": id, "kind": "mutate" }]`: every note of `from` triggers one mutation in `to` at that voice's next step |
| `harmony` | | A harmonic timeline (Phase 3; see below). Without it the key stays fixed and the "chord" is the tonic triad. |
| `chordFollow` | "root" | How voices follow the harmony unless they say otherwise: `root`, `tones`, `key` or `fixed` (see below) |
| `input` | | Live MIDI input: harmony from the keyboard, controller bindings, pads (Phase 5b; see below) |

## Harmony (spec §8)

The `harmony` block changes the chord, and optionally the key or mode, at harmonic-rhythm boundaries. Changes fall on bar lines of the master clock.

| Field | Default | Meaning |
|---|---|---|
| `mode` | `progression` if `progression` is given, else `static` | `progression` \| `weighted` \| `fifths` \| `relative` \| `modal-drift` \| `common-tone` \| `static` |
| `rhythm` | "2 bars" | Harmonic rhythm: a span (`"1 bars"`, `"3 beats"`), or a list of spans used in turn |
| `rate` | 1 | Multiplies the harmonic rhythm: 2 changes chord twice as often (0.125–8). The live harmony rate starts here; Save writes it |
| `progression` | | A list of chord symbols, or objects `{ "chord", "bars" or "duration", "key", "scale", "type", "pedal", "inversion", "bass" }`. A key or scale change lasts until the next one (or the loop back to the start). `inversion` (`root` \| `first` \| `second` \| `third`, or 0–3) and `bass` (a numeral or degree) say how a `chords` voice voices that chord alone, in place of its own `inversion` and `bass`; other voices ignore them. |
| `loop` | true | Progression: start again after the last chord; otherwise stay on it |
| `chord` | "triad" | Shape of generated chords: `triad`, `seventh`, `ninth`, `sus2`, `sus4`, `add9`, `six`, `power`, `quartal`, `quartal4` |
| `tension` | 0 | Chance (0–1) that a generated chord carries its seventh |
| `resolution` | 0 | Harmonic resolution (0–1): in `weighted` and `common-tone` modes, weights moves down a fifth or toward a more stable chord, and makes sevenths rarer. 0 leaves the harmony to its weights. |
| `start` | "I" | First chord of a generated progression (numeral or degree) |
| `pedal` | none | A scale degree (`"I"`, `"V"` or a number) held under every chord: drones in `bass` mode and chords with `"bass": "pedal"` sound it |
| `weights` | "functional" | `weighted`: `functional` (strong pulls toward IV, V and I, few retrogressions), `uniform`, or a 7 × 7 table of from-degree × to-degree weights |
| `commonTones` | 0.5 | `weighted`: extra weight per pitch shared with the current chord |
| `direction` | "down" | `fifths`: `down` (I IV vii° iii vi ii V, the cycle of descending fifths) or `up` |
| `move` | "chord" | `fifths`: move the chord root within the key (`chord`) or the key itself (`key`). In a scale without seven notes the chord moves to the degree nearest a fifth away, never to itself |
| `modes` | lydian … phrygian | `modal-drift`: the modes in order, brightest first; the tonic stays and the mode moves one step at a time |
| `stay` | 0.5 | `modal-drift`: chance of staying at each boundary |
| `phrase` | 4 | Bars in a phrase, for live changes quantised to the phrase |

`relative` alternates between the key and its relative major or minor. `common-tone` moves to a different diatonic chord that shares at least one tone with the current one, chosen at random.

**Chord symbols.** Roman numerals take their quality from the scale: in C major `ii` is D minor, `V7` the dominant seventh, `viiø7` half-diminished. If the numeral's case or mark contradicts the scale, the chord is built as written: `iv` in a major key is the borrowed minor subdominant, `V` in a minor key the major dominant. An accidental (`bVII`, `#iv°`) does the same; accidentals are measured from the major scale, so `bVI` and `bVII` are A♭ and B♭ in both C major and C minor. Suffixes: `7`, `maj7`, `9`, `sus2`, `sus4`, `add9`, `6`, `°`, `ø`, `+`. Bare numbers (`"5"`) are diatonic degrees counted from 1. This holds in any scale, not only seven-note ones: in an octatonic or pentatonic key a numeral whose chord the scale cannot build is built as written, and the root is taken as the nearest scale degree. Accidentals beyond a double sharp or double flat are rejected.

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
| `engine` | "steps" | `steps`, `turing`, `euclidean`, `drone`, `tintinnabuli-melody`, `tintinnabuli`, `isorhythm`, `pendulum`, `additive`, `canon`, `chords`, `counterpoint` or `echo` |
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
| `noteGate` | none | The share of each note's value that sounds, 0.05–1.5, whatever gate it was written with (a phrase's own, a pattern's articulation, `gate`). A voice that takes its lengths from its source (canon, T-voice, counterpoint against) sounds that share of the source's note. Live: `gs_host_voice_set` 6, per mille, 0 as written |
| `swing` | 0.5 | 0.5 is straight, about 0.67 is triplet feel. Swing moves when notes sound, never which notes are chosen. |
| `microOffsetTicks` | 0 | Constant delay in ticks (6720 per quarter note) |
| `muted` | false | A muted voice keeps running, so other voices that follow it still hear it |
| `mutation` | never | `every`: `never` \| `step` \| `cycle` \| `bars` \| `external`. `bars`: N. `probability`, `maxPerCycle`, `count`, `magnitude` (largest pitch move in scale degrees). `weights`: `{pitch, octave, rhythm, velocity}`. |
| `exceptions` | | Deliberate note-specific changes: `[{ "note": n }` or `{ "bar": b, "beat": x }`, then `"pitch"`, `"velocity"` or `"rest": true }]`. What sounds changes; the rules underneath continue unchanged. Up to 32 per voice. |
| `pattern` | | Hand-written layers that replace the generated ones: `pitch` (degrees, a degree moved off the scale as `"3#"` or `"6b"`, note names, `null` for a rest, `[…]` for a chord), `rhythm` (a string: `x` = note, `.` = rest, `-` = tie, `2`–`8` = a note ratcheted that many times; any of them followed by `*n` lasts n steps, e.g. `"x*3.x-*2"`), `velocity` [ints], `gate` [fractions]. Layers may have different lengths. |
| `humanize` | | Performance deviations, on their own random stream, so they never change which notes are chosen. `timing`: the largest deviation in ms, early or late (0–100). `drift`: 0 = each note independent, 1 = a slow random walk (the voice rushes and drags). `velocity`: ± velocity. `gate`: ± fraction of the note length. Followers by ear hear the humanised timing. |
| `ratchet` | | Generated ratchets: `probability` per trigger, `min`/`max` repeats (2–8), `ramp` (velocity of the last repeat relative to the first, −1 … 1), `spacing`: `even`, `accelerando` or `ritardando`. `ramp` and `spacing` also apply to ratchets written in the rhythm. Followers hear the first repeat only. Drones and chord parts are never ratcheted. |
| `density` | 1 | Scales every trigger's probability (0–1). Above 1 (up to 2), rests are filled with quiet repetitions of the coming pitch, without advancing the pattern. Usually set by the Density macro rather than here. |
| `octave` | 0 | Moves what sounds by octaves (−3 … 3). Refused for voices whose register is part of a rule (see the strictness guard). |
| `delayAware` | 0 | How the voice listens to the scene's `delay`: a number (0–1, how strongly triggers thin where echoes are predicted) or `{ "density": 0–1, "pitch": true }`. `pitch` moves a note a semitone or tone when it would rub against an echo of a pitch that has left the scale (after a key change). |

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

**`motif`** (Satie addendum, `docs/SATIE.md`): a motif stated phrase by phrase, developed, with silences and an optional answering chord.

- **`notes`**: scale degrees, `null` for a rest (up to 48). If omitted, a motif of `generate` notes (default 5) is made from the seed.
- **`durations`**: steps or note values, cycled. For a generated motif without durations, they are drawn from 1, 2, 2 and 3 steps.
- **`motifs`**: several motifs in place of `notes`, up to four: `[ { "notes": […], "durations": […] }, … ]`. A motif without its own durations takes the block's.
- **`count`** (default 1): the number of motifs to generate when none is written.
- **`finalHold`**: a generated motif's last note lasts at least this long (steps or a note value).
- **`form`**: the order of statements, repeated, e.g. `"A A B B A' A'"`.
  - Letters name motifs (A is the first).
  - A plain letter is the motif as it stands.
  - A primed letter (`'` or `′`) is one development of it. A run of the same primed letter repeats that variant.
  - Without a form: motif A, developed by chance (`develop`).
- **`intro`**: silence before the first phrase only, in steps or a note value (`"12/4"` is four bars of 3/4).
- **`textures`**: scorings taken in turn, one per phrase: `[ { "chord": [0, -7], "velocity": 42 }, … ]`.
  - `chord`: scale degrees relative to each note (0 the note itself); empty is the line alone.
  - `velocity`: an absolute MIDI velocity, in place of the phrase's arch.
  - The chord moves with the line when the line is folded into range.
  - It makes the voice polyphonic.
- **`develop`** (default 0.6): the chance a phrase is developed.
- **`drift`** (default 0): the chance a development becomes the motif from then on.
- **`returnEvery`** (default 0, never): phrases between statements of the original.
- **`locked`**: never developed.
- **`weights`**: an object over `repetition`, `transposition`, `augmentation`, `diminution`, `extension`, `fragmentation`, `ornamentation`, `inversion`, `modal` and `reharmonization`. The last three are 0 unless named.
- **`modes`**: scale names for `modal` reinterpretation, each on the voice's tonic, e.g. `["aeolian", "mixolydian"]`.
- **`consonant`** (default false): with `textures`, a chord that would hold a tritone (a diminished triad, or F over B) is re-read with the note as the fifth, third or root of a major or minor chord, in that order of preference (within `readings`). The Ogive uses it.
- **`readings`**: for `reharmonization`, which members of its chord a note may be: any of `root`, `third`, `fifth` (default all three). Needs `textures`.
  - Default: 3, 3, 1, 1, 2, 2, 2, 0.
  - A given object names the only developments used.
- **`transpose`** (default 3): the largest transposition, in scale steps.
- **`silence`**: steps of rest after each phrase: a number, a note value, or `[shortest, longest]` (default `[2, 4]`).
- **`response`**: `{ "chord": [degrees], "length", "velocity", "from": "last" | "tonic" }`.
  - A held chord after each phrase, with degrees relative to the phrase's last note.
  - It lasts `length`, or the whole silence when no length is given.
  - It makes the voice polyphonic.

Notes are kept in the voice's range by octave. Modulation targets: `development`, `silence`.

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
- `fit`: `free` (default) \| `strict` \| an amount 0 … 1. How far the chords are held to a pitch collection. `free` lets the harmony go beyond it (the default, and what the Satie presets use); `strict` moves every chord tone outside the collection to its nearest member (up first on a tie); an amount is the chance, per chord, of doing so. `collection`: a voice id (that voice's scale and tonic, e.g. the melody's), `{"scale": "gnossienne"}` (a named scale on this voice's tonic), or omitted (this voice's own scale).
- Voice leading searches the combinations of the nearest candidate pitches, scoring movement, completeness, doubling, spacing, common tones, parallels and crossing, and takes the best. It is deterministic, and its search is bounded so a chord change has a fixed worst-case cost.

**`counterpoint`** (spec §20): a line written note by note against one or more sounding voices, by weighted rules. In the spirit of species counterpoint, not a complete historical rule system: no suspensions (fourth species), no cambiata, no cadence formulas, no planning ahead. See `docs/PHASE3.md`.
- `source` (the primary voice), and/or `sources` (up to 4 in all; the first listed is primary). The line is consonant against all of them; motion rules apply against the primary.
- `rhythm`: `against` (default; notes start with the primary source's notes) or `own` (the voice's own rhythm: `pattern.rhythm`, or a generated one; each note is chosen against what the sources are sounding).
- `ratio` (1–4, `against` only): notes per source note, on the voice's `step`. 1 is first species, 2 second, 4 third.
- `strictness`: `strict` \| `moderate` (default) \| `loose` \| `free`. Strict forbids dissonance except passing tones between notes against the same source note, parallel and consecutive fifths and octaves, hidden fifths and octaves, unisons (except at the opening), crossing, tritone and seventh leaps and leaps beyond an octave. Moderate allows rare accented passing tones and the risk of a passing tone just before the next source note. Loose and free turn the prohibitions into ever lighter preferences.
- `position`: `auto` (above or below the primary source by register) \| `above` \| `below` \| `either`. `spacing` (semitones, default 19): wider distance from the sources is discouraged. `maxLeap` (default 12).
- `chordTones` (default 2 with a harmony, 1 without): weight of the current chord's tones.
- `choice` (0–1, default 0.7): 0 always takes the best-scoring note (the same line under any seed); 1 chooses in proportion to the scores.
- `duration` (`source` \| `gate`), `timing` (`performed` \| `logical`), `velocity` (relative to the source), `opening`: where the line opens on a perfect consonance (octave, fifth or unison): `composition` (default; the first note only), `cycle` (the first note of every cycle of the primary source, or of the line's own rhythm), or `none`. When no perfect consonance lies in the line's range, the opening takes the nearest allowed consonance rather than falling silent.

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


### `markov` (Markov chains)

Learns pitch (scale degrees, order 1 or 2) and rhythm (note and rest lengths) from `learn` phrases, a `learnFile` (MIDI) and/or a voice it listens to (`from`). It then generates with the same tendencies. The keys are `order`, `rhythmOrder`, `change`, `novelty`, `length`, `learn`, `learnFile`, `from` and `listen`; see `docs/MARKOV.md`.

`model` is what a chain had learned, as Save writes it: `{ "pitch": [[context, [[state, count], …]], …], "rhythm": […], "learned": n }`. With it the voice starts knowing exactly that, and `learn` and `learnFile` are not taught again (Forget returns to the model).

**Save and what a voice has become.** Saving a scene from the app writes a voice's state where it has moved since the scene loaded: a step pattern's layers (`pattern`), a Turing register (`turing.initial`), a cellular generation (`cellular.start`), a Markov model (`markov.model`), motifs drift has changed (`motif.notes` or `motif.motifs`, with their durations: the file starts from them, and Return goes back to them), and a take playing in the voice's place (`take`, played from the start when the file opens; a released take is left out). Untouched voices are left to the seed.

### `cellular` (cellular automata)

`type` is `elementary` (one row, Wolfram `rule` 0–255; the neighbourhood picks the degree) or `life` (a grid of `rows` pitch rows, `lifeRule` such as `"B3/S23"`; columns sound as chords up to `maxNotes`). The other keys are `width`, `every`, `start` (`centre`, `random` with `density`, or rows of `x`/`.`), `degrees`, `wrap` and `reseed`; see `docs/CELLULAR.md`.

### `echo` (MIDI echo, Phase 4)

Real repeated notes of another voice, on this voice's own port and channel. Echo notes are marked; tintinnabuli, canon, counterpoint and other echo voices ignore them unless told otherwise.

| Field | Default | Meaning |
|---|---|---|
| `source` | (required) | The voice to echo |
| `time` | (required) | Between repeats: a note value (`"3/16"`, `"1/4."`) or milliseconds (converted at the scene tempo, so its relation to the grid changes if the tempo does, as with a real delay unit) |
| `repeats` | 3 | 1–16 |
| `feedback` | 0.6 | Velocity of each repeat relative to the one before (0–0.95) |
| `transpose` | 0 | Scale degrees per repeat (−7 … 7); 1 climbs the scale a step per repeat |
| `probability` | 1 | Chance of each repeat |
| `acceptEchoes` | false | Also echo the source's own echoes (bounded by the lineage limit) |
| `timing` | "performed" | `performed` echoes the humanised timing; `logical` echoes the grid |

### `live` (a played voice, Phase 5b)

Engine `live`: the notes come from a MIDI input instead of a generator. They sound on the voice's own port and channel (unless `thru` is off) and go into the voice graph like any source's notes, so a tintinnabuli voice, a counterpoint line, a canon or an echo can follow a player.

| Field | Default | Meaning |
|---|---|---|
| `channel` | "any" | Input channel 1–16, or `"any"` |
| `port` | "any" | Input port, or `"any"` |
| `range` | full | Only notes in `[low, high]`: a keyboard split, e.g. `["C4", "C7"]` for the right hand |
| `thru` | true | Sound the played notes. Off: the voice only feeds the voices that follow it. |
| `quantize` | "none" | `scale` pulls each note to the nearest note of the voice's scale (ties go down); `chord` to the nearest chord tone |
| `velocity` | "played" | Or a fixed 1–127. The `velocity` modulation parameter (Tension) is added. |
| `transpose` | 0 | Semitones (−48 … 48) |

What the followers do with a held note:
- **Tintinnabuli** with `"duration": "source"` holds its answer as long as the played note is held, and lets go with it. A new note replaces the answer; the late release of an earlier note does not end the new answer.
- **Counterpoint** treats a released source as silent.
- **Canon** and **echo** copies of a played note have this voice's own length (`step` × `gate`), because a played note's length is not known when it starts. Give an echo voice a `step` such as `"3/8"` for longer echoes.
- A live voice's notes trigger `connections` (mutations) and envelopes like any voice's.

Not allowed: a live voice as the source of a pattern-mode canon or of an isorhythm (it has no stored pattern).

## Scene: modulation, macros and delay (Phase 4)

### `modulation`

```json
"modulation": {
  "sources": [
    { "id": "slow", "shape": "sine", "period": "8 bars", "phase": 0.25 },
    { "id": "wander", "shape": "smooth", "period": "2 bars" },
    { "id": "kickEnv", "shape": "envelope", "trigger": "kick", "on": "notes", "attack": "0", "hold": "0", "decay": "1/8" }
  ],
  "routes": [
    { "from": "slow", "to": "density", "voice": "mel", "depth": 0.3 },
    { "from": "kickEnv", "to": "velocity", "depth": 0.2 },
    { "from": "slow", "to": "octave", "voice": "mel", "depth": 0.17, "unipolar": true }
  ]
}
```

- **Sources** (up to 16): `sine`, `triangle`, `ramp`, `ramp-down`, `square`, `random` (a new value each period), `smooth` (random values joined smoothly), `envelope`. Periods run from 1/16 to 4096 bars; `phase` is a fraction of the period or a duration. Every source is a function of the master timeline, so after a relocation or a resumed save it is in the same phase, and a random source gives the same values. An envelope is triggered by a voice's notes (`"on": "notes"`), its phrase starts (`"on": "phrase"`), or a fixed interval (`"every": "2 bars"`); it acts from the instant after its trigger.
- **Routes** (up to 96 with the macros): `from` a source or a macro name, `to` a parameter, optionally one `voice` (default: every voice it applies to), `depth` −1 … 1 of the parameter's range, `unipolar` to swing 0 … 1 instead of −1 … 1.

| Parameter | Range | Takes effect | Reaches |
|---|---|---|---|
| `density` | 0 … 2 | each step | voices with their own rhythm |
| `velocity` | −64 … 64 | each note | every voice |
| `gate` | ×0.1 … ×2 | each note | every voice |
| `swing` | 0.5 … 0.75 | each step | voices with their own rhythm |
| `humanize` | ×0 … ×2 | each note | humanised voices |
| `ratchet` | 0 … 1 | each step | voices with their own rhythm |
| `mutation` | 0 … 1 | when a mutation is due | voices that mutate |
| `turingKnob` | −1 … 1 | each step | Turing voices |
| `pulses` | 0 … 32 | the end of a cycle | Euclidean voices |
| `octave` | −3 … 3 | the bar line | voices with their own pitches, unless guarded |
| `strictness` | strict … free | the bar line | counterpoint, unless written strict |
| `choice` | 0 … 1 | each note | counterpoint |
| `harmonyTension` | 0 … 1 | each chord change | the scene |
| `harmonyRate` | ×½ … ×2 | each chord change | the scene |
| `delayAware` | 0 … 1 | each step | delay-aware voices |
| `echoFeedback` | 0 … 0.95 | each echo | echo voices |

With no modulation at all, or with everything at its neutral value, a scene plays exactly as written.

### The strictness guard

Some parameters define a rule, and modulation never reaches them:
- `octave` on a tintinnabuli T-voice (the register is part of the rule; extended T-voices have no pitches of their own to move), on a tintinnabuli melody (its mode fixes its register), on counterpoint (pitches are chosen against the sources) and on a canon (the interval is the canon);
- `strictness` on a counterpoint line written `strict`;
- `delayAware.pitch` on the same voices as `octave`.

A refused route is skipped for that voice, and the engine reports it once (`Engine::guardLog()`), for example `lfo -> octave: refused for voice 't' (the register is part of the tintinnabuli rule)`. A route to one named voice that has nothing to act on is reported too.

### `macros`

Fifteen performance controls, each 0 … 1, with 0.5 meaning "as written". The first seven are the Phase 4 macros; the last eight are the Satie character controls (`docs/SATIE.md`):

| Macro | Factory mapping |
|---|---|
| `memory` | fewer mutations; the Turing knob towards locked |
| `density` | trigger probability (and filled rests above the middle); Euclidean pulses ±4 |
| `complexity` | generated ratchets; counterpoint choice |
| `evolution` | more mutations; faster harmonic rhythm (×½ … ×2) |
| `tension` | harmonic tension (sevenths, unstable chords); velocity ±19 |
| `space` | shorter notes; lower density; stronger delay awareness; longer echo tails |
| `motion` | humanisation ×0 … ×2; swing up to 0.6 |
| `phraseLength` | motif developments tilted toward extension and augmentation (up) or fragmentation and diminution (down) |
| `resolution` | melodic, harmonic and ornamental resolution together (see `docs/SATIE.md`) |

The Satie page's other names are labels for existing controls: Activity is `evolution`, Silence is `space`, Richness is `tension`, Expression is `motion`, Harmonic movement is the harmony rate and Ambiguity is Chromaticism with Gravity.

Modulation targets added for them, also available to routes: `ornamentRate`, `ornamentResolution` (−4 … 4 steps along immediate, delayed, harmony, phrase, none), `melodicResolution` (a line's pull toward stable pitches), `harmonicResolution` (the harmony's pull toward stable chords; scene-wide), `phraseLength` (motif) and `chordTension` (chords voices).

`"macros": { "space": 0.7 }` sets a starting value. `"macros": { "tension": { "value": 0.3, "targets": [ { "to": "velocity", "depth": 0.2 } ] } }` replaces the factory mapping with your own. Macros can be moved live (`cmdSetMacro`). `"lfo": { "shape": "sine", "period": "4 bars", "depth": 0.5 }` inside a macro's object gives it a modulator that moves it around its setting (`docs/MACRO_MODULATION.md`).

### `delay`

The delay unit the music is played through, so the engine can predict its echoes:

| Field | Default | Meaning |
|---|---|---|
| `time` | (required) | A note value or milliseconds |
| `feedback` | 0.45 | Level of each echo relative to the one before |
| `level` | 0.6 | Level of the first echo |
| `threshold` | 0.05 | Echoes below this level are inaudible and not predicted |
| `voices` | all | The voices sent to the delay |
| `active` | true | |

The predicted echoes, and the notes echo voices have scheduled, go into an occupancy map: the predicted energy (velocity × level) and pitch classes for every 1/64 note, 128 beats ahead. Delay-aware voices consult it.

## Scene: Harmonic Gravity (Satie addendum)

How strongly lines and harmony are drawn back to an anchor. It is separate from tension, resolution and chromaticism. Without the field the engine is exactly as before. Full design: `docs/SATIE.md`.

| Field | Values | |
|---|---|---|
| `gravity` (scene) | `0 … 1`, `"strong"` (0.85), `"moderate"` (0.55), `"weak"` (0.25), `"none"` (0), or an object | |
| `gravity.amount` | as above | |
| `gravity.anchor` | `"tonic"` (default), `"chord"`, or a note name (`"E"`) | what lines are drawn to |
| `gravity.pull` | `0 … 1`, default 0.5 | how much more likely a return becomes the longer a line stays away |
| `gravity.harmony` | `0 … 1` | the harmony's own amount (weighted, common-tone and modal-drift modes); default `amount` |
| `gravity.stable` | a list of intervals above the anchor: `b9 9 b3 3 4 11 #11 b6 6 13 7 b7 maj7` | heard as stable (level 2, as the triad), e.g. `["maj7", "9"]`; a voice's own list replaces the scene's |
| `gravity` (voice) | as the scene's, without `harmony` | this voice's own, in place of the scene's |

It acts on generated pitch patterns, pitch mutations and Turing machines, and in the harmony's weighted, common-tone and modal-drift modes. Strict tintinnabuli voices are not affected.

Modulation targets: `gravity` (a voice) and `harmonyGravity` (the scene). Controller target: `"to": "gravity"`. Performance command: `{ "do": "gravity", "value": 0.2 }`, or `-1` for the scene's value.

## Scene: contextual chromaticism (Satie addendum)

Ornaments chosen target first, as a layer over what a voice plays. They are never written into its patterns. Full design: `docs/SATIE.md`.

| Field | Values | |
|---|---|---|
| `chromaticism` (scene) | `0 … 1`, or `{ "amount", "budget" }` | chance a chromatic form is used where one exists (default 0: the scale only); `budget` 0 … 1 sets the ensemble tension budget |
| `ornament` (voice) | a mode name, or an object | switches ornaments on for the voice |
| `take` (voice) | `{ "bars": 2, "notes": [[onset, length, pitch, velocity], …] }` | a captured take, looped in the voice's place from the start (its own generation runs silently beneath). Onsets and lengths in ticks, 6720 a quarter, fractions allowed; onsets from the take's start (a first note up to a 32nd early is allowed). Up to 256 notes, 1–64 bars. `takeJson` writes one. |
| `ornament.mode` | `strict`, `ornamental` (default), `expressive`, `modal`, `ambiguous`, `free` | |
| `ornament.rate` | `0 … 1`, default 0.25 | chance a note is ornamented where one fits |
| `ornament.length` | a note value, default `"1/16"` | an ornament note |
| `ornament.resolution` | `immediate` (default), `delayed`, `phrase`, `harmony`, `none`, or an amount 0 … 1 (1 immediate … 0 none) | |
| `ornament.chromaticism` | `0 … 1` | the voice's own, in place of the scene's |

Modulation target: `chromaticism`. Controller target: `"to": "chromaticism"`. Performance commands: `"do": "chromaticism"` and `"do": "tensionBudget"` (a number, or `"none"`).

## Scene: controller output (Phase 5)

`cc` is a list of up to 32 lanes. Each sends a modulation source or a macro to a synth as MIDI controllers:

```json
"cc": [
  { "cc": 74, "from": "wander", "voice": "chords", "range": [40, 110], "rate": 30 },
  { "cc": 1, "hiRes": true, "from": "tension", "port": 0, "channel": 4 },
  { "type": "pitchbend", "from": "slow", "voice": "lead", "range": [6144, 10240] },
  { "type": "pressure", "from": "kickEnv", "channel": 2 }
],
"ccRate": 500
```

| Field | Default | Meaning |
|---|---|---|
| `type` | "cc" | `cc`, `pitchbend` or `pressure` (channel aftertouch) |
| `cc` | (required for cc) | 0–119. Numbers 120–127 are channel mode messages and are refused. |
| `hiRes` | false | 14-bit: the coarse value on `cc` (0–31) and the fine value on `cc + 32` |
| `from` | (required) | A modulation source id or a macro name |
| `voice` | | Use this voice's port and channel. The lane is silent while the voice is muted. |
| `port`, `channel` | 0, 1 | Otherwise |
| `range` | full | Output range: 0–127, or 0–16383 for 14-bit and pitch bend (8192 is the centre). The whole swing of the source maps onto it; an envelope's 0 … 1 maps onto it from `low`. |
| `rate` | 30 | At most this many values a second (1–200) |

- A lane sends only when its value changes. A macro lane therefore sends once, and again only when the macro moves.
- `ccRate` (10–1000, default 500) limits each port to that many controller messages a second, which leaves room for notes on a 5-pin DIN cable. Lanes that share a port take turns, so none is starved.
- At the same instant, controllers are sent before notes, so a filter is set before the note it shapes.

## Scene: live MIDI input (Phase 5b)

```json
"input": {
  "harmony": { "mode": "chord", "range": ["C2", "B3"], "quantize": "bar" },
  "cc": [ { "cc": 1, "to": "space" }, { "cc": 64, "to": "hold" }, { "cc": 21, "channel": 2, "to": "turingKnob", "voice": "bass", "range": [-0.5, 1] } ],
  "notes": [ { "note": "C1", "do": "hold" }, { "note": 37, "channel": 10, "do": "mutate", "voice": "lead" } ]
}
```

### `input.harmony`: chords and keys from the keyboard

| Field | Default | Meaning |
|---|---|---|
| `mode` | "chord" | `chord`: the chord you hold becomes the harmony. `key`: it sets the key (its root becomes the tonic). |
| `channel`, `port` | "any" | |
| `range` | full | Only notes in `[low, high]` count, e.g. the left hand below middle C |
| `quantize` | "bar" | When the change takes effect: `now`, `beat`, `bar`, `chord`, `phrase` (as for live harmony commands) |
| `gather` | 40 | Milliseconds: notes this close together are one chord. With `now`, the chord is read this long after its first note. |
| `holdTimeline` | true | Chord mode: after a played chord the harmonic timeline waits (as if held) until it is resumed — by a pad, a pedal or the interface. Off: the timeline continues from its own next change. |
| `detectScale` | true | Key mode: a major third gives `major`, a minor third `natural-minor`; a chord with no third keeps the scale |

- Chords are recognised from what is held when each note arrives: triads (major, minor, diminished, augmented), sus2/sus4, power chords, sixths, add9, sevenths (dominant, major, minor, minor-major, half-diminished, diminished) and ninths. The lowest note is preferred as the root, so C/E reads as C. A missing fifth is allowed.
- The chord is named in the current key: D F A C in C major is ii7, B♭ D F is ♭VII, A♭ C E♭ in C minor is VI. A chord on a scale degree is the scale's own chord unless what you play differs (a C7 in C major sounds as C7, not Cmaj7).
- A single note is the scale's own triad on it (a major triad if it lies outside the scale).
- A newer reading replaces one still waiting for its quantise point. A note that arrives within `gather` after a chord took effect corrects that chord at once, so a chord played a little late across the bar line still lands on the bar.
- A played chord does not use up the progression's next chord: when the timeline resumes, the progression continues where it was.

### `input.cc`: controllers

| Field | Default | Meaning |
|---|---|---|
| `cc` | (required) | 0–119 |
| `channel`, `port` | "any" | |
| `to` | (required) | A macro name (`memory`, `density`, `complexity`, `evolution`, `tension`, `space`, `motion`), `harmonyTension`, `harmonyRate`, `turingKnob` (with `voice`) or `hold` |
| `voice` | | For `turingKnob`: a Turing voice |
| `range` | [0, 1] | The part of the target the controller sweeps; `turingKnob` −1 … 1. `harmonyRate`: 0 is a quarter as often, 0.5 as written, 1 four times as often. |
| `pickup` | true | Soft takeover: the controller does nothing until it reaches (or passes) the target's current value, so the music does not jump when a knob and the scene disagree |

`hold` is a sustain pedal: down (≥ 64) holds the current chord, up lets the timeline go on.

Controllers can also be **learned** from the interface: `cmdLearnCc(target, macro or voice)` binds the next controller that moves, replacing any binding of that target and any binding of that controller. `cmdClearCc` removes a target's bindings; `cmdLearnCancel` stops waiting. Learned bindings are part of the runtime state.

### `input.notes`: pads and footswitches

| Field | Default | Meaning |
|---|---|---|
| `note` | (required) | A note name or number |
| `channel`, `port` | "any" | |
| `do` | (required) | `advance` (next chord), `hold` (a toggle: hold / resume), `sustain` (hold while pressed), `resolve` (a cadence), `mutate`, `undo`, `capture` (these three with `voice`) |
| `voice` | | For `mutate`, `undo`, `capture` |
| `quantize` | "bar" | For harmonic actions |

A pad's note does nothing else: it is not played by a live voice and does not count towards a chord.

### Input in performance files

A performance (`genseq-render … --performance file.json`) can play input as well as commands, which is how a live scene is heard without a keyboard:

```json
{ "bar": 2, "beat": 4.6, "do": "play", "note": ["F2", "A2", "C3"], "length": "3/2", "velocity": 64, "spread": 12 },
{ "bar": 9, "beat": 1, "do": "cc", "cc": 1, "value": 40 }
```

`play`: one note or a list (`spread`: milliseconds between a chord's notes), `length` a note value, `velocity`, `channel` (1–16), `port`. `cc`: `cc`, `value` (0–127), `channel`, `port`.

### Transitions in performance files

`{ "bar": 9, "do": "transition", "scene": "other.json", "bars": 8, "switch": 0.5, "curve": "smooth", "quantize": "bar", "align": 0 }` moves to another scene file while playing. Fields and behaviour: `docs/LIVE_CONTROL.md` and `docs/PHASE5.md` (5c). The target must have the same `beatsPerBar`.

### For the platform layer

The interface pushes each incoming message into `Engine::input()` (a lock-free queue, safe from the MIDI thread) as `InputEvent { time, port, status, d1, d2 }`, with `time` the master (musical) time it arrived. `render` reads them in time order; a message stamped in the past takes effect at once. Played notes are passed through after `outputLatency()`, like everything else the engine sends.

## Scene: long form

`form`: sections of a number of bars that move macros along a smooth curve (`macros`, `ramp`), `mute` / `unmute` voices, and change `key`. `end` is `loop`, `hold` or `stop`. A hand on a macro takes it from the form until the next section. See `docs/FORM.md`.

## Scene: automation

`automation`: macro lanes that loop, each `{ "macro", "bars", "points": [[bar, value], …] }`. Lanes of different lengths run independently. See `docs/AUTOMATION.md`.

## Variants (the preset browser)

A scene file may be written as a variant of another:

```json
{ "basedOn": "../satie_gnossienne", "name": "Gnossienne, strict fit",
  "voices": [ { "id": "acc", "chords": { "fit": "strict" } } ] }
```

- `basedOn` is a path relative to the file; `.json` may be left off. A variant may itself be based on a variant, up to four deep.
- The rest of the file is a merge patch (RFC 7386) over the base scene. Objects merge key by key, `null` removes a key, and anything else replaces it.
- One extension: `voices` merge by voice `id`. A voice with an id the base has is patched, a new id is added, and `{ "id": "mel", "remove": true }` removes one.
- `variantPatch(base, scene, name)` writes the smallest such file for an edited scene: what the interface stores under "Yours". Factory examples are in `presets/variants/`.

`addVoices(scene, other, ...)` gives the preset browser's "Add voices": `scene` with `other`'s voices appended, keeping `scene`'s harmony, tempo and everything else. An id already taken is renamed (`mel` → `mel2`), and references to it inside the added voices follow (a chord voice fitting to `mel` now fits to `mel2`). A channel already used on the same port moves to the lowest free one. The changes are listed for the interface to show. More than 16 voices is refused. The app then moves to the result with a scene transition, so the voices already playing carry on untouched.

## Runtime state

`genseq-render --state state.json` writes the engine's complete runtime state:
- pattern memory, including undo history and snapshots;
- random-stream counters;
- clocks and play positions;
- Turing registers;
- the harmonic timeline (position, key, generated chord and its random stream), chord voicings and counterpoint memory;
- controller lanes (last value sent, next time, port budget),
- macro values, envelope triggers, values held until their next boundary (octave, strictness, pulses), the humanisation walk, waiting echoes and the occupancy map;
- held notes and scheduled notes;
- live input: notes held on the input (and what they sound as), input waiting for its time, the keyboard harmony's held notes and its waiting chord, controller bindings (including learned ones, and whether each has been picked up);
- a transition under way (`"transition"`): its phase, start, switch and end times, the macros it moves between, and for each voice whether it is fading, interpolating or waiting to switch, with the values it moves between. To resume one, prepare the same target scene with `prepareTransition` before `loadRuntimeState`; without it the load fails.

`loadRuntimeState` restores it onto an engine prepared from the same scene, and playback then continues exactly where it stopped. This is how "resume" works; "recall from the beginning" is a plain `prepare`.
