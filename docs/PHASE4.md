# Phase 4: performance, modulation, delay awareness

Phase 4 adds how notes are performed (humanisation, ratchets), what changes them over time (modulation and macros), and the space around them (delay awareness, MIDI echo). They were built in that order: each stage sits between a note's rule and its sounding, and the later ones are parameters of the earlier ones.

Field-by-field reference: `docs/SCENE_FORMAT.md`. Live control: `docs/LIVE_CONTROL.md`. Tests: `tests/unit/test_phase4.cpp`.

## Order of operations for one note

1. The engine's rule chooses the pitch (pattern, Turing register, counterpoint, …). Nothing below changes this choice.
2. Modulated parameters in force at that instant are applied: density, octave, swing, ratchet probability, …
3. Delay awareness may thin the trigger, or move the pitch off a stale echo.
4. Ratchets subdivide the note.
5. Velocity offset, gate scale and humanisation.
6. The note is published for followers by ear (with its humanised timing), then scheduled.

## What each part guarantees

**Humanisation**
- Timing (±ms, converted at the scene tempo), velocity and gate deviations, each from the voice's own random stream. It draws the same number of values for every note, so humanisation never changes which pitches are chosen. A test checks that the pitch sequence is identical with and without it.
- `drift` blends independent deviations with a slow random walk, so a voice rushes and drags over several notes as a player does. At drift 1 the average change between neighbouring notes is about a fifth of the independent case.
- Notes can be early. The engine therefore schedules everything a fixed latency after its musical time (twice the largest humanised timing, leaving room for the Motion macro) and reports it (`Engine::outputLatency()`); the platform layer and the render tool subtract it. With no humanised timing the latency is zero.

**Ratchets**
- Written: a digit 2–8 in a rhythm string. Generated: a probability per trigger, with 2–8 repeats.
- Repeats divide the note's full length (ties included), evenly, accelerating or slowing, with a velocity ramp.
- Followers by ear hear one note per trigger: a T-voice does not answer each repeat.

**Modulation**
- Sources are functions of the master timeline: LFOs (fixed-point; the sine is within 0.2% of the true sine), random and smooth random (values from a counter-based stream, indexed by period), and envelopes. Envelopes are the only sources with state, which is saved.
- Up to 64 routes. A parameter changes only at its boundary: note-level parameters at once, octave and strictness at the bar line, Euclidean pulses at the end of a cycle (so a cycle is never torn mid-way), harmony tension and rate at each chord change.
- When every contribution is zero the parameter takes its written value exactly. All earlier presets play as before; their golden hashes did not change in this phase.

**Strictness guard**
- Rule-defining parameters (the register of tintinnabuli voices and tintinnabuli melodies, counterpoint pitches, canon intervals, the strictness of a strict line) cannot be modulated. Refused routes are reported once, by voice and reason.

**Macros**
- Seven, each a list of routes from one control to several parameters. 0.5 is the scene as written. Factory mappings are in `docs/SCENE_FORMAT.md`; a scene may replace any of them.
- Space is wired to the delay model, as the architecture planned: it strengthens delay awareness and lengthens echo tails.

**Delay awareness**
- The scene describes the delay the music is played through. For every note sent to it, the engine predicts the echoes (time, level and pitch class) into an occupancy map, a 1/64-note grid 128 beats long. Echo voices add the notes they have already scheduled.
- `delayAware.density` lowers a trigger's probability in proportion to the predicted echo energy around it. In the test, a voice playing every sixteenth never plays on the first echo (level 0.9), rarely on the second, more often on the third, and always where nothing is predicted.
- `delayAware.pitch` handles the specific problem the architecture names: echoes still ringing after a harmonic change. When a pitch would sit a semitone from an echo of a pitch that has left the scale, it moves to the nearest scale pitch clear of all such echoes (within a tone). In the test, F moves to E for two bars while F♯ echoes from G major die away, then returns.

**MIDI echo**
- Real notes on the echo voice's own channel: decaying velocity, transposition by scale degrees per repeat, a probability per repeat, a time in note values or milliseconds.
- Echo events are marked. Tintinnabuli, canon, counterpoint and other echo voices ignore them unless an echo voice is told to `acceptEchoes` (bounded by the lineage limit).

## Not in this phase

- **CC output.** Modulation reaches the engine's own parameters, not MIDI CCs. CC generation (with rate throttling) and CC learn are planned with the interface.
- **The external delay's own timing.** The delay model trusts the time it is given; it does not measure the real unit. A delay set in milliseconds keeps its time when the tempo changes, so its echoes move against the grid, as a real delay does.
- **Mono echo collisions.** Echoes sent to the same mono destination as their source cut the source's release; the note-ownership rules decide, and the default is a separate channel.

## Presets

- `delay_ostinato`: the Frahm Ostinato idea through a dotted-eighth delay; the ostinato and an upper line leave room for the echoes. Compare `delay_ostinato_unaware` in the audio folder: the same scene with awareness off, through the same simulated delay.
- `echo_cascade`: a sparse dorian melody with a rising and a falling echo voice and a T-voice that ignores the echoes.
- `breathing_ensemble`: modulation, macros, humanisation and ratchets together; `performances/breathing_ensemble_live.json` moves every macro over five minutes.

The audio previews of the delay presets include a simulated delay (`render_audio.py --delay`), since the delay is outside the sequencer.

## Compatibility

Earlier behaviour is unchanged: the 18 golden hashes from Phase 3 are identical, and three were added for the new presets. Saved states from Phase 3 still load.
