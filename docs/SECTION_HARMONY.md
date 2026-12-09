# Harmony by section: review before building

Status: D1, D2 and D3 built (§14). §1–§13 are the review as approved.

## 1. The request

Three levels of harmonic organisation:
1. **The piece** sets a reference progression: its harmonic identity.
2. **Sections** can inherit that progression, transpose it, modify it or replace it.
3. **Players** interpret whatever harmony results, through their own techniques.

Example: A has four chords; B has another progression; C is reduced to a pedal; A′ returns to the original. The line,
the Pulse, phasing and the other processes go on independently throughout.

What this review does not cover: a new harmonic engine, or harmonic transformation (development, simplification,
expansion, departure and return). That is recorded in §13 as a direction only.

## 2. What exists today

- **The piece's chords.** `Saved.progression` holds the piece's chords. `apply(keepForm: true)`, the path an
  arrangement or section is brought in by, never touches them, so there is one progression per piece.
- **Arrangements and sections are whole snapshots.** Each is a full `Saved`: players, lines, key, key motion, tempo
  and meter. A section is a copy of an arrangement; "Take again from …" and "Take what plays now" refresh it. Since
  2248df8, `snapshot()` also writes `progression` into every arrangement and section kept. Those copies are read by
  nothing.
- **How a section arrives.** `bring` calls `seq.replace(json:over:)`, which is the engine's scene transition
  (`prepareTransition` / `txAdopt`, engine.cpp).
  - A voice written identically in both scenes keeps playing untouched (`sourceHash`, same tempo).
  - An independent voice that changed takes its new settings at the end of its own cycle.
  - A dependent voice that changed takes its new settings at the switch point.
- **How harmony crosses a section boundary.** It is keyed by `keyHash`, a hash of the tonic, scale, `harmony` and
  `chordFollow` (scene.cpp).
  - If the hash is the same, the harmony state carries on where it was, mid-progression.
  - If it differs, the target's harmony starts at the switch point from its first chord.
- **The player voices that follow the chords are written without the chords in them.** The Chords player has
  `chord: "harmony"`. An Ostinato has `chordFollow: root`. A Pulse layer follows `root` or `key`. So a change of
  progression does not change their written voice: they stay "written identically" and keep playing.

## 3. Where ownership belongs

**Recommendation: in the arrangement's snapshot, and so in the section's copy of it. Both, but through the one
mechanism that already carries the key, the players and the tempo.** No section-only field is added, and no new kind
of object.

New optional field on `Saved`:

```
chords: OwnChords?      // nil: the piece's chords (every existing piece, arrangement, section and passage)
enum OwnChords { case own([ChordSpan]), none }
```

- **nil: inherit.** The piece's progression, in this section's key. This is today's behaviour, and it is what every
  existing file decodes to.
- **own:** this arrangement's own chords: a replacement, or a modified copy of the piece's.
- **none:** no written chords; the key alone. Harmonize, drones and the key's own motion carry the harmony.

The existing `progression` copies inside arrangements and sections are cleared by `strip` and never read. Reading them
would turn chords the piece has since changed into stale overrides, so existing pieces would no longer play as
before.

Why this fits each case:

| Concern | How it falls out |
| --- | --- |
| Reuse (A and A′) | A′ is another section from arrangement A, so it gets A's choice. If that choice is inherit, A′ returns to the piece's chords, whatever B and C did. |
| Divergence | A section's copy can differ from its arrangement, as its key already can, through "Take what plays now". "Take again from A" brings A's choice back. |
| Passages | Unchanged. A passage stores the compiled scene and the engine state, so it replays exactly, chords included. Its `Saved` gains the field, so opening it restores the ownership too. |
| Territory | It moves the section's key and line; the chords are degrees, so they follow the moved key. It never edits chords. |
| Home | Returns the key to the home key. Chords are untouched, and play in the home key. |
| Transitions | Unchanged. Each way (Cut, Crossfade, Accumulate, Dissolve, Suspend) brings the target scene, chords included (§5). |
| Reproducibility | The chords are part of the scene JSON, and the harmony's random stream is seeded from the scene seed (`harmony/timeline`). Same scene, same notes. |

