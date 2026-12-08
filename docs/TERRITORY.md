# Musical territory: a section's editor

A prototype. It turns one section of the Form into a place you move through, to develop it away from the
material it was written with. It is entered from Form and takes the whole screen. Everything else in the app is
unchanged; nothing here adds an engine or changes the scheduler.

## Where it lives

On Form, each section row has three new things:

- **Enter its territory**: opens the editor full screen. The section starts playing from its beginning and
  loops on its bar count (a section "until moved on" simply goes on).
- **The departure glyph**: two nested diamonds (two and four steps out), Home as a dot, and the section's
  place marked, with its label beside it (`Home`, `H2 · R1`). It says how far the section has been taken.
- **Hear it in context**: plays from the section before, so the way in and the way out are heard. For the first
  section, that is the last one when the form plays again; otherwise it starts from itself.

## Home and the four directions

Home is the section as it was when first entered: its lead line (lane 1's phrase), its key and mode, and the
settings of its Harmonize players. It is stored with the section, never changed afterwards, and every place is
made afresh from it. There is no accumulated drift.

| Direction | Screen | Chain, one operation per step | Reach |
|---|---|---|---|
| **Harmony** | up | The mode moves one step along the brightness order (lydian, ionian, mixolydian, dorian, aeolian, phrygian, locrian), each step changing one note of the scale. It goes towards the side with more room; the seed breaks ties. Past the last mode, the tonic moves by fifths. Harmonize readings are reseeded per step; from two steps up, their style becomes rich. | 4 |
| **Rhythm** | right | 1 syncopated (half the on-beat notes after the first anticipated by an eighth), 2 displaced by an eighth (a rotation of the line), 3 rhythm redistributed (the existing rhythm development step). If a step changes nothing, the next one in the cycle is used, with a sixteenth displacement as spare. | 3 |
| **Material** | down | 1 ornament, 2 sequence, 3 fragment, 4 turned ending: the existing phrase development steps. If one cannot apply to the line it has reached, a spare is used (new ending, octave, then the others). | 4 |
| **Time** | left | Augmentation: 1 ×3/2, 2 ×2, 3 ×3. The line is at most eight bars; a longer result has its end left out, and the words say so. | 3 |

Every operation is seeded by the territory's seed (taken at random when Home is taken) and by its step, so a
place is always the same music.

## Places, and why the path does not matter

A place is a pair (x, y): x is Rhythm (+) or Time (−), y is Harmony (+) or Material (−). Only adjacent
directions combine, since x and y are each one axis, and at most four steps are taken in all (|x| + |y| ≤ 4):
the places form diamond rings around Home. With the reaches above there are 39 places.

A place is realized from Home in one fixed order: Material, then Rhythm or Time on the line, then Harmony on the
key and the readings. So H1 · R1 reached by going right then up is note for note what it is by going up then
right. The UI test checks this through a fingerprint of the realized line and key
(`territory.place`'s accessibility value).

## Moving, hearing, keeping

- **Touch or draw** to a place (see "Playing it"). The line is handed over from the next beat, and it goes on from where it was
  in its own length rather than starting again (an in-place handover in the engine, `gs_host_voice_set_phrase_in_place`).
  Players that follow the line (Phase, Ostinato, Counterpoint, Harmonize) are handed over in the same way.
  A key change also lands on the beat.
- **from the next beat** in vermilion until it lands, then **sounding**.
- **Back**: returns to Form with the section exactly as it was when entered; what was tried is let go.
- **Home**: to Home (undoable).
- **Undo**: to the place before, back through the whole visit.
- **Keep**: the section takes what plays now (as "Take what plays now" does) and keeps its place. Only this
  section changes; the arrangement it came from is untouched.

## Playing it

Nothing underneath changes: every gesture ends in the same move to a place (`territoryMove`), on the beat.

- **One finger draws.** The pen leaves a vermilion line that fades to ink. Under it the nearest place is
  magnetic: the place you are on holds a little longer (a margin of an eighth of a cell) so the line does
  not flicker between two. While you draw, each new place is sent; a fast sweep lands only where the pen
  is when the beat comes, because each send replaces the one still waiting.
- **A tap** goes straight to the place under it.
- **One stroke, one Undo.** Undo goes back to where the stroke began, not through every place it crossed.
- **Two fingers: spread and turn.** Spread or pinch moves outward or inward one terrace for every
  1.32× of spread; the terrace you are on is outlined while you hold. Turning moves around the terrace.
  It starts from where the stroke began, and from Home it keeps the last direction you used. Pinch all the
  way in for Home. A spread is also one Undo.
- The first 0.12 s of a touch waits to see whether a second finger follows, so a spread never starts
  with a stray one-finger move.
- A ring springs onto the place that is coming; it settles when it sounds.

Limits: holding one place while the other hand explores is not built. The terraces are the reaches
(Harmony and Material 4, Rhythm and Time 3), so a spread past a short axis's reach skips that axis.

## The field

A page of paper with the territory drawn on it, in ink with watercolour washes. Two kinds of mark, kept apart:

**Exact** (everything you touch and everything that reports state):
- The places: a point at the centre of each step (larger on the four chains).
- The four directions: hairlines through Home, a stroke across past the last step, the name beyond.
- Home: a small stepped diamond, firmer than the rest, with HOME on it.
- In vermilion, and only here: the steps the sounding place is made through, washed and edged, in the order it is
  made (Material down Home's column, then Rhythm or Time along the row, then Harmony up the place's column), so
  the shape shows how the place is made, not how you got there; a dot where it sounds; while a move waits for the
  beat, the steps of the place asked for outlined in dashes and a ring on it. KEEP is the only other vermilion.
- The loop: a small dial at the top right, a mark for each bar, an arc for how far the section has played, and
  BAR 3 OF 8.
- The line as it sounds along the foot, over Home in grey, with bar lines and the playhead.

**Drawn** (seeded, so the same every time; never touchable, never a reading):
- The terraces: one stepped contour for each ring of places, traced on a grid a third of a step fine, so each
  contour falls between two rings and never on a place. Their outline is the true reach: four steps up and down,
  three left and right.
- Washes on the bands two and four steps out and two quadrants a shade deeper, mottled; the paper's grain.
- The ink edges lift now and then and waver by a fraction of a point.

Light is the default; Inverted (top right) draws the same page in light ink on dark. Typography is the app's own
face, in tracked capitals for the names. The page holds in portrait and landscape.

## Storage

`Section.territory` (Codable, in the piece): `home` (the Phrase), `tonic`, `scale`, `readings` (player id and
Harmonize settings), `seed`, `x`, `y`. A section without one has never been entered.

## Reusable operations

The phrase operations added for this are in the core and the C API, and are useful outside the territory:

- `phraseScale(p, num, den, restate)`: augmentation and diminution by ratios from 1/4 to 4. Length is rounded
  up to a whole bar, at most eight bars. A restated diminution repeats to fill the original length.
  On Line and on Score, **Augment** (×2) and **Diminish** (×1/2, restated) are words in the act row.
- `phraseSyncopate(p, seed)`, `phraseDisplace(p, ticks)`, `phraseDevelopStep(p, step, seed)`.

## Limits

- Satie, Markov and reloaded scenes still change at the bar line, not the beat.
- Time can leave out the end of a long line (eight bars at most).
- The loop stays on the section; it does not restart it from bar one at each change.
- Only the lead line (lane 1) is transformed; other lanes follow only where they follow it.
- Drawn journeys and transformations within a section are not built.

## Screenshots

`docs/screenshots/territory-light.png` (H2 · T1 sounding, light), `territory-inverted.png` (the same, inverted),
`territory-light-material.png` (M2), `territory-landscape-inverted.png`. Made by `testTerritory`.
