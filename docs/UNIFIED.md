# One instrument, one language: the ink shell

The Compose page as one composed object rather than a graphic score inside an application shell. It is the only
Compose page (the classic boxed shell was removed; see the tag `checkpoint-before-pruning`). Every page,
Perform and Library included, is now drawn in it. Settings → Appearance chooses near-white ink or inverted ink.

## Rules

- **One field, no cards.** A score header, a rule, the surfaces named in words, the music as the largest element,
  a rule, the player index, the chosen player's form and settings, a rule, the library.
- **Quiet structure.** Chips are words with a rule under the chosen one; outlined buttons are plain words in
  medium weight; boxes round controls are gone (`Boxed`). Ink rendering is reserved for musical forms.
- **Palette** (`Palette.inkLight` / `inkDark`): paper F8F7F2, ink 141414, secondary 656460, rules CBC9C3,
  intervention A43D2A. Inverted is the whole page in light ink on 141414, not a dark rectangle in beige chrome.
- **Vermilion means intervention**: the candidate, the target, the play position, recording. The top navigation's
  active rule is ink, not vermilion.
- **State without colour alone.** Record: an open circle, filled while recording, and the word changes. Players:
  filled mark sounding, open silent, a dash muted, with the words "muted" / "solo" and accessibility values;
  M and S beside every player in Arrange's ensemble (melody and chords included) mute and solo it at once;
  the chosen player has a rule beneath it and the selected trait.
- **Targets** stay at least 44 points.
- **Material, technique, direction.** Three levels of authority: what the players play (the lines, made on Line),
  how each interprets it (its technique, set on Arrange), and how that interpretation moves over time (Go and Hold,
  the live controls, Perform). A change at one level leaves the others as they are. Concretely, in the engine
  (`Engine::txSwitchVoice`, `Engine::start`, `Engine::inherit`, `gs_host_reload_json`): a player whose settings
  change goes on from where it is rather than starting over. A Markov player keeps what it learned by listening when
  its settings change, when the piece is written again while stopped, and through Stop then Play; a Satie player
  whose motif is the same keeps what it has become and its place in its form. Only new material starts a player
  again: a Markov player taught another line, a Satie player given another motif (it states the new one at the end
  of its phrase). Opening another piece starts everything afresh. Its Markov panel on Arrange says how much it has
  heard (`markov.heard`).

## Typography

A disciplined counterpoint to the organic ink: one restrained sans in regular and medium, tabular figures, no
serif titles and no typewriter numbers. Helvetica Neue stands in for the face to be chosen (ABC Diatype
preferred; licence needed before distribution). `Typeface.inkFace` is the one place to change it. Large titles
are tracked tight (`Typeface.tight`); secondary structural labels are small spaced capitals. Notation keeps Bravura.

## Player index

Name, channel, activity mark, selection rule. Choosing a player shows its form and settings beneath (one tap);
adding, removing, mute, solo and routing are where they were.

## Focused process: Phase

"Open the phase space" on a phase player: an inverted, full-screen field. The ring at full size (press, turn,
release to glide; the target outlined in vermilion), one prominent value beside it ("1¾ / steps ahead"), the
state in vermilion only while moving, then Drift/Hold, Step behind, Step ahead, Return, Reverse under a rule.
Drift settings are a tap away. Done (or the escape gesture) returns to the page.

Growth, ostinato and harmony are to follow the same pattern.

## Every page

Every page is drawn in ink, as are the harmony strip and the sheets' title bars:
- **Choices** are words with a rule under the chosen one (`InkChoice`), not filled boxes.
- **Actions** are words in ink. Vermilion stays for what is happening (recording, a variation waiting, the
  playhead, a note just changed).
- **The Library:** each piece has the player index's mark, filled while it plays.

The Paper and Studio palettes are no longer reached. Light and dark choose the ink palette, light or inverted.

## Stages

The app is four stages in order, and the Library, which is not a stage. The top bar shows them as
**1 Line  2 Arrange  3 Form  4 Perform**, numbered, without arrows; then the transport (play or stop, bar : beat: on every page, since the
piece plays under all of them), the Library, **Save…** and Settings (MIDI out, preview sound, clock and appearance in one menu).

Each page opens with its heading: the stage's number and name, what it is for in one sentence, what it needs and
what it hands on, and the way to the next stage (**Arrange →**).

