# Drift (prototype, built)

Drift is a player technique after Eno (*Music for Airports*, *Discreet Music*): a few notes, intervals or chords, each
returning at its own unequal period, with silence between. Because the periods are unequal, the elements meet
differently each time round, and the whole comes round together again only after a very long time.

This is the smallest mechanism the design review proposed, with one surface (the orbits). It is ready for listening.
Short phrases as material are not built yet.

## What it is built from

There is no new engine type and no engine change. Each element compiles to one `isorhythm` voice marked `steady`
(`Drift.voice`, `apple/App/Numerus/Ensemble.swift`):

| Need | Existing machinery |
|---|---|
| A period independent of bars and phrases | an isorhythm talea: rest to its place, the sound, rest to the end of the period |
| Fine time | a 48th-note step (12 to the beat; 560 engine ticks, exact) |
| Long periods | talea values up to 4,096 steps; a longer rest is written in pieces |
| A note, an interval or a chord | the color: one degree, or degrees sounded together (up to 8) |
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

## Surface: the orbits

`DriftView.swift`, opened by The orbits on the Drift panel. No new page.
- One orbit per element, the first outermost. A whole turn is its period.
- Its sounding arc is drawn heavy, with a tick at its end; what it sounds is written at the arc's start.
- A body shows where the element is in its period now, as the engine has it (`voicePlayhead`, from the voice's cycle
  start and length): filled while it sounds, open while it is silent.
- **Drag along an orbit** to move where it sounds. **Drag the end of its arc** to make it longer or shorter. **Pinch an
  orbit** for a longer or shorter period; its sound keeps its place in the turn.
- A change shows in vermilion until the next bar line, where it is written.
- Back restores the elements as they were when the orbits were opened; Undo takes back one edit; Keep keeps them.
- Pitches are changed on Arrange, not on the orbits.

## The score

- The score on Form and the full score render what the engine plays, so Drift is in them.
- Export on Perform adds "every part" (stopped only): the arrangement playing, rendered for as many bars as its longest
  Drift period (8 to 64).

## Not built (from the brief)

- Short phrases as an element's material. The route is there (several talea and color entries, as Canon and Satie
  take a phrase), with the voice budget as the limit.
- Seconds-true periods (see Times).
- More than twelve voices for the players. A larger budget is an engine-wide change.
