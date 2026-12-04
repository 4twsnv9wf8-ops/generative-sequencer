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

## Macros (Phase 4)

`cmdSetMacro(Macro::Space, 0.8)` sets one of the nine macros at once: Memory, Density, Complexity, Evolution, Tension, Space and Motion (Phase 4), Phrase length and Resolution (Satie). 0.5 is the scene as written. Each macro reaches several parameters in every voice through its mapping (`docs/SCENE_FORMAT.md`), skipping rule parameters that the strictness guard protects. The Satie page's Activity, Silence, Richness and Expression are Evolution, Space, Tension and Motion under other names. In a performance script: `{ "bar": 9, "do": "macro", "macro": "density", "value": 0.8 }`.

`cmdResolution(ResolutionPart::Melodic | Harmonic | Ornamental, 0 … 1, voice = -1)` sets one part of Resolution on its own (the advanced page); the Resolution macro then moves around it, and `-1` returns to the scene's value. In a performance: `{ "bar": 9, "do": "resolution", "part": "ornamental", "value": 0, "voice": "mel" }`.

### Interface (proposal)

The modulation matrix is powerful but is not a performance surface. The proposal keeps three levels apart:
- **Seven macro knobs** in one row, always visible, next to the harmony strip. This is the only Phase 4 control on the main screen. A macro that has no effect on the selected voice (because nothing it maps to applies, or the guard refused it) shows dimmed for that voice, with the reason in its long-press help.
- **Per-voice performance page** (in the voice settings): humanise (timing, drift, velocity, gate), ratchet (probability, repeats, ramp, spacing) and delay awareness, each a single small group. Written ratchets are entered in the step editor by repeated taps on a step (x → 2 → 3 … → 8 → x).
- **Modulation page** (advanced, one screen): a list of sources with a live value meter each, and a list of routes (`source → parameter · voice · depth`). Editing a macro's mapping happens here too. Nothing on this page is needed to play.
- On hardware, the macros are a row of seven encoders.

## Playing in (Phase 5b)

A MIDI keyboard, pad controller or knob box can drive the engine directly. Everything is set in the scene's `input` block and in `live` voices (`docs/SCENE_FORMAT.md`):
- **A live voice** sounds what you play and feeds it to the voices that follow it: a T-voice answers each note and lets go with it; counterpoint answers it; canons and echoes repeat it.
- **Keyboard harmony**: chords played in a range of the keyboard (typically the left hand) become the harmony at the next bar line, named in the key (ii7, ♭VII …). In key mode they set the key instead. The timeline waits after a played chord until it is resumed.
- **Controllers** move macros, harmonic tension and rate, a Turing knob, or hold the chord (a sustain pedal). Soft takeover keeps a knob from making the music jump.
- **Pads and footswitches**: next chord, hold (toggle or while pressed), resolve, and mutate / undo / capture a voice.

### Learning a controller (interface)

`cmdLearnCc(InputTarget::Macro, int(Macro::Space))` waits for the next controller that moves and binds it to Space; `cmdLearnCc(InputTarget::TuringKnob, voiceIndex)` to a voice's knob. `Engine::learning()` says whether it is waiting, and `Engine::ccBindings()` lists the bindings for display. Proposal for the GUI: long-press a macro knob → "Move a controller…" → the binding appears as a small "CC 21" tag on the knob; long-press again to clear it (`cmdClearCc`).

### Platform note

The iPad layer forwards CoreMIDI input to `Engine::input()` with the musical time of arrival. Played notes come out after the output latency like everything else (zero unless voices humanise timing), so a player hears the engine's answers in time with their own notes.

## Scripted performances

`genseq-render scene.json --performance commands.json` sends commands at given times, as a performer would. It is useful for hearing and testing live control before the interface exists. The format is in `core/include/genseq/scene.hpp` (`parsePerformance`). An example using every control is `presets/performances/functional_drift_live.json`, rendered to `renders/functional_drift_live.mid`. Performances can also play input (`"do": "play"`, `"do": "cc"`), standing in for a player: `presets/performances/live_tintinnabuli_player.json` plays a melody and left-hand chords into `presets/live_tintinnabuli.json` (rendered to `renders/live_tintinnabuli_player.mid`).

### Scene transitions in a performance

```json
{ "bar": 8, "beat": 3, "do": "transition", "scene": "../breathing_night.json", "bars": 8, "switch": 0.5, "curve": "smooth", "quantize": "bar" }
```

`scene`: the target scene file (a path relative to the performance file works). `bars` (default 4), `switch` (0–1, default 0.5), `curve` (`smooth` or `linear`), `quantize` (default `bar`), `align` (start on a multiple of this many bars). What happens to each voice is in `docs/PHASE5.md` (5c). Example: `presets/performances/breathing_ensemble_transitions.json`.

Interface (proposal): a scene list where tapping a scene arms it; the transition length, switch point and curve sit beside it; a bar shows the fade-out, switch and fade-in as it runs.

## Contextual chromaticism (Satie addendum)