| Stage | What it is for | Needs | Hands on |
|---|---|---|---|
| 1 Line | Make the line: generate it, shape it, develop it, or take it from the keyboard | nothing | the line |
| 2 Arrange | Decide who plays with the line, how each of them plays, and whom each listens to | a line | the players, their settings and relationships; kept as the piece's arrangements |
| 3 Form | Put arrangements in order as sections, to give the piece its shape | an arrangement kept on Arrange | the sections, in order |
| 4 Perform | Play the piece and steer it live | a line; the sections, if Form has any | |
| Library | The pieces you have saved, and the passages kept on Perform; open one to go on with it | | |

**Each control lives on one page.** Other pages may show a value quietly; tapping it goes to where it is set (the
key, tempo and meter line on Line and Arrange goes to Perform).

| Line | Arrange | Perform |
|---|---|---|
| Whose line (the melody's, or a second melody's own, when there is one); its material, character, length; generate, more like this, take from keyboard; develop, simplify, answer, hold, undo, keep | The piece's arrangements: keep what plays as one, open one, rename, replace or remove it. The players: add, choose, remove (not the melody), follow, channel, octave | The tempo, dragged or − and + |
| Score (the touch layer, one field: drag a note, draw, tap, double-tap, drag along the bar numbers), Controls (Studies in debug builds only) | Each player's technique: which process and how it grows (the melody's and a second melody's too; their lines are made on Line, reached by **Its line →**), how a copy drifts (the phase ring and phase space), how an ostinato is built, harmony, a Satie player's manner, what a Markov player learns from (docs/ENSEMBLE.md) | The meter (2/4 to 9/4, 5/8 to 12/8, at the next bar line, the music from its start) |
| Staff or roll; the kept lines and what new material leans to | | The key, chosen outright or directed; the chords |
| | | Each player's Solo and Mute, and its process directed (Back, Hold/Go, Ahead, Reverse, Return) |
| | | Direction: Activity, Independence, Stability, Pace; recorded as movement |
| | | Record, Export, and Keep this passage (docs/LISTENING.md) |
| | | The sections: which plays, From the first, Next section, a section by a tap |

