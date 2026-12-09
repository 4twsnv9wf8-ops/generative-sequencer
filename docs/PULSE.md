# Pulse (built)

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
  - a source for its pitches: none (a single tone), the Line, or the current harmony; a layer sounding the Line is
    written again whenever the line changes (an edit on Line, a move on the Territory);
  - its own accent cycle;
  - its own breath (shape, length, depth, which destination).
- **Breath lengths are counted in pulses, not bars,** so a breath stays the same musical length whatever the meter.
- **Interlock:** layers can be offset by a number of pulses, so two layers share one pulse stream between them (the *Six Pianos* texture).
- **On Arrange,** the panel shows the layers, The rings, Division, Figure, Plays and Breath, and (with two layers or
  more) Begins later by, with Interlock. **More** opens the rest: Voicing, Register, Accent every, the breath's
  length, depth and what it moves, and Through the piece (Held or This arrangement only).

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

### As built (step 2)

Each layer compiles to one `isorhythm` voice marked `steady`, on its own channel, with ids `p<id>` (layer 1) and `p<id>l<k>`.
- **Division:** eighths, triplet eighths, sixteenths, quintuplets, sextuplets, septuplets, quarters, dotted quarters, halves.
- **Figure** (the talea, in pulses): every pulse; every other; two and a rest; three, two, one; five in eight.
- **Plays:** **voicing** single, fifth or triad; **register** by octave. What it plays is one of:
  - **One tone**, with **Which note**: a degree of the key, 1 to the octave above (the tonic unless chosen);
  - **Its source's line**: the line's notes in order, one to each pulse that sounds;
  - **The harmony** (follows the chord), with **Which chord tone**: root, third or fifth;
  - **Its own notes**: a cycle of up to 16 degrees, from an octave below the tonic to an octave above, one to each
    pulse that sounds. Tap a degree under *Add a note* to add it at the end; tap one of its notes to take it out; Clear
    leaves the tonic. Written as the isorhythm's color, so it runs against the figure: three notes on a figure of
    five pulses meet the same way every fifteen.
  - A piece begun **From a pulse** plays its own notes (1 3 5 3) and opens on Arrange, where they are changed.
- **Accent every** n pulses (off, 2, 4, 6, 8): the accent list is one strong velocity then n−1 soft ones, so the cycle runs in the layer's own pulses.
- **Breath:** none, Swell, Rise, fall slowly, Swell, then quiet, or a drawn shape. One `drawn` modulation source per layer, period = breath length × the division, routed to that layer's voice only; depth Light/Medium/Deep; it moves loudness (velocity) or length (gate).
- **Begins later by** 0–7 pulses (layers 2 and 3): the talea is rotated so the figure's last pulses come first. This is the first half of interlock.
- Edits are written at the next bar line. The panel's summary names each layer and any polyrhythm between them ("Layers 1 and 2: 2 against 3").

## Held through the piece

- A switch, on by default.
- When on, the player belongs to the piece, not to an arrangement. It is written into every section's scene under a reserved id, with identical breath sources, so the engine's continuity of unchanged voices keeps it running exactly across every section change.
- Suspend rests every player except a held Pulse.

As built:
- Up to four Pulse players (docs/STARTING_POINTS.md, D4): a breath is a separate choice from a pulse, so three pulses and three breaths are two players. Each has a reserved id, 60 to 63 (`Pulse.reservedIds`; the first is 60, as when there was one), so its voices are `p60`, `p60l1`, `p60l2` and its breath sources `b60l0`… in every arrangement. Each takes its channel from the top (15 down), away from the channels other players take from 1 up.
- Each held Pulse is kept by its id when an arrangement or section comes in: it takes the place of that arrangement's player with the same id, or is added. An arrangement's own Pulse players with other ids stay as they are.
- The voices are counted before a player or a layer is added: a scene holds sixteen, the ensemble uses three of its own and one is kept for a Suspend's drone, so twelve are for the players. Arrange shows how many are used ("5 of 12 voices") and says when there is no room, instead of letting the scene fail.
- When an arrangement or section is brought in (`bring`), a held Pulse playing now replaces any Pulse the arrangement has, or is added if it has none. Its voices and breath sources are then identical in both scenes, so the engine's transition leaves them untouched: a core test checks that the pulse and its breath velocities over a cut and over a two-bar transition are exactly those of a piece with no change at all.
- Accumulate never counts it as new; Dissolve never lets it leave; Suspend rests everything but the bridge and the held Pulse.
- "Through the piece": Held, or This arrangement only. Switched to this arrangement only, the Pulse goes with the arrangement it is kept in, like any player.

## Surface

A full-screen surface in the ink language:
- one ring per layer, with a radial mark per pulse; breath is shown by the marks' lengths expanding and contracting;
- polyrhythmic layers are rings with different numbers of marks per turn, so 3 against 2 is visible as marks that meet once per beat;
- draw around a ring to shape its breath; the drawn breath shows in vermilion while pending and lands at the next breath;
- pinch to change a layer's breath length, turn to offset (interlock), tap to change its division;
- Back, Undo, Keep, as on the Territory.

As built (`PulseView.swift`, opened by "The rings" on the Pulse panel). The way in is drawn as a small picture of
the rings as they stand (a ring for each layer, a turn a bar, a mark for each pulse and a dot where the figure rests),
named in bold with a line saying what is done there, all in a ruled box, so that it reads as a place to go:
- A turn of each ring is one bar; its marks are the layer's pulses in the bar, a dot where the figure rests, heavier on an accent. A mark's length is the breath at the moment that pulse sounds, so the lengths change from bar to bar as the breath moves. A hand shows where the bar is.
- Round the outside of each ring, a hairline draws the breath's whole shape (a whole turn is the whole breath), with a point where the breath is now.
- A stroke that starts on a ring shapes its breath: its place round the ring is the place in the breath, and how far in or out of the ring it goes is the breath's value. It is gathered into at most 32 points. The stroke and the shape show in vermilion until the next bar line, where the edit is written, like every edit. **Deviation from the design:** it lands at the next bar line, not at the start of the next breath. The breath keeps its phase, so the new shape takes over mid-breath without a jump in time.
- A tap on a ring moves it to the next division. Two fingers on a ring: spreading lengthens the breath (a step of the breath lengths per 1.35×), pinching shortens it; turning begins the layer later or sooner, a pulse per pulse-width of the ring.
- Back restores the layers as they were when the rings were opened; Undo takes back one edit; Keep keeps them.

## CC breath and interlock (as built)

- **It moves:** Loudness, Length, Expression (CC 11), Breath (CC 2), Volume (CC 7) or Pressure. For a controller the layer's breath source has no route; a `cc` lane on the layer's voice (its port and channel, silent while muted) sends it at most 30 times a second, over 80–120, 55–124 or 30–127 for Light, Medium and Deep. The notes keep their written velocity. A core test checks CC 11 on the channel, its swing, the rate and the untouched attacks.
- **Interlock with layer 1** (layers 2 and 3): the layer takes layer 1's division and figure, begun at the offset where the figure best fills its own rests (the fewest notes together, then the smallest offset). With a figure that has no rests, it is not offered.

## Order of work

1. `ModShape::Drawn` and the `steady` flag, with tests. **Built.**
2. The Pulse player compiled to existing engines, one layer, then three, with divisions. **Built.**
3. Held through the piece. **Built.**
4. The surface. **Built.**
5. CC breath and interlock. **Built.**