`cmdChromaticism(0.0 … 1.0)` sets the chance that an ornament takes its chromatic form; `cmdChromaticism(-1)` returns to the scene's value. Only voices with `ornament` are affected. `cmdTensionBudget(x)` sets the ensemble's tension budget (`-1` the scene's, `-2` none).

In a performance: `{ "bar": 9, "do": "chromaticism", "value": 0.7 }`, `{ "bar": 17, "do": "tensionBudget", "value": "none" }`. On a controller: `"to": "chromaticism"`.

## Motifs (Satie addendum)

For a motif voice:

- `cmdMotifLock(voice, true)`: states its motif as it stands at every phrase. `false` frees it.
- `cmdMotifReturn(voice)`: brings back the original at the next phrase. The voice's Restore does the same.

In a performance: `{ "bar": 12, "do": "motifLock", "voice": "mel" }`, `"motifFree"`, `"motifReturn"`.

The macros reach motif voices:

- Evolution (Activity): how often phrases are developed;
- Space (Silence): the silence between phrases;
- Phrase length: longer developments (extension, augmentation) or shorter ones (fragmentation, diminution).

### Writing ornaments into the pattern

`cmdOrnamentCommit(voice, true)` writes the ornaments last heard into the voice's pattern. Each pitch step keeps what was last played there: an ornament, or none.

- **Replay:** written steps then sound the same every cycle, with no random choice. Steps where nothing was heard yet stay live.
- **Moving notes:** a written ornament is stored relative to its note, so it follows the note if the harmony moves it.
- **Locked steps** are left alone.
- **Free:** `cmdOrnamentCommit(voice, false)` removes the written ornaments.
- **Undo:** both take a snapshot first, so Recall (`cmdRecall(voice, 0)`) brings back the pattern as it was. Undo cannot, because a commit can change more steps than one undo entry holds.
- **Motif voices:** a restated note keeps its written ornament; a developed note loses it.
- **Performance file:** `{ "bar": 9, "do": "ornamentCommit", "voice": "mel" }`, or `"ornamentFree"`.

### Takes

`cmdTake(voice, bars)` captures the last `bars` bars the voice sounded, exactly, and loops them in its place from the next bar line; the voice's generation runs on silently. `cmdTake(voice, 0)` releases it; `cmdTake(voice, -1)` plays the kept take again. `takeJson(engine, voice)` writes the take as a scene `take` block. In a performance: `{ "bar": 9, "do": "take", "voice": "mel", "bars": 2 }`, `"takeRelease"`, `"takeAgain"`. Details: `docs/SATIE.md`.

## Harmonic Gravity (Satie addendum)

`cmdGravity(0.0 … 1.0)` sets how strongly lines and harmony are drawn back to their anchor; `cmdGravity(-1)` returns to the scene's value. It acts on the next choices and never retunes a sounding note.

In a performance: `{ "bar": 17, "do": "gravity", "value": 0.15 }`. On a controller: `"to": "gravity"`, or learned with `cmdLearnCc(InputTarget::Gravity, 0)`.

It is independent of Tension (the harmony's wish for instability) and Resolution (a line's wish to land). Example: begin strong; lower Gravity with no chromaticism to hear diatonic ambiguity; raise it again to come home. See `docs/SATIE.md`.

## Markov voices and recording

- **Markov.** `cmdMarkov(voice, MarkovOp::Learn, from, bars)` learns what another voice sounded in the last bars. `Listen` (1/0) starts or stops learning from the scene's source voice. `Forget` returns to the scene's material, and `Clear` forgets everything. In a performance: `"markovLearn"` (`"from"`, `"bars"`), `"markovListen"` (`"value"`), `"markovForget"`, `"markovClear"`. See `docs/MARKOV.md`.
- **Record into pattern memory.** `cmdRecordPattern(voice, source, bars)` turns the last `bars` bars that `source` sounded (−1: the voice itself) into the voice's own step pattern. It starts at the next bar line.
  - **Conversion.** Onsets become triggers on the voice's step grid, lengths become ties and gates, notes on the same step become chords, and pitches become degrees, with alterations for notes outside the scale.
  - **A take.** A voice playing a take records the take, and the take is released.
  - **Undo.** The previous pattern is kept as a snapshot; Recall (`cmdRecall(voice, 0)`) brings it back.
  - **Which voices.** Recording works on steps, Euclidean and extended Turing voices; the other engines rebuild their own patterns.
  - **In a performance:** `{ "bar": 9, "do": "record", "voice": "seq", "from": "kb", "bars": 2 }`.

## Long form

`cmdFormGoto(section)` starts a section of the scene's `form` at the next bar line (−1: the next one). A macro moved by hand is the hand's until the next section begins. In a performance: `{ "bar": 20, "do": "form", "section": "Peak" }`. See `docs/FORM.md`.

## Automation

`cmdAutoRecord(macro, bars)` records the hand's moves on a macro (−1: every macro) for some bars from the next bar line, then loops them. `cmdAutoLane(macro, Stop | Play | Clear)` acts on a lane. A hand on a playing lane's macro takes it until the loop starts again. In a performance: `autoRecord`, `autoStop`, `autoPlay`, `autoClear`. See `docs/AUTOMATION.md`.

`cmdMacroMod(macro, shape, period, depth)` gives a macro (−1: every macro) an LFO or random modulator around its setting; period or depth 0 turns it off. In a performance: `macroLfo`. See `docs/MACRO_MODULATION.md`.
