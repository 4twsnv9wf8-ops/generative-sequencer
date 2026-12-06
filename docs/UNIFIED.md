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

Performance and Scenes are drawn in ink too, as are the voice sheet, the harmony strip, the key picker and the sheets'
title bars:
- **Performance:** its transport matches Compose's (the filled square, tempo − / +, bar : beat, the chord as a
  numeral over the key, Record as a word), then the piece's name with Save… and Undo.
- **Choices** are words with a rule under the chosen one (`InkChoice`), not filled boxes.
- **Actions** are words in ink. Vermilion stays for what is happening (recording, a variation waiting, the
  playhead).
- **Scenes:** each piece has the player index's mark, filled while it plays.

The Paper and Studio palettes are no longer reached. Light and dark choose the ink palette, light or inverted.

## Pieces

What you make on Compose can be kept under a name. **Save…**, beside Export, keeps the players, their phrases
and settings, the key and its motion, and the tempo. The piece's name then shows beside the bar and player count.
Scenes lists **Your pieces** first: tap one to open it on Compose as it was saved. Hold it to rename or delete it.
Pieces are kept on the iPad (`composePieces`).

## Two pages, no task on both

**Compose writes the piece; Performance plays it.** Nothing is done in both places.

| Compose (writing) | Performance (playing) |
|---|---|
| Play and stop, where the music is (bar : beat) | Play and stop, where the music is |
| The material: generate, develop, take, keep; the library | The tempo: drag the number up or down, or − and + |
| The players: add, follow, channel, octave, their technique's settings (which process, how it drifts, how an ostinato is built) | The meter: drag it, or − and + (2 to 9 beats; it lands at the next bar line, the music from its start) |
| What the key, tempo and meter are (a quiet line; tap it to go to Performance) | The key: chosen outright (twelve notes, the modes) as the piece's own key, kept with it, and where Home returns; or directed (brighter, darker, a fifth, relative, move, rehear, by itself) |
| Save… | The chords: next, hold, resolve, a chord |
| | Each player: Solo, Mute; and its process directed: Back, Hold/Go, Ahead, Reverse, Return; all at once above them |
| | Record and Export |

Under each player whose technique is a process (a phasing copy, a phrase growing in cells or building up, an
ostinato developing) are the conductor's controls of DIRECTION.md §2.2.2, the same words for every process. The
process moves by itself whichever page is shown (the ensemble's clock runs under both). **Edit on Compose** and
**Another piece…** lead off the stage. It no longer saves scenes of its own, and Scenes no longer lists them: the
engine scenes (Satie techniques, form, automation, the voice sheets) are reached only with `--scene` at launch, for
tests and development, until each is brought to Compose or let go. The phase space (Compose › Phase › Open the
phase space) keeps its own direct controls: it is a surface to play with the finger, not a duplicate list.

## Not yet

- The page still scrolls as one; the field's gestures take priority over scrolling.
- Library cards, Touch, Controls and Studies take the palette and type but were not otherwise recomposed.
- Play/Edit consolidation is not attempted.