**Transposition needs nothing new.** A section's chords are Roman numerals, read in that section's key. An inherited
progression in a section a fourth up is the transposed progression.

**Modification:** "Own chords" starts as a copy of the piece's, to edit.

**Replacement:** "Own chords", starting from a starting progression, or from nothing.

## 4. How key changes interact with independent progressions

- **Every progression, inherited or own, is degrees in the key that sounds.** A section's key, key motion (Brighter,
  Darker, moving by itself), Home and Territory all move the chords with the key. This is exactly how the piece's one
  progression behaves today.
- **Borrowed chords** (♭VII, iv in major, and so on) stay borrowed, relative to the new key.
- **No chord is written at an absolute pitch.** Nothing pins a chord to an absolute root; that would be new, and is
  not proposed.

## 5. What happens at a section boundary

- **The harmony changes at the switch point.** That is the bar line for a cut. For a crossfade it is the transition's
  switch point within its bars. For Dissolve and Suspend it is the moment of arrival, after the leaving or the held
  fifth.
- **A different progression or key starts from its first chord at the switch point** (`keyHash` differs).
- **The same progression in the same key carries on mid-progression** (for example A straight into A′). That is
  today's rule, and I'd keep it. A "start the chords again on arrival" flag would be a small addition if you want one
  later.

## 6. Held notes and common tones through a transition

- **The Chords player, set the same in both sections:** the same voice carries on and keeps its last voicing. The
  first chord of the new progression is voice-led from the last chord of the old one, and its common tones are held,
  per its Common tones setting.
- **The Chords player, set differently** (another voice count or spacing): it takes the new settings at the end of its
  own cycle. Its new voicing starts fresh, with no voice-leading across that one change.
- **A drone, or a held Ostinato pedal, written the same:** it keeps sounding through the boundary.
- **Suspend:** holds a fifth in the next key over the rests, as it does now.

I will confirm the voice-led crossing with a core test before relying on it. I have read the code path, but nothing
tests it yet.

## 7. Does changing a progression reset processes?

- **Player processes: no.** A progression edit, or a section that differs only in chords, rewrites no player's voice.
  Phrase processes, phasing positions, Pulse breaths, Ostinato development and canons all go on. Arriving at a section
  already re-sends every line through `restore` (`meterChanged`); that is today's behaviour, unchanged by this work,
  and `bring` keeps each lane's process when its line is the same.
- **The harmony's own position: yes.** Editing a chord while playing restarts the progression from chord 1 at the next
  bar line, because the edited scene's `keyHash` differs. This is the known limit from §15a. It can be fixed without a
  new C API: in `txAdopt`, when only the progression changed (same tonic and scale, no `formSection`), carry the chord
  index (modulo the new length) and the time into the chord. That is a small change in engine.cpp plus a test. I
  propose it as a separate, optional step (D3).

## 8. Getting the original progression back

- **The piece's progression is never edited by a section.** "Own chords" works on a copy.
- **To return to it, a section or arrangement chooses "The piece's chords".** That one choice brings the piece's
  chords back; nothing is rebuilt by hand. The own chords are kept beside it, so the choice can be undone.
- **A′ needs nothing at all.** It is arrangement A, which inherits.
- **Undo on the Chords surface** keeps its history per edit, as now.

## 9. Harmonize and the other players that depend on harmony

- **The Chords player** voices whatever written harmony sounds: the piece's or the section's own. With "none" it has
  nothing to voice and says so; a section with "none" should normally drop it.
- **The Ostinato** follows the written chords' roots when the section has written chords. Otherwise it follows the
  Harmonize chords, or the key alone. That is today's rule (Ensemble.swift, `chordFollow`), now applied per section.
- **Pulse layers** set to follow the chords follow the root of the written harmony; layers set to the key follow the
  key.
- **Harmonize reads the melody and makes its own chords.** It does not read the written progression. In a section with
  both, two harmonies sound: the written one (Chords player, Ostinato) and the melody's reading (Harmonize). This is
  true today, and section ownership does not change it. "None" gives a section in which Harmonize leads.
