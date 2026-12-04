# Satie modes: calibration against the source reference pack

The source reference pack (`satie_source_reference_pack.pdf`, supplied by the designer; not in
the repository, and its sources are not redistributed here) asks for three things before the
presets change:

1. a report of the present settings against its checks;
2. a Gravity sweep;
3. a metrics report, with MIDI and short audio exports.

This file is that report, before and after.

## How it is measured

- **Metrics:** `python3 tools/satie/metrics.py scene.json log.txt [--melody Name] [--chords Name]` reads a render log.
- **Melody-only rest fraction:** the share of time the melody is silent.
- **Ensemble rest fraction:** the share of time nothing sounds.
- **Phrases:** runs of notes separated by a rest of a beat or more.
- **Final-note hold:** the length of a phrase's last note.
- **Chord changes:** the chord sounding at each attack, compared with the one before. A bass-only attack does not count as a change.
- **Common tones:** the share of pitches kept at a change.
- **Voice leading:** the mean move per voice, in semitones.
- **Ornaments by function:** `genseq-render` now prints them per voice (passing, neighbour, appoggiatura, approach, enclosure, suspension, anticipation, escape, borrowed, colour).
- **Gravity sweep:** `python3 tools/satie/gravity_sweep.py --seeds 40`. A test does the same on 8 seeds.

"Before" is the presets as committed at v0.6.0-satie, rendered for 32 bars. "After" is three
minutes of each recalibrated preset (`renders/satie_*.{mid,txt}`).

## Gravity

The stability levels already match the pack: tonic 4, fifth 3, triad 2, scale 1, chromatic 0.
These are Lerdahl's basic-space counts less one; the pack's C-major weights 5 1 2 1 3 2 1 4 1 2 1 2
are these plus one. No change was needed.

**New: stable extensions.** `"gravity": { "stable": ["maj7", "9"] }` raises those intervals above the anchor to level 2. The pack asks that major sevenths and ninths be adjustable separately.

- It is accepted on the scene and on a voice.
- The accepted names are `b9 9 b3 3 4 11 #11 b6 6 13 7 b7 maj7`.

**Sweep.**

- **Scene:** C major over a held tonic chord. The melody is generated: seven pitches, two rewritten every cycle, no ornaments. Only Gravity pulls it home.
- **Instability:** 1 − level/4.
- **Seeds:** the same 40 at every amount, 32 bars each.

| G | tonic occupancy | mean instability | phrases ending on the tonic |
|---|---|---|---|
| 0 | 0.165 ± 0.091 | 0.529 ± 0.062 | 0.169 ± 0.116 |
| 0.25 | 0.203 ± 0.098 | 0.492 ± 0.066 | 0.207 ± 0.129 |
| 0.5 | 0.262 ± 0.109 | 0.444 ± 0.068 | 0.239 ± 0.128 |
| 0.75 | 0.293 ± 0.110 | 0.418 ± 0.078 | 0.273 ± 0.153 |
| 1.0 | 0.338 ± 0.103 | 0.382 ± 0.057 | 0.312 ± 0.158 |

- **Monotonic.** As G rises, tonic occupancy rises and instability falls. The test checks the order at 0, 0.5 and 1.
- **Same by time.** The line has one note value, so occupancy by time equals occupancy by note count.
- **Bounded.** Gravity is bounded (±6 in the logit), so even at 1.0 a third of the notes are on the tonic, not all of them. This is by design: no candidate is ever excluded.
- **Files.** The scenes and seed-1 MIDI files are in `renders/satie/gravity_sweep/`.

The pack's full cost function (G, L, V, D and R terms) was not adopted as a new chooser. The
existing choosers already have the voice-leading, dissonance and resolution terms as separate
weights, and Gravity adds the G term. A single summed cost would replace tested behaviour for no
audible gain. The pack also says not to force cadences, and nothing does.

## Engine changes the presets needed

| Need (pack) | Change |
|---|---|
| Several motifs repeated in pairs, varied returns | `"motifs": [ … ]` (up to four), `"count"` for generated ones, and `"form": "A A B B A' A'"`. A plain letter is exact; a primed one is a development, and a run of the same primed letter repeats one variant. |
| Four bars before the melody enters | `"intro"`: silence before the first phrase |
| Held endpoints | `"finalHold"`: a generated motif's last note lasts at least this long |
| The same chant in octaves, full chords, reduced chords | `"textures"`: per phrase in turn, chord degrees under the line and an absolute velocity. The chord moves with the line when it is folded into range. |
| F G A♭ B C D♭ E♭ | new scale `gnossienne` (Hungarian minor with a flat seventh) |
| Separately adjustable sevenths and ninths | `gravity.stable` |
| Ornaments labelled by function | counts by kind in `genseq-render` |

