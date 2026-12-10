# Starting points: Line, Chords, Pulse

A design review, written before anything is built. It answers the brief "Alternative compositional starting
points" (section numbers in brackets refer to it) and stops for approval. Nothing here is implemented.

Every claim about the code says where it was read. **To verify** marks what was not confirmed in the source and
must be checked before building on it.

---

## 1. Summary

- **The engine is not melody-first. The app is.** The core already has a harmonic timeline with written
  progressions, durations, key changes, pedals and chord shapes (`docs/SCENE_FORMAT.md`, Harmony), and a chordal
  engine that voices it with voice leading (`chords` in `core/src/scene.cpp`). The melodic bias lives in the app:
  - a piece always has player 0, the melody;
  - Arrange and Perform are described as needing a line;
  - the app never writes the scene's `harmony` block, so the timeline is static (the tonic triad) unless chords
    are picked live on Perform.
- **There are two harmonies today, and they do not know about each other.** This is the most important finding.
  - **The engine's harmony** is the scene's timeline. Pulse ("The harmony"), and any voice following `root` or
    `tones`, read it. In the app it only moves when chords are picked on Perform's Harmony strip, or when the key
    moves.
  - **Harmonize's chords** are a reading of the melody, written as three phrases (upper, middle, bass) plus a
    chord track that the ostinato follows (`ComposeModel.reharmonize`, `Sequencer.hold(chordRoots:)`). They never
    reach the engine's timeline.
  - So a Pulse layer on "The harmony" does **not** follow Harmonize's chords. I said otherwise in an earlier
    answer; that was wrong.
- **Proposal, in one line:** a written progression becomes the engine's harmonic timeline, and the players that
  read harmony read that one timeline. Line, Chords and Pulse are then three ways to put the first material into
  the same piece, not three modes.

---

## 2. Inventory: players and what they need [05, 15]

What each technique takes its pitches from today. "Source" is the player it follows (`Player.source`).
"Timeline" is the engine's harmony.

| Player | Needs a melodic line? | Reads harmony directly? | Without a line today |
|---|---|---|---|
| Melody | Is the line | No | Silent; Arrange says "There is no line yet" |
| Second melody | Its own line (made on Line) | No | Silent until written |
| T-voice | Yes: answers each note of its source | Its triad: **to verify** whether it is the tonic triad or the timeline's chord | Silent |
| Counter-line | Yes: written against its source | Rules only; **to verify** whether it reads the chord | Silent |
| Canon | Yes: its source, later | No | Silent |
| Phase | Yes: a copy of its source's phrase (`needsPhraseSource`) | No | Cannot start |
| Process | Yes: its source's phrase (`needsPhraseSource`) | No | Cannot start |
| Harmonize | Yes: reads the line in chords (`needsPhraseSource`) | No: it *makes* chords from the line | Cannot start |
| Satie | Uses its source's line as a motif (`needsPhraseSource`) | No | Makes a motif of its own (`generate`) |
| Markov | Learns from its source, or from the keyboard | No | Learns nothing, unless from the keyboard |
| Ostinato | No: its own notes from the key | Follows Harmonize's chord track if asked ("Follow them"), else the key | Plays |
| Pulse | One tone / The harmony: no. Its source's line: yes | "The harmony": the timeline's root. "One tone": the key's tonic | Plays (except source-line layers) |
| Coincidence | Rhythms of two other players | No | Plays where those two meet |

Harmonic sources that already exist in the engine (`SCENE_FORMAT.md`, "Following the harmony"; drone and chords
engines): the current key (`key`), the chord's root (`root`), chord tones (`tones`), a fixed pitch (`fixed`), a
written or generated progression (`harmony.progression`, `mode`), and a pedal (`harmony.pedal`, drone `bass` and
`pedal`). **Possible later sources, not promised:** upper voices, common tones, and individual voice-leading
paths. The chords engine computes voice leading internally, but does not expose a path for another player to
follow.

---

## 3. What already supports Chords and Pulse [06, 09, 15]

