// genseq — voice configuration, per-engine parameters and voice runtime state (§7).
//
// Implementation note: components are a closed set selected by EngineType and
// stored by value (no heap, no virtual dispatch in the real-time path). The
// interfaces in ARCHITECTURE §7.2 describe the contract each one fulfils.
#pragma once
#include <cstdint>
#include <string>
#include "genseq/pattern.hpp"
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"
#include "genseq/time.hpp"

namespace genseq {

constexpr int kMaxVoices = 16;
constexpr int kMaxPorts = 8;
using VoiceUuid = uint64_t;

enum class EngineType : uint8_t { Steps, Turing, Euclidean, Drone, TintMelody, Tintinnabuli };
const char* toString(EngineType t);
bool parseEngineType(std::string_view s, EngineType& out);

enum class MutationBoundary : uint8_t { Never, Step, Cycle, Bars, External };

struct MutationConfig {
    MutationBoundary every = MutationBoundary::Never;
    int bars = 8;                  // for Bars
    Prob prob = 0;
    int maxPerCycle = 1;           // per rhythm cycle
    int count = 1;                 // changes per mutation event
    int magnitude = 2;             // max scale-degree distance for pitch changes
    uint16_t wPitch = 6, wOctave = 1, wRhythm = 2, wVelocity = 1;
};

struct ExplicitLayers {            // optional user-entered layers (override generation)
    bool hasPitch = false, hasRhythm = false, hasVelocity = false, hasGate = false;
    FixedVector<PitchStep, kMaxSteps> pitch;
    FixedVector<RhythmStep, kMaxSteps> rhythm;
    FixedVector<uint8_t, kMaxSteps> velocity;
    FixedVector<uint16_t, kMaxSteps> gate;
};

struct StepsConfig {
    int pitchLen = 8, rhythmLen = 16, velLen = 16, articLen = 16;
    int densityPermille = 600;
    bool anchorFirst = true;
};

struct TuringConfig {
    int length = 16;               // 2..64
    int knob = 1000;               // −1000 (locked, inverted ×2) … 0 (random) … +1000 (locked)
    bool extended = false;         // pattern-memory mode
    int pitchBits = 8;
    bool weighted = true;          // map through degree weights (else linear)
    int density = 8;               // 0..8: trigger when 3 gate bits < density
    uint64_t initial = 0;          // 0 = derive from seed
    uint64_t bitLocks = 0;         // bit k set: the bit entering at cycle position k never flips
};

struct EuclidConfig {
    int steps = 16, pulses = 5, rotation = 0;
    int accentPulses = 0, accentRotation = 0, accentBoost = 20;
    bool controlOnly = false;      // emit graph events only (e.g. mutation triggers)
    int pitchLen = 1;              // 1 = single fixed degree
    int degree = 0;
};

struct DroneConfig {
    enum class Mode : uint8_t { Tonic, TonicFifth, Triad, Pedal } mode = Mode::TonicFifth;
    FixedVector<int16_t, kMaxChord> pedal;   // degrees for Pedal mode
    int retriggerBars = 0;                    // 0 = hold
    bool followHarmony = true;
};

struct TintMelodyConfig {
    enum class Mode : uint8_t { Expand, Ascend, Descend, Toward, Sequence } mode = Mode::Expand;
    int center = 0;                           // scale degree
    int direction = 1;
    bool alternate = true;                    // alternate direction each phrase
    bool returnToCenter = true;
    FixedVector<uint8_t, 64> phraseLengths;   // default 1,2,3,4,5,6,7
    FixedVector<int16_t, kMaxSteps> sequence; // for Sequence mode
};

enum class RegisterPolicy : uint8_t { KeepPosition, Rest, ReflectPosition, OctaveFold };
enum class TintDuration : uint8_t { Source, OwnGate, UntilNext };
struct TintConfig {
    std::string sourceId;
    int sourceIndex = -1;                          // resolved at load
    FixedVector<int8_t, 16> positions;             // e.g. {−1} or {+1, −1}
    bool allowUnison = false;
    RegisterPolicy registerPolicy = RegisterPolicy::KeepPosition;
    int triadTonic = -1;                           // −1 = scene tonic
    PitchClassSet triad = PitchClassSet::of({0, 4, 7});  // relative to triadTonic
    bool extended = false;                          // allow non-traditional triads/OctaveFold
    int followEvery = 1;
    TintDuration duration = TintDuration::Source;
    int velocityPermille = 800;
    bool followPerformed = true;                    // sound together with the source
};

struct VoiceConfig {
    std::string id, name;
    VoiceUuid uuid = 0;
    EngineType engine = EngineType::Steps;
    uint8_t port = 0, channel = 0;                  // channel 0..15
    MusicalTime stepLen = noteValue(1, 16);
    int64_t rateNum = 1, rateDen = 1;
    int registerBase = 48;                          // tonic placed nearest this note
    int tonicOverride = -1;
    std::string scaleOverride;
    DegreeWeights weights{};
    MelodicConstraints constraints;
    RemapPolicy remap = RemapPolicy::Auto;
    int velLow = 70, velHigh = 100;
    int gatePermille = 500, gateVariation = 0;
    int swingPermille = 500;
    MusicalTime microOffset = 0;                    // ≥ 0
    bool mono = true;
    bool muted = false;
    MutationConfig mutation;
    ExplicitLayers explicitLayers;
    StepsConfig steps;
    TuringConfig turing;
    EuclidConfig euclid;
    DroneConfig drone;
    TintMelodyConfig melody;
    TintConfig tint;
};

struct TuringFlip { int64_t step; int bit; };

// Runtime state of one voice. Everything needed for exact continuation.
struct Voice {
    VoiceConfig cfg;
    int index = 0, topo = 0;
    VoiceClock clock;
    PatternMemory mem;
    HarmonicContext ctx;