- **Not proposed now: Harmonize voicing the written chords.** Making Harmonize voice the written chords against the
  melody is a new harmonize mode, and belongs with §13. The Harmonize panel should say "reads the melody, not the
  written chords" when a section has written chords.
- **T-voice, counter-line, canon and Satie** follow the global harmony context as now, which is the written chords
  where they exist.
- **A derived line** ("Derived from Chords") is derived from the chords sounding at the time. It notes which, and over
  a section's other chords it may clash. It is not re-derived silently.

## 10. Files and engine paths

**Swift (most of the work)**
- `ComposeModel.swift`:
  - `Saved.chords`, and `snapshot` / `apply`: `keepForm` now applies the arrival's chords;
  - `strip` clears the copied `progression`;
  - a computed `sounding` progression, which `ensembleJSON` passes in place of `progression`;
  - `setChords` / `editChord` / `addChord` / `removeChord` / `moveChord` edit the piece's chords or the own copy,
    depending on what sounds;
  - `useOwnChords`, `usePieceChords`, `useNoChords`;
  - `hasChords` and `chordVoice(for:)` read what sounds.
- `ChordsView.swift`: an ownership line at the top, with three choices: The piece's chords / Own chords for this
  arrangement / No chords. It says which one is being edited.
- `FormView.swift`: each section's summary says "the piece's chords", "its own chords (4)" or "no chords". The
  arrangement Ask says the same.
- `Ensemble.swift`: no change. `json(... progression:)` already takes whatever it is given.
- `Listening.swift`: a new fixture, 10-sections: A inherit, B own, C one chord over a pedal bass, A′ inherit.

**Core**
- No change is required.
- Optional (D3): `Engine::txAdopt` keeps the chord position when only the progression changed.

**Tests**
- `tests/golden/ensemble/`: the nine existing fixtures and their tapes must stay "same", and their hashes unchanged.
- New 10-sections fixture and tapes; hashes added to `ensemble.txt`.
- A core test: a progression change across a transition voice-leads, and holds common tones in a kept Chords voice.
- A UI test: own chords for B, back to the piece's for A′, with the Form summary checked.

**Docs**
- `SECTION_HARMONY.md` (this note, then "as built"), `FORM.md` (sections), `QUICKSTART.md` step 5.

## 11. Proving existing pieces play as before

- **The calls.** `tools/check-fixtures.sh`: the app's engine calls for all nine kept pieces, compared byte for byte
  with the tapes.
- **The output.** `test_compat`: 64 bars of MIDI from each tape, hashed against `ensemble.txt`.
- **Old files.** Every existing piece, arrangement, section and passage decodes the new field as nil and compiles to
  the same scene JSON. The fixtures check this rather than assume it.

## 12. Decisions

- **D1. Editing chords while the section inherits.** Recommended: the edit changes the piece's chords, so every
  inheriting section changes too, and the surface says so. "Own chords" is an explicit tap. The alternative is that
  the first edit silently makes own chords. That is safer, but the piece's reference then drifts out of reach.
- **D2. Ownership in the arrangement's snapshot,** copied to its sections, as in §3. Recommended over a section-only
  override.
- **D3. Keep the chord position when a progression is edited while playing.** A small engine change; recommended as
  a separate step after D1–D2.

## 13. Future direction (recorded, not designed)

Harmonic material should develop the way the line does: varied, simplified (fewer chords, a pedal), expanded
(passing chords, extensions), taken away from (borrowing, another key area) and returned to. Possibly with operations
that mirror the phrase operations (`STARTING_POINTS.md` §13), a harmonic territory beside the melodic one, and
direction axes that act on harmony. None of it is designed here. The ownership above is meant to leave room for it:
a section's own chords could later be produced by an operation on the piece's chords instead of written by hand.

## 14. As built

### D1 and D2: whose chords

- **Data.** `Saved.chords: OwnChords?` (Ensemble.swift: `.own([ChordSpan])` or `.keyOnly`). Nil means the piece's
  chords, which is what every earlier file decodes to. What plays has one (`ComposeModel.ownChords`).
  - `keepArrangement` and "Take what plays now" keep it with the arrangement or section, as they keep its key.
  - `bring` brings it back with the arrangement or section.
  - A passage keeps it with the rest.
  - `chords` is what sounds, and is what `ensembleJSON` writes.
  - The piece's `progression` is never changed by a section.
  - The copies of the piece's chords that arrangements carried since the chords commit are cleared on keeping
    (`strip`), and never read.