**Defect found and fixed.** The Sarabande fell silent for whole chords: about 40% of the time
nothing sounded.

- **Cause:** its bass range, D2–A2, is less than an octave, so roots B, B♭ and C had no place in it. The voicing failed, and the chord was dropped.
- **Fix:** when the bass range holds no octave of the bass note, the nearest octave just outside it is used. This is tested.

## Mode by mode

### Gymnopédie

| Check (pack) | Before | After |
|---|---|---|
| Tempo 60–76 | 72 | 72 |
| IVmaj7–Imaj7 rocking, related chords at phrase ends | Imaj7 / IVmaj7 in C, nothing else | IVmaj7 / Imaj7 in D for 12 bars, then ii7 vi7 iii7 Imaj7 |
| Four bars before the melody | melody from bar 1 | melody from bar 5 (tested) |
| Melody held 1–4 bars at phrase ends | final note 2.8 beats | 5.8 beats (about 2 bars) |
| Phrases | median 4.9 beats, max 8.9 | 11.8 beats (4 bars), form A A′ B A |
| Melody-only rest | 0.447 | 0.314 |
| Gravity 0.35–0.55 | 0.55 | 0.45, maj7 and 9 stable |
| Chord changes per bar | 0.97 | 0.99 |
| Common tones kept | 0.49 | 0.46 (IVmaj7 and Imaj7 share two of four tones, so about half is the ceiling) |
| Ornaments | not reported | neighbour 10, approach 2, passing 1 in 3 minutes |

### Gnossienne

| Check (pack) | Before | After |
|---|---|---|
| Tempo 56–76 | 58 | 64 |
| F-centred F G A♭ B C D♭ E♭ | E Dorian | melody on the `gnossienne` collection on F; harmony in F minor |
| A stable four-beat accompaniment | bass 1, chord 3 | bass 1, chord 2 held |
| i and iv as anchors | i ♭VII i iv i v over a pedal | i and iv only, 2- and 1-bar spans; 0.40 changes per bar |
| 2–4 motifs repeated in pairs, varied returns | one motif, developed 80% of phrases | three generated motifs: A A B B A′ A′ C C B′ B′ |
| Melody rests 0.5–2 beats | median 7.4 beats | 1.7 beats |
| Held endpoints 1–4 beats | 2.7 beats | 1.8 beats |
| Gravity 0.4–0.65 | 0.25 | 0.5 |
| Ornaments | not reported | borrowed 24, neighbour 16, passing 13 |

**Note.** The collection has no B♭, so a numeral iv in it would be built on B. The harmony is therefore in F minor (i and iv are Fm and B♭m) and the melody alone uses the collection. Its B♮ rubs against the B♭-minor chord, which is the effect the pack describes.

### Sarabande

| Check (pack) | Before | After |
|---|---|---|
| Tempo 45–65, 3/4 | 52 | 54 |
| Quarter attacks alternating with held half-note chords | weight on beat 2, parts thinned | bar 1: three quarter attacks; bar 2: an attack, then a half note on beat 2 |
| A beat of silence at phrase ends | 3-bar silences (the defect) | one beat every 8 bars: ensemble rest 0.038 (before 0.406) |
| 4–6 voices | 6 | 5 |
| Common tones, chromatic inner motion | parallels; 0.55 kept, voice leading 9.97 semitones | `commonTones` 0.8; 0.51 kept, voice leading 1.60 semitones per voice |
| A♭maj7 Fm9 D♭maj7 Emaj7 | D major mediants | Imaj7 vi9 IVmaj7 ♭VImaj7 in A♭, 2 bars each |
| p / f contrast | velocity sd 3.8 | stepped source on velocity every 2 bars: 28–89, sd 17.2 |
| Gravity 0.25–0.5 | 0.2 | 0.35, maj7 and 9 stable |

### Ogive

