# Listening: keeping passages and comparing them by ear

The next gains in Numerus come from listening (the musical-refinement note, December 2026). This page is the kit:
how to keep a passage so that it can be heard again exactly, what to listen for, and a log to fill in.

## Keeping a passage

On **Perform**, while it plays, **Keep this passage**. At the next bar line the engine writes its whole state; the app
keeps with it everything else that made the music at that moment:

| Kept | What it is |
|---|---|
| the scene | exactly as the engine had it (`Sequencer.sceneJSON`): every player's voice, the relationships, the recorded direction |
| the engine's state | every random generator, every voice's position and pattern, what a Markov player has learned, where a Satie player is in its form, a phase copy's offset, notes held across the bar line, the macros and where the direction axes stand (`saveRuntimeState`, taken on the real-time thread at the bar line: 0.3–0.9 ms on the Mac for the presets measured; notes are scheduled 15 ms ahead, so nothing is heard late) |
| the piece | its lines, players and their settings, arrangements, form, the section playing and its bar, direction |
| the tempo and the seed | the seed is the scene's (every Compose ensemble has the same one, so it does not tell passages apart: the state does) |

A passage is a file, named after the piece and its bar, in **Library › Passages** and in Files (On My iPad › Numerus ›
Passages), so it can be copied off the iPad. Hold it to rename it, write notes, or delete it.

**Opening** one puts the piece back as it was and the engine at that bar line; **Play** goes on from there and plays
what it played then: the same notes at the same times through the same MIDI channels (engine test:
`tests/unit/test_capture.cpp`; UI test: `testPassage`). It goes on from the passage once: Stop, then Play again,
starts the piece from its beginning as usual.

What it does not keep, by agreement:
- what was done by hand after it was kept (a Hold, an axis moved, a section asked for). From the bar line on, the
  music is what the instrument does by itself; anything changed by hand makes it diverge from then.
- what the app does at bar lines by itself is redone, not replayed: a process left to grow on Line, a player waiting
  to come in, a section moving on. These follow the bar count, so they normally fall the same way, but they are not
  part of the engine's state.
- the synthesiser: its patch and settings are yours to note (see the log).
- a passage cannot be kept while a section is changing; keep it once the next has arrived.

## How to listen

- Through real synthesisers, MIDI out, not the preview sound; record the audio on the synth side when you can.
- Long enough: at least four or five minutes for a passage you mean to judge, so that development can be heard.
- Keep the passage *before* you start adjusting, then again after: two passages of the same moment, compared.
- One change at a time between two passages, written down.

## The questions

| | Ask |
|---|---|
| Melody | Would I have written or kept this phrase? |
| Harmony | Does it surprise without sounding arbitrary? |
| Counterpoint | Do the voices sound aware of one another? |
| Repetition | Does it create expectation or boredom? |
| Development | Can I recognise the original musical identity? |
| Transitions | Do sections feel connected or assembled? |
| Direction | Does an intervention reliably express my intention? |
| Enjoyment | Do I want to continue playing? |

And the one above them: *does Numerus let me make music I would not otherwise have conceived, but that I recognise as
my own?*

**Over 64 bars** (Line) can sit beside the ear: it says what repeats, what returns and what is transformed, never
whether that is good. Repetition and stagnation look the same to it.

## The log

One entry per passage listened to. Copy the block; the passage's name is the one in the Library (its notes can carry a
short version of the verdict).

```
Passage:            (name in the Library)            Date:
Synths / patches:   ch 1 …   ch 2 …   ch 3 …
Length heard:       (minutes)
Changed since the last passage of this moment:  (one thing)

Melody         1 2 3 4 5   …
Harmony        1 2 3 4 5   …
Counterpoint   1 2 3 4 5   …
Repetition     expectation · boredom · neither   …
Development    identity kept · lost · not developing   …
Transitions    connected · assembled · none heard   …
Direction      did what I meant · did something else · not used   …
Enjoyment      wanted to go on · did not   …

What I would change:
What I would keep:
```

Numbers are for comparing two passages of the same moment, not for comparing pieces.