| Need | Exists | Where |
|---|---|---|
| Individual chords, progressions | Yes | `harmony.progression`: chord symbols or `{ chord, bars/duration, key, scale, type, pedal }` |
| Different chord durations | Yes | `bars` or `duration` per chord; `rhythm` lists |
| Key changes | Yes | per chord (`key`, `scale`), and live `setKey` |
| Pedal tones | Yes | `harmony.pedal`; drone `bass` / `pedal`; chords `"bass": "pedal"` |
| Chord voicings, voice leading | Yes, in the engine; not exposed in the app | `chords` engine: inversion, `maxMove`, `commonTones`, `crossing`, `parallels`, own shape or `"harmony"` |
| Harmonic styles | Partly | timeline modes: `weighted`, `fifths`, `relative`, `modal-drift`, `common-tone`, `static`; Harmonize styles (its own) |
| Players that follow the harmony | Yes | per-voice `chordFollow`; Pulse; drone |
| Live chord changes | Yes | Perform's Harmony strip: chord picks, Next, Hold, Resolve (`gs_host_harmony_select`, `gs_host_harmony`) |
| Several pulse layers | Yes, within one player | Pulse: up to 3 layers, each with its own division, figure, accents, breath, register, offset |
| Continuity across sections | Yes, for Pulse | held Pulse (`Pulse.reservedId`) plays untouched through section changes |

**Not supported:** the app writing a `harmony` block. That is the only missing link for Chords; everything else
the brief asks for in 06 is already in the core.

---

## 4. How each starting point would be represented [15]

No stored "mode". A piece holds whatever material it has; the starting point is only what was made first. This
keeps the piece free to become anything [02].

- **Line**: as now. `lanes[0].phrase`.
- **Chords**: a new optional field on the piece, `progression: [ChordSpan]?`, where `ChordSpan` is
  `{ symbol, bars or beats, key?, scale?, pedal? }`, the same shape the scene format already reads. Compiled
  into the scene's `harmony` block with `mode: progression`. Nil means no block, which is today's behaviour.
- **Pulse**: the existing Pulse player, with no line required. Nothing new is stored.

