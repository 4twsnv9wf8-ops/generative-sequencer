# Harmony by section: review before building

Status: review. Nothing here is built yet.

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
