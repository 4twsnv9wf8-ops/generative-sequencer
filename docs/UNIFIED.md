# One instrument, one language: the ink shell

The Compose page as one composed object rather than a graphic score inside an application shell. It is the only
Compose page (the classic boxed shell was removed; see the tag `checkpoint-before-pruning`). Performance and
Scenes keep the Paper/Studio palette until they are restyled. Settings → Appearance chooses near-white ink or
inverted ink for Compose.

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
  the chosen player has a rule beneath it and the selected trait.
- **Targets** stay at least 44 points.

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

Every page is drawn in ink, as are the voice sheet, the harmony strip, the key picker and the sheets' title bars:
- **Choices** are words with a rule under the chosen one (`InkChoice`), not filled boxes.
- **Actions** are words in ink. Vermilion stays for what is happening (recording, a variation waiting, the
  playhead, a note just changed).
- **The Library:** each piece has the player index's mark, filled while it plays.

The Paper and Studio palettes are no longer reached. Light and dark choose the ink palette, light or inverted.

## Stages

The app is four stages in order, and the Library, which is not a stage. The top bar shows them as
**1 Line → 2 Arrange → 3 Form → 4 Perform**; then the transport (play or stop, bar : beat: on every page, since the
piece plays under all of them), the Library, **Save…**, MIDI out and Settings.

Each page opens with its heading: the stage's number and name, what it is for in one sentence, what it needs and
what it hands on, and the way to the next stage (**Arrange →**).

| Stage | What it is for | Needs | Hands on |
|---|---|---|---|
| 1 Line | Make the line: generate it, shape it, develop it, or take it from the keyboard | nothing | the line |
| 2 Arrange | Decide who plays with the line, and how each of them plays | a line | the players and their settings |
| 3 Form | Put arrangements in order as sections, to give the piece its shape | a saved arrangement | the sections, in order |
| 4 Perform | Play the piece and steer it live | a line | |
| Library | The pieces you have saved; open one to go on with it | | |

Form is not built yet: what a section holds is being agreed first. Its page says so.

**Each control lives on one page.** Other pages may show a value quietly; tapping it goes to where it is set (the
key, tempo and meter line on Line and Arrange goes to Perform).

| Line | Arrange | Perform |
|---|---|---|
| The melody's line: material, character, length; generate, more like this, take from keyboard; develop, simplify, answer, hold, undo, keep | The players: add, choose, remove (not the melody), follow, channel, octave | The tempo, dragged or − and + |
| Score (the touch layer: Edit, Draw, Tap, Move, Select), Controls, Studies | Each player's technique: which process and how it grows (the melody's too), how a copy drifts (the phase ring and phase space), how an ostinato is built, harmony | The meter (2 to 9 beats, at the next bar line, the music from its start) |
| Staff or roll; the kept lines and what new material leans to | | The key, chosen outright or directed; the chords |
| | | Each player's Solo and Mute, and its process directed (Back, Hold/Go, Ahead, Reverse, Return) |
| | | Record and Export |

A process moves by itself whichever page is shown (the ensemble's clock runs under every page). The phase space
(Arrange › Phase › Open the phase space) keeps its own direct controls: it is a surface to play with the finger,
not a duplicate list.

**Save…** (top bar) keeps the piece: the players, their lines and settings, the key and its motion, the tempo and
the meter. The Library lists **Your pieces**: tap one to open it on Line; hold it to rename or delete it. Pieces are
kept on the iPad (`composePieces`). The engine scenes (Satie techniques, form, automation, the voice sheets) are
reached only with `--scene` at launch, for tests and development; their own header (play, Save…) then stands in
for the shell's.

### Editing the line by hand

Line › Score › **Edit**: tap a note to remove it (a line keeps at least one); tap an empty place to add one (on the
sixteenth under the finger, at the pitch under it, lasting up to a quarter or to the next note; a note already on
that sixteenth takes the new pitch instead); drag a note up or down by steps. Without dragging: Previous note, Next
note, Higher, Lower, Remove. Each change is the line itself, adopted at once (at the next bar line while playing),
with the line before it kept for Undo. Draw, Tap and Move still propose a change to try, then keep or take back.
Editing works on the line as written: while the melody plays through a process, that is set on Arrange.

## Not yet

- The page still scrolls as one; the field's gestures take priority over scrolling.
- Library cards, Controls and Studies take the palette and type but were not otherwise recomposed.
- Form, and moving between sections live on Perform.
- Play/Edit consolidation is not attempted.
