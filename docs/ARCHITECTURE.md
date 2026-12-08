# Numerus: a generative MIDI composition instrument — Architecture

Version 0.2 · December 2026 · Status: approved; Phases 1–5 and the Apple layer implemented, Ableton Link not yet (see README.md, docs/PHASE2.md, docs/PHASE3.md and docs/APPLE.md)

This document describes how the instrument's engine will be built. It covers every item in Part One §8 of the specification. Wherever an engineering decision changes what you will hear or how the instrument will behave, the reason is given in plain language. Section 18 lists contradictions and gaps in the specification. Section 20 lists decisions that need your answer.

---

## 0. Decisions at a glance

| Topic | Decision | Why it matters musically |
|---|---|---|
| Core language | C++20 core library (`genseq`) with no dependencies on Apple frameworks, built with CMake. Features that embedded compilers handle poorly are avoided (§15). | The same engine can run on iPad, Mac, Linux test machines and future hardware. |
| Interface bridge | A narrow C++ facade used from Swift through Swift's built-in C++ interop, with a plain C API as fallback. | The interface can never reach into the engine's timing. |
| Musical time | Exact integer time: 6,720 ticks per quarter note, each tick divided into 65,536 sub-ticks. | Polyrhythms, tuplets, phasing and 60-minute performances never drift. Every subdivision up to 1/128 notes, including triplets, quintuplets and septuplets, lands exactly on the grid. |
| Physical time | Floating point is used **only** when converting musical time into clock time for transmission. | Every musical decision comes out identical on every machine. |
| Randomness | Counter-based random generators. Each stream is keyed by scene seed + a stable stream identity + a counter. | Adding or muting a voice never changes another voice's choices. Exact continuation only requires saving counters. |
| Engine model | A voice is assembled from **layer sources** (pitch, rhythm, velocity, articulation and so on). The "engines" fill those layers or transform events coming from other voices. | Isorhythm, Turing-driven pitch with a Euclidean rhythm, and similar combinations fall out of the design instead of needing special cases. |
| Pitch storage | Patterns store harmonic **references** (scale degree, chord tone or absolute pitch). These are turned into MIDI notes at playback through a selectable remapping policy. | A pattern keeps its identity when the harmony moves underneath it. Remapping never destroys the stored pattern. |
| Voice relationships | A typed dependency graph. A loop between voices must contain at least one explicitly **delayed** connection, or the edit is rejected. | No runaway feedback and no evaluation order that depends on luck. |
| Scheduling | The engine renders events slightly ahead of time ("lookahead"). The same render function serves standalone (Core MIDI timestamps) and AUv3 (sample offsets within the host's audio block). | AUv3 support does not require a rewrite. Timing does not depend on how busy the interface is. |
| Notes | A central note-ownership table. Every note-on has a recorded owner. Same-pitch collisions follow a configurable policy. A panic control flushes everything. | No stuck notes on stop, on scene change, or when a destination changes. |
| State | Configuration and runtime state are kept separate, both versioned JSON. | You can recall a scene "from the beginning" or "exactly where it was". |

---

## 1. System overview

```
┌──────────────────────────────────────────────────────────────────────┐
│  SwiftUI app / AUv3 view                                              │
│     reads Snapshots ◄──────────────┐        sends Commands ──┐        │
└────────────────────────────────────┼─────────────────────────┼────────┘
                                     │  lock-free queues        │
┌────────────────────────────────────┼─────────────────────────▼────────┐
│ genseq::EngineHost  (facade, the only API the platform sees)          │
│                                                                       │
│  Transport ─ TempoMap ─ ClockSource (internal | MIDI clock | Link | host)
│      │                                                                │
│  Renderer: render(window) ──► VoiceGraph (topological evaluation)     │
│      │                         │                                      │
│      │                Voices: layer sources, engines, transformers    │
│      │                         │                                      │
│      │                HarmonicContext · ScaleLibrary · Modulation     │
│      ▼                                                                │
│  EventStream ─► Performance stage (swing, microtiming, humanize)      │
│      ▼                                                                │
│  NoteOwnership ─► CC throttle ─► OutputRouter ─► MidiOutput (abstract)│
└───────────────────────────────────────────────────────────────────────┘
                                     │
┌────────────────────────────────────▼──────────────────────────────────┐
│ Platform adapters: CoreMidiOutput · AUv3MidiOutput · SmfWriter (files)│
│                    · TestSink (unit tests) · future hardware UART      │
└───────────────────────────────────────────────────────────────────────┘
```

The layers, each kept strictly separate, as specification §43 requires:

1. **Musical rules.** Scales, harmony, engines and patterns. These are pure, deterministic code with no knowledge of clock time or MIDI ports.
2. **Musical timeline.** Transport, tempo map and per-voice clocks.
3. **Event scheduling.** Rendering windows, event ordering and the performance offsets (swing, microtiming, humanization).
4. **MIDI transmission.** Note ownership, routing, controller (CC) throttling and the platform adapters.
5. **Interface and visualization.** These observe snapshots and never drive timing.

---

## 2. Proposed directory structure

As built, `core/src` is flat (one file per module), long runs are in `tests/unit/test_longrun.cpp`, and the Apple
layer is in `apple/` (docs/APPLE.md).

```
generative-sequencer/
├── CMakeLists.txt
├── docs/
│   ├── ARCHITECTURE.md                 (this document)
│   ├── TINTINNABULI.md                 (rule reference; each rule tagged by evidence)
│   └── SCALES.md                       (pitch-collection sources and conventions)
├── core/                               libgenseq, portable C++20
│   ├── include/genseq/                 public headers
│   └── src/
│       ├── time/        Tick, MusicalTime, TempoMap, Transport, VoiceClock, ClockSource
│       ├── random/      CounterRng, StreamId, distributions (integer only)
│       ├── pitch/       PitchClassSet, ScaleLibrary, HarmonicContext, PitchRef,
│       │                Realizer, RemapPolicy, DegreeWeights, Stability
│       ├── harmony/     Progression, ChordTransitionModel, VoiceLeader
│       ├── pattern/     Layer<T>, Pattern, LockMask, PatternMemory, MutationScheduler,
│       │                Mutator
│       ├── sources/     layer sources: StepSource, EuclideanSource, TuringSource,
│       │                PendulumSource, MarkovSource, CellularSource, AdditiveSource ...
│       ├── transform/   event transformers: Tintinnabuli, Canon, MidiEcho, Counterpoint
│       ├── voice/       Voice, VoiceConfig, Articulation, Performance (swing/humanize)
│       ├── graph/       VoiceGraph, Connection, EventBus, EventHistory
│       ├── modulation/  ModSource (LFO, S&H, random walk, env, events), ModMatrix,
│       │                Macro, StrictnessGuard
│       ├── delay/       DelayModel (predicted echoes), Occupancy map
│       ├── midi/        MidiMessage, NoteOwnership, CcThrottle, OutputRouter,
│       │                MidiInput, SmfWriter, SmfReader
│       ├── scene/       Scene, RuntimeState, Serializer (JSON), Migrations, Transition
│       ├── host/        EngineHost facade, Command, Snapshot, SpscQueue, TripleBuffer
│       └── util/        Fixed-capacity containers, Result<T>, FixedPoint, Hash
├── tools/
│   └── genseq-render/   command-line tool: scene JSON → .mid file + text event log
├── tests/
│   ├── unit/            one suite per module
│   ├── golden/          scene files + expected event hashes
│   └── long/            simulated 60-minute runs
├── presets/             factory scenes (JSON)
└── platform/            (not in the engine deliverable)
    └── apple/           CoreMidiOutput, LinkClock, AUv3 wrapper, Swift bridge, SwiftUI app
```

Third-party dependencies, all permissively licensed, used only outside the real-time path:
- A small built-in test harness (`tests/unit/test.hpp`).
- A small hand-written JSON reader and writer (`json.hpp`).
- Nothing else in the core.
- Ableton Link is used only in the platform layer. Its licence is a risk (§19).

---

## 3. Time

### 3.1 Units

```cpp
constexpr int64_t kPPQ      = 6720;          // 2^6 · 3 · 5 · 7
constexpr int64_t kSubticks = 65536;         // fractional resolution for phasing
using MusicalTime = int64_t;                 // in sub-ticks: 1 quarter = 6720·65536
```

6720 divides evenly by every subdivision the spec needs: 1/2, 1/4, 1/8, 1/16, 1/32, 1/64 and 1/128 notes; dotted values; and triplet, quintuplet and septuplet groupings. With 64-bit integers the counter overflows after roughly 20 billion quarter notes, so overflow is not a concern.

Sub-ticks exist for continuous phasing. In that mode a voice's clock runs at a rate such as 1.0025× the master, and its event positions fall between ticks.

### 3.2 Three time domains

| Domain | Representation | Who uses it |
|---|---|---|
| **Logical musical time** | `MusicalTime` (integer) | All engines, patterns, the dependency graph and mutation boundaries |
| **Performed musical time** | logical time + performance offset (integer sub-ticks) | Swing, microtiming, humanization and output |
| **Physical time** | host time in nanoseconds, or a sample offset | Transmission only, converted through the `TempoMap` |

All musical decisions are made in logical time. Swing and humanization shift when notes are *heard*, never which notes are *chosen*. This is how "humanization must not undermine mathematical relationships" (§29) is guaranteed. A tintinnabuli voice sounds at the same moment as its source by default, so it follows the source's performed time (`timing: performed`). Delayed imitation (canon, Phase 2) follows the source's performed time by default, as a second player follows by ear (decided December 2026). Logical time is available. Either can be switched.

### 3.3 Voice clocks

Each voice has its own clock that maps master time to voice time:

```
voiceTime(t) = phaseOffset + floor((t − anchor) · rateNum / rateDen) + discreteShift
```

- `rateNum/rateDen` is an exact ratio of two integers. Clock division and multiplication (3/2, 1/4 and so on) and continuous phasing (for example 401/400) all use it.
- Every voice time is computed **directly from the absolute master time**, never by adding increments step by step. Rounding error therefore cannot accumulate, which satisfies §40. A 128-bit intermediate prevents overflow.
- `discreteShift` is changed by discrete phasing, one step at a time, at scheduled boundaries.
- Changing the rate resets `anchor` and `phaseOffset` so that the voice continues without a jump.

To find step boundaries inside a render window, the inverse mapping is used:

```
masterTimeOf(voiceTime v) = anchor + ceil((v − phaseOffset − discreteShift) · rateDen / rateNum)
```

### 3.4 Tempo map and clock sources

`TempoMap` is a list of segments, each holding a start time, a tempo and a ramp (none or linear). It converts between musical time and physical time.

`ClockSource` is an interface implemented by:

- **InternalClock**: the app's own tempo is the master.
- **MidiClockFollower**: external MIDI clock (24 pulses per quarter note). A phase-locked loop estimates tempo and phase from the incoming pulses. Song Position Pointer messages relocate the playhead. Jitter is smoothed with a second-order filter. Only the **master** timeline is locked to the external clock; voice clocks keep their own ratios, so deliberate internal phasing survives (§40).
- **LinkClock** (platform layer): beat and phase are taken from an Ableton Link session.
- **HostClock** (AUv3): the host's musical context and transport state, read every audio block.

The app can also send MIDI Clock, Start, Stop, Continue and Song Position Pointer from the master timeline. These go out on dedicated output ports, separately from note events.

### 3.5 Transport

States: `Stopped`, `Playing`, `Paused`.

- **Start** resets every voice clock and pattern position and re-applies the scene's start state.
- **Continue** resumes from the current position.
- **Stop** sends note-offs for every note the engine owns (§12).

---

## 4. Randomness and determinism

### 4.1 Generator

The engine uses a **counter-based** generator: a keyed hash of the form SplitMix64 / Philox-style.

```
random(seed, streamId, counter) = mix64(mix64(seed ^ streamId) + counter * GOLDEN)
```

Each stream stores only `(streamId, counter)`. As a result:
- **Exact continuation** only requires saving the counter, not replaying history.
- Streams are completely independent. A voice that is added, removed or muted consumes nothing from anyone else's stream.

### 4.2 Stream identities

A stream identity is a 64-bit hash of a stable **path**:

```
streamId = hash("voice:" + voiceUUID + "/layer:pitch/source:turing/purpose:feedback")
```

Voice UUIDs are assigned when a voice is created and never change, even if voices are reordered. Each layer, engine and purpose (mutation, probability gate, humanization, echo repeats and so on) gets its own stream. Humanization randomness can therefore never change which pitches are chosen.

### 4.3 Integer-only decisions

Probabilities are stored as 32-bit thresholds (`p · 2^32`). Weights are integers. Weighted choice works on integer cumulative sums. LFOs and other modulation used in decisions run on fixed-point phase accumulators with polynomial shapes, not `std::sin`.

**Reproducibility guarantee:** the same project state, seed and timestamped input-event history produce bit-identical logical event streams on every platform, compiler and processor architecture. Only the physical transmission time, a floating-point conversion, may differ, by less than a microsecond. Continuous integration (CI) will enforce this by comparing event-stream hashes on x86-64 Linux, arm64 Linux and arm64 macOS.

### 4.4 Determinism classes (§42)

Every source declares one of these classes. The interface displays it, and the `StrictnessGuard` uses it (§10.4).

| Class | Example | Guarantee |
|---|---|---|
| `Strict` | Tintinnabuli T-voice, Euclidean, canon | No randomness at all |
| `Seeded` | Turing Machine, Markov, cellular automaton with random seed | Reproducible from seed + counters |
| `Continuous` | Continuous Markov generation, random-walk modulation | Reproducible, but never settles into a repeating pattern by design |
| `Live` | Keyboard input, external triggers | Reproducible only if the input history was recorded |

### 4.5 Seeds and live changes

Saving a seed saves the scene seed plus every stream counter at that moment. Live parameter changes after that point remain possible. They are recorded as `Command` events with timestamps, and the event recorder (§14) can capture them if exact reproduction of the performance is needed.

---

## 5. Pitch, scales and harmony

### 5.1 Pitch-class sets

```cpp
struct PitchClassSet { uint16_t mask; };                 // bit n = pitch class n relative to the root
struct ScaleDef {
    ScaleId id; std::string name; Category category;
    PitchClassSet pcs;
    std::array<int8_t, 12> stability;                     // per-degree stability rank (§5.4)
    std::optional<ScaleId> rotationOf; int rotationIndex; // e.g. Dorian = Ionian rotation 1
    uint8_t distinctTranspositions;                       // 12 normally; 2 for whole tone, etc.
};
```

`ScaleLibrary` holds the 60+ named collections from §5. It flags collections that are identical by content (for example Ionian and Major) or that are rotations of each other. Only one entry per **content + rotation** is shown in the main picker; aliases remain searchable. The number of distinct transpositions is computed from the set itself, not hard-coded. Applied to Messiaen's modes this gives 2, 3, 4, 6, 6, 6 and 6 transpositions.

Custom scales are entered as a 12-bit pitch-class set plus a name and are stored in a user library file.

### 5.2 Harmonic context

```cpp
struct HarmonicContext {
    int8_t   tonic;             // pitch class 0..11
    ScaleId  scale;
    ChordRef chord;             // current chord: root degree + quality, or a PitchClassSet
    PitchClassSet chordPcs;
    int32_t  epoch;             // increments on every harmonic change
};
```

There is one global context. Each voice may override any field (§2 "global, with overrides"). A `HarmonicTimeline` changes the context according to the progression engine (§8), with each change quantized to a boundary.

### 5.3 Pitch references

Patterns never store MIDI note numbers directly unless the user asks for absolute pitch.

```cpp
struct PitchRef {
    enum class Kind : uint8_t { ScaleDegree, ChordTone, Absolute, Rest };
    Kind    kind;
    int16_t index;      // scale degree (can exceed scale length: wraps with octave) or chord-tone index
    int8_t  octave;     // relative to voice register base
    int8_t  alteration; // chromatic offset in semitones; 0 by default
};
```

`Realizer::realize(PitchRef, HarmonicContext, VoiceRange, RemapPolicy) → midi note` is a pure function.

### 5.4 Remapping policies (Part One §6)

A pattern is always stored with the context it was **authored in** (`authoredContext`). When the current context differs, the realizer applies the voice's remap policy:

| Policy | Rule |
|---|---|
| `DegreePreservation` | Degree *n* stays degree *n* in the new scale. When the new scale has fewer degrees, the index wraps and the octave is carried. |
| `NearestPitch` | Realize the pitch in the authored context, then move it to the nearest pitch class in the new scale. |
| `Proportional` | `newDegree = round(n · newLen / oldLen)`, with round-half-down. The reference's relative height within the octave is kept. |
| `ChordRelative` | The degree is reinterpreted relative to the chord root: a chord tone stays the same chord tone, and a non-chord tone keeps its step distance from the nearest chord tone. |
| `AbsolutePreserve` | Keep the authored pitch if it is in the new scale; otherwise apply `NearestPitch`. |

The default is `Auto`: `DegreePreservation` when both scales have the same number of degrees, otherwise `NearestPitch`, as Part One §6 specifies.

**Deterministic tie-breaking for `NearestPitch`**, when two candidates are equally close:
1. Prefer the pitch class in the current chord.
2. Prefer the more stable degree (§5.5).
3. Prefer the pitch in the direction of the voice's previous melodic motion.
4. Prefer the lower pitch.

**Octave handling:** remapping keeps the octave of the realized pitch. When the remapped pitch crosses the octave boundary (for example B moving up to C), the result is the closer of the two candidates; the octave is not wrapped. The voice-range policy (§6.4) is applied afterwards.

**Tintinnabuli precedence:** a T-voice is never remapped. It is recalculated from the realized M-pitch and the current triad (§8.3).

### 5.5 Stability, weighting, tension and resolution

**Scale-degree weighting** is stored per voice as an integer weight for each degree of the current scale. The presets in §6 of the specification are defined by **function** (root, fifth, third, step, and so on). To apply a preset to a specific scale, each function is first located in that scale:

- **root** is the tonic.
- **fifth** is the perfect fifth if present, otherwise the diminished fifth, otherwise the augmented fifth. Locrian therefore uses its diminished fifth, and whole tone uses the tritone.
- **third** is the degree closest to 3–4 semitones.
- **step** means degrees adjacent to the previous note.

If a scale has no candidate for a function (whole tone has no fifth), that function's weight goes to the next most stable degree. The interface shows this.

**Stability ranking** for each scale is computed from interval consonance with the tonic. Ranking, most stable first: the unison/octave, then the perfect fifth, then thirds, then sixths, then the perfect fourth, then seconds, then sevenths, then the tritone. The user can override the ranking for each scale.

**Tension** `T ∈ [0, 1]` is applied as follows:

```
w'(d) = w(d) · lerp(1, instabilityBoost(d), T)
```

Weight moves toward less stable degrees. Out-of-scale pitches are never introduced, and the user's weighting is preserved as the starting point (§7).

**Resolution** `R ∈ [0, 1]` increases the weight of the resolution target (the tonic or a chosen pitch), and of the degree one step from the previous note in the target's direction. The increase grows with `R` and with the number of steps since the target last sounded.

### 5.6 Weighted pitch selection, with constraints

```
choosePitch(voice, ctx, prev, rng):
    cands = degrees of ctx.scale within voice range
    for d in cands:
        w = weights[d] (after tension/resolution)
        iv = |pitch(d) − prev|
        if iv > maxInterval:          w = 0
        if iv == 0:                   w *= repeatBias
        if iv in preferredIntervals:  w *= preferBias
        if isStep(d, prev):           w *= stepBias
        if direction matches pref:    w *= dirBias
        if octave jump:               w *= octaveBias
    if all w == 0: return nearest legal degree to prev (deterministic fallback)
    return weightedChoice(cands, w, rng)      // integer cumulative sum
```

All biases are fixed-point integers.

### 5.7 Harmonic progression (Phase 3, interface reserved in Phase 1)

`Progression` is a list of `{chord or modal change, durationInBars}` items, or a `ChordTransitionModel`: a weighted graph of chord-to-chord moves with options for common-tone preference, cycle of fifths, relative major/minor and modal drift. It produces `HarmonicContext` changes at harmonic-rhythm boundaries. `VoiceLeader` (Phase 3) assigns chord voices by minimum total movement, subject to the maximum movement per voice and to common-tone preservation. It solves this exactly by searching every assignment, since there are at most 6 voices (6! = 720 combinations).

*Phase 3 implementation:* `core/src/harmony.cpp`. The timeline is a `HarmonyConfig` (scene data) and a `HarmonyState` (a few integers plus one random stream, saved and resumed). Voice leading searches every combination of the nearest candidates per voice (about five each, up to 8 voices) depth-first with branch-and-bound (a partial assignment already costlier than the best complete one is abandoned), and stops after 4,000 nodes with the best found so far, which bounds a chord change at well under a millisecond. Candidates are tried nearest first; over 8,000 random chord changes of 4–8 voices, all but one matched the unbounded search. Counterpoint (§20) is in `core/src/counterpoint.cpp`: a scored choice over the candidate pitches, with no allocation. Its limits are listed in `docs/PHASE3.md`.

---

## 6. Pattern representation and memory

### 6.1 Layers

```cpp
template <typename T>
struct Layer {
    FixedVector<T, kMaxSteps> steps;   // kMaxSteps = 128
    uint16_t length;                   // independent per layer
    LockMask locks;                    // per-step lock bits
    LayerSourceRef source;             // what fills/mutates this layer
};

struct RhythmStep  { enum Type {Rest, Trigger, Tie} type; uint32_t duration; uint8_t ratchet; };
struct VelocityStep{ uint8_t value; bool accent; };
struct ArticStep   { uint16_t gatePermille; LegatoMode legato; };
struct ProbStep    { uint32_t threshold; };

struct Pattern {
    Layer<PitchRef>     pitch;          // also chord stacks: see 6.3
    Layer<RhythmStep>   rhythm;
    Layer<VelocityStep> velocity;
    Layer<ArticStep>    articulation;
    Layer<ProbStep>     probability;
    HarmonicContext     authoredContext;
    PhraseSpec          phrase;         // phrase length, repeats, development interval
};
```

**How the layers advance.** The **rhythm layer** sets when events happen. Every `Trigger` step advances the pitch, velocity, articulation and probability layers by one position each. Each layer wraps at its own length. A layer can instead be set to advance on **every step** (including rests), which gives the other kind of polyrhythmic interaction. Both are needed: the first is isorhythm (talea and color), the second is the step-sequencer convention.

**Duration of a rhythm step.** In step mode every step lasts one voice step. In isorhythm mode each step has its own `duration`, which is how a talea is expressed.

### 6.2 Pattern memory (§4, §36)

Each voice owns a `PatternMemory`:

```
PatternMemory
  original      : Pattern               // the first established pattern
  current       : Pattern               // what plays
  history       : RingBuffer<Delta, 256> // undo per mutation
  snapshots     : FixedVector<NamedPattern, 32>
  favourites    : persisted to user library, transferable between voices
```

- A mutation is stored as a `Delta`, a list of `(layer, step, old, new)` entries, so undo is cheap and exact.
- "Restore original" copies `original` into `current`. "Capture" copies `current` into `snapshots`.
- Patterns are plain values. Copying one between voices is a value copy followed by re-anchoring `authoredContext`.
- **A pattern is never lost:** every mutation can be undone through the 256-entry history, and the 32 most recent captured or pre-transition patterns are retained automatically.

### 6.3 Chords inside a voice

`PitchRef` steps can be stacks of up to 8 (`kMaxChord`) when the voice is in polyphonic mode. Monophonic voices use a single reference. The realizer and the note-ownership table handle stacks note by note.

### 6.4 Voice range policy

The voice register is `[low, high]`. When a realized pitch falls outside it, the voice's policy decides:

- `Fold`: move by octaves until the pitch is in range. This is the default for non-strict sources.
- `Clamp`: use the nearest in-range pitch of the same pitch class.
- `Skip`: rest.
- `Allow`: ignore the range.

Strict sources declare which policies they allow (§8.3).

### 6.5 Mutation

`MutationScheduler` decides **when** mutations happen:

- **Boundaries:** every step, every pattern repetition, every bar, every 4, 8, 16 or 32 bars, after a duration, on an external trigger, or on an event from another voice through the graph.
- **Probability:** a probability per boundary.
- **Limit:** a maximum number of mutations per cycle.

A `Mutator` belonging to the layer source decides **what** changes:

- single-note change
- interval change
- octave change
- rhythm change
- degree substitution
- bit flip (Turing Machine)
- generation advance (cellular automaton)

**Magnitude** limits how far a single change may go: a maximum degree distance, number of bits, or number of steps.

Locked steps and locked layers are never touched. A partial lock is a lock mask over a range of steps.

```
onBoundary(b):
    for each layer L with mutation enabled and not fully locked:
        if b matches L.mutationInterval and rng.chance(L.mutationProb):
            n = min(L.maxPerCycle, 1 + rng.below(L.magnitudeCount))
            delta = L.source.mutate(L, n, unlockedSteps(L), rng)
            memory.apply(delta)          // records in history
            bus.emit(MutationEvent{voice, layer, delta.size})
```

---

## 7. Voices, layer sources and engines

### 7.1 The key structural decision

The specification asks for one engine per voice (§2), but also for isorhythm in which "each component may be generated by another engine" (§12), and for Euclidean patterns that control pitch changes or another voice's mutations (§13). Treating the engine as one monolithic object per voice would block those combinations. The design is therefore split into three kinds of component:

1. **Layer sources** produce or mutate the contents of a single layer. Turing Machine, Euclidean, Markov, cellular automaton, pendulum, additive and step entry are all layer sources. A source can feed a pitch, rhythm, velocity, articulation or probability layer, or emit only control events.
2. **Transformers** produce events by deriving them from other voices' events. Tintinnabuli, canon, MIDI echo and counterpoint are transformers.
3. **Processes** are meta-controllers that change parameters over time: phasing, additive and subtractive minimalism staging, long-form development and scene transitions.

What the user sees as an **"engine"** is a curated **voice template** that wires these components together and shows one parameter page. For example:
- The *Turing Machine engine* is a `TuringSource` on pitch, a `TuringSource` on rhythm (the "pulses" view of the same register), and a step source on velocity.
- The *Isorhythm engine* is a color source on pitch and a talea source on rhythm, with layer lengths kept independent and per-trigger advance.
- *Tintinnabuli* is a `TintinnabuliTransformer` reading an M-voice.

The musician sees engines. The code sees composable parts. New engines become new templates or new components and never require restructuring, which meets the requirement in Part One §7.

### 7.2 Interfaces

```cpp
// Produces/mutates one layer. Must be deterministic given its RNG stream.
class LayerSource {
public:
    virtual ~LayerSource() = default;
    virtual DeterminismClass determinism() const = 0;
    virtual void generate(LayerView layer, const SourceContext&, Rng&) = 0;  // fill initially
    virtual void advance(LayerView layer, const StepContext&, Rng&) {}       // per-step (e.g. shift register)
    virtual Delta mutate(LayerView layer, int count, StepMask unlocked, Rng&) = 0;
    virtual void onBoundary(Boundary, const SourceContext&, Rng&) {}
    virtual ParamSet& params() = 0;
    virtual void saveState(StateWriter&) const = 0;
    virtual void loadState(StateReader&) = 0;
};

// Consumes events from source voices, emits derived events.
class Transformer {
public:
    virtual DeterminismClass determinism() const = 0;
    virtual std::span<const ConnectionSpec> inputs() const = 0;   // declared dependencies
    virtual void onInput(const VoiceEvent&, TransformContext&, EventSink&) = 0;
    virtual void onTick(MusicalTime, TransformContext&, EventSink&) {}  // e.g. sustained T-voices
    virtual void saveState(StateWriter&) const = 0;
    virtual void loadState(StateReader&) = 0;
};

class Process {
public:
    virtual void onBoundary(Boundary, ProcessContext&) = 0;   // may schedule parameter changes
};
```

*Phase 1 implementation:* the components are a closed set selected by `EngineType` and stored by value inside each `Voice`. There are no virtual calls and no heap allocation; a test verifies that no allocation happens during rendering. The interfaces above remain the contract each component meets. If a third-party plug-in mechanism is ever needed, this can move to virtual dispatch on objects held in fixed pools.

### 7.3 Voice

```cpp
struct Voice {
    VoiceId uuid;  VoiceConfig cfg;   // channel, port, range, scale override, etc.
    VoiceClock clock;
    PatternMemory memory;
    std::array<LayerSourceSlot, kLayerCount> sources;
    TransformerSlot transformer;      // optional; if set, voice is derived
    ProcessSlots processes;
    PerformanceStage perf;            // swing, microtiming, humanize, articulation realization
    PlayState play;                   // positions per layer, phrase counters
};
```

### 7.4 Turing Machine source, in detail

**Authentic mode** reproduces the Music Thing Modular behaviour:

```
state: bits[0..len-1] (len 2..64), stored in a uint64
on clock:
    out = bits[len-1]
    p   = flipProbability(lockKnob)      // knob: −1 … 0 … +1
    fb  = rng.chance(p) ? !out : out
    bits = (bits << 1 | fb) & mask(len)
    value = taps → integer (default: lowest 8 bits, as the module's DAC)
```

`flipProbability` follows the module:
- At the centre (0) the probability is 0.5: fully random.
- Turning clockwise towards +1 brings it to 0: the pattern is locked and loops with period `len`.
- Turning anticlockwise towards −1 brings it to 1: always inverted. Each pass flips the bits, so the pattern loops with period `2·len`. This is the module's well-known "doubled length" behaviour, and it will be reproduced.

**Note mapping:** the tapped value (0–255) is scaled into the voice's range and mapped to a scale degree. Two scaling modes are offered:
- `Linear`, as the module does with a quantizer.
- `Weighted`, where the value indexes the cumulative weight table, so degree weighting applies.

Rhythm uses a second set of bit taps as gates, like the module's Pulses expander. Bits can be locked, and rotation and inversion are offered.

**Extended pattern-memory mode:** the register value at each step is **captured into the pitch and rhythm layers**, and from then on the layers are what play. Mutation then uses the musical mutators (§6.5) at musical boundaries instead of per-clock bit flips. An "audition → lock" button freezes the current register into the layers.

### 7.5 Euclidean source

The canonical pattern is Bjorklund's algorithm. It is cross-checked against Toussaint's published table, which the tests include: for example E(3,8) = `x..x..x.`, E(5,8) = `x.xx.xx.`, E(2,5) = `x.x..`. Up to 128 steps are supported.

The implementation uses the bucket (Bresenham-style) formulation, then rotates the result to match Bjorklund's output:

```
euclid(k, n, rot):
    p[i] = ((i * k) mod n) < k ? 1 : 0   for i in 0..n−1     // onset where bucket wraps
    rotate p to Bjorklund's canonical rotation (e.g. E(5,8): x.x.xx.x → x.xx.xx.), then by rot
    verify == bjorklund(k,n) in debug builds
```

Additional features:
- **Accent layers** are a second Euclidean pattern over the onsets (accents among pulses), with their own rotation.
- **Nesting:** pattern B steps only when pattern A fires.
- **Output targets:** the rhythm layer, a "pitch advance" gate, or **control events** on the graph that trigger mutations in another voice.
- **Changes** to pulses or steps are applied only at the next boundary of the chosen type.

### 7.6 Drone source

The drone source produces long `Tie` rhythm steps and pitch references to the tonic, the fifth, a triad, or a pedal list.

A drone subscribes only to harmonic-context changes that are explicitly routed to it. Its notes are owned with `sustain` priority (§12), so a mutation in another voice can never cut them off.

Retrigger options are none, every N bars, or on a harmonic change. With "on harmonic change", a common tone is held through the change instead of being retriggered.

---

## 8. Tintinnabuli transformer

This is the most rule-sensitive component, so its rules are stated here exactly.

> **Status:** `docs/TINTINNABULI.md` is the authoritative reference. It tags each rule as source-supported, work-specific, engineering convention or unresolved, and cites the evidence. It supersedes the summary below where they differ. Since v0.2:
> - ranks are signed integers, validated only at emission;
> - octave displacement is a separate step after rank selection;
> - `unison: allow` and ranks beyond ±3 are extensions;
> - Hillier's four melodic modes and Summa's stepwise process are implemented.

### 8.1 Definitions

- **M-voice:** a sequence of realized MIDI pitches, from any voice.
- **Triad:** a pitch-class set. In traditional mode it is the tonic major or minor triad of the piece, and it never changes.
- **T-pitches(triad):** the ascending list of every MIDI pitch 0–127 whose pitch class is in the triad.
- **Position k:** an integer `±1`, `±2` or `±3`. Positive means *superior* (above the M-pitch), negative means *inferior* (below it).

### 8.2 Rule

```
tPitch(m, triad, k, unison):
    T = T-pitches(triad)
    if k > 0:
        above = [t in T where t > m]   (or t >= m if unison == Allow)
        return above[k-1]
    else:
        below = [t in T where t < m] descending   (or t <= m if unison == Allow)
        return below[|k|-1]
```

- **Unisons.** In the traditional setting (`unison = Exclude`), when the M-pitch is itself a triad tone, the first position is the *next* triad tone, so the T-voice never doubles the M-voice. `Allow` is available as an explicit option.
- **Alternating position** switches between `+k` and `−k` on successive M-notes. The interface also offers **predetermined position sequences**, such as `[+1, −1, −2, +1]`, which cycle independently.
- A T-voice **always takes its pitch from the realized M-pitch at the moment of the M-event**. It is never quantized to a scale, never subject to tension or weighting, and never remapped (§5.4).

### 8.3 Register constraints, explicit and never silent

When `tPitch` falls outside the T-voice's register, the T-voice's `RegisterPolicy` applies. Only the following options exist, and the voice shows which one is active:

| Policy | Behaviour | Stays strictly tintinnabuli? |
|---|---|---|
| `KeepPosition` (default) | Play the correct pitch even if it is outside the register (still within MIDI 0–127). | Yes |
| `Rest` | Do not play that note. | Yes: no wrong pitch is played |
| `ReflectPosition` | Use the mirror position (+k becomes −k) for that note only. | Partly: a defined alternative rule, labelled "modified" |
| `OctaveFold` | Move by octaves into range. | **No.** Marked as a modern extension |

The engine **never** changes position silently to fit a range.

### 8.4 Following and rhythm

A T-voice can:
- follow every M-event, or every *n*-th one;
- follow only M-events whose metric position matches a mask;
- re-sample at its own slower rhythm, taking the most recent M-pitch;
- sustain across several M-events, recomputing only when its own rhythm triggers;
- follow an independent rhythm layer.

Velocity and articulation come from the T-voice's own layers. Randomness is limited to those layers and to an optional "follow probability", and only when the user enables it. Pitch logic stays in the `Strict` class.

### 8.5 M-voice generation (`TintinnabuliMelodySource`)

This is a pitch source. Its modes:
- stepwise ascending or descending;
- moving toward or away from a central pitch;
- expanding or contracting symmetric phrases;
- a predetermined sequence;
- input from another voice or from live MIDI.

Phrase lengths come from a numerical sequence. The default is 1, 2, 3, … expanding; the user can supply their own, for example syllable counts. The pseudocode for the central-pitch expansion pattern described in §14 of the specification:

```
phrase i (i = 1, 2, 3, ...):  len = seq[i]
    for s in 1..len: emit center + dir·s        (scale degrees)
    if returnToCenter: emit center
    dir = alternate ? −dir : dir
```

Contrary-motion pairs use two instances with `dir` negated, either sharing one centre or using two.

### 8.6 Modern extensions, clearly separated

The following are available only when the voice's **Tintinnabuli mode = Extended**. The interface labels that mode and keeps it visually distinct from traditional mode:

- triads that change with the harmonic timeline;
- suspended, diminished and augmented triads;
- seventh chords;
- user pitch sets;
- `OctaveFold`;
- random position choice.

---

## 9. Voice dependency graph

### 9.1 Connections

```cpp
enum class ConnKind : uint8_t {
    PitchFollow,      // read realized pitch (tintinnabuli, canon)
    EventFollow,      // note-on/off stream
    Trigger,          // rhythmic trigger / pattern advance
    MutationTrigger,  // causes mutation in target
    Modulation,       // value → parameter
    Harmonic,         // harmonic context changes
};
enum class Timing : uint8_t {
    Immediate,        // same logical time; requires topological order
    PreviousEvent,    // value of source's last event strictly before now
    PreviousStep, PreviousCycle,
    Delayed           // fixed MusicalTime or event-count delay (canon)
};
struct Connection { VoiceId from, to; ConnKind kind; Timing timing; int64_t delay; };
```

### 9.2 Validation and ordering

Only `Immediate` edges count when ordering voices. The graph made of immediate edges must be **acyclic**. An edit that would close a loop out of immediate edges is rejected, and the interface offers to make one of those edges `PreviousEvent`.

The evaluation order is a topological sort (Kahn's algorithm). Ties are broken by voice creation order, which keeps the order deterministic and stable when unrelated voices are added.

### 9.3 Preventing runaway events

- Every event carries `lineageDepth`. Events produced by a transformer have depth = input depth + 1, and anything above `kMaxLineage = 8` is dropped and logged.
- A voice can never receive its own events.
- Delayed connections read from the source's **`EventHistory`**, a ring buffer of the source's past events (pitch, time, velocity, duration). They never re-enter the current render pass. Loops through delayed edges therefore produce at most one event per source event per pass.
- MIDI echo events have `isEcho = true`. Transformers ignore them unless explicitly configured to accept them.

### 9.4 Evaluation within a render window

```
render(window [t0, t1)):
    collect all step boundaries / scheduled events of all voices in window (via VoiceClock inverse)
    sort by (time, kind priority, topoIndex)
    for each time slice t in ascending order:
        for voice v in topoOrder:
            if v has a boundary at t: run mutation/process boundaries
            if v is source-driven and steps at t: produce VoiceEvents
            if v is a transformer: deliver Immediate inputs produced at t by its sources
            publish v's events at t to EventBus and EventHistory
    emit all VoiceEvents to Performance stage → NoteOwnership → output
```

---

## 10. Modulation and macros

### 10.1 Sources

LFOs (sine, triangle, ramp) are fixed-point phase accumulators with periods from 1/16 note up to 4,096 bars. Their phase is taken from the master timeline, so after a relocation they resume in the correct phase. The random sources (smooth random, stepped random, sample-and-hold, random walk) each have their own RNG stream.

The other sources are one-shot envelopes, clock divisions, phrase- and pattern-completion events, graph events and external MIDI CC.

### 10.2 Destinations

Every parameter is registered with:

```cpp
struct ParamDesc { ParamId id; Range range; Kind kind; ApplyAt applyAt; bool strictLocked; };
// Kind:   Continuous | Discrete
// ApplyAt: Immediately | Step | Pattern | Bar | Phrase    (discrete params default to Pattern/Bar)
```

Continuous parameters are evaluated once per **control quantum**, 1/96 of a quarter note. Discrete parameters (pulse count, pattern length, scale, octave range) are sampled and applied only at their `ApplyAt` boundary. This keeps a slowly modulated Euclidean pulse count from tearing a pattern apart in mid-cycle (§31).

### 10.3 The modulation matrix

The matrix holds up to 96 routes, macro mappings included, of the form `{source, destination, depth, curve, scope(voice set)}`. Modulation is computed **before** the strictness guard.

### 10.4 Strictness guard

A component in the `Strict` class registers the parameters that define its rules. For tintinnabuli these are position, triad, unison policy and register policy; for canon, the transformation.

Modulation and macros **cannot** reach those parameters. A macro assigned to a voice simply skips them. The interface shows that the macro has no effect there, and the guard logs it once.

This satisfies the requirement that macros "should never silently invalidate strict rules" (§33).

### 10.5 Macros

The nine macros are Memory, Density, Complexity, Evolution, Tension, Space, Motion, Phrase length and Resolution. Each macro is a list of `{param, curve, depth, voiceScope}` entries. Factory mappings are defined per template, and users can edit them.

**Space** has a particular role: besides lowering density, it feeds the delay-aware occupancy model (Phase 4) as its weighting.

---

## 11. Delay awareness and MIDI echoes (Phase 4, implemented)

**DelayModel** predicts echoes. It takes the delay taps (subdivision or milliseconds), the feedback and the level, and produces predicted echo events (`time`, `pitch`, `estimated level`) for each real note. These go into an `OccupancyMap`, a rolling per-step record of predicted energy and pitch classes.

Generators can consult the map in their weighting: they can reduce the trigger probability where predicted energy is high, favour steps that complement the echoes, and avoid pitch classes that clash with echoes still ringing after a harmonic change.

Delay times given in milliseconds are converted at the current tempo. Their relationship to the musical grid therefore changes when the tempo changes. That is how real delay units behave, and it is documented in the interface.

**MidiEcho** is a transformer that creates real repeated note events. They have `isEcho = true`, their own destination and channel, velocity decay, an optional transposition (quantized to the scale), and a probability per repeat. Mono-synth collision rules come from note ownership (§12).

---

## 12. Note ownership and MIDI output

### 12.1 Events

```cpp
struct MidiMessage { uint8_t bytes[3]; uint8_t size; };          // MIDI 1.0; UMP at the adapter
struct OutEvent    { MusicalTime when; PortId port; MidiMessage msg; NoteOwner owner; uint32_t seq; };
```

Events with the same timestamp are sent in a deterministic order:
1. note-offs;
2. controller (CC) and program messages;
3. note-ons;

and within each group by `(topoIndex, seq)`.

### 12.2 The ownership table

The table is keyed by `(port, channel, note)`. Each entry stores a list of owners (voice ID plus note instance ID) and the scheduled note-off times.

Same-pitch overlap policy, per destination:

| Policy | What is sent | Typical use |
|---|---|---|
| `Retrigger` (default) | Note-off immediately before the new note-on, then one note-off at the latest owner's end. | Most synths: each attack is heard |
| `Merge` | The second note-on is suppressed; the note is held until the last owner releases it. | Drones, or multiple voices sharing one channel |
| `Steal` | The new owner takes the note over; the old owner's note-off is cancelled. | Mono synths with legato |

**Reference counting rule:** a note-off is sent only when the last owner releases the note, or under `Retrigger` at the moment it is retriggered. This is how MIDI 1.0's inability to tell two same-pitch notes apart (§41) is handled.

### 12.3 Monophonic destinations

These are voices or destinations marked `mono`:
- **Legato mode** lets successive notes overlap by a configurable number of sub-ticks, so synths with glide or single triggering slide between notes.
- **Retrigger mode** forces a gap (note-off, then note-on after at least 1 ms of physical time).
- Notes from echoes or other voices arriving at a busy mono destination follow a priority rule: `last`, `high`, `low` or `source-voice-first`.

### 12.4 Flushing

These events release every note an owner holds, on the **destination the note was sent to**, not the voice's current destination:
- transport stop;
- scene change, with voices that are not continuing released at their boundary;
- muting a voice;
- changing a voice's destination or channel;
- removing a voice;
- disconnecting a device, where the platform adapter reports the port as gone, the entries are cleared, and nothing is sent;
- the app being interrupted.

**Panic** releases everything owned, then sends CC 123 (All Notes Off) and CC 120 (All Sound Off) on all 16 channels of every port.

### 12.5 CC output

`CcThrottle` controls controller traffic per port:
- **Change detection:** nothing is sent unless the 7-bit value, or the 14-bit value for high-resolution controllers, has changed.
- **Minimum interval** per CC, 10 ms by default.
- **Byte budget** per port. DIN MIDI defaults to 50% of 3,125 bytes per second, so notes always get priority; USB and virtual ports get a higher budget.
- **Overflow:** when the budget is exceeded, intermediate values are dropped (latest value wins) and notes are never delayed.
- **High resolution:** 14-bit CCs (MSB/LSB pairs) and NRPN are supported. Running status is not used, because Core MIDI handles that.

### 12.6 MIDI input

`MidiInput` turns incoming messages into timestamped `InputEvent`s, which are placed in the command queue. Their uses:

- live M-voice;
- keyboard tonal centre;
- held-note pitch sets;
- chord detection into a temporary harmonic context;
- external triggers;
- CC learn;
- recording into pattern memory;
- material for Markov learning.

**Live tintinnabuli** (§37): a played note becomes an M-event at the next render pass. Latency is therefore one render quantum plus the lookahead (§13). The aim is under 10 ms in standalone mode.

> **Implemented (v0.5.1):** input arrives in its own lock-free queue (`Engine::input()`), not the command queue, so the MIDI thread never competes with the interface. Done: live voices (with thru, scale/chord quantise and release events that held answers follow), keyboard tonal centre and chord detection into the harmony (quantised), external triggers (pads, footswitches, a sustain pedal), CC bindings with soft takeover, and CC learn. Not yet: recording into pattern memory and Markov material. See `docs/PHASE5.md`.

---

## 13. Scheduling, threads and platform integration

### 13.1 The render contract

```cpp
// Called on the real-time thread only. No allocation, no locks, no I/O.
void EngineHost::render(const RenderRequest& rq, OutputBuffer& out);
// rq: window [t0, t1) in MusicalTime, tempo map snapshot, transport state,
//     drained commands and input events up to t1.
```

The same function serves standalone mode, AUv3 and offline rendering. Only the code that calls it differs.

### 13.2 Standalone mode on iPad and macOS

A real-time thread, using Mach time-constraint scheduling, wakes every **2 ms**.

```
loop:
    now = hostTime()
    horizon = now + lookahead            // default 15 ms, user range 2–100 ms
    window = [renderedUntil, toMusical(horizon))
    engine.render(window)
    for each event: hostTs = toHost(event.when + perfOffset); MIDISendEventList(..., hostTs)
    renderedUntil = window.end
```

Events are sent with Core MIDI timestamps, so jitter in the thread's wake-up is absorbed by the lookahead.

**Trade-off.** Events already handed to Core MIDI cannot be withdrawn. Any edit (a mutation button, a tempo change) therefore takes effect after at most one lookahead, 15 ms by default.

**Tempo changes** are applied at the start of the window and are never retroactive.

**Timing measurement** (§40) uses a loopback test mode that records outgoing timestamps against received timestamps, together with a jitter histogram.

### 13.3 AUv3 MIDI processor

The AUv3 runs as a MIDI processor (`aumi`). The host's render block supplies the frame count, its musical-context block supplies beat and tempo, and its transport block supplies the transport state.

```
renderBlock(frames):
    window = [beatAt(sampleTime), beatAt(sampleTime + frames))   // from host musical context
    engine.render(window)
    for event: offset = framesFrom(event.when) clamped to [0, frames)
               midiOutputEventBlock(sampleTime + offset, cable, bytes)
```

In AUv3 the lookahead is zero: the host's block *is* the window. The engine itself is unchanged. Only the clock source (`HostClock`) and the output adapter differ.

### 13.4 Threads and communication

| Thread | Responsibility |
|---|---|
| Real-time (render) | The only owner of engine state. |
| Interface (main) | Sends `Command`s through a lock-free single-producer, single-consumer queue of 1,024 entries. Reads `Snapshot`s through a triple buffer, so it never blocks and never sees half-written state. |
| Worker | Parses scenes, reads MIDI files, trains Markov models and writes files. It builds complete new objects, which are swapped in at a boundary with a single atomic operation. Old objects are freed later on the worker thread. |

`Snapshot` contains:
- the current step of each voice;
- the visible layers;
- register bits (Turing Machine);
- the current generation (cellular automaton);
- the phase offset;
- predicted echoes;
- the active notes.

It is written at most every 1/60 of a second. As the visualization requirement in §46 states, the interface observes and never drives timing.

### 13.5 Swift bridge

`EngineHost` is a small, non-template C++ class with value-type commands and snapshot structs. As built, it is wrapped by a plain C API (`host_c.h`), the only engine header Swift sees; SwiftUI code reaches it only through GenSeqKit.

---

## 14. Scenes, state and recording

### 14.1 Separation

```
Scene
├── config          (what the user built: voices, sources, params, routing, graph,
│                    scales, progressions, modulation, macros, seeds)
└── runtimeState    (optional: pattern memories incl. history, RNG counters,
                     clock anchors, play positions, phrase counters, mod phases,
                     Markov/CA state)
```

- **Recall from the beginning** loads the configuration and regenerates patterns from the seeds, or restores the stored original patterns if the scene has them.
- **Resume** loads the configuration and the runtime state and continues exactly where the scene left off (§35).

### 14.2 Format

The format is JSON with `"schemaVersion"`. Every change to the format ships with a migration function `vN → vN+1`, and the tests load every older fixture. The JSON stores IDs, not array indices. Very large runtime state (Markov tables, history buffers) can go in a binary sidecar file referenced from the JSON. That is optional; Phase 1 uses JSON only.

### 14.3 Saving without glitches

The interface sends `CaptureState`. At the next control quantum the real-time thread copies its state into a preallocated buffer and signals the worker. The worker serializes the copy. Playback never pauses.

### 14.4 Scene switching and transitions

*Implemented in Phase 5c (`docs/PHASE5.md`). Quantise points are now, beat, bar, chord, phrase, or an alignment of N bars; the meter cannot change during a transition.*

Switches are quantized to the next beat, bar, 4 bars, 8 bars or the end of the pattern.

During a transition, each voice is paired with its counterpart in the target scene by voice ID:
- **Continuous parameters** are interpolated over N bars along a chosen curve.
- **Discrete structures** (patterns, scales, engines) are switched at the voice's own next pattern boundary within the transition.
- **Voices that exist in only one of the two scenes** fade in or out through velocity and density, then join or release at a boundary.

The previous pattern of every voice is pushed onto its snapshots, so a transition never loses a pattern.

### 14.5 Recording and export (§38)

An event recorder captures the actually **performed** output stream (timestamps after swing and humanization, plus CC) into a buffer. A Standard MIDI File writer exports it as:
- type 1 multitrack, one track per voice plus a CC track per destination;
- per-voice files;
- a timed capture of a set duration.

The same writer serves the offline command-line tool.

---

## 15. Hardware portability

- **C++20:** use concepts, `std::span`, designated initializers and `constexpr`. Avoid modules, coroutines and `<format>`, and avoid `<ranges>` in the real-time code. That subset compiles with the GCC versions supplied for ARM microcontrollers.
- **Real-time code:** no exceptions and no RTTI; errors are returned as `false` with a message. The core builds with `-fno-exceptions -fno-rtti`, and only the JSON and file input/output (which are not real-time) use the standard library more freely.
- **Memory:** no heap allocation after `prepare()`. Fixed capacities are compile-time constants: `kMaxVoices`, `kMaxSteps = 128`, `kMaxHistory`, and so on. The iPad build uses generous values; a hardware build can reduce them.
- **Isolation:** JSON, file input/output and the MIDI file writer live in separate files (`json.cpp`, `scene.cpp`, the SMF code in `midi.cpp`). A hardware build can replace them with a binary format.
- **Hardware performance:** the integer-only decision path means a Cortex-M7-class processor (Daisy Seed, Teensy 4) can run 8 voices. RP2040-class hardware would need lower limits. This should be confirmed by profiling during Phase 6, not designed for now (§43).

---

## 16. Testing strategy

| Level | What | How |
|---|---|---|
| Unit | Every module and source | doctest, run on Linux in CI |
| Rules | Scale membership; weighting distribution (a chi-squared test over 100k seeded draws); Euclidean output against Toussaint's table; Turing locked and Möbius periods; tintinnabuli positions over every M-pitch × triad × position × unison policy, compared with a reference table | Table-driven tests |
| Properties | Locked patterns never change; locked steps are never mutated; T-voice pitches are always triad members at the declared position; canon transformations invert exactly (retrograde of retrograde = identity) | Seeded property tests over thousands of random configurations |
| Determinism | The same scene and seed give the same event-stream hash. Adding an unrelated voice leaves the other voices' hashes unchanged. Save → load → continue gives the same result as an unbroken run. | Golden hashes, compared across 3 platforms in CI |
| Long duration | 60 minutes of simulated performance at several tempos and phase ratios, checking no drift (compared with closed-form expected times), no stuck notes (the ownership table is empty after stop), and no unbounded memory growth | Simulated clock runs in seconds |
| Graph | Loops of immediate edges are rejected; lineage depth is enforced; event counts are bounded under adversarial graphs | Unit tests plus fuzzing |
| Real-time safety | No allocation inside `render()` | Allocation-counting hooks in test builds |
| Listening | The command-line tool renders every factory preset to `.mid` for you to audition before any interface exists | `genseq-render presets/frahm_ostinato.json --minutes 10 -o out.mid` |
| Hardware (Phase 6) | Loopback timing and jitter; mono and poly synths; 30–60-minute performances | Manual plus measurement |

---

## 17. Phased implementation plan

Each milestone ends with tests passing and `.mid` renders you can listen to.

**Phase 1: Foundation** (the next deliverable)
1. **M1.1 Core spine:** time units, voice clock, tempo map, counter-based RNG, fixed containers, `Result`, CMake and CI skeleton.
2. **M1.2 Pitch:** pitch-class sets, scale library (all collections in §5 plus documented sources), stability, weighting presets, the realizer and remap policies.
3. **M1.3 Pattern:** layers, pattern memory with undo and snapshots, lock masks, mutation scheduler and mutators.
4. **M1.4 Voices and output:** voice, render loop, performance stage (swing and microtiming only), note ownership, CC throttle, MIDI file writer, `genseq-render`.
5. **M1.5 Engines:** Turing Machine (authentic and extended modes), Euclidean, drone, step entry.
6. **M1.6 Graph and tintinnabuli:** dependency graph and event history; tintinnabuli melody source and transformer (after the verification task in §8).
7. **M1.7 Scenes:** JSON configuration and runtime state, migration framework, the resume-equals-unbroken test.
8. **M1.8 Presets:** Frahm Ostinato, Nocturnal Bass, Tintinnabuli Duet and Tintinnabuli Quartet, rendered for your review.

**Phase 2:** isorhythm template, additive and subtractive process, pendulum, continuous and discrete phasing, canon.
**Phase 3:** counterpoint (rule-weighted, §18.8), chordal voice leading, extended tintinnabuli, harmonic progression engine.
**Phase 4:** Markov (learning from MIDI files), cellular automata, long-form development processes, delay model, MIDI echo.
**Phase 5:** modulation matrix, macros, CC learn and automation, scene transitions, snapshots in the interface, live MIDI input.
**Phase 6:** Apple platform layer (Core MIDI, Link, AUv3, SwiftUI), design-system work and concept approval (Part Three §11), timing measurement.

**Status (v0.4.0):** Phases 1–3 are done. At the user's request Phase 4 was re-scoped to humanisation, ratcheting, modulation (matrix and macros, moved forward from Phase 5), the delay model and MIDI echo; these are done (`docs/PHASE4.md`). Markov, cellular automata, long-form development, CC learn and automation move to later phases.

**Status (v0.5.1):** Phase 5 so far: controller output (5a) and live MIDI input with CC learn (5b), `docs/PHASE5.md`. Scene transitions are next; the Apple layer (Phase 6) needs a Mac.

**Status (v0.5.2):** Phase 5 is done: controller output (5a), live MIDI input with CC learn (5b) and scene transitions (5c). Next is the Apple layer (Phase 6), which needs a Mac.

**Status (v0.6.0):** The Satie addendum and the items moved out of Phase 4 are done: Markov chains (`docs/MARKOV.md`), cellular automata (`docs/CELLULAR.md`), recording into pattern memory and learning from live input (`docs/LIVE_CONTROL.md`), preset variants, long-form development (`docs/FORM.md`) and macro automation (`docs/AUTOMATION.md`). Everything planned for the engine before the Apple layer is done; the Apple layer needs a Mac.

**Status (Apple layer):** Core MIDI, MIDI clock in and out, the AUv3 MIDI processor and the iPad app are done (`docs/APPLE.md`); Ableton Link waits on its licence.

Phase 1 reserves the interfaces needed by Phases 2–5: `Transformer`, `Process`, `ParamDesc.applyAt`, the delay `OccupancyMap` hook and `InputEvent`. Later phases therefore only add modules and never restructure the engine.

---

## 18. Contradictions and shortcomings in the specification

1. **"One engine per voice" conflicts with the engine combinations the specification asks for** (§2 against §12 and §13). This is resolved by layer sources, transformers and templates (§7.1). The interface can still present one engine per voice.
2. **The tintinnabuli register range conflicts with the positional rule** (§14). The specification correctly forbids silent changes but does not say what should happen instead. Resolved with the explicit `RegisterPolicy` in §8.3. The default keeps the correct pitch even outside the range.
3. **Some canon transformations cannot run on live input.** Retrograde and retrograde inversion need the *complete* source phrase. On live or continuously generated input they are only possible with a delay of at least one phrase length, applied to the stored phrase. The canon component will therefore offer two modes, as the specification itself hints: *delay events* (works on any source, but supports only transposition, inversion, augmentation and diminution) and *transform stored pattern* (all transformations, but requires a pattern-memory source).
4. **Duplicates and inconsistencies in the scale list:**
   - Ionian = Major, Aeolian = Natural minor, and Melodic minor is listed twice.
   - Whole tone = Messiaen mode 1, and both diminished scales = Messiaen mode 2.
   - Egyptian and Yo are rotations of the major pentatonic.
   - "Chinese pentatonic" has no fixed definition (sources give the major pentatonic or a Lydian-type pentatonic).
   - Hirajoshi, Kumoi, Iwato and Insen differ between sources (for example the Burrows and Sachs/Slonimsky versions of Hirajoshi).

   One documented version will be chosen for each, with its source recorded in `docs/SCALES.md`.
5. **Degree-weighting presets assume a seven-note scale with a perfect fifth.** Resolved by placing presets by function (§5.5). Whole tone, the diminished scales, Locrian and the Messiaen modes behave differently, and the interface will show how.
6. **Tension is undefined for symmetrical scales.** "Less stable degrees" means little in whole tone or the diminished scales. Resolved with interval-class stability rankings relative to the tonic, which the user can override per scale.
7. **Humanization and swing on dependent voices.** If a canon follows its source's *performed* time, it inherits the source's humanization. Making the follower humanize itself as well would double the effect. The default is to follow logical time.
8. **Counterpoint scope.** As the specification itself warns, this will not be a complete species-counterpoint system. It will be a weighted, rule-based generator, run one note ahead, against voices already evaluated earlier in the graph order. It will be documented as such.
9. **Delay awareness in milliseconds conflicts with musical time** when the tempo changes (§11). Documented; subdivision-based delays avoid the problem.
10. **The voice limit of 8 is tight.** The *Autonomous Chamber Ensemble* preset uses 6 voices, and one M-voice with three T-voices takes 4. The limit is now a compile-time constant set to 16, which can be reduced on hardware (decided, §20).
11. **Exact continuation and live input.** Live input cannot be "regenerated". Exact continuation is achieved by saving state, not by replaying history. Reproducing a whole performance requires the recorded input history (§4.4).
12. **The two colour palettes differ slightly.** Part Two §44 says "ivory, graphite, muted brown, gray"; Part Three §4 adds olive, ochre and vermilion. This does not affect the engine; it is noted for the design phase.
13. **Mutation "every step"** contradicts "repetition is the default" when combined with a high probability. This is allowed but not a default, and factory presets never use it.
14. **MIDI echo on mono synths** will cut off the original note's envelope. This is documented, and the default sends echoes to a separate destination where possible.

---

## 19. Architectural risks

| Risk | Impact | Mitigation |
|---|---|---|
| **Ableton Link licence**: GPLv2, or a separate proprietary licence from Ableton. GPL is incompatible with App Store distribution. | Link cannot ship in a closed-source App Store app without Ableton's licence. | Apply for Ableton's proprietary licence before Phase 6. Link stays isolated in the platform layer behind `ClockSource`. |
| Support for AUv3 MIDI processors varies between hosts (AUM, Loopy Pro, Logic and Cubasis behave differently). | Features may be inconsistent across hosts. | Test against AUM and Loopy Pro first. Standalone mode remains the primary product. |
| Swift–C++ interop in app extensions | Build friction | Fall back to the C API (§13.5) |
| Some MIDI drivers and Bluetooth MIDI ignore or blur Core MIDI timestamps | Jitter on those destinations | Per-port timing calibration and a "send immediately at time" fallback mode; measure during Phase 6 |
| Scope: about 12 engines plus the performance system | Schedule | Phased plan; nothing in later phases requires restructuring |
| Musical quality is subjective | The engine may be correct but uninteresting | Each milestone ends with rendered `.mid` files for your listening review before moving on |
| Tintinnabuli rule detail | Rules taken from secondary sources | Verification task (§8); every behaviour that might be contested is configurable |

---

## 20. Decisions (resolved December 2026)

1. **Same-pitch overlap:** `Retrigger` is the default (each attack is heard). `Merge` and `Steal` remain available per port.
2. **Tintinnabuli register:** `KeepPosition` is the default: the correct pitch plays even outside the range.
3. **Voice limit:** 16.
4. **Pattern steps:** 128 per layer; the Turing register is up to 64 bits.
5. **Scene recall:** chosen per scene slot, with *resume exact state* as the default.
6. **Lookahead:** 15 ms.
7. **MIDI 2.0:** out of scope.
8. **Scale conventions:** no preference; the choices made are recorded in `docs/SCALES.md`.
9. **Ableton Link:** optional. If licensing becomes a problem, it will be dropped without affecting anything else, because it sits behind `ClockSource`.
