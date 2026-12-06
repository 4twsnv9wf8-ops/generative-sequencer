# Interference: a playable drawing

Status: **prototype for evaluation** (checkpoint `checkpoint-before-interference`). It follows the supplemental
brief *From seeing to playing* (December 2026), whose recommended first prototype this is. The brief puts the
rule this way: a graphical form should either say something musically important or invite a meaningful action.
This one does both.

## What it is

A new player, **Coincidence**, listens to two other players and **sounds only where their onsets meet**. Its panel
draws the two players' rhythms as cycles (A and B). The points where they coincide are marked, and they are
exactly where the coincidence player sounds. **Drag** a cycle that can move, or tap **Earlier** or **Later**, and
the meetings move with it.

- **Line-up "Interference":** two ostinatos with cycles of sixteen and twelve sixteenths, and a coincidence player
  on the two. They line up again every three bars. The bass sounds the chord's root where their notes meet.
- **"+ Add player → Coincidence"** listens by default to the two players added last. The earlier one is A; the
  later one is B, which is the one you move.

## The drawing

Every mark is heard:

| Mark | Meaning |
|---|---|
| Black dot on row A or B | An onset of that player's cycle |
| Faint dashed line | A bar line |
| Vermilion vertical line, ring on B | A meeting: A and B begin a note together, or within a thirty-second if you choose |
| Small dot on the third row | The coincidence player's note at that meeting |

The span drawn is the time it takes the two cycles to line up again, up to four bars. Beyond that, the first four
bars are drawn and the line under the drawing says when they line up. Each row's caption says how many notes are
in how many sixteenths. A row that can move says *drag*. While you drag, it shows by how many sixteenths, in
vermilion, and the meetings are redrawn before anything is heard.

## Moving a cycle

| B is | Moving it does | When it is heard |
|---|---|---|
| A phasing copy | Sets its offset against its source (the phase target) | By steps: at once. Gliding: it glides there |
| An ostinato | Turns its rhythm (rotation) | Where its rhythm comes round |

The melody, a second melody, a process copy, a T-voice and a canon are drawn, but are not moved here. Their
material stays as it is. A counter-line and the harmony make their rhythm as they play, so their meetings are
heard but not drawn; the panel says so.

## What it plays

- **Root, below** (default): the chord's root in the bass register, an eighth long. This is the brief's "a bass
  event".
- **Higher note** or **Lower note**: the higher or lower of the two notes that met, in the middle register.
- **They meet together**, or **within a thirty-second**. The second setting matters for a gliding phase copy,
  whose onsets drift off the grid.

Its loudness is that of the louder of the two notes. It has its own MIDI channel, octave, mute and solo, like
every player.

## The engine

`coincide` is a small transformer in the core, like the T-voice or the echo; it is not a new generator. At each
instant it reads its two sources' note-ons:
- A chord counts as one onset.
- Rests, echoes and releases don't count.
- A muted source still counts, so its rhythm can be heard only through the meetings.

An onset of one source within the tolerance of an onset of the other that hasn't met anything yet makes one note,
at the later of the two. Meetings follow the music as it is played. That includes phasing (logical time moves with
the copy's clock), ostinato development and new phrases. The drawing is the app's reading of the same cycles.

Scene JSON:

```json
{ "id": "p4", "engine": "coincide", "channel": 4, "register": "A2", "range": ["E1", "E3"],
  "coincide": { "sources": ["p2", "p3"], "pitch": "root", "tolerance": "1/32", "length": "1/8", "velocity": 1.0 } }
```

Tests: `tests/unit/test_interference.cpp` covers:
- meetings at the right places;
- the root, higher and lower note;
- tolerance;
- a muted source;
- a phasing offset;
- refusing a single source.

`testInterference` in the UI tests covers:
- the line-up;
- hearing the player;
- moving a cycle with a button and by dragging;
- a phasing copy against the melody.

## Not yet

- Accent the meeting in a source instead of adding a voice, and a bass event where cycles *diverge*. The brief
  lists both; it says to start with one deterministic rule.
- **A known limit:** the drawing assumes both cycles begin together at a bar line. That holds for the line-up (one
  cycle is a bar long) and for a phasing copy against its source. Two cycles that are *both* off the bar, and came
  in at different times, can meet elsewhere than drawn. The engine, which is what you hear, is right; the drawing
  isn't. A fix needs the engine to report where each cycle began. A playhead waits for the same fix.
- Dragging A and B with two fingers at once.
- Harmonic space, musical sculpture and conducting (brief pages 2, 4 and 5), after this one has been played.
