# Macro modulation

Each of the nine macros can have its own modulator: an LFO or a random source that moves the macro around wherever it is set. The hand, the automation lane and the long form set the centre, and the modulator swings around it. The music hears the sum, clamped to 0 … 1.

## In a scene

```json
"macros": {
  "density": { "value": 0.5, "lfo": { "shape": "sine", "period": "7 bars", "depth": 0.6 } },
  "space":   { "lfo": { "shape": "smooth", "period": "5 bars", "depth": 0.5 } }
}
```

- **`shape`**: one of `sine`, `triangle`, `ramp` (rising), `ramp-down`, `square`, `random` (a new value each period, held) or `smooth` (random values joined smoothly).
- **`period`**: a duration such as `"4 bars"`, `"1/4"` or `"6/4"`, from 1/16 up to 4096 bars. The default is 4 bars.
- **`depth`**: −1 … 1, with a default of 0.5. A depth of ±1 swings the macro ±0.5 around its setting. A negative depth turns the shape upside down.

Each modulator is a function of master time, like the modulation sources. That keeps it in phase with the bars, and a random shape gives the same values every time for the same seed. A scene resumed from its saved state finds every modulator where it was.

## Live

- **C++:** `cmdMacroMod(macro, shape, period, depth)` sets one macro's modulator, or every macro's with −1. A period or depth of 0 turns it off.
- **C:** `gs_host_macro_lfo(h, macro, shape, beats, depth)` does the same, with the period in quarter notes. The snapshot carries each macro's setting (`macros`), its live value (`macros_live`) and its modulator (`lfo_shape`, `lfo_depth`, `lfo_beats`).
- **In a performance:** `{ "at": "8 bars", "do": "macroLfo", "macro": "density" | "all", "shape": "sine", "period": "2 bars", "depth": 0.4 }`.

`Engine::macro()` is the setting; `Engine::macroLive()` is the value with the modulator.

## With the other controls

- **Automation:** a recorded lane moves the centre and the modulator rides on top. A recording records the hand, not the modulator.
- **Long form:** sections move the centre in the same way.
- **Transitions:** a scene transition brings in the target scene's modulators when it completes.
- **MIDI pickup:** controller pickup compares against the setting, not the modulated value.

The preset `macro_currents` gives every macro a modulator at a different rate.
