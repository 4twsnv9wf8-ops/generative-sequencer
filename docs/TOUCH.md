> **Status.** The Touch surface was removed once the Score surface (docs/SCORE.md) carried everything it did:
> contour and rhythm by hand, Try / Another way / Keep / Back, phase by direct manipulation. The longer-term
> objectives below still stand. The surface itself is recoverable from the tag `checkpoint-before-pruning`.

# Touch: playing the phrase by hand (an experiment)

From the brief "The screen is the instrument": an interaction layer over what Numerus already does, not a
replacement for it. The engine, the named techniques, notation, MIDI routing and every control stay as they were;
the touch surface sits beside them on the Compose page ("Surface: Controls / Touch"), one tap away either way.
Checkpoint before this work: git tag `checkpoint-before-touch`.

## What was reviewed first

- Phrase changes already land at the next bar line with an undo history (`adopt`, `undo`), and the notes a change
  brought are already shown in the accent colour (`Lane.changed`).
- Phasing already had go, hold, a step ahead or behind, return, gliding or by steps; it could not go to a chosen
  place. That was the one engine operation added.

## The prototype: three interactions

1. **Gestures on the phrase.** The staff stays on top as the reading of the music. Under it, a plane on which time
   runs across and pitch upward, so a finger's height means pitch. A mode is always shown, so a gesture means one
   thing:
   - **Contour**: trace a line over the notes. The notes there keep their times and take pitches that follow it:
     where the line rises by half a scale step or more between two notes, the second is higher; where it falls,
     lower; where it is level, a step at most. The width it moves in is at least an octave around where the notes
     already are. (`phraseContour`.)
   - **Rhythm**: tap where notes should fall, higher on the plane for louder. After a short pause the span's pitches,
     in their order, take your rhythm, passing between them where there are more taps than notes. (`phraseRhythm`.)
   - **Span**: drag across to choose the part to work on (to the beat); tap to let go. Without a span a contour acts
     where it is drawn and a rhythm on the bars tapped in.
   - The same by buttons, for when a gesture is not wanted or cannot be made: Shapes (Rising, Falling, Arch,
     Valley) and Rhythms (Even, Long–short, Off the beat), over the span or the whole phrase.
2. **Try, keep, back.** A gesture never overwrites silently: its result is heard from the next bar line against the
   ensemble, marked "Trying …", with the new notes in the accent colour. **Another way** answers the same gesture
   again (a new seed); **Keep** keeps it; **Back** returns to what played before the trying began and leaves
   nothing tried in the undo history. Gestures made while trying work on what is heard, so they add up; Back undoes
   them all. Other voices are untouched; with a Second melody the surface chooses which phrase it plays.
3. **Phasing by hand.** In a Phase player's panel (with the Touch surface on), the phrase and its copy are drawn one
   above the other over a cycle. Drag the copy to where it should be: the target is shown, read out exactly ("To 2¼
   steps ahead", to the quarter step, whole steps when it moves by steps), and on release it glides there at the
   drift's pace and stays as long as wanted. Every button below (Go, Step ahead, Hold, Return, the drift and hold
   times) is as it was. (`PhaseOp::Target`, value in thousandths of a step; `gs_voice_state.phase_goal`.)

## Requirements met

Touch targets of at least 44 points on the surface; the result marked as pending until its bar line; Back and Undo;
a contour needs a horizontal stroke of at least 24 points and a tap must move less than 12, so an attempt to scroll
on the plane changes nothing; the plane and the strip are the only places that take drags; buttons for every
gesture; the paper and charcoal appearances.

## Tests

Core: `phrase gestures: a traced contour is followed…`, `…a tapped rhythm puts a note at each tap…`,
`phase, drawn to a place…`. UI: `testTouchSurface` (shape tried, another way, back; contour traced and kept;
rhythm tapped; span chosen; the copy dragged and gliding; back to Controls).

## Not done, on purpose (the brief's stop point)

No other techniques on the surface yet, no ensemble relationship view, no conducting gestures. To be decided after
playing it on the iPad with an instrument: which of the three is worth keeping, what to simplify, what to drop.

## Longer-term design objectives (kept for after the evaluation)

The aim is not only to make musical editing easier on a touchscreen but to make the touchscreen itself an expressive
musical instrument. Directions to explore, none of them started:

- **Touch the music itself.** Manipulate the musical representation (the staff, the roll, the ensemble) directly,
  rather than always going through a separate control or drawing area.
- **Continuous performance gestures** as well as discrete phrase transformations: gestures that shape the music
  while they last, not only ones that produce a new phrase to try.
- **Several players at once.** Simultaneous multitouch, a hand on each of two or more players.
- **Momentary, latched and remembered gestures.** A gesture that acts only while held; one that stays where it was
  left; one that is stored and can be recalled.
- **Musical interpretation of a contour, not a literal one.** A rising gesture can describe a phrase that ascends
  overall without every note being higher than the last. (The current contour gesture is too literal here: a rise of
  half a step or more on the curve forces the next note higher.)
- **Harmonic Gravity, contextual chromaticism and Resolution** taken into account when a gesture is interpreted.
- **Conventional controls kept** wherever they are more precise or more convenient than a gesture.
