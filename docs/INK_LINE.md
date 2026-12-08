# Ink on the line (design note, not built)

The Ink studies (`INK.md`, Line › Studies) stay in place as an experiment. This note says how they are to be put to use: as an **Ink mode of Score**, a way to shape an existing line by brushing it rather than by editing notes.

## What it is, and what it is not

- **It is not "draw ink, get notes".** Draw (contour), Tap (rhythm) and Move already make and place notes. A free brushstroke turned into pitches is imprecise and hard to repeat.
- **It is the Territory's idea at a finer scale.** The Territory moves a whole section's line through seeded phrase operations. Ink acts on **part of a line**: these two bars, this note. That is the only reason for it to exist, so every gesture is span-local.
- **It is a mode of Score:** Edit / Draw / Tap / Move / **Ink**. It is not a further surface beside Score, Controls and Studies. Each control lives on one page.
- **It stays experimental,** like the rest of the touch layer.

## The line as ink

The line is drawn as one brushstroke, with the studies' "Organic" hand by default:
- height is pitch;
- stroke weight is loudness (velocity);
- gaps are rests.

## Gestures

Only gestures that ink expresses better than the existing modes. Raising and lowering is Move; breaking the stroke is a rhythm change (Tap, or the Territory's Rhythm).

| Gesture | Musical result | Operation | New work |
|---|---|---|---|
| **Thicken** (brush along the stroke, repeated passes go further) | Accent the notes under the brush, louder | Velocity of notes in the span, in fixed steps, capped | App only; exact, no seed |
| **Thin** (brush across with the eraser end, or two-finger rub) | Simplify the span: its weakest notes go, the notes before them sound on | A span version of `phraseSimplify` | Engine: `phraseSimplify(in, from, to, out)` |
| **Smudge** (small circular rub on a note) | Ornament that note | A span version of the `Ornament` development step | Engine: `phraseDevelopStep` with a span |

Later, if the first three earn their place:
- **Stretch / compress a span:** local augmentation and diminution. Not in the first version: it changes the whole phrase's length, and runs into the eight-bar limit.

Weight and Thin are opposites, so a line can be brought back by brushing the other way.

## Rules (the Territory's)

- **Determinism:** every gesture ends in an existing or span-limited seeded phrase operation. The seed comes from the line and the span, not from time, so the same gesture on the same line always gives the same music.
- **Timing:** a change is heard at the next beat, as in the Territory.
- **Undo:** one stroke is one Undo.
- **Home:** the line before the first Ink stroke stays recoverable (Home), as in the Territory.
- **Pending changes** show in vermilion until heard.

## Showing distance

The studies' "levels of hand" can show how far the line has moved from Home: the more Ink operations applied, the rougher the hand (Exact → Organic → Expressive). This is display only, not a control, and comes last.

## Code

- **Draw with the shared `Brush`** (`Brush.swift`), not a separate copy. The audit found three Catmull–Rom and two noise implementations; the ComposeView split merged them into `Brush` (one `spline`, `sampled`, `through` and `path(through:)`; one `noise`, `unit` and `smooth`), and the studies draw with it. Their seeded irregularities therefore differ slightly from before the merge.
- **Studies keep working unchanged until then.** They are not removed in audit tier 4.

## When

After Pulse, and after the Territory has been judged by ear. Ink assumes the same thing the Territory does: that nearby gestures give related music. If the Territory's neighbouring places don't sound related, Ink's won't either.