- **Chords surface (Line).** Three choices sit above the chords:
  - **The piece's chords.** The note under the choices reads, in full and in ink: "You are editing the piece's chords,
    its reference harmony. An edit is heard in every section and arrangement that takes them", followed by their
    names.
  - **Own chords here.** An immediate copy of what sounds, so nothing heard changes. The note says the piece's chords
    are untouched, and how to keep the own chords (Keep as an arrangement…, or Take what plays now).
  - **No chords here.** The key alone.

  Every choice and every edit can be undone. Undo is cleared when a section or arrangement is brought in.
- **Form and Arrange.** Each section says "the piece's chords", "its own chords (n)" or "no chords"
  (`form.chords.<i>`). The arrangement dialog says the same.
- **Harmonize** says what it does under its chords: "Its own chords, read from the melody: it does not follow the
  chords written on Line." When written chords are present it adds, in ink, that two harmonies sound together.

### D3: live edits keep their place; a section begins at its start

- **Engine.** A new flag, `TransitionConfig.harmonyInPlace`, passed through `EngineHost::change(…, harmonyInPlace)`
  and the new `gs_host_edit_json`. It applies when the change is an edit of the scene playing, both scenes have a
  progression, and both are in the same key. In that case `txAdopt` keeps the harmony state, hold, tension and rate
  included, and:
  - keeps the chord index (the first chord if that index is gone);
  - keeps when that chord began, and lets its new length decide when it ends;
  - moves to the next chord at once if the edited chord is already over.

  Without the flag nothing changed: a different progression starts at its first chord at the switch point.
- **App.**
  - `rebuild`, the path of every live edit, sends edits with the flag. This covers editing a chord, its length,
    inversion or bass, adding, removing or moving one, and the three choices of whose chords.
  - "Begin again from…" sends without the flag, so the progression it starts begins at its first chord.
  - A section or arrangement brought in (`bring`) sends without the flag, so it begins at its first chord.
  - In `Sequencer`, a change waiting behind another stays in place only if every change waiting is an edit.

### Tests

