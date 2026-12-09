# Long-form development

A scene's `form` lays the piece out as sections, each lasting a number of bars. When a section begins, it can:

- move any of the nine macros toward its own values, along a smooth curve;
- bring voices in (`unmute`) or take them out (`mute`);
- change key.

After the last section the form loops, holds, or stops. The voices keep generating as usual: the form shapes the music, it doesn't write the notes.

```json
"form": { "end": "loop", "sections": [
  { "name": "Opening", "bars": 8,  "macros": { "density": 0.45, "space": 0.65 }, "ramp": 0, "mute": ["line", "cells"] },
  { "name": "Line",    "bars": 16, "macros": { "density": 0.5, "evolution": 0.5 }, "unmute": "line" },
  { "name": "Peak",    "bars": 12, "macros": { "density": 0.9, "tension": 0.8 }, "ramp": 4, "key": { "tonic": "G", "scale": "mixolydian" } },
  { "name": "Close",   "bars": 20, "macros": { "resolution": 0.95, "space": 0.68 }, "mute": "cells", "key": { "tonic": "D", "scale": "dorian" } } ] }
```

| Key | Meaning |
|---|---|
| `sections[].name` | Shown in the interface and used by the performance command. Defaults to the section's number. |
| `bars` | The section's length (1–4096). |
| `macros` | Target values (0–1) by macro name: `memory`, `density`, `complexity`, `evolution`, `tension`, `space`, `motion`, `phraseLength`, `resolution`. Macros not named are left as they are. |
| `ramp` | Bars to reach the targets, from wherever the macros stand when the section begins. Omitted, the ramp lasts the whole section; 0 sets them at once. The curve is smooth: slow at both ends. |
| `mute`, `unmute` | A voice id or a list. A muted voice stops at once (its notes are released). |
| `key` | `{ "tonic", "scale" }` at the section's first beat. Numerals in the harmony continue in the new key. |
| `end` | `loop` (default): from the first section again. `hold`: the last section's values stay. `stop`: every voice falls silent. The array form `"form": [ … ]` loops. |

## Hand and form

Moving a macro by hand (on screen or on a controller) takes it away from the form until the next section begins. The other macros keep following the form. So a player can push one dimension against the plan without fighting it, and the plan picks up again at the next section.

## Live control and state

- **Going to a section.** `cmdFormGoto(section)` (0-based) starts that section at the next bar line; −1 goes to the next section. In a performance: `{ "bar": 20, "do": "form", "section": "Peak" }`, or a 1-based number.
- **Position.** `Engine::formPosition()` gives the section playing, the bar within it, the number of completed passes, and whether the form has ended.
- **Saving.** The section, its start time, the macros as they stood when it began, and the macros the hand has taken are saved with the runtime state, so a resumed scene continues exactly, in the middle of a ramp included.
- **Scene transitions.** A transition to another scene starts that scene's form at the switch point.

## Presets

- `presets/form_arc.json`: five sections (Opening, Line, Growth, Peak, Close) over 72 bars, with a Markov line and a cellular row entering and leaving, and a key change at the peak.
- `presets/variants/gnossienne_long_form.json`: the Gnossienne with only a form added (statement, colour, withdrawal, close). It holds at the end.

## Interface (proposal)

- **Form strip.** A thin strip across the top of the home page shows the sections as blocks proportional to their length. The playing section is filled, with a playhead in it.
- **Section details.** Tapping a block shows its targets as ghost marks on the macro knobs. Holding it arms "go to here" for the next bar line.
- **Hand overrides.** A macro the hand has taken shows a small hand mark until the next section.

## Transitions

The way from one section of a Compose form into the next, over its bars of transition (Form, "Into the next"). Each
is one simple idea, built from what already exists: the engine's crossfade, a player held silent (the engine's
per-voice mute, not the player's own Mute, so Perform's Mute stays the performer's), and a scene written again with
one voice more.

