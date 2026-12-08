# Variation

This is the reference for musician-triggered variation in Numerus. It starts with the decisions for stage 1,
then the review of the engine behind them, then what stage 1 implements and what is left.

## Framing

| | Who | What it is |
|---|---|---|
| **Evolution** | the engine, by itself | mutation, the Turing knob, Markov change, cellular generations, motif development |
| **Variation** | the musician, on demand | a Vary press: one operation over chosen events of chosen lanes |
| **Editing** | the musician, by hand | the voice's definition, step and layer locks |

Variation adds to the generative behaviour; it replaces none of it.

**A variation changes the underlying material: the pattern, or a Turing register.** Macros, automation, modulation and the form go on shaping that material as before. A variation never touches performance values: density, velocity offset, length, swing, octave, or anything else the modulation reaches.

## Stage 1 scope

**Engines:**
- Turing, in both modes:
  - *Register mode:* pitch and rhythm together vary the register itself. Pitch alone or rhythm alone vary a per-position layer over the register's output (see below).
  - *Pattern-memory mode:* the pattern itself.
- Steps.
- Euclidean: pitch, velocity, gate and octave. Its rhythm comes from the pulse count.

Other engines ignore Vary, and the interface doesn't offer it on their voices.

**Operations:**
- **Vary:** moves chosen events a little, or a lot with intensity.
- **Regenerate:** draws chosen events afresh from the voice's tendencies.
- **Rotate**, **Reverse**, **Invert:** applied to a contiguous stretch whose length is set by the extent.

**Targets:** pitch, rhythm, velocity, gate and octave, alone or combined. Pitch is varied independently of rhythm, and rhythm independently of pitch. This is the central requirement.
- *Steps:* the pitch sequence and the rhythm are separate layers. Varying the rhythm moves where the notes fall, but leaves the order of pitches unchanged.
- *Turing register mode:* pitch and rhythm come from the same bits, which shift through both over time. A pitch-only or rhythm-only variation therefore can't flip bits. It writes a per-position layer over the register's output instead:
  - degree offsets for pitch;
  - forced notes or rests for rhythm.
  The register evolves underneath, and the layer goes on shaping what it plays.
- *Euclidean:* a single-note voice, varied in pitch, gets one pitch step per pulse, so it can become a line.
- *Turing and Euclidean:* a one-value velocity or gate layer, varied, gets one value per step.

**Extent:** one, a few, about half, most, or all of the eligible events.

**Intensity** is set separately from extent, and has a musical meaning for each lane:

| Lane | Low intensity | High intensity |
|---|---|---|
| Pitch | steps to neighbouring degrees, leaning to stable degrees | leaps of up to about an octave, with no stability lean |
| Pitch, Regenerate | stays near the line's centre | ranges wider |
| Rhythm | notes move a step or two, toward strong positions | notes move further, toward weak positions (syncopation) |
| Velocity | small deviations | wider contrast, shaped by the metre (strong positions louder) |
| Gate | small changes | contrast between staccato and legato |
| Octave | moves toward the voice's register centre, narrowing | moves away from the centre, widening |
| Rotate | by one step | by up to half the stretch |

Rhythm Vary and Regenerate keep the number of notes: they redistribute activity (placement, rests, syncopation) rather than add or remove it. Invert swaps notes and rests.

**Pitch** is chosen in scale degrees:
- chord tones are favoured on strong positions;
- Harmonic Gravity, Resolution and the voice's degree weights are respected;
- the voice's range is kept, folding by an octave when needed.

Chromatic alterations written on a step are kept as the degree moves. Contextual chromaticism stays a performance layer over what plays, so a varied line gets its ornaments like any other.

**Protection:** locked steps and locked layers are never changed, by variation or by evolution.
- Every check goes through `isProtected(layer, step, Agent)`, where the agent is `Evolution` or `Variation`.
- Today both agents read the same locks. Protection from each can be made independent later without touching the operations.

## References

- **From the reference** (the default): every variation starts from the reference, so presses explore independent alternatives to one idea.
- **From what plays:** each variation develops the last one.
- **Keep** (promote): what plays now becomes the reference. It is one touch, on the Performance page as well as the voice page.
- **Reference:** goes back to the reference.
- **Original:** goes back to the scene's own pattern. This is always possible, separately from the reference.
- At the start the reference is the original.

## Rapid experimentation