A process moves by itself whichever page is shown (the ensemble's clock runs under every page). The phase space
(Arrange › Phase › Open the phase space) keeps its own direct controls: it is a surface to play with the finger,
not a duplicate list.

**A piece and its arrangements.** A piece is what is worked on and saved; an arrangement belongs to a piece. An
arrangement is the players, their lines and settings, the key and its motion, the tempo and the meter. On Arrange,
**Keep as an arrangement…** keeps what plays under a name (the same name replaces it); the piece's arrangements are
listed beside it: tap one to play it in place of what plays (at the next bar line; a player in both with the same
line keeps its process); hold one to rename it, replace it with what plays, or remove it (sections made from it
stay as they are). Form makes sections only from the piece's arrangements.

**Save…** (top bar) keeps the piece: what plays now, its arrangements and its sections. The Library lists **Your
pieces**: tap one to open it on Line (with its arrangements and form); hold it to rename or delete it. Each row
says how many arrangements and sections it holds, when it was saved and its tempo. **New piece** (after asking,
since what plays is not kept unless saved) starts over on Line with a melody and a T-voice, A aeolian at 80. Pieces are
kept on the iPad, one file each in Numerus/Pieces (Files, On My iPad), newest first; those kept before as one
`composePieces` setting are moved into files the first time the app opens, and the setting is removed. A piece is
written whole or not at all, and the Library changes only once it is written. If writing fails (a full iPad, say),
the message says **Not saved**, with the reason. A piece saved before under that name is unchanged, a new one is not
listed, and what plays is untouched, so Save can be tried again. That message stays until tapped. A rename that cannot
be written leaves the piece as it was, and says so. UI test: `testSaveFailure`, run with `-failWrites`, a debug-only
argument that makes every write fail. Pieces saved before arrangements were kept in the piece open with none; a
section made from such a piece can still be taken again from it. The engine scenes are no
longer opened on their own: the scene interface (`--scene`, the voice sheets, saving scenes) was retired in audit
tier 4. The bundled scenes remain for the renderer, the self-test and the plug-in.

### Editing the line by hand

Line › Score: double-tap a note to remove it (a line keeps at least one; one tap chooses it); tap an empty place to add one (on the
sixteenth under the finger, at the pitch under it, lasting up to a quarter or to the next note; a note already on
that sixteenth takes the new pitch instead); drag a note up or down by steps. Without dragging: Previous note, Next
note, Higher, Lower, Remove. Each change is the line itself, adopted at once (at the next bar line while playing),
with the line before it kept for Undo. A drawn contour and a tapped rhythm still propose a change to try, then keep or take back. There are no modes: the gesture says what it means (a drag from a note moves it, a drag through the space draws, one tap adds a note, three or more in time a rhythm, a double-tap removes, a drag along the bar numbers chooses a part).
Editing works on the line as written: while the melody plays through a process, that is set on Arrange.

### Form and sections

A section is a copy of one of the piece's arrangements, taken when it is added, so changing that arrangement later
does not change the form; **Take again from …** refreshes it from the arrangement as kept now, and **Take what plays now**
from what is playing. Each section holds:

1. a name (tap it to rename it);
2. its arrangement: the players, their lines and every setting;
3. its key and the key's motion, its tempo and its meter;
4. its length in bars, or **Until moved on** (it plays until Next section, or a section, is tapped on Perform);
5. its way into the next: a **Cut** at the bar line, or **Over 1, 2, 4 or 8 bars** in one of four ways (docs/FORM.md,
   "Transitions"): **Crossfade** (players leaving fade out, players arriving fade in, the structure changes halfway;
   only between sections of the same meter, since another meter starts the engine again from the music's start),
   **Accumulate** (the next arrives and its new players come in one at a time over the bars), **Dissolve** (the
   players not in the next leave one at a time over the bars, then it arrives) or **Suspend** (everything rests over
   a held fifth in the next section's key for the bars, then it arrives). Dissolve and Suspend begin that many bars
   before the section's end, so the next lands on time;
6. what carries across: a player in both sections with the same line keeps its process where it was; a voice
   written the same in both plays straight on (the engine pairs voices by id); everything else starts as the
   section has it. Solo, mute and Record stay on Perform and are not part of a section.

After the last section the form **Stays on it** or goes **Again from the first**. The sections are kept with the
piece (Save…).

Each section can be developed in its **territory** (docs/TERRITORY.md): **Enter its territory** opens a full-screen
ink field where the section loops and moves away from its Home in four directions (Harmony up, Rhythm right,
Material down, Time left), heard from the next beat; **Keep** changes only that section. The row shows its
**departure** (a small diamond with its place, `H2 · R1`) and offers **Hear it in context**, from the section before.

On Perform, the **Sections** strip shows them in order, the one playing underlined and where it is (`Verse: bar 3 of
8`); the one asked for is in vermilion until it lands at the bar line. A transition under way says so
(`Full: bar 2 of 8, accumulating: 1 still to come in`, `To Quiet: dissolving, 2 still to leave`, `To Full: suspended,
3 bars`). Asking for another section, or Stop, ends it: every player sounds again as it is set. **From the first** plays the form from its
start; **Next section →** and a tap on a section move on at the next bar line, through the way out of the section
playing. A section counts its bars and, in its last, asks for the next so that it lands on time. Editing on Line or
Arrange while a section plays changes what plays, not the section (until **Take what plays now**).

### Drifting and holding

Every player that can change by itself carries a mark: **drifting** (a wave: it changes by itself), **moving** (a
line to an arrival: going where it was sent, then it holds) or **holding** (two bars: it stays as it is until it is
moved). Drifting and moving are in ink, holding is quiet; neither is vermilion, which stays for intervention.

| Player | Drifting when | Moving when |
|---|---|---|
| Phase | it drifts by itself (Go) | it moves a step, glides to an offset or returns |
| Ostinato | it develops by itself (Go) | |
| Process (and the melody's or a second melody's process) | it grows or shrinks by itself (Go) | |
| Satie | it develops its statements (Develops: Sometimes, Often) | |
| Markov | its line is rewritten (Its line: Slowly, Always new) | |

The marks are on Perform's player rows and in Arrange's player index; by the transport, on every page, one mark
says whether anything drifts (with how many of how many) or that every process holds; tapping it goes to Perform,
where each is directed (Hold or Go, Hold all, Go all).

### Direction

Perform's **Direction** strip is the conductor's intention for the whole ensemble, separate from any player's
technique. Four axes, each a strip from 0 to 1 dragged with the finger (a double tap returns it to the middle), each
naming in words where it stands and what is heard:

| Axis | Low | High | Moves (engine macros) |
|---|---|---|---|
| Activity | restrained | active | Density up, Space down |
| Independence | together | apart | Motion and Complexity up |
| Stability | settled | unsettled | Resolution down, Tension up |
| Pace | still | restless | Evolution up, Memory down |

The word under each axis reads back what the engine is doing, not only where the strip was left. An axis held by the
hand stays where it was put when the arrangement changes, a section changes, the piece is written again, and through
Stop and Play (`Engine::keepMacros`, `txKeep_`); opening another piece returns it to the middle.

**Record 4 / 8 / 16 bars** arms at the next bar line and records every axis moved in that time as a looping
movement (thinned to at most 120 points per axis, written into the scene as automation lanes). The status line says
**Recording**, **Moving by itself: Activity, …** or **No movement recorded**; **Forget the movement** removes the
lanes and leaves the axes where they are. A lane written the same keeps its place in its loop when the scene is
written again. **Reset** returns every axis to the middle; **Recall** returns every player's process to where it
was written (each Return, and a Satie player's original statement). Direction is saved with the piece and with each
arrangement.

### Over 64 bars

On Line, under the line: **Play it through** plays the ensemble as it is now (the scene with everything set live,
and each pattern the app has given a voice written out: `gs_host_scene_with_live`) through a host of its own, offline
and as fast as it renders (`Sequencer.render`), and describes each of the 64 bars against the bars before it:

| Kind | The bar is |
|---|---|
| new | unlike any bar before |
| transformed | not heard before, but made from an earlier bar: the same rhythm with other notes (or moved), or at least half the same notes |
| returns | a bar heard before, coming back after something else |
| repeats | the same as the bar one cycle earlier (a cycle of up to 16 bars) |
| silent | without a note |

It shows a strip of 64 marks (new tall, transformed shorter, returns outlined, repeats a short quiet dash; no colour
carries a value), the counts (`64 bars: 1 new, 1 transformed, 62 repeating.`), the runs in order (`1 new · 2
transformed · 3–64 repeats every 2 bars`), the same for each player, and the pitch classes and range used. It
describes; it does not judge. Repetition and return are as much music as change, and whether a loop is hypnotic or
dull is for the ear.

"The same" means every note in the bar starts at the same point (to a 96th of a bar) on the same key on the same
channel; "made from" is a heuristic. A new line clears the result. Limits: it plays from the start, not from where the
music is; what the app does at bar lines by itself (a process left to grow on Line, a player coming in where its
source comes round) is not played through, only what the engine does (phase, canon, ostinato development, Markov,
Satie, relationships, recorded direction).

## Not yet

- The page still scrolls as one; the field's gestures take priority over scrolling.
- Controls and Studies take the palette and type but were not otherwise recomposed. Boxes left on purpose: the
  ostinato's step grid (each cell is a step), and the key menu's popover (a surface over the page). The phrase under Controls and the player rolls on Perform are now ruled,
  not boxed; what is to come in a roll is a rule, not a tinted block.
- Sections in the exported score and the recording are as played; the form itself is not written into the score.
- Play/Edit consolidation is not attempted.

## Arrange: the refinement pass

A pass on Arrange only, to be carried to Line, Form and Perform once it has been used and approved.

- **Fewer words.** Each technique describes itself in one short line. The stage header's "Needs … · Hands on …"
  line is gone from every page. The ensemble's legend (sounding, silent, muted), "its settings below", the
  explanation under Listens to, and the hints on the ostinato's rhythm and the Markov player's memory are said to
  VoiceOver (as hints) instead of printed.
- **Levels.** Page title; section headings (Ensemble, Listens to: 18 semibold; the open player's name in the title
  face); row labels in small tracked capitals, quiet (`RowLabel`, switched on by `\.trackedLabels`, which only Arrange
  sets for now); options as before, the chosen one in ink and underlined; descriptions and status quiet, 13–14.
- **Drawings in place of words** where the picture is clearer: a Pulse layer's figures (a stroke a note, a dot a
  rest) and breaths (the shape once through; a dashed rule for none; a drawn breath as drawn), and a canon's two
  bars of its source with the copy later and moved by its octave. Each keeps its name for VoiceOver and the tests.
  Division, phase and the rest stay in words. The ostinato's rhythm was already drawn.
- **Width.** Two columns within a player would wrap the long rows of options. Instead, for comparison only, the
  ensemble can sit beside the open player (launched with `-arrangeSide YES`); the default is unchanged.
- The header (status, Library, Save…, Settings) was simplified later: the arrows between the stages are gone, and
  MIDI out and Settings are one menu, Settings.
