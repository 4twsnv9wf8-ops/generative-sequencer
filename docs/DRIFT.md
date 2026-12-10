# Drift (prototype, built)

Drift is a player technique after Eno (*Music for Airports*, *Discreet Music*): a few notes, intervals or chords, or the
line from Line, whole or in parts, each returning at its own unequal period, with silence between. Because the
periods are unequal, the elements meet differently each time round, and the whole comes round together again only
after a very long time.

This is the smallest mechanism the design review proposed, with one surface (the orbits), and then the line as
material. It is ready for listening.

## What it is built from

There is no new engine type and no engine change. Each element compiles to one `isorhythm` voice marked `steady`
(`Drift.voice`, `apple/App/Numerus/Ensemble.swift`):

| Need | Existing machinery |
|---|---|
| A period independent of bars and phrases | an isorhythm talea: rest to its place, the sound, rest to the end of the period |
| Fine time | a 48th-note step (12 to the beat; 560 engine ticks, exact) |
| Long periods | talea values up to 4,096 steps; a longer rest is written in pieces |
| A note, an interval or a chord | the color: one degree, or degrees sounded together (up to 8) |
| The line, or some of its bars | talea and color entries, one per note and rest of the phrase (at most 48 events) |
| Fixed pitches, or following the harmony | `chordFollow`: key, root or fixed |
| Untouched by density, swing, humanising | the `steady` flag (as Pulse) |
| Continuity through sections | held through the piece, as Pulse: the same voices in every section |

## Times

- **Tempo-relative.** Periods, lengths and places are counted in steps of a 48th note, and shown in seconds at the
  tempo now. A tempo change scales every period together, so the ratios between them, and so the drift, never change.
  Seconds-true periods would need a second time base in the engine, which the brief excludes.
- Periods run from 2 to 256 beats (1.5 s to 3:12 at 80). The choices on Arrange are unequal on purpose: 8, 11.5, 15.25,
  17.75, 19.5, 23.5, 25.75, 29.25, 31.75, 37.5, 41.25, 53 and 67.5 beats. A pinch on the orbits sets any period.
- An element sounds for at most its period less one step, and its place keeps the whole sound within the period (it
  does not wrap past the period's start).
- The summary says when every element comes round together again (the least common multiple of the periods).
- A core test (`tests/unit/test_drift.cpp`) checks each onset exact, to the tick, over half an hour, each sound as long as
  written, and an interval's notes together.

## The player

- Up to four Drift players, each with up to four elements. Each element is one voice of the twelve the players share.
- Ids 1000 to 1003, kept for Drift (far above the ids players are given in turn), so a held Drift is the same player in
  every section. A Drift takes its channel from the top (15 down), as a Pulse does.
- Begins with three elements: the tonic every 23.5 beats, the third every 29.25 beats, and a low tonic and fifth every
  31.75 beats, each at its own place.
- **On Arrange:**
  - the elements (1 to 4), Add one, Remove;
  - a summary of each and when they meet again;
  - The orbits (the surface);
  - Sounds: the degrees it sounds, one or several together;
  - Returns every, Sounds for, Sounds at (the start, a third in, two thirds in, the end);
  - More: Register, Level (soft, medium, loud), Follows (the key, the chord's root, fixed), Through the piece.
- **Held through the piece**, as Pulse, on unless switched off: it plays on unchanged through every section change,
  Accumulate, Dissolve and Suspend. A core test checks the onsets over a cut and over a two-bar transition are exactly
  those of a piece with no change.
- An edit is written at the next bar line, like every edit. The element changed starts its period again there; the
  others are untouched.

## The line as material

Each element has a **Sounds** choice: **Notes** (as above), **The line** (the whole line from Line) or **Part of the
line** (some of its bars).
- **Which line:** the melody's, as written on Line (`ComposeModel.driftLine`). A move on the Territory changes it too.
  Its process (cells, build-up) is not followed: a Drift sounds the line as written, as Satie does.
- **Spans are chosen by bars** (From bar, To bar), counted from 1. Bars are what the app counts in elsewhere (Form,
  the wear readout, exports), and a span of bars stays put when notes are added or moved; a span of notes would shift.
  A span past the end of a shorter line is held to its last bar.
- **Made as Canon and Satie make a motif** (`Drift.fragment`): at each onset the highest note; a note held to the next
  unless it stops well short of it (then a note and a rest); rests kept; at most 48 events. In 48th steps, so the
  rhythm is the line's own to a 48th.
- **Its length is the phrase's** (its bars, silence at the end included). Sounds for is not shown; the phrase's length is
  shown instead, with its notes.
- **The period must be longer than the phrase:** if the period chosen is not at least a beat longer, the element plays the
  shortest period of the choices that is, and the panel says so in vermilion ("its period is lengthened to …"). The
  period chosen is kept: if the line becomes shorter again, it returns.
- **Line edits follow:** a change on Line or a move on the Territory writes the scene again at the next bar line. An
  element whose phrase changed starts its period again there; the elements unchanged (notes, or a span whose notes did
  not change) are written the same and play on untouched.
- **No line yet:** a phrase element is all rest (one voice still), the panel says "Silent until there is a line on Line"
  and the summary says silent. The scene plays on.
- One voice per element, as for notes. Register, Level, Follows and Through the piece work as for notes.
- **Held through the piece:** a held Drift sounding the line plays on untouched through a section change whose line is
  the same. Where the next section's line differs, the elements sounding it take up the new line at the change.
- Two combinations: **one line, several periods** (two or three elements on the whole line, or overlapping spans, each
  with its own period, register and level, overlapping differently each time round); and **fragments** (each element a
  different bar or two, returning on its own clock).
- Core tests: a phrase element's every note recurs exactly on its period, with its pitch and length, over 2,400 beats;
  one line at two periods gives the onsets expected of each, and an element with no line is silent; a held Drift
  sounding part of the line is untouched through a cut and a two-bar transition.

## Surface: the orbits

`DriftView.swift`, opened by The orbits on the Drift panel. No new page.
- One orbit per element, the first outermost. A whole turn is its period.
- Its sounding arc is drawn heavy, with a tick at its end; what it sounds is written at the arc's start. A phrase
  element draws its notes along the arc, each a short stroke as long as it sounds, higher notes further out.
- A body shows where the element is in its period now, as the engine has it (`voicePlayhead`, from the voice's cycle
  start and length): filled while it sounds, open while it is silent.
- **Drag along an orbit** to move where it sounds. **Drag the end of its arc** to make it longer or shorter: for part of
  the line, this chooses a span a bar longer or shorter (as many whole bars as reach where it is let go, from the same
  first bar); for the whole line it does nothing (there is no tick to take). **Pinch an orbit** for a longer or
  shorter period; its sound keeps its place in the turn.
- A change shows in vermilion until the next bar line, where it is written.
- Back restores the elements as they were when the orbits were opened; Undo takes back one edit; Keep keeps them.
- Pitches are changed on Arrange, not on the orbits.

## The score

- The score on Form and the full score render what the engine plays, so Drift is in them.
- Export on Perform adds "every part" (stopped only): the arrangement playing, rendered for as many bars as its longest
  Drift period (8 to 64).

## Not built (from the brief)

- Transformations of the line (inversion, retrograde, transposition), a phrase editor of its own, and phrases from the
  Library: the line comes from Line only.
- A line other than the melody's (a second melody, say).
- Seconds-true periods (see Times).
- More than twelve voices for the players. A larger budget is an engine-wide change.