- The operation, targets, extent, intensity, source and timing stay selected for each voice. One touch of Vary repeats them.
- Several presses before the boundary: the latest replaces the waiting one. There is no queue.
- While a variation waits:
  - the voice's Vary button is filled;
  - its roll shows a marker where the variation will land.
- Each variation has its own random stream, seeded from the scene's seed, the voice and the variation's serial number.
- So the variations are deterministic, and a Vary press never moves what evolution would do.
- The last 32 variations are logged with their settings and serial numbers.

## Timing

- The default is the next bar. The next beat, the end of the voice's cycle and the next phrase are also offered. The next step exists for tests.
- A variation lands between steps: sounding notes finish, nothing restarts, and play positions go on.

## Memory

- Undo and redo of the musician's variations, 12 deep, kept apart from evolution's own history.
- Restore the reference, restore the original.
- Four slots A–D. Recall is quantized.
- **Freeze evolution**, for one voice:
  - mutation still draws, and its change is taken back at once;
  - the Turing register still draws its flips but doesn't take them;
  - so unfreezing doesn't shift what follows.
- Undo, restore and recall change only that voice's material: its pattern, its register and its layer. Locks stay as they are now. Macros, modulation, automation, form position, the voice's performance settings and other voices are untouched.
- **Stop then Play:** a varied voice keeps its material, reference, history, slots and freeze, instead of being rebuilt from the scene. A register resumes from the start of its cycle.
- **Save:** a varied Steps or Euclidean pattern is written into the scene, through the save path that already writes mutated patterns.

## Dependent voices

These recalculate from the varied source as it plays:
- tintinnabuli;
- canon (events);
- echo;
- counterpoint;
- isorhythm reading another voice;
- Markov listening to another voice.

A canon in pattern mode is derived again when its source's variation lands.

## Real-time safety

- Commands arrive through the engine's queue and land on the engine thread.
- All state is fixed-size, inside the voice: histories, slots, reference, scratch.
- A spare state that carries a voice through Stop and Play is allocated when the scene loads.
- No locks are used, and no large patterns live on the stack.

## Review of the engine (summary)

**What already existed:**
- Pattern memory: an original, the current pattern, undo of deltas, snapshots, locks for steps and layers.
- Random mutation of single steps (pitch, octave, rhythm, velocity), weighted by degree weights, Resolution and Gravity.
- Turing operations: flip, rotate, invert, knob, bit locks.
- The developments of motif, canon, Euclidean, Markov, cellular, additive and pendulum.

**Editable patterns:** Steps, Euclidean, Isorhythm, Turing in pattern-memory mode, and Markov with change = 0.

**Rewritten by their process:** Turing in register mode, Cellular, Additive, Motif, Pendulum, Drone and Chords. These need their rule or source varied, which is a later stage.

**Harmony** is applied as notes play: patterns hold scale degrees.

**Capturing state:** `Pattern` is fixed-size (about 12 KB), and `Rng` is counter-based. Both can be copied exactly.

## Stage 1: what is implemented

- **Engine:** `core/include/genseq/variation.hpp` and `core/src/variation.cpp`.
  - Commands `Vary` and `VaryMemory`, in `engine.hpp`.
  - Landing in `Engine::landVariation`.
  - The carry through Stop and Play in `Engine::start`.
  - The Turing layer in `turingClock`.
- **C API:** `gs_host_voice_vary` and `gs_host_voice_vary_memory`, plus the variation fields of `gs_voice_state`.
- **Tests:** `tests/unit/test_variation.cpp`. They cover:
  - each operation and target;
  - determinism and the log;
  - locks;
  - undo and redo;
  - reference and promotion;
  - replacement of a waiting variation;
  - isolation from other voices, macros and performance values;
  - Stop and Play;
  - freezing;
  - Turing pitch alone and rhythm alone;
  - the Euclidean rhythm left alone.
- **App:** none now. The Performance page's voice rows and the voice page that offered Vary and Keep belonged to
  the scene interface, which was retired (audit tier 4). The engine and its C API keep variation.

## Later

- Rule and source variation for Motif, Markov, Cellular, Pendulum and Chords.
- Variation of derived voices' rules.
- Further operations: transpose, simplify, elaborate, accent displacement, answering phrases.
- Separate protection for evolution and for variation.
- A global Vary.
- Saving a varied Turing register into the scene.
