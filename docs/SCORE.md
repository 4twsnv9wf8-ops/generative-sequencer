# The living score

The Score surface (Compose → Surface → Score) is a graphic field that is both the representation and the
place it is changed. It sits beside Controls and Touch; nothing they do was removed.

## The field

- Across: time. Bar lines are fine ticks numbered in mono; the tonic's octave is a heavy axis.
- Up: pitch, by scale degree, at least ten rows.
- Point size: emphasis — velocity, weighted by metric position (1.25 at the bar, 1.0 at the half bar,
  0.85 on the beat, 0.68 off it).
- Horizontal extent: duration. Fine connecting lines: contour, broken at rests of a beat or more.
- Solid: established. Outlines: proposed (a Try in progress) or anticipated (a pending change).
- Faint: the version before the last change.
- Vermilion: active intervention — the candidate, the play position, the cycle's point.
- Other voices (off by default): other lanes and phase copies as secondary lines, fine rings where onsets coincide; the chords written on Line as faint stacks of root, third and fifth, each as long as it lasts, with its numeral above.
- The ring at the right is the cycle: one fine inner ring per repetition heard.

## Manipulating it

- Draw: a contour, read as the phrase's overall shape; its own detail is kept on it.
- Tap: a rhythm, applied after a pause of 0.9 s; the pitch sequence is kept.
- Move: hold a note and drag it up or down, a step at a time. Previous / Next / Higher / Lower do the same by button.
- Select: a span, for the rail's directives to act on.
- Every change is a Try: Another way, Keep or Back.

## Processes

- Phase: a ring for the phrase, an inner ring for the copy turned by its offset. Press and drag the ring to aim
  the copy; release to glide there. Lines join notes that coincide.
- Growth (additive processes): each stage is a row — past faint, current solid with Build's new notes in
  vermilion, future outlined. Tap a row to go to that stage; hold and drag to aim.

## Palettes

Paper and Studio (Settings → Appearance).
