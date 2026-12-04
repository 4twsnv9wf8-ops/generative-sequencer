# Automation

An automation lane records how a macro moves over some bars, then plays those moves in a loop. Each of the nine macros has one lane. A lane is either recorded live from the hand (the screen or a bound controller) or written in the scene.

## Recording

`cmdAutoRecord(macro, bars)` arms a macro's lane, or every macro's (−1). Recording starts at the next bar line and lasts `bars` bars (1–256).

- **What is recorded.** Every hand move on the macro, with its exact time.
- **The loop's start.** It begins with the value the macro had when recording began.
- **When recording ends.** The lane plays at once, in a loop on the same bar grid.
- **No moves.** If the hand did not move a macro during the window, its lane stays as it was. So "record everything" captures only what was actually touched.
- **Recording over a lane** replaces it. The old lane stays silent while the new one records.
- **Dense input.** A controller sending hundreds of values a bar is thinned to fit 256 points: every other point is dropped, always keeping the first and last, and the minimum spacing doubles.

## Playing

A lane holds each recorded value until the next point, so playback repeats the movement exactly. Notes in between are not smoothed.

- **The hand wins.** A hand on a macro whose lane is playing takes it until the lane's loop starts again, then the lane resumes.
- **The long form.** Automation is applied after the long form, so a playing lane overrides a section's ramp for that macro.
- **Lengths.** Lanes of different lengths run independently, giving polymetric macro movement.

`cmdAutoLane(macro, op)` acts on a lane, or on all of them (−1):

| `op` | Effect |
|---|---|
| `Stop` | Keeps the lane but stops it. The macro stays where it was. |
| `Play` | Starts the lane again, on its original bar grid. |
| `Clear` | Empties the lane. A recording under way is abandoned. |

`Engine::automation(macro)` reports the lane's state (empty, armed, recording, playing, stopped), number of points, length and position, and whether the hand holds it. The interface needs nothing else.

## In the scene

```json
"automation": [
  { "macro": "density", "bars": 8, "points": [[0, 0.3], [2, 0.48], [4, 0.72], [6, 0.52]] },
  { "macro": "space",   "bars": 3, "points": [[0, 0.45], [1.5, 0.6]] } ]
```

- `points` are `[bar, value]`. `bar` counts from the loop's start, from 0 up to (not including) `bars`, and may be fractional. `value` is 0–1.
- If there is no point at 0, the loop starts with its last value.
- One lane per macro.
- Written lanes start with the scene, and with a scene transition at the switch.

## Performances and state

- **Performance events:** `{ "bar": 4, "do": "autoRecord", "macro": "density", "bars": 2 }`. Also `autoStop`, `autoPlay` and `autoClear`, with `"macro": "all"` (the default) or a name.
- **Saved state:** lanes, recordings under way and the hand's hold are saved with the runtime state.

## Preset

`presets/automation_tides.json`: lanes for density (8 bars), tension (5 bars) and space (3 bars). The three line up again only every 120 bars.

## Interface (proposal)

- **Macro knob.** A long press shows the lane as a ring of ticks around the knob, with the playhead running round it. The knob's own pointer follows the lane.
- **Recording.** "Rec" arms the macros you will touch; a bar-count chip sets the length. A red ring fills over the recording window.
- **Hand override.** A small hand mark shows on a knob the hand has taken, until the loop comes round.
