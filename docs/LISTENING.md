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
Passages), so it can be copied off the iPad. Hold it to rename it, write notes, or delete it. It is listed only once
its file is written. If the write fails, Perform says **Not kept**, with the reason, and nothing is added. A rename
or notes that cannot be written leave the passage as it was, and say so (UI test: `testSaveFailure`).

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

## Examples

Six pieces of about five minutes each, made to hear how Numerus develops over time rather than how a piece opens.
They are in `listening/` in the repository:

| File | What it is |
|---|---|
| `N-name.mid` | the recording: what the app played, every channel, from Record on (primary: play it through your synths) |
| `N-name.txt` | how it was made: key, meter, tempo, the theme's seeds, each section's players, line and way into the next |
| `N-name.passage` | the passage kept at bar 5 or 6 of its first section (also on the iPad, in Library › Passages) |
| `N-name.profile.txt` | the recording described bar by bar in the wear test's terms (below) |
| `audio/N-name.m4a` | a preview through the plain additive tones of `tools/render-audio` (secondary; not in git) |

| | Example | Key, meter, tempo | Form |
|---|---|---|---|
| 1 | Drift (Reich) | E dorian, 4/4, 108 | a one-bar figure against a drifting copy · a build-up below and a T-voice · the figure developed, canoned · the drift again with the theme |
| 2 | Cells (Glass) | A aeolian, 4/4, 138 | growing cells over a bass line · a second process building up · Suspend into F lydian, the figure developed and harmonized in pulses · the cells again in A |
| 3 | Gymnopédie (Satie) | D ionian, 3/4, 70 | a Satie player stating the line with silence between, over pulsed chords (the line itself silent) · Gnossienne in D dorian · Ogive on the line said another way · Gymnopédie again, developing often |
| 4 | Rewriting (Markov) | G mixolydian, 5/4, 96 | a Markov line learned from the melody, making room for it · always new and straying, with a counter-line · the line simplified · home, looping |
| 5 | Delay (Frahm) | D aeolian, 4/4, 84 | an ostinato with written echoes, developing by itself, over a bass ostinato and pedal · the line enters · Suspend into B♭ lydian, the line developed · the return to D |
| 6 | Chorale (Pärt, counterpoint) | B aeolian, 4/4, 60 | a sparse line between T-voices below and above · harmonized as a chorale · answered, against a counter-line and a canon · the tintinnabuli again over the chorale |

**How they were made.** In the app, in real time, on the simulator: `-listening 1,2,…` builds each one through the
model as the pages would (a new piece; its key, meter and tempo; a theme generated with fixed seeds; for each section
a line-up, the line it plays, Keep as an arrangement, Add as a section, its bars and its way into the next), turns
Record on, plays the form, keeps a passage near the start, and stops after the form's length. Only one thing is done
by hand during the performance, as a performer would: a phase player is sent off (**Go**) once in each section. The
code is `Listening` in `Listening.swift`, compiled into debug builds only. Everything the app does by itself at bar lines (processes, an ostinato
developing, sections moving on, transitions) is in the recording.

**The themes' seeds** were chosen mechanically, not by ear: for each kind and character, the seed among forty whose
phrase spans the most scale degrees, so that no example starts from a degenerate line (ostinato-kind themes are three
or four degrees by design). Every other choice (the players, the sections and their lengths) is mine, made to show
the techniques in contrast, and it is not a verdict on what sounds best; listening is.

**Reproducing one.** Open its passage (Library › Passages): the piece as it was at that bar, the engine in the same
state; Play goes on from there as it did in the recording. From the passage's bar on, the music is the same notes at
the same times, until the first phase Go of the next section, which the recording had at a moment the app chose, not
a bar the passage holds. Its piece, with its arrangements and form, comes with it: change anything, and play the form
again from Form.

**The profile.** `python3 tools/listening/profile.py listening/1-drift.mid --bpm 108 --beats 4` (needs numpy) says,
channel by channel and bar by bar, what repeats (the same as a bar at most 16 before), recurs (the same as one further
back), is transformed (the same rhythm, or half the same notes, as an earlier bar) or is new, and how many notes and
pitches sound each minute. It describes; it does not judge, and it cannot tell whether a repetition creates
expectation or boredom. Its bar grid is the piece's first tempo and meter.

**Timing.** The recordings are written from the engine's ticks. Onsets off the sixteenth grid: none in 2, 4, 5 and 6;
in 1 (14%) they are the phase player's drift, as meant; in 3 (17%, under 4 ms for 95%) the Satie players' rubato and
the Gymnopédie's own tempo against the profile's grid. Examples 3 to 5 were recorded while the Mac was also building;
nothing in them shows it.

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
