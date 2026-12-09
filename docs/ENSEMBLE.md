# Ensemble — architecture review and next stages

Status: stages A to D are built (see "As built" below).

## 1. What the code already supports

The limit of one accompaniment at a time comes from the Compose page, not from the engine.

| Need | Already in the engine / host | Missing |
|---|---|---|
| Many voices | 32 engine voices; evaluated in topological order of their sources | — |
| Relationships | Canon (source voice, Pattern/Events), Counterpoint (up to 4 sources), Tintinnabuli (source), Echo (MIDI repeats of a source), Isorhythm `colorFrom`/`taleaFrom` (borrow another voice's pitch or rhythm layer) | A source other than the Compose melody is never offered |
| Live per-voice settings | mute, MIDI channel, octave, density, velocity, length, swing (`gs_host_voice_set`); phrase hand-off at bar or cycle | engine type and source fixed per scene |
| Changing the line-up while playing | `gs_host_change_json`: an edited scene takes over at the next bar line; voices written the same play straight on | Compose never builds a scene; it mutes voices of a fixed 11-voice scene |
| Independent cycles | Isorhythm: color (pitch), talea (rhythm, or Euclidean), accents, each with rotation and its own length | octave cycle, pedal, development over time |
| Delay as structure | `DelayConfig` models an external delay (time, feedback, level, audibility threshold, which voices are sent); `DelayAware` thins notes / avoids pitches where echoes will sound; `Echo` writes the repeats as MIDI | not exposed in Compose; not tied to an ostinato's rhythm |
| Performance capture | `gs_host_record` / `gs_host_record_smf`: every message sent, from the next bar line, one named track per voice, tempo and meter | Record and Export in Compose; a MusicXML score of the recording as well (§9e) |
| Key change | `setKey(tonic, scale, quantize)`: moves material into the new key | only transposition; the motion is a fixed 8-bar clock |

Consequence: the ensemble can be built mostly in the app layer, by compiling an ensemble description into a scene and handing it over at a bar line. The engine needs one new generator (the ostinato) and small additions; it doesn't need a redesign.

## 2. Ensemble model

**The melody.** The shared phrase you write, generate, adopt and process, as now.

**Players.** Up to 8, the melody included. Each player has:

- **technique:**
  - Phase: the melody, drifting.
  - Canon: delay, interval.
  - Counter: species and the voice it is against.
  - Tint: T-voice.
  - Harmony: upper / middle / bass, as one player of 1–3 parts.
  - Process: its own copy of the melody, growing or building.
  - Ostinato (§3).
  - Second melody: its own phrase.
  - Take: a recorded loop.
- **source:** the melody by default, or any other player. Examples:
  - a canon of the phasing player;
  - a T-voice over the counter line;
  - counterpoint against two players.
- **channel:** assigned 1, 2, 3… in order of adding, and changeable.
- **register:** chosen to avoid the players already present, and changeable.
- **rhythm:** follows the source, or has its own (process, ostinato, second melody).
- **level and mute.**

A player compiles to one or more engine voices; Harmony with 3 parts uses 3. Eight players fit well within 32 voices. Each change rebuilds the scene and hands it over at the next bar line, so the players that didn't change play on undisturbed. Sources cannot form loops; the scene check already refuses cycles.

Direction applies to the selected player, or to all when none is selected:
- start, stop, hold, advance, back, faster, slower, return, reverse;
- for a process or phase, the existing controls.

## 3. Interface: an ensemble strip, one player open at a time

- **The strip.** One row of up to 8 small tiles replaces the Accompaniment picker. Each tile shows:
  - the player's name and technique;
  - its channel;
  - a light that blinks when it plays;
  - mute and solo when tapped and held.
- **"+".** Opens the same short list of techniques the picker offers now. A player starts with sensible defaults: free channel, free register, the melody as source. A sound plays at once.
- **Selecting a tile.** Opens that player's panel below the strip. The panels are the existing ones (Phase, Harmony, Process, Key), each holding one player's controls.
- **Lanes.** The lanes (roll/staff) show the melody plus the selected player. A toggle shows all players.
- **Starting points.** A few line-ups to begin from, each opening as 2–4 players:
  - Phase pair;
  - Canon trio;
  - Tintinnabuli;
  - Ostinato and bass;
  - Harmonized melody.

The page gains one row and stays as it is for one player. The current choices remain available as players: nothing is removed.

## 4. Ostinato player (Frahm-inspired)

This is a new engine type built on the Isorhythm machinery. Each layer is its own cycle with its own length, and coprime lengths give long periods. The panel says when the pattern repeats ("repeats every 15 bars").

| Layer | Content |
|---|---|
| Pitch vocabulary | 2–6 notes: chord tones, scale degrees, or picked by hand; a cycle through them |
| Rhythm | onsets on a 16th grid of length R: Euclidean with rotation, or drawn by hand |
| Syncopation | 0–100%: moves onsets off strong beats, keeping their number |
| Accents | an independent cycle of length A: velocity and length |
| Octave | an independent cycle of displacements (0, +12, −12), length O |
| Pedal | none / under (a held or repeated low note) / alternating (every k-th note returns to it) / above |
| Development | a slow walk: every N cycles one change |

Development changes one thing at a time:
- add or remove an onset;
- rotate a layer;
- substitute a pitch;
- widen or narrow the vocabulary;
- change the octave pattern.

It is directable like the processes: hold, advance, back, return to the original, reverse.

**Bass-line use.** Low register. The pitch vocabulary is root, fifth and octave of the current harmony, so the player follows key and chord changes. The pedal is optional.

**Delay as part of the rhythm.** The delay time is set as a note value (dotted 8th, 8th triplet, …), together with feedback and how many repeats are audible. The rhythm is composed with the echoes counted in:
- onsets are thinned where echoes already fill the grid;
- pitches avoid clashing with echoes still sounding;
- the panel's roll shows the predicted echoes faintly.

Where the repeats come from is a separate switch with three settings:
- **External:** your hardware delay, so only the dry notes are sent.
- **MIDI:** the echoes are written as notes, for synths without a delay.
- **Off.**

The composition is the same under all three settings, so moving between hardware and MIDI echoes doesn't change the music.

## 5. Harmonic motion

The fixed 8-bar clock is replaced by four settings:

- **Rate:**
  - every 2, 4, 8, 16 or 32 bars;
  - at the melody's cycle;
  - or irregular within a range.
- **Distance:**
  - near: relative key, or another mode on the same tonic;
  - middle: fifth, fourth;
  - far: thirds, chromatic mediants, tritone.
- **Home pull:** 0–100%. The chance of heading home grows with time away; at 100% every excursion returns.
- **Ambiguity:**
  - Low: arrivals are confirmed (tonic on a strong beat, clear bass).
  - High: the motion moves by pivots and pedal points, avoids landing on the tonic, and thins thirds in the harmony.

Each move is one of two kinds:

- **Transpose.** The material moves into the new key, as now.
- **Reinterpret.** The melody's pitches stay as they are. Only the context changes: key and mode, the harmony parts, bass, ostinato and T-voice. Candidates are keys and modes that contain all of the melody's pitches, or nearly all.
  - Example: C-major material reheard over A aeolian, F lydian or D dorian.
  - Example: a chromatic reharmonization by common tone.

A balance setting chooses how often each kind happens. Both kinds can also be triggered by hand from the Key panel ("Move key" / "Rehear"). Harmonize already builds harmony under fixed pitches, so Reinterpret reuses it with a new key and mode.

## 6. Personal vocabulary

Adopted and saved phrases are the corpus. From them the app extracts:
- interval and contour profile;
- rhythm cells and cell lengths;
- register and range;
- cadence types;
- the share of repeated cells.

A source setting chooses Standard, Mine, or a blend by amount. Generation, building and development are biased by the profile; they aren't restricted to it. The profile can be inspected and reset. It becomes useful after about 10 adopted phrases.

## 7. Realized performance export

**MIDI.** Record from the next bar, stop, then export. The engine's recorder already produces one track per voice. These are renamed by player and keep each player's channel, so the file holds exactly what was sent: phasing drift, canon entries, counterpoint, T-voice, echoes written as MIDI.

**MusicXML of a recording.** Each track is notated on the 1/64 grid with the existing notation code. Phasing that drifts off the grid is rounded to the nearest 1/64 and marked in the score, because exact notation of continuous drift is not readable. For exact timing, use the MIDI.

## 8. Stages

Each stage can be used on its own. The stages run in order, A to D.

**A — Ensemble (built).**
- The ensemble model compiled into a scene; changes at the bar line.
- The strip with "+", one player's panel open, solo and mute.
- Up to 8 players from the existing techniques plus Second melody. Sources are chosen among players. Channel and register are per player.
- Starting line-ups. Today's scenes open as a melody plus one player.
- Record and export of the realized performance as MIDI. The MusicXML of a recording is in A if time allows, otherwise in B.
- Tests: compile and round trip, bar-line change without dropped notes, source loops refused. UI test for adding, selecting and muting players.

**B — Ostinato player (built).** The engine (layers, pedal, octave cycle, syncopation, development, delay modes), its panel and tests. It is added to the "+" list and to two line-ups.

**C — Harmonic motion (built).** Rate, distance, home pull and ambiguity; transpose vs reinterpret; "Move key" / "Rehear".

**D — Personal vocabulary (built).**

## 9. Stage A as built

- `apple/App/Numerus/Ensemble.swift`: `Technique`, `Player`, `EnsembleScene.json` (the scene: melody, keyboard,
  take, then each player's voices as `p<id>`; harmony as `p<id>u/m/b`), `LineUp`.
- `ComposeModel` (ComposeModel.swift): players, add / remove / line-up, `set` (written settings: the scene is written
  again) and `live` (channel, octave, mute, solo: at once), `sync` after each scene change (voice indices by id, live
  values applied again), `barTick` (players coming in where their source comes round), `propagate` (followers of a
  phrase take it, landing with it).
- Engine: an edit (`gs_host_change_json`) keeps an unchanged voice's live performance values, and the live key when
  the key and harmony are written as before; a voice that comes in late starts its phasing in unison. Tested in
  `tests/unit/test_ensemble.cpp`; the UI in `testEnsemble`.
- Counterpoint against several players, a score of a recording and keeping the ensemble between launches came
  later: §9e.

Decisions taken: the order of stages is left to design (A, then B); one melody plus a second melody is enough
independent material; channels are given 1, 2, 3 … in order of adding.

## 9b. Stage B as built

- Engine: `core/include/genseq/ostinato.hpp`, `core/src/ostinato.cpp`. An `OstinatoSpec` (notes, order, rhythm as
  Euclidean onsets with rotation, syncopation, accents, octaves, pedal, delay) is compiled into a layered `Pattern`:
  rhythm per step, pitch / velocity / articulation per note, so each layer keeps its own cycle. `ostinatoPeriod` gives
  when it comes round; `ostinatoDevelop(seed, stage)` makes one change per stage (nine kinds; a change that leaves the
  pattern as it was is not counted). C API `gs_host_voice_set_ostinato` and friends; Swift `Ostinato`,
  `Sequencer.setOstinato`. Tested in `tests/unit/test_ostinato.cpp`.
- Delay: with a delay set, onsets that an earlier note's echo would land on are dropped (at least three are kept).
  Echoes from "Your delay" send only the dry notes and write the scene's delay block; "MIDI" adds an echo voice.
  The music is the same either way.
- Pedal: every 2nd / 3rd / 4th note returns to the root an octave down, or a root held below as its own voice.
- Panel (`OstinatoPanel`): the realized pattern, "Comes round every N bars", notes, order, rhythm, syncopation,
  pedal, delay, and behind **More** accents, octaves, the echoes' detail and whether it follows the Harmonize chords; Develop / Stay, Stage back, Stage on, Turn round, As written, Another way, and how
  many cycles each stage plays. Changes land at the next bar line.
- Line-ups "Ostinato and bass" and "Through a delay". UI test `testOstinato`.
- A rhythm drawn by hand: a row of sixteenths under the roll; a tap turns one on or off. What plays (turned,
  syncopated) becomes the drawn rhythm, so the tap changes what is heard. A drawn rhythm is not thinned for the
  echoes; development adds or takes out one of its notes (never the downbeat), or turns it. "Spread evenly" goes back
  to the Euclidean rhythm, as does changing the number of notes. (`OstinatoSpec::drawn`.)
- Pitches against the echoes ("A note against an echo": Step aside / Clash): a note of the line that would make a
  second or a seventh with an echo still sounding (an echo sounds as long as its note did) takes the nearest note of
  the vocabulary that does not; the pedal never moves. The pitch layer becomes as long as pitches and rhythm take to
  come round together, when that is 128 notes or fewer; otherwise the line stays as written. (`ostinatoLine`.)
- Echoes drawn in the roll as outlines, quieter with each repeat, those of the end of the drawn span coming in at
  its start when it loops.
- Following the chords ("With the Harmonize chords": Follow them / Stay in the key; shown when there is a Harmonize
  player). The Harmonize bass voice holds its reading's roots, one a slot, landing with its phrase; the ostinato
  reads, at each note, where that voice is in its cycle and moves its notes by the root, the shorter way round (v
  from i down a fourth, not up a fifth). Its own cycles carry on: nothing restarts when the chords change.
  (`Pattern::chords`, `gs_host_voice_chords`, `Engine::chordTrackShift`.) The score export writes the ostinato in
  the key; the recording's score has what was played.
- UI test `testOstinatoDrawnEchoesChords`; core tests for each.

## 9c. Stage C as built

- Engine: `core/include/genseq/keymotion.hpp`, `core/src/keymotion.cpp`. A key is a tonic and its pitch classes.
  `keyLevel` grades a move: near (another mode a note apart, the same notes on another tonic), middle (a fifth, two
  notes changed), far (thirds, chromatic mediants, the tritone, the parallel mode). `transposeMove` draws a move up to
  the distance set, mostly at it; ambiguity weights moves by the notes they keep, so veiled motion goes by pivots.
  `nextKeyMove`: home first, with a chance `pull^(1/moves away)` (always at 100, never at 0); else a rehearing as
  often as set; else a transposition. `reinterpretMove` picks a key holding every note of the melody (else all but
  one); `reinterpretPhrase` writes the same pitches in the new key's degrees. Locrian is a destination only from
  Locrian. C API `gs_key_move_op`, `gs_phrase_pitch_classes`, `gs_phrase_reinterpret`; Swift `KeyMotion`.
  Tested in `tests/unit/test_keymotion.cpp`.
- App (key panel): Move key and Rehear by hand; moving by itself every 2, 4, 8, 16 or 32 bars, with the melody's
  cycle, or irregularly (3–12 bars); How far (Near, Middle, Far); Drawn home (Free, Some, Strongly, Always);
  Arrivals (Clear, Veiled); Moves (Carried, Either, Reheard). A rehearing waits for the melody to come round, then
  the melody and second melodies are written in the new key's degrees (sounding the same), the harmony players read
  them again in the new scale, and the key changes with them at the bar line; the T-voice and ostinato follow the
  key. UI test `testKeyMotion`.
- Arrivals. Clear: Harmonize readings begin and end on the tonic chord (its usual reading). Veiled: moves favour
  pivots; new phrases do not end on the tonic; Harmonize readings avoid the tonic chord at either end and put the
  second above each root in place of its third (`harmonize(…, veiled)`, C style + 16), and switching re-reads the
  harmony players at the next bar line. A pedal through an arrival came later (§9e).

## 9d. Stage D as built

- Engine: `core/include/genseq/vocabulary.hpp`, `core/src/vocabulary.cpp`. `phraseProfile` reads kept phrases:
  steps between notes (−7…+7 degrees), contour, note lengths, where notes start in the beat, notes a bar, silence,
  register (centre and span), the last note's degree and length, bars repeating an earlier bar's rhythm, and how
  they are played (velocity, gate). `profileDistance` measures a phrase against it. C API `gs_profile_build`,
  `gs_profile_distance`; Swift `Vocabulary`. Tested in `tests/unit/test_vocabulary.cpp`: from ten kept phrases of
  one character, the nearest of twelve candidates of any character is of that character 90–100% of the time
  (25% by chance).
- App: the corpus is the library (phrases kept with Keep). "New material leans" Standard / Blend / Mine: Generate,
  More like this and Develop make 1, 4 or 12 candidates and keep the nearest, so the bias grows without ruling
  anything out; the lane says "leaning to yours". "What it has learned" says the profile in words (motion, rhythm,
  register, endings, repetition); "Start learning again" leaves out phrases kept before then (the library stays).
  UI test `testVocabulary`.
- Melodies let play, and the ostinato's and build-up's leaning, came later (§9e).

## 9e. After the stages

- **A score of a recording.** Export writes, beside the performance MIDI, `… performance.musicxml`: a part a voice,
  in its own clef, with the meter and tempo heard. Each voice is written as one line read to the nearest
  thirty-second; where a voice sounds several notes at once (a T-voice alternating, a chord), its highest is written,
  and a note ends where the next begins. Spelling is in the scene's home key; notes outside it are raised. Phasing
  that drifts is rounded, not marked. For exact timing and every note, the MIDI. `recordingMusicXML`
  (notation.cpp), `gs_score_recording_musicxml`, `Score.musicXML(recording:)`; `tests/unit/test_recording_score.cpp`.
- **The ensemble kept between launches.** The players and their settings, the phrases with the last 16 of each
  lane's history, processes, the key's motion settings and the tempo are written within two seconds of a change and
  read when the app starts ("As you left it"). Harmony readings are made again from the melody. UI test
  `testEnsembleKept`; the other UI tests start fresh (`-freshEnsemble`).
- **Counterpoint against everyone playing.** A counter-line has "Against: Its source / Everyone" (Everyone by
  default). With Everyone the scene gives it, besides its source, up to three other lines as `counterpoint.sources`:
  a second melody, the Harmonize bass (its top voice when the line is above), an ostinato, then the melody and the
  rest. A line that already sounds after the counter-line (a canon of it, a T-voice over it, a counter-line built on
  it) is never one of them, so the scene cannot go round in a circle (`EnsembleScene.against`). Rules, consonance and
  spacing then hold against all of them; motion rules stay with the source. In the test, a counter-line below a
  melody clashed with a second line at 19 of 64 shared onsets against its source alone, 1 of 64 against both
  (`test_phase3.cpp`). UI: `testCompose`.
- **A pedal through an arrival.** In the key panel, "Through an arrival, the Harmonize bass holds": Nothing, A shared
  note (the old tonic if the new key has it, else the new tonic if the old key had it, else the new fifth or any note
  both keys hold), or The new fifth. At a key move (by hand, by itself, home or reheard) the Harmonize bass holds that
  note, low, from the arrival (struck again every two bars), and the chords' bass comes back where the melody next
  comes round, two bars on at least (sixteen at most). The upper voices go on in the new key over it. The key note
  says which note is held. Needs a Harmonize player; without one nothing is held. UI: `testHarmonizeAndKey`.
- **Melodies let play count toward your vocabulary.** A melody adopted and left playing twice round (eight bars at
  least) without being replaced joins the vocabulary at half the weight of a kept phrase (kept phrases are counted
  twice). The last 48 are remembered on the device; "Start learning again" leaves them out too. Only the melody's
  lane counts (a second melody sits in another register). "What it has learned" says how many of each.
- **The ostinato and the build-up lean.** With Blend or Mine, an ostinato's development seed (when added, and
  Another way) and a build-up's order (when chosen, when it comes in, and Another order) are chosen from 4 or 12 seeds:
  the one whose stages (the first eight of the ostinato's, up to eight of the build-up's) lie nearest on average to
  the vocabulary of phrases of that kind, or to the whole vocabulary when fewer than four are of that kind. Grow cells
  has no seed and does not lean. UI: `testVocabulary`.
- **Starting from chords or a pulse.** A piece can begin from a line, from chords or from a pulse. Written chords
  are edited on Line's Chords surface. The Chords player voice-leads them, and up to four Pulse players can run
  together, with up to four Drift players (`DRIFT.md`). Players that need a line wait for one, or derive one from the chords. Details and limits are in
  `STARTING_POINTS.md` §15a. UI: `testChordsPiece`, `testPulse`.

## 10. Decisions for you (answered)

1. Is the order A → B → C right? If the ostinato matters more than combining techniques, B can come first. As a lone player it would replace the current accompaniment, like the others do.
2. Is one shared melody plus one "Second melody" player enough independent material, or should any number of players own their own phrases?
3. Channels: assign 1, 2, 3… in order of adding, or follow a fixed map you give (for example bass always on channel 2)?

## Satie and Markov players

Two players bring the engine's Satie motif writing (docs/SATIE.md) and its Markov chains (docs/MARKOV.md) into the
ensemble, added on Arrange like any other.

**Satie** takes its source's line as written (before any process) as its motif and states it phrase by phrase,
with silence after each, now and then developed (`"engine": "motif"`). Its source must hold a line (the melody, a
second melody, a process or a phasing copy); with none yet it states a motif of its own. When that line changes on
Line, the player is written again with it, at the next bar line. Settings:

| Manner | How it states the line |
|---|---|
| Gymnopédie | half as fast; form A A′ A A′; long silences (12–24 sixteenths); transposition, extension, ornamentation, fragmentation; light ornaments; humanised |
| Gnossienne | as fast as written; in pairs, A A A′ A′; short silences (2–8); ornamentation first; modal ornaments |
| Ogive | half as fast; restated, each statement scored anew: octaves, full chords, thin chords, full chords (the Ogive's textures) |

**Develops**: Never, Sometimes, Often (the chance a statement is developed: 0, 0.5, 0.9); each manner has its own
default (Sometimes, Often, Never).

**Markov** learns which note follows which, and how long notes and rests last, from what its source sounds as it
plays (`"from"`, `"listen": true`), and plays a line of its own in that manner, in eighths. Settings: **Learns from**
its source or the keyboard; **Looks back** one note or two (`order`); **Its line** Loops (`change` 0, an 8-event
loop), Slowly (0.25) or Always new (1); **Strays** Never, A little, Often (`novelty` 0, 0.08, 0.25). When its
source holds a line (the melody, a second melody, a process or a phasing copy), that line as written is learned
before it starts (`learn`, in eighths), so it plays in that manner from the first bar, then goes on learning from
what its source sounds. What it learned by listening is kept when its settings change, when the piece is written
again while stopped, and through Stop then Play; it is let go only when what it learns from changes (its source's
line, or source against keyboard), or another piece is opened. Its panel says how many notes it has heard.
A Satie player whose Develops changes keeps what its motif has become and its place in its form.

Tested: `tests/unit/test_players.cpp` (each manner and Markov load and sound; Markov's notes are the melody's pitch
classes; a change of technique keeps what Markov heard and Satie's place, a new line does not, another piece does
not), `testSatieMarkov` (added, set while playing, no error, a new line taken, what Markov heard kept when Strays
changes).

## Relationships

A player can listen to another, one way only. On Arrange, under a player's settings, **Listens to** has a row for
each other player: **Not**, **Makes room** or **Swells**, and with either, **A little** or **Much**. Choosing a
relation from one side removes any relation the other way round, so the two never answer each other in a loop. The
ensemble's index shows them in words ("Ostinato makes room for Melody, much"). They belong to the arrangement: kept
with it, saved with the piece.

- **Makes room**: while the other plays, this one plays fewer notes (its density down by a quarter or nearly half of
  its range). A player that has no rhythm of its own to thin (a T-voice, a counter-line, a canon, Harmonize,
  Coincidence) plays softer instead.
- **Swells**: while the other plays, this one plays louder.

How it is written: one envelope for each player listened to, triggered by that player's notes (no attack, held an
eighth, fading over a half note), routed to each of the listener's voices (`EnsembleScene.modulation`). Nothing is
written into either player, so a relation added, changed or removed while playing takes hold at the next bar line
with both players playing on; they are not played afresh (docs/UNIFIED.md, "Material, technique, direction"). At
most twelve relations.

Tested: `tests/unit/test_relations.cpp` (a player thinned to under half where the other plays and as before where it
rests; swelling by more than fifteen velocity steps with as many notes; a relation added while playing takes hold),
`testRelations` (set, made much, turned round from the other side, still playing, no error).