| Check (pack) | Before | After |
|---|---|---|
| Tempo 40–60 | 60 | 50 |
| Two clauses of 8–16 events, quarters, eighths and halves, a long final note | 8 even quarters | clauses of 9 and 10 events (eighths, quarters, halves), each ending on a dotted half |
| Exact restatements | developed 60% of phrases | not developed |
| Octave / full / reduced / full at 42 / 94 / 30 / 94 | an answering chord after each phrase | textures in that order and at those velocities |
| Phrase-end hold 2–4 beats | 6 | 2.9 beats |
| Silence 0–2 beats | 4 beats | median 1.1 beats |
| Gravity 0.5–0.75 | 0.35 | 0.6 (it has nothing to act on while the chant is not developed) |
| Response chord | present | removed |

## Score tendencies (round 2)

The aim is music in the manner of Satie, not his pieces. The scores were meant to set tendencies (voicing, rhythmic spacing, silence, contour, harmonic vocabulary, phrase construction) and not to supply material.

**The scores could not be read here.** Fetching the public-domain MIDI files from IMSLP was refused by this environment's permission rules, so nothing below was measured from a score. What follows is from general knowledge of the published pieces and is marked as such. The source pack stays the authority where it speaks: no change below overrides a pack check.

**The tool.** `tools/satie/score_profile.py` measures the six tendencies from a MIDI or MusicXML file, with no dependencies. It reads genseq renders the same way, so a score and a render can be compared directly:

    python3 tools/satie/score_profile.py gymnopedie1.mid renders/satie_gymnopedie.mid

Given score files, each preset can be checked against its model the same way the pack checks were.

**Changes.**

| Preset | Finding | Change |
|---|---|---|
| Gymnopédie | Motif A (F♯ A G F♯ C♯ D in D) followed the opening of the first Gymnopédie almost note for note: reproduction, not manner | An original line: A G F♯ G E F♯, falling by step with one turn and resting on the third. Every pack check is unchanged (phrases 11.8 beats, final hold 5.8, melody-only rest 0.314, 0.99 changes a bar). Melody now 74% steps, 2% leaps; median G5 |
| Ogive | 21% of chords under the chant were diminished triads and 5% bare tritones (the thin texture puts B under F in D dorian). The Ogives are harmonised in consonant triads and octaves (general knowledge) | `motif.consonant`: such a chord is re-read as a major or minor chord. Now 48% minor, 28% major, the rest open fourths and thirds; no tritones (tested) |
| Sarabande | Considered: more ninth chords, parallel motion. The pack names A♭maj7 Fm9 D♭maj7 Emaj7 with common tones | Kept as the pack has it |
| Gnossienne | Paired statements are never note-for-note repeats here, because live ornaments vary each one; the score's repeats are literal | Unchanged: ornaments stay live by default. `ornamentCommit` or a take makes repeats exact |

**Profiles of the four presets** (three-minute renders):

| | Voicing | Rhythm (melody attacks a bar) | Silence (melody rests while others play) | Contour | Harmony | Phrases (beats, final hold) |
|---|---|---|---|---|---|---|
| Gymnopédie | bass, then 3-note chords spanning a fifth | 1.47 | 0.27 | 74% steps, falling | maj7 83%, m7 17% | 11.8, hold 5.8 |
| Gnossienne | bass, then 3-note chords spanning a sixth | 4.79 | 0.25 | 50% steps, 30% thirds, arches | minor 100% | 4.8, hold 1.8 |
| Sarabande | 5 voices across two octaves | 2.01 | (one part) | top voice holds common tones | maj7 52%, m9 26% | 5.0, hold 2.0 |
| Ogive | octaves, dyads, 5-note chords | 3.12 | 0 | 74% steps, arches | minor 48%, major 28%, fourths 18% | 18.9, hold 2.9 |

## Exports

- **MIDI and logs:** `renders/satie_{gymnopedie,gnossienne,sarabande,ogive}.{mid,txt}`, three minutes each. The acceptance set is in `renders/satie/`. The sweep is in `renders/satie/gravity_sweep/`.
- **Audio:** short m4a renders of the four modes are in the shared Drive folder `Satie`.

**Permissions.** Nothing from the pack's sources (scores, modern editions, research copies) is
copied into the repository or the renders. The presets' motifs and progressions are original
except where the pack names a progression to test against (the Gymnopédie's IVmaj7–Imaj7 rocking
and the Sarabande's A♭maj7–Fm9–D♭maj7–Emaj7). Those are harmonic outlines, not melodies.
