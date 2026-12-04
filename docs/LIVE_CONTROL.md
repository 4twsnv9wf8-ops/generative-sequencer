# Live control of harmony

Everything in this document can be done during performance. The interface sends commands to the engine through its lock-free queue. The commands are built with the helpers in `core/include/genseq/engine.hpp` (`cmdHarmonyAdvance`, `cmdHarmonySelect`, and so on).

## Harmonic commands

| Command | What it does |
|---|---|
| Advance | Move to the next chord of the progression now (or at the quantised time). The chord after it follows its own duration. |
| Select chord | Choose the next chord by hand: a Roman numeral such as `IV`, `ii7`, `bVII`, `V7`. It takes the place of the progression's next chord, and the progression continues after it. Generated progressions continue from it. Also works in a scene without a `harmony` block. |
| Hold | Freeze the current chord indefinitely. Advance and Select still work while holding. |
| Resume | Let the progression run again. If the chord has already lasted its length, it changes at the resume time; otherwise it finishes its length first. |
| Resolve | A cadence: V7 then I. From the dominant it goes straight to I. A written progression then starts again from its beginning. |
| Tension | 0 (resolution) to 1 (tension). Sets the chance of sevenths and, in `weighted` and `common-tone` modes, pulls the harmony toward I, IV and V (low) or away from them (high). Over 300 bars of weighted harmony, I, IV or V sounded in 246 bars at 0 and 99 at 1. A negative value returns to the scene's own setting. |
| Rate | How fast the harmony changes: 1 as written, 2 twice as often, 0.5 half as often (0.125 to 8). Durations are rounded to whole beats. Takes effect from the next change. |
| Key / scale | Change the tonal centre or scale. A progression keeps its numerals in the new key. |
| Follow (per voice) | Switch a voice between `root`, `tones`, `key` and `fixed` (see `SCENE_FORMAT.md`). |

## When a change happens

Advance, Select, Hold, Resume, Resolve and Key take a quantisation:

| Quantise | Takes effect |
|---|---|
| Now | immediately |
| Beat | at the next beat |
| Bar | at the next bar line |
| Chord | when the current chord would have changed anyway (a substitution); while holding, at the next bar |
| Phrase | at the next phrase boundary (`harmony.phrase`, default 4 bars) |

Up to 16 commands can wait at once. Waiting commands, the hold state, tension, rate and every voice's follow mode are part of the saved state, so a performance resumed from a save continues exactly.

## Interface layout (proposal, for the GUI phase)

The aim is that harmony is one gesture away during performance without adding controls to every voice page.

- **A single harmony strip**, always visible, along one edge:
  - the current chord (Roman numeral and name) and the next scheduled one;
  - **Next**, **Hold/Resume** (one toggle) and **Resolve** buttons;
  - a **Tension** slider and a **Rate** slider;
  - one **quantise** selector (Now / Beat / Bar / Chord / Phrase) shared by all harmonic buttons. It defaults to Bar, so a stray touch never lands mid-beat.
- **A chord palette**, opened from the current-chord display: the seven diatonic chords of the key in one row, and a second row of common colours (borrowed iv, ♭VI, ♭VII, V7, ii7, sus chords). Tapping a chord selects it at the shared quantise. The key and scale picker lives in the same sheet.
- **Follow mode in the voice settings**, as a single four-way selector (Root / Tones / Key / Fixed). It does not need its own space on the main screen; a small badge on the voice (for example a pin icon for Fixed) shows the exception.
- On hardware, the strip maps to four buttons (Next, Hold, Resolve, quantise shift), two encoders (Tension, Rate), and the palette to a row of seven pads.

## Scripted performances

`genseq-render scene.json --performance commands.json` sends commands at given times, as a performer would. It is useful for hearing and testing live control before the interface exists. The format is in `core/include/genseq/scene.hpp` (`parsePerformance`). An example using every control is `presets/performances/functional_drift_live.json`, rendered to `renders/functional_drift_live.mid`.