| Way | What happens | How |
|---|---|---|
| Cut | the next at the bar line | `EngineHost::change`, no bars |
| Crossfade | the one gives way to the other over the bars | `EngineHost::change` with bars (same meter only) |
| Accumulate | the next arrives at once; its players not in the one before are held back and come in one at a time, evenly over the bars, in the arrangement's order | `ComposeModel.heldOut`, `transitTick` |
| Dissolve | the players not in the next leave one at a time, evenly over the bars; then the next arrives at the bar line | the same, the other way; begins the bars before the section's end |
| Suspend | the section is written again with a drone (tonic and fifth, struck every two bars, low, on the melody's channel) in the next section's key; every player rests; after the bars the next arrives | `ComposeModel.bridge`, the scene's key changed with it (`keyKept` false) |

A player is "the same" in both when it has the same id and technique (an arrangement's players keep their ids within
a piece). In Accumulate and Dissolve the melody is never held back or let go. A transition is left as soon as another section is asked for, or
on Stop. Engine test: `tests/unit/test_transitions.cpp` (the bridge sounds the next key's tonic and fifth while the
player already there goes on without a gap). UI test: `testTransitions`.

### Not built: Transform and Overlap (design note)

**Transform** — the next section's players reached by changing the ones playing, rather than by replacing them.
Each player in both sections whose technique is the same but whose settings differ would move its settings toward
the next's over the bars: numeric settings (density, octave, a phase's rate, an ostinato's development) interpolated
at each bar line; categorical ones (a process's kind, a Satie manner) changed at a set point, the most disruptive
last. Players only in one are handled as in Accumulate and Dissolve. What is needed first: a per-setting
interpolation table, since every write today is a scene rebuild (cheap, and with step 1 a player keeps its state
through one, but a rebuild per bar per player must be shown not to click or reset anything); and a rule for lines,
which are material: a line is never interpolated, so a player whose line differs between sections cannot be
transformed, only replaced.

**Overlap** — the next section starts while the one playing goes on, for the bars, then the first stops. Two full
arrangements at once is two engines' worth of players in one scene: the ids collide (the same player in both), the
channels collide, and the key and meter can differ. Rules it would need: only between sections of the same meter;
the next section's key wins at once (the first's players are transposed into it, or the overlap is refused across
keys); players in both are not doubled, they simply carry on; the first's own players keep their channels and the
next's take free ones; and the density of each side is halved for the overlap so the sum is not twice as thick.
Both are left until the four simple ways have been lived with.


## Territory

A section can be developed away from what it was written with, without touching the arrangement it came from:
see docs/TERRITORY.md. On Form, each row has **Enter its territory**, the departure glyph, and **Hear it in context**.

## Chords at a section

A section plays the chords its arrangement had when kept: the piece's chords (the default, and every earlier piece),
its own, or none (the key alone). A section with other chords begins them at its first chord, at the switch point. A
Chords player set the same way in both holds the tones the chords share through the boundary. A live edit of the
chords keeps the progression's place. Details, tests and limits: `docs/SECTION_HARMONY.md`.

## The full score

**Full score** on Form, under the sections, writes every part through every section as one MusicXML file and offers
it to share (Files, Mail, a notation app). It is the deterministic engine's own playing, not a recording: what you
would hear playing the form from the first section without touching anything.

How it is made:
- For each section in turn, the app sets the section and records what it gives the engine (the same tape the
  compatibility fixtures use). The core (`gs_render_score`) plays each tape offline from its start, for the
  section's bars (8 for a section set to "until moved on"), and notates every MIDI channel heard as a part. Players
  that share a channel share a part, named "A / B". The piece is then put back as it was.
- At each section: a rehearsal mark with the section's name on the top part, the tempo where it
  changes, and the key and time signature where they change.
- Notated on a sixteenth grid. A note shorter than the gap to the next one, where that gap is a quarter or less, is
  written to the next onset with a staccato dot when it sounds half the value or less; so a pulse reads as staccato
  eighths, not sixteenths and rests. Notes struck together are one chord; a tone held across a chord change is tied.
- A part spanning more than two octaves, from below G3 to above G4, gets a grand staff split at middle C. Otherwise
  one staff, bass clef when the part sits low.
- Parts that play nothing in any section are left out.

Limits:
- Only while stopped (the control says so while playing). Writing it sets each section in turn.
- Each section is played from its own start, as if chosen fresh: a process, a Markov player's learning and a
  progression's place do not carry over from the section before, and transitions (Accumulate, Dissolve, Suspend,
  Crossfade) are not written. Each section starts on a new bar.
- What is set live while playing (direction movements, a line changed mid-section, a keyboard) is not in it; for a
  performance as it happened, record it and use Export on Perform.
- Within the sixteenth grid, timing that drifts (phase, humanised onsets) is rounded.

Undo histories (lanes and chords) and the section's bar survive it.

Tests: `tests/unit/test_compat.cpp` ("full score: …", from the kept Sections and Chords pieces' tapes: every
heard note struck, ties paired, key, meter and tempo changes marked); `testSectionChords` (written while stopped,
not while playing, offered to share, the arrangement as it was afterwards). The output validates against the
MusicXML 4.0 schema.

## The score on Form

**Sections | Score** at the top of Form, once there is a section. Score shows the same full score, drawn in the
app: systems of whole bars across the page, each with every part's staves (a grand staff where the full score has
one), the bar number at each system, a boxed rehearsal mark at each section's first bar, the tempo where it changes,
the clef and key at each system and the time and key where they change. Read only.

- One layout, two writers: the core lays the score out once (`layoutFullScore`) and writes it either as MusicXML or
  as JSON for the app (`gs_render_score_layout`); a core test checks the two say the same thing.
- In a bar, every staff shares one column per moment, so what sounds together lines up. Columns widen with the
  time to the next onset (by its square root) and for accidentals and dots; systems are packed greedily and
  justified; the last is not stretched far.
- Tap a bar: the form plays from the start of that bar's section (as choosing the section and pressing Play). While
  playing, that section's mark is filled in ink.
- It is made while stopped, as the full score is: on opening Score, when the form changes, and when playing stops.
  Changed while playing, it is shown faded with "Stop to bring it up to date".
- The same limits as the full score: each section from its own start, transitions not drawn, live moves not in it.

Tests: `test_compat.cpp` ("full score, laid out to be drawn: …": measures, parts, notes, chords, ties and staccato
against the MusicXML); `testSectionChords` (Score shows the systems with their bars and sections, a tap plays, the
sections are as they were after).