**Where Chords is edited.** On the first stage, as a third surface beside Controls and Score, named
**Chords**. The stage stays "Line" for now [11]. The editor is a row of chord spans:
- a chord picker (the diatonic and borrowed chords Perform's strip already lists);
- a length in bars or beats;
- an optional key change and pedal;
- add, remove and reorder, with Undo;
- each change written at the next bar line, like every edit;
- a small set of starting progressions [07]: tonal, repeating modal, descending minor, a pedal under changing
  chords, a common-tone progression (using the existing `common-tone` mode), and a single held chord.

**Hearing chords with no other player.** A progression on its own is silent until something voices it. Two
options; see §10, decision D1.

---

## 5. Created, derived and internal material [03]

Three kinds, and how the musician tells them apart:

| Kind | Examples | How it is shown |
|---|---|---|
| **Made by you** | a line drawn or generated on Line; a progression written on Chords; Pulse layers | named plainly: "Line", "Chords" |
| **Derived on request** | a line derived from the chords; Harmonize's reading of a line | the player's source line says so: "Derived from Chords", "Follows Melody" |
| **Internal** | anything the engine needs and you did not ask for | **none should sound**. Today there is none that sounds without a line, except a fresh piece's generated melody, which *is* audible and is made without asking |

**The provisional line.** A Chords or Pulse piece does not need one: the melody player can exist with no phrase
(Arrange already handles `lanes[0].phrase == nil`). No hidden line is proposed. If one turns out to be needed (for
example by Form's Territory, which transforms the lead line), it is never sounded and never handed to a player
without a deliberate choice. **To verify:** every path that assumes `lanes[0].phrase` exists. Perform's and Form's
"needs a line" checks are the known ones.

---

## 6. Line-dependent players with no line [04]

When a player that needs a line is added and there is none, the choice appears **in the panel itself**, not in a
dialog: a short row at the top of the player, "Its line:", with only the options that work:

- **Follows** another player that has a line: always offered when one exists.
- **Derived from Chords**: a line made from the progression, offered when there is one. This is new: the
  existing generator is given the chord tones as its pitch weights. That is a limited extension, and it is
  **to verify** whether the phrase generator takes per-span pitch weights today.
- **Write one on Line →**: goes to Line with that player's lane.

Until one is chosen the player is silent, and its name in the ensemble shows it as waiting, as "coming in" does
now. Choosing to derive is the consent [04]; opening a Chords or Pulse piece is not. The chosen source is then
named in the panel's one line: "Derived from Chords", "Follows Melody".

---

## 7. Written chords and Harmonize [08]

Four things that must stay apart:

1. **The harmony you established**: the written progression, which is the engine's timeline.
2. **A player voicing it**: a new technique, **Chords**, built on the existing `chords` engine with
   `"chord": "harmony"` (voice leading, inversions, common tones). It voices the timeline and makes up no
   harmony of its own.
3. **Harmonize**: reads a *line* in its own chords. With a written progression present, see decision D2.
4. **A deliberate reharmonization**: a new reading of the written chords, only on request. Not in the first
   implementation.

**Rule:** the written progression takes precedence. Nothing replaces it silently. In practice:
- Harmonize never writes the engine's timeline;
- key motion and Territory's Harmony direction do not overwrite a written progression unless decision D3 says so.

**One harmony for the followers.** With a progression written, the players that follow chords follow it:
- Pulse "The harmony";
- Ostinato "Follow them", which today follows Harmonize's chord track and would follow the timeline instead
  (**to verify:** whether the ostinato engine can take the timeline's root directly, or needs the chord track
  computed from it; the latter is a small Swift change).

Without a progression, today's behaviour stays exactly as it is.

---

## 8. Pulse as the first material [09]

- **Default tonal foundation:** the piece's key, as chosen (today A aeolian for a new piece). A Pulse layer on
  "One tone" plays its tonic. The key is shown, and set on Perform as now. Nothing is inferred from internal
  material.
- **Fixed pitch, tonic, pedal:** "One tone" is the tonic. A fixed pitch other than the tonic, or a pedal on
  another degree, would be a small addition to Plays (a degree), using the existing `isorhythm` colour list and
  `chordFollow: fixed`. Not proposed for the first step.
- **Interval or harmony:** Voicing already gives the fifth or a triad.
- **Several pulse players [09]:** up to four Pulse players, each held through the piece by its own reserved id
  (§10, D4).
- **A chord progression stays optional.** With one, "The harmony" follows it. Without, it follows Perform's
  chord picks, as now.

---

## 9. Arrange, Form, Perform [15]

- **Arrange:** works with no line. The "There is no line yet" notice becomes informative rather than blocking,
  and changes with what exists: "No line: players that need one wait for a source."
- **Form:** sections hold arrangements as now. Does a section carry its own progression, or does the piece have
  one? See decision D5. **Territory** transforms the lead line only (`docs/TERRITORY.md`, Limits). In a piece
  with no line it has nothing to move except key and mode; that is acceptable for now and is said on the screen.
- **Perform:** needs anything that sounds, not a line. The Harmony strip's chord picks play over a written
  progression as they do over the timeline now (a picked chord holds the timeline until resumed,
  `holdTimeline`). Resolve is unchanged.
- **Continuity [10]:** a progression change is a harmony change. It does not rebuild players, so processes,
  phase positions, ostinato stages and Pulse breaths carry on. Adding a line rebuilds only the players that follow
  it (`propagate`). This is **to verify** for the scene rebuild a progression edit would cause: the intent is to
  send it through the live harmony API rather than a scene rebuild.

---

## 10. Decisions (approved)

D1, D2, D3, D5, D6 and D7 as recommended:
- **D1:** a new Chords piece starts with a Chords player, so what is written is heard.
- **D2:** Harmonize stays, labelled as a reading of the line, not your chords.
- **D3:** key moves transpose a written progression; Territory's Harmony direction changes mode only.
- **D5:** one progression per piece for now.
- **D6:** stored as numerals relative to the key.
- **D7:** the stage stays "Line".

**D4, revised: several Pulse players.** Reich writes for six or more pulsing parts, and a breath is a separate
choice from a pulse: three pulses and three breaths is two players. So:
- **Up to four Pulse players**, each with up to three layers.
- Each holds one of four reserved ids (60–63), so every held Pulse plays untouched through section changes, as
  the one Pulse does now.
- Bringing in an arrangement keeps each held Pulse by its id: it replaces that arrangement's player with the same
  id, or is added. An arrangement's own Pulses with other ids stay as they are.
- Channels are taken from the top (15 down), as now.
- **The voice budget is the limit.** A scene holds 16 voices and the ensemble uses 3 of its own, so six Pulse
  layers leave seven for everything else. The app counts voices before adding a player or a layer, and says when
  there is no room instead of letting the scene fail. Raising the engine's limit (`kMaxVoices`) is possible, but
  it is a core-wide change to real-time memory, and is left for later.
- **Later, not now:** a layer that only breathes (a held tone that swells, with no pulse).

**Chords: a collaboration, decided per chord.** The musician says as much or as little as they want about each
chord; the algorithm decides the rest, by voice leading.
- **Per chord:**
  - the chord (numeral, quality, shape: seventh, sus, add9…);
  - its length;
  - optionally its **inversion**: root, first, second, third, or **Let it choose**, the default, where voice
    leading picks;
  - optionally a **bass note** other than the chord's (a pedal, or a slash chord).
- **For the Chords player:** voices (1–8), spacing (close, open, spread), register, and how strongly common tones
  are kept. These are the `chords` engine's existing settings.
- **Another voicing:** asks the algorithm for a different voice leading of the same chords, as Another reading
  does for Harmonize.
- **What exists and what does not:**
  - The `chords` engine has inversion and bass settings, but **per voice**, for every chord alike.
  - Per-chord inversion and bass are a backward-compatible core extension: two optional fields on a progression
    item (`inversion`, `bass`), carried with the chord to the `chords` engine, where they override the voice's
    setting for that chord only.
  - A scene without them behaves exactly as before.

## 11. Files, structures and engine paths [03, 15]

**Core and scene format:** unchanged. The `harmony` block, `chords` engine and live harmony API already exist.
**To verify:** whether the ostinato engine reads the timeline directly (§7). If it does not, the change is in
Swift, by computing the chord track from the progression.

**Swift (app):**
- `ComposeModel.swift` (`Saved`): an optional `progression`. Optional fields are already how the format has
  grown, so older pieces decode unchanged. Edits are applied through `Sequencer.selectChord` / a new
  `setProgression` on the C API if a live, rebuild-free update needs one. **To verify:** whether the host can
  replace the timeline live; if not, a small C API addition (`gs_host_set_progression`), backward compatible.
- `Ensemble.swift` (`EnsembleScene.json`): writes `harmony: { progression, mode: "progression" }` when there is
  one. Adds a `.chords` technique compiling to the `chords` engine. Pulse and Ostinato `chordFollow` unchanged.
- `LineView.swift` / `ComposeView.swift`: the Chords surface.
- `ArrangeView.swift`: the "Its line:" choice for line-dependent players with no source; the source named in
  the panel line.
- `ComposeModel.swift`: a derived line (generator with chord-tone weights; **to verify** the generator's API); the
  "needs a line" checks on Form and Perform relaxed to "needs something that sounds".
- `PerformanceView.swift` / `HarmonyView.swift`: the strip shows the written progression's current chord.

**Reused as is:** the chords engine; the harmony timeline and its modes; live chord picks, Hold and Resolve;
Pulse; drone; key motion; the save format's optional-field pattern; the bar-line hand-over.

---

## 12. Backward compatibility and regression tests [14]

- **A saved piece with no `progression` is a Line piece.** It compiles to exactly the scene it does today (no
  `harmony` block), so it plays as before. This is the rule the rest depends on.
- **Tests to add before any change:**
  1. *Scene identity:* for each bundled listening example and a set of saved pieces, the scene JSON produced by
     `EnsembleScene.json` and the phrases handed to each voice are written out now and compared after the change,
     byte for byte. Pieces have no `progression`, so they must match exactly.
  2. *Performance identity:* each of those scenes rendered offline for 64 bars through the core (as the golden
     preset test does, `tests/unit/test_longrun.cpp`, `tests/golden/presets.txt`), comparing note events: pitch,
     time, duration, velocity, channel. This needs the scenes and phrases from (1) saved as test fixtures, so the
     core test can run them without the app.
  3. *Structure:* arrangements, sections, player sources, passages and Territory homes decode and round-trip
     unchanged (a Swift test over saved pieces).
- **Seeds:** Compose scenes use a fixed seed (`0x5eed0100`), and phrases are stored, so identity is achievable.
  Generate and Another way use fresh seeds by design and are outside the comparison.
- **Any difference is listed in this document**, not accepted silently.
- **In place (commit after `chords-checkpoint`):**
  - `tests/golden/ensemble/`: eight pieces kept from the app (the six listening examples, a Pulse piece, a
    harmonized piece with an ostinato and a canon), and for each piece and section a *tape*: every call the app made
    to the engine after loading the scene fresh (`Sequencer.tape`, written by the debug `-fixtures` harness in
    `Listening.swift`). 26 tapes.
  - *Performance identity:* `genseq-tests compatibility` (`tests/unit/test_compat.cpp`) replays each tape in a host
    of its own, plays 64 bars and compares a hash of every MIDI message with `tests/golden/ensemble.txt`.
  - *Scene identity and structure:* `tools/check-fixtures.sh` opens the kept pieces in a debug build in the
    simulator, writes the tapes again and compares them byte for byte; each piece must also decode and encode back to
    the same file.

---

## 13. Harmonic equivalents of the phrase operations [13]

Recorded, not proposed for building. What exists that would support each:

| Phrase operation | Harmonic counterpart | Existing support |
|---|---|---|
| Augment / diminish | slower or faster harmonic rhythm | `harmony.rate`, live `setHarmonyRate` |
| Transpose / Territory's mode steps | move the progression's key or mode | per-chord `key`/`scale`; `setKey` |
| Simplify | fewer chords: keep those on strong bars | none (`Phrase.simplified` is melodic) |
| Ornament | passing or neighbour chords | none |
| Fragment | loop a part of the progression | `loop`; none for a sub-span |
| Sequence | a progression pattern repeated a step higher | none |
| Turned ending | a different cadence | `resolution`, Resolve |
| Reinterpret | the same chords heard in another key | `keymotion` Reinterpret (for the line) |
| Preserve some notes while others move | common-tone motion | `common-tone` mode; chords engine `commonTones` |
| Ambiguity | veiled harmony, pedals | `keyMotion.ambiguity`, `pedal` |
| Delay or avoid resolution | weights away from the tonic | `resolution` low, `modal-drift` |
| Depart and return | Territory's Home for harmony | none: Home is melodic today |

---

## 14. Deferred, and recorded only [12, 13]

**Artistic direction (from the brief, recorded as asked).** Harmony should eventually become a directly
manipulable musical object, not something set only through chord selectors and bar grids:
- sustained ink forms representing harmonies;
- individual voices moving between them, with common tones staying continuous;
- harmonic transformations explored through touch.

It is to be consistent with the principles of Musical Territory. It is not to be designed until the Chords
prototype has shown which harmonic relationships matter.

**Musical possibilities, deferred:**
- developing a progression, simplifying it, revoicing it;
- reinterpreting unchanged material;
- holding chosen notes while others move;
- introducing ambiguity, delaying or avoiding resolution;
- departing from a harmonic identity and returning to it, exactly or transformed;
- a harmonic Home in Musical Territory, and a rhythmic one;
- upper-voice, common-tone and voice-leading paths as sources for other players;
- a fixed pitch or pedal on any degree for Pulse;
- a breath-only Pulse layer;
- raising the engine's 16-voice limit;
- per-section progressions (D5);
- renaming Line to Material, after use, in a separate commit [11].

---

## 15. First implementation, after approval [16]

Chords first, then several Pulse players:
1. Golden fixtures and tests (§12), committed before anything changes.
2. `progression` in the piece, compiled to the scene. Starting progressions. The Chords surface on Line.
3. The Chords player (chords engine). Pulse and Ostinato following the timeline when a progression exists.
4. Line-dependent players: "Its line:" with Follows / Derived from Chords / Write one.
5. Arrange, Form and Perform without a line.
6. Several Pulse players (D4, revised), with the voice count checked.
7. Full core and UI suites, compatibility tests, docs, install, report, then stop for hands-on evaluation.

Seven-note behaviour stays as it is. In a scale of another size, chords are built on the scale's own degrees
(the engine does that today), and a derived line follows `docs/SCALES.md`.

### 15a. As built

- **Fixtures first.** `tests/golden/ensemble/` holds nine pieces as `piece.json`: the six examples, 7-pulse,
  8-harmonized and 9-chords. For each section it also holds the exact engine calls the app makes, as
  `<name>-<k>.tape`, recorded by `Sequencer.tape`. `test_compat.cpp` replays each tape into a host, plays 64 bars, and
  checks a hash of every MIDI message against `tests/golden/ensemble.txt`. `tools/check-fixtures.sh` opens the kept
  pieces in the app (DEBUG, `-fixtures … -fixturePieces …`) and compares the calls the app makes with the tapes. After
  every change below it still reports "fixtures: same". Pieces 1–8 were recorded before any change.
- **Progression in the piece.** `Saved.progression` is optional, with one per piece rather than one per section. A
  non-empty progression is written to the scene as `harmony: {mode: progression, …}`. An empty one writes nothing, so
  older pieces compile as before. Each chord has a symbol and a length in beats, and optionally a shape, an inversion
  (0–3) and a bass degree. Inversion and bass are new in the core (`HarmonyItem`, `HarmonicContext`; see
  `SCENE_FORMAT.md`). They are saved and resumed with the state, and change nothing when absent
  (`test_written_chords.cpp`).
- **New piece:** From a line / From chords / From a pulse. Each starts with nothing but its material: "From a line" the melody alone; "From chords" starts with a Chords player and the first of
  six starting progressions: Tonal (I vi IV V), Modal (i VII), Descending, Over a pedal, Common tones, One chord.
  "From a pulse" starts with a Pulse playing notes of its own (1 3 5 3) and opens on Arrange, where they are chosen
  (`PULSE.md`, Plays).
- **Chords surface** on Line, beside Score and Controls. It shows the chords as cards. Tap a card to change:
  - its chord (diatonic or borrowed);
  - its shape;
  - its length (1–16 bars);
  - its inversion, or let the engine choose;
  - its bass;
  - its place (move it earlier or later, or remove it).

  "+" adds a chord after the selected one. There is also Undo, "Begin again from" a starting progression, and "No
  chords". Each edit can be undone and is heard in place: the progression keeps its position (`docs/SECTION_HARMONY.md` §14).
  "Begin again from" starts at its first chord.
- **Chords player** (Arrange, first in Add): voice-leads the written progression with the chords engine. Settings:
  3–6 voices, spacing, common tones held, struck once a bar or on a pattern, and "Another voicing", which shifts the
  register. Its panel says how many chords there are and links back to the Chords surface.
- **Following the timeline.** An ostinato follows the chord roots when there is a progression. Pulse layers and
  Harmonize already followed the harmony.
- **"Its line:"** Some players need a line: melody-derived players, the T-voice, the counter-line and the canon. When
  one has no line, it shows "Its line:" with **Derived from Chords** and **Write one**.

  Derived from Chords works in three steps:
  1. It generates a line in the piece's settings.
  2. It moves each note to the nearest root, third or fifth of the chord sounding at that point (down on a tie).
  3. It adopts the result, up to eight bars long, as the melody.

  Until a line exists, the index says "waits for a line" and Arrange says "No line: players that need one wait for a
  source."
- **Several Pulse players:** up to four (ids 60–63). Each has its own layers and is held through a section change by
  its id. A voice budget of 12 is shown as "N of 12 voices". A player or layer that would go over the budget is
  refused with a message, rather than failing in the engine.

Known limits, for hands-on evaluation:
- Editing a chord keeps the progression in place only within the same key; a section with other chords begins at its first.
- Over a borrowed chord, a derived line uses the nearest diatonic chord tones.
- A Chords player is offered as a "Follows" source for a T-voice. It should not be.
- Perform's strip does not show which written chord is sounding.
- A section with no line has no territory: Enter its territory says so ("Not opened: … has no line") and opens
  nothing. (This note once said such a piece would move only in key and mode; it never did. `enterTerritory`
  needs the section's first lane phrase as Home.)