- **Compatibility.** The nine kept pieces make byte-identical engine calls (`tools/check-fixtures.sh`, "fixtures:
  same"), and their 27 MIDI hashes over 64 bars are unchanged (`test_compat`).
- **New fixture.** `10-sections`: A takes the piece's chords (i VI iv v); B has its own (i VII); C has one chord
  over the tonic; then A again. Four new hashes (A and A again hash the same).
- **Core tests.** In `test_compat.cpp`, on the app's own scenes and calls, played as the app plays a section change
  or a live edit:
  - a section with other chords brings them from its first chord, at the bar line;
  - tones the chords share (A and C, from VI into i) are held through the boundary, neither released nor struck
    again;
  - compared with the same section change with unchanged chords, other chords change no rhythm. The melody, the
    phasing voice, the Ostinato and the Pulse play note-on times that are identical. The Pulse and the Ostinato take
    the new roots;
  - a live chord edit leaves every line exactly where it was, melody pitches included;
  - a section of one chord over the tonic sounds nothing else in the Chords player, and the Pulse stays on its root.
    A comes back from the piece's first chord;
  - D3: a chord edited during an earlier chord is heard in its place, and without the flag the progression restarts;
  - D3: a chord shortened past where it has reached gives way to the next at the bar line;
  - D3: a section with chords of its own still begins at its first chord.
- **UI test.** `testSectionChords`:
  - the piece's chords are said to reach "A";
  - own chords for B, with one chord removed;
  - the piece's chords are back, untouched;
  - "No chords" for C;
  - Form says whose chords each section plays;
  - B, brought back, has its own three chords.

### Lines going on through a section's arrival (fixed after 8e1078d)

**What it was.** When a section arrived while playing, `bring` marked the arrival (`meterChanged`), and `sync` then
called `restore`, which sent every line again "at the next bar": the melody, the phase voice, derived players and the
Ostinato. A line identical in both sections played its first bar again one bar into the new section, phase
relationships began again in unison, and the Ostinato restarted its cycle there. The Pulse and the Chords player were
not affected.

**What it does now.** On arrival, a player goes on as it was, and is sent nothing, when all of these hold
(`ComposeModel.playersGoingOn`):
- the same player (id and technique) is in both sections;
- its voices are written the same in both scenes, so the engine keeps them playing (the engine already kept such a
  voice; it was the app that started it again);
- its line is the same (`shown`: the phrase, or the stage of its process), with the same kind of process; the process
  goes on where it was, as before;
- an Ostinato's cycle is the same (pattern, stage of development, delay);
- a player whose line is another's (Phase, Process, Harmony, Satie) goes on only if that one does;
- the meter is the same (another meter is a fresh engine: everything is sent again, as before).

Anything else is sent again as before: new material comes in at the next bar line after the arrival is seen (in
practice the bar after the arrival). The key, the tempo, what is set live and which voice holds the chords are set on
every arrival, as before. Chords and pitches that follow the chords change with the section; only where a line is in
its cycle is kept.

**Behaviour that changes.** Pieces whose sections share players and lines now play those lines straight through each
boundary. Before, they started again one bar in. A piece recorded through its form before this change will differ
from one bar after each arrival in those voices. The checkpoint before the change is the tag
`checkpoint-section-continuity-pre`.

**Tested** by `tools/check-continuity.sh` (a debug build in the simulator, about a minute in real time). It plays the
kept 10-sections piece (A, B with chords of its own, C a pedal, A again) straight through its form. The sections are
5, 3, 7 and 5 bars, not a multiple of the 8-bar line, and the Ostinato's cycle is set to three beats, so it crosses
bar lines. The whole performance is recorded as MIDI and compared voice by voice with A played unbroken for as long.
1. Melody, Phase, Ostinato and Pulse must start every note at the same tick. Their pitches may differ: they follow
   the chords.
2. The same form with a line of its own in B: Melody and Phase must take the new line within the bar after B arrives,
   while Ostinato and Pulse still go on unchanged.

Before the fix, check 1 failed: Melody and Phase were out of place from bar 13, and the Ostinato from bar 11. The
per-section fixtures (`tools/check-fixtures.sh`) are unchanged: they load each section fresh, where nothing goes on.

### Limits

- **The same progression carries on across a boundary.** A section whose progression and key are the same as the one
  before (A straight into A) carries on mid-progression; only different chords begin at their first. To always begin
  at the first chord would need a "begin again on arrival" flag.
- **D3 applies only in the same key.** An edit that also changes the key starts the chords at their first chord. Key
  changes do not go through this path today.
- **Own chords made during a section belong to what plays.** They are kept only by Keep as an arrangement… or Take
  what plays now. The form then moves to the next section, and own chords not kept are gone with it, as any other
  edit is.
- **Undo is cleared when a section or arrangement is brought in.**
- **Harmonize still makes its own reading next to written chords.** It now says so; nothing else changed.

## 15. Future work (recorded, not designed)

**Three relations of a harmony player to the harmony.** Harmonize does only one of these today: (b), generating
harmony from the melody. The other two would be explicit choices:
- **(a) Following the written harmony:** voicing the written chords against the melody.
- **(b) Generating harmony from the melody:** today's behaviour.
- **(c) Superimposing an independent harmonic interpretation, deliberately:** a reading meant to sound against the
  written chords, and said to be one.

**Harmonic rhythm as material.** These should become compositional operations like the line's, at the level of a
section's chords and over a whole form:
- changing durations;
- suspending a harmony (holding a chord through what would follow);
- accelerating or slowing harmonic movement;
- redistributing harmonic time across a progression.

The engine already has a live rate (`ratePermille`) and a hold. D3 keeps the progression's place through edits,
which these operations would rely on.

**Harmonic development** (§13) stays as recorded: development, simplification, expansion, departure and return, a
harmonic territory, and direction acting on harmony.