    // play state
    int rpos = 0, ppos = 0, vpos = 0, apos = 0, prpos = 0;
    int64_t stepIndex = 0;                 // rhythm steps taken
    MusicalTime nextVoiceTime = 0;         // voice-time of next rhythm step
    MusicalTime lastStepMaster = -1;
    int64_t cycles = 0;
    int mutationsThisCycle = 0;
    int pendingMutations = 0;              // requested by graph / commands
    bool cycleWrapped = false;
    int prevPitch = -1, prevDir = 0, stepsSinceTonic = 0;

    // random streams (each with a stable identity)
    Rng rGen, rMutWhen, rMutWhat, rProb, rTuring;

    // Turing Machine
    uint64_t reg = 0, regInitial = 0;
    RingBuffer<TuringFlip, 64> flips;

    // Euclidean pending change (applied at cycle boundary)
    int pendingPulses = -1, pendingSteps = -1;

    // Tintinnabuli transformer
    uint32_t tintCount = 0, tintPosIdx = 0;
    int heldPitch = -1;                    // UntilNext / Drone single held note bookkeeping
    uint32_t heldToken = 0;

    // Drone
    FixedVector<int8_t, kMaxChord> droneHeld;
    FixedVector<uint32_t, kMaxChord> droneTokens;
    int32_t droneEpoch = 0;

    MusicalTime nextMasterTime() const {
        return nextVoiceTime == kNever ? kNever : clock.masterTimeOf(nextVoiceTime);
    }
};

// --- engine functions (engines.cpp) ---------------------------------------
void euclidPattern(int pulses, int steps, int rotation, FixedVector<uint8_t, kMaxSteps>& out);
// Tintinnabuli T-pitch: the |position|-th triad pitch above (+) or below (−) m.
// Returns −1 if none exists in 0..127.
int tintinnabuliPitch(int m, PitchClassSet triadAbsolute, int position, bool allowUnison);
int applyRegisterPolicy(int m, PitchClassSet triadAbs, int position, bool allowUnison, RegisterPolicy p,
                        int low, int high, bool extended);

void seedVoiceStreams(Voice& v, uint64_t sceneSeed);
void generatePattern(Voice& v, MusicalTime barLen);       // establishes pattern memory
void turingClock(Voice& v);                                // authentic: shift and write layers
void turingRotate(Voice& v, int steps);                    // rotate the register (shifts the loop's start)
void turingInvert(Voice& v);                               // invert every bit
bool mutateVoice(Voice& v);                                // one mutation event; true if changed
bool undoVoice(Voice& v);
void restoreVoiceOriginal(Voice& v);

} // namespace genseq
