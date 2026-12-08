# Ink studies

Debug builds only: Line → Studies (not in the app as shipped). The same actual musical state drawn three ways, to judge how much of a human hand
the score should carry. Only the drawing differs; musical coordinates and touch targets stay exact.

- A · The graphic score: the melody as line, mass and negative space; the cycle as a ring with a mass arc.
- B · The living process: phase as an orbit (phrase, copy, displacement as mass, lines where events coincide)
  and additive growth as stacked rows.
- C · The ensemble: the last two complete bars as played, each technique with its own line quality; harmony as
  struck bands, ostinato as short strokes, counter-line as open points, crossings ringed.

## Hands

| | Exact | Organic | Expressive |
|---|---|---|---|
| wobble | 0 | 0.35 | 1.0 |
| width variation | 0 | 0.14 | 0.4 |
| taper | 0 | 0.35 | 0.85 |
| roundness variation | 0 | 0.014 | 0.045 |
| ink density | 0 | 0.05 | 0.12 |
| swell | 0 | 0.5 | 1.3 |
| mass | 0 | 0.5 | 1 |

Variation is deterministic, seeded by each mark's musical identity rather than by time, so a mark does not
shimmer while it animates. No paper texture, aging or hand-lettering; text is set type.

Grounds: light (F5F3EE / 131313) and inverted (111111 / F0EDE6), vermilion for the play position.

## Next

The studies stay as an experiment. `INK_LINE.md` describes putting them to use as an Ink mode of Score: brushing part of a line (weight, thinning, smudge) through seeded phrase operations.
