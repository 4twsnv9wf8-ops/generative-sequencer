# Pulse (agreed design, not built)

Pulse is a player technique inspired by Reich (*Music for 18 Musicians*, *Six Pianos*, *Music for Mallet Instruments, Voices and Organ*). Its job is to hold a persistent rhythmic presence while other players, phrases and harmonies change around it. Two kinds of time run together:
- a mechanically regular pulse;
- a slower, organic breath that swells and fades.

Nothing in Pulse is random. Stability against gradual change is the idea.

## What it is built from

Pulse adds no new engine type. It compiles into machinery that already exists:

| Need | Existing machinery |
|---|---|
| A single-tone or fixed-figure pulse | `steps` / `isorhythm` voices |
| Harmonic pulses following chords, common tones or tonal movement | the `chords` engine with `parts` rhythms |
| Accent cycles independent of the pulse | isorhythm talea/color of different lengths |
| Breath on velocity | modulation sources with per-voice routes |
| Breath beyond attack intensity | `cc` lanes on the layer's own channel: CC 11 (expression), CC 2 (breath), CC 7 (volume) or channel pressure, thinned by `CcThrottle` |

Two engine additions:
- **`ModShape::Drawn`:** up to 32 breakpoints, integer arithmetic, with period and phase. This is the drawn breath.
- **A `steady` voice flag** in the strictness guard. Density, ratchet, swing, humanising, mutation and delay-aware thinning never reach a steady voice.

## The player

- **One Pulse player with up to three layers.** Each layer has:
  - a **division** (below);
  - an articulation;
  - a register and voicing;
  - a source for its pitches: none (a single tone), the Line, or the current harmony;
  - its own accent cycle;
  - its own breath (shape, length, depth, which destination).
- **Breath lengths are counted in pulses, not bars,** so a breath stays the same musical length whatever the meter.
- **Interlock:** layers can be offset by a number of pulses, so two layers share one pulse stream between them (the *Six Pianos* texture).

### Divisions

Each layer chooses its own division of the beat. This is how 3-against-2, 5-against-4 and similar relationships reach the app.

| Division | Step | Per quarter |
|---|---|---|
| Eighths | `1/8` | 2 |
| Triplet eighths | `1/8t` (= `1/12`) | 3 |
| Sixteenths | `1/16` | 4 |
| Quintuplet sixteenths | `1/20` | 5 |
| Sextuplets | `1/16t` (= `1/24`) | 6 |
| Septuplet sixteenths | `1/28` | 7 |
| Quarters, dotted quarters, half notes | `1/4`, `1/4.`, `1/2` | slow pulses |

- **No engine work is needed for divisions.** `parseDuration` already takes any `a/b` up to 1024, plus `.` and `t`. The engine's 6,720 ticks per quarter divide exactly by 2, 3, 4, 5, 6 and 7, so none of these drift. `findings/three-over-two` in the review package showed a 3:2 render is exact.
- **Two layers with different divisions form a polyrhythm.** They realign every lowest common multiple: 3 against 2 meet once per beat, 5 against 4 once per beat, 3 against 4 once per beat.
- **Accent cycles are counted in the layer's own pulses.** An accent every 4 triplet eighths drifts against the beat and realigns every 4 beats.
- **Breath and accents stay on the layer's grid.** `Drawn` breakpoints are placed in pulses of that layer.
- **Continuity:** a layer's position (pulse count, accent-cycle position, breath phase) is preserved across section and arrangement changes in its own division. Changing a layer's division takes effect at the next bar line, where every one of these grids meets.
- **The rest of the app stays on its grids for now.** Ostinato and Process can take divisions later, by the same route (the `step` string per voice). Melody input and `phraseToPattern` stay on sixteenths.

## Held through the piece

- A switch, on by default.
- When on, the player belongs to the piece, not to an arrangement. It is written into every section's scene under a reserved id, with identical breath sources, so the engine's continuity of unchanged voices keeps it running exactly across every section change.
- Suspend rests every player except a held Pulse.

## Surface

A full-screen surface in the ink language:
- one ring per layer, with a radial mark per pulse; breath is shown by the marks' lengths expanding and contracting;
- polyrhythmic layers are rings with different numbers of marks per turn, so 3 against 2 is visible as marks that meet once per beat;
- draw around a ring to shape its breath; the drawn breath shows in vermilion while pending and lands at the next breath;
- pinch to change a layer's breath length, turn to offset (interlock), tap to change its division;
- Back, Undo, Keep, as on the Territory.

## Order of work

1. `ModShape::Drawn` and the `steady` flag, with tests.
2. The Pulse player compiled to existing engines, one layer, then three, with divisions.
3. Held through the piece.
4. The surface.
5. CC breath and interlock.
