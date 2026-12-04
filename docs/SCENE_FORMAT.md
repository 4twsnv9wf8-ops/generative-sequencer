# Scene file format (schema version 1)

A scene is a JSON file. Comments that start with `//` are allowed. Probabilities and fractions are written as decimals between 0 and 1. Notes can be written as names (`"D2"`, `"F#3"`, `"Bb1"`; C4 = 60) or as MIDI numbers. Durations are written as note values: `"1/16"`, `"1/8."` (dotted) or `"1/8t"` (triplet).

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

## Voice: common fields

| Field | Default | Meaning |
|---|---|---|
| `id` | (required) | Stable identifier. It also identifies the voice's random streams, so renaming a voice changes its random choices. |
| `name` | id | |
| `engine` | "steps" | `steps`, `turing`, `euclidean`, `drone`, `tintinnabuli-melody` or `tintinnabuli` |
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

**`drone`**: `mode`: `tonic` \| `tonic-fifth` \| `triad` \| `pedal` (with a `pedal` list of degrees). `retriggerBars` (0 = hold). `followHarmony` (common tones keep sounding through harmonic changes).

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
- `duration`: `source`, `gate` or `until-next`.
- `velocity`: a fraction of the M-note's velocity.
- `timing`: `performed` or `logical`.
- `extended`.

See `docs/TINTINNABULI.md` for the rules themselves.

## Runtime state

`genseq-render --state state.json` writes the engine's complete runtime state:
- pattern memory, including undo history and snapshots;
- random-stream counters;
- clocks and play positions;
- Turing registers;
- held notes and scheduled notes.

`loadRuntimeState` restores it onto an engine prepared from the same scene, and playback then continues exactly where it stopped. This is how "resume" works; "recall from the beginning" is a plain `prepare`.
