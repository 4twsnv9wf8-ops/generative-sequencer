# Long-form development

A scene's `form` lays the piece out as sections, each lasting a number of bars. When a section begins, it can:

- move any of the nine macros toward its own values, along a smooth curve;
- bring voices in (`unmute`) or take them out (`mute`);
- change key.

After the last section the form loops, holds, or stops. The voices keep generating as usual: the form shapes the music, it doesn't write the notes.

```json
"form": { "end": "loop", "sections": [
  { "name": "Opening", "bars": 8,  "macros": { "density": 0.45, "space": 0.65 }, "ramp": 0, "mute": ["line", "cells"] },
  { "name": "Line",    "bars": 16, "macros": { "density": 0.5, "evolution": 0.5 }, "unmute": "line" },
  { "name": "Peak",    "bars": 12, "macros": { "density": 0.9, "tension": 0.8 }, "ramp": 4, "key": { "tonic": "G", "scale": "mixolydian" } },
  { "name": "Close",   "bars": 20, "macros": { "resolution": 0.95, "space": 0.68 }, "mute": "cells", "key": { "tonic": "D", "scale": "dorian" } } ] }
```

| Key | Meaning |
|---|---|
| `sections[].name` | Shown in the interface and used by the performance command. Defaults to the section's number. |
| `bars` | The section's length (1–4096). |
| `macros` | Target values (0–1) by macro name: `memory`, `density`, `complexity`, `evolution`, `tension`, `space`, `motion`, `phraseLength`, `resolution`. Macros not named are left as they are. |
| `ramp` | Bars to reach the targets, from wherever the macros stand when the section begins. Omitted, the ramp lasts the whole section; 0 sets them at once. The curve is smooth: slow at both ends. |
| `mute`, `unmute` | A voice id or a list. A muted voice stops at once (its notes are released). |
| `key` | `{ "tonic", "scale" }` at the section's first beat. Numerals in the harmony continue in the new key. |
| `end` | `loop` (default): from the first section again. `hold`: the last section's values stay. `stop`: every voice falls silent. The array form `"form": [ … ]` loops. |

## Hand and form

Moving a macro by hand (on screen or on a controller) takes it away from the form until the next section begins. The other macros keep following the form. So a player can push one dimension against the plan without fighting it, and the plan picks up again at the next section.

## Live control and state

- **Going to a section.** `cmdFormGoto(section)` (0-based) starts that section at the next bar line; −1 goes to the next section. In a performance: `{ "bar": 20, "do": "form", "section": "Peak" }`, or a 1-based number.
- **Position.** `Engine::formPosition()` gives the section playing, the bar within it, the number of completed passes, and whether the form has ended.
- **Saving.** The section, its start time, the macros as they stood when it began, and the macros the hand has taken are saved with the runtime state, so a resumed scene continues exactly, in the middle of a ramp included.
- **Scene transitions.** A transition to another scene starts that scene's form at the switch point.

## Presets

- `presets/form_arc.json`: five sections (Opening, Line, Growth, Peak, Close) over 72 bars, with a Markov line and a cellular row entering and leaving, and a key change at the peak.
- `presets/variants/gnossienne_long_form.json`: the Gnossienne with only a form added (statement, colour, withdrawal, close). It holds at the end.

## Interface (proposal)

- **Form strip.** A thin strip across the top of the home page shows the sections as blocks proportional to their length. The playing section is filled, with a playhead in it.
- **Section details.** Tapping a block shows its targets as ghost marks on the macro knobs. Holding it arms "go to here" for the next bar line.
- **Hand overrides.** A macro the hand has taken shows a small hand mark until the next section.
