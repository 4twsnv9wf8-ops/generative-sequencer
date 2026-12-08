// genseq — modulation sources, the modulation matrix, parameters and macros (ARCHITECTURE §10).
//
// Every source is a function of master time (and, for envelopes, of the last trigger), so a scene
// resumed anywhere finds its LFOs in phase and its random sources on the same values.
// Sources are fixed point: the sine is a rational approximation in integers, never std::sin.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "genseq/time.hpp"

namespace genseq {

constexpr int kMaxModSources = 16;
constexpr int kMaxModRoutes = 96;
constexpr int kMacroCount = 9;

// The Phase 4 macros, and two the Satie addendum adds for capabilities the others do not reach
// (its other character controls are names for existing ones: docs/SATIE.md).
enum class Macro : uint8_t { Memory, Density, Complexity, Evolution, Tension, Space, Motion, PhraseLength, Resolution };
const char* macroName(int k);
int macroIndex(std::string_view name);      // −1 if unknown

enum class ModShape : uint8_t {
    Sine, Triangle, RampUp, RampDown, Square,   // periodic, bipolar
    Stepped,                                    // a new random value each period (sample and hold)
    Smooth,                                     // random values joined smoothly
    Envelope,                                   // attack, hold, decay from a trigger; unipolar
    Drawn                                       // breakpoints over the period, joined by straight lines (docs/PULSE.md)
};
enum class EnvTrigger : uint8_t { Notes, Phrase, Period };
constexpr int kMaxDrawnPoints = 32;

struct ModSource {
    std::string id;
    ModShape shape = ModShape::Sine;
    MusicalTime period = 0;          // LFO and random period; Period-triggered envelope interval
    MusicalTime phase = 0;           // offset into the period
    // drawn: points in order of place, each at a place in the period (1/65536 of it, 0 … 65535) with a value
    // (−1000 … 1000); from the last back round to the first. Fixed storage: nothing allocated while playing.
    std::array<uint16_t, kMaxDrawnPoints> drawnAt{};
    std::array<int16_t, kMaxDrawnPoints> drawnValue{};
    uint8_t drawnCount = 0;
    uint64_t stream = 0;             // random sources: stream identity
    // envelope
    EnvTrigger trigger = EnvTrigger::Notes;
    std::string triggerVoiceId;
    int triggerVoice = -1;           // resolved at prepare
    MusicalTime attack = 0, hold = 0, decay = 0;
};

// The parameters modulation can reach.
enum class ParamId : uint8_t {
    Density,        // scales every trigger's probability (permille, 0 … 2000)
    Velocity,       // added to every velocity (−64 … 64)
    Gate,           // scales every note length (permille, 100 … 2000)
    Swing,          // permille, 500 … 750
    Humanize,       // scales the voice's humanisation (permille, 0 … 2000)
    RatchetProb,    // chance of a generated ratchet (permille)
    MutationProb,   // chance of a mutation when one is due (permille)
    TuringKnob,     // −1000 … 1000
    EuclidPulses,   // 0 … 32, at the end of a cycle
    Octave,         // −3 … 3, at the bar line; moves what sounds
    CpStrictness,   // 0 strict … 3 free, at the bar line
    CpChoice,       // counterpoint: best note (0) … weighted choice (1000)
    HarmonyTension, // scene: 0 … 1000, at each chord change
    HarmonyRate,    // scene: −1000 (half as often) … 1000 (twice as often), at each chord change
    DelayAware,     // how strongly a voice avoids predicted echoes (permille)
    EchoFeedback,   // an echo voice's velocity ratio between repeats (permille, 0 … 950)
    Gravity,        // a voice's Harmonic Gravity (permille, 0 … 1000), for its next choices
    HarmonyGravity, // scene: the harmony's Gravity, 0 … 1000, at each chord change
    Chromaticism,   // a voice's chromaticism (permille), for its next ornaments
    Development,    // a motif voice: chance a phrase is developed (permille), at the next phrase
    Silence,        // a motif voice: the silence after a phrase (permille of as written, 0 … 3000), at the next phrase
    OrnamentRate,   // a voice's ornament rate (permille), for its next notes
    OrnamentResolution, // how soon ornaments resolve: −4 (sooner) … 4 (later) steps along immediate, delayed, harmony, phrase, none
    MelodicResolution,  // a voice's pull to the tonic and other stable pitches the longer it is away (permille), for its next choices
    PhraseLength,   // a motif voice: −1000 (fragment, diminish) … 1000 (extend, augment), at the next phrase
    ChordTension,   // a chords voice: chance of an added seventh (permille), at the next chord
    HarmonicResolution, // scene: how strongly chords move to stable relationships and sevenths are let go (permille), at each chord change
    Count
};
enum class ApplyAt : uint8_t { Step, Bar, Pattern, Chord };
struct ParamDesc {
    ParamId id;
    const char* name;
    int lo, hi;
    ApplyAt at;
    bool scene;     // a scene parameter (the harmony), not a voice's
};
const ParamDesc& paramDesc(ParamId p);
bool parseParam(std::string_view name, ParamId& out);

// A matrix slot: source → parameter. Its contribution is value × depth × (range of the parameter).
struct ModRoute {
    int8_t source = 0;               // ≥ 0: a source; −1 − k: macro k
    ParamId dest = ParamId::Density;
    int8_t voice = -1;               // −1: every voice
    int32_t depthPermille = 0;       // −1000 … 1000 of the parameter's range
    std::string voiceId;             // as written
    bool fromMacroDefault = false;
    bool unipolar = false;           // a bipolar source swings 0 … 1 instead of −1 … 1
};

// A modulator on a macro: the macro moves around wherever the hand, the automation or the form sets it
// (docs/MACRO_MODULATION.md). Periodic and random shapes only; a function of master time, like the sources.
struct MacroMod {
    ModShape shape = ModShape::Sine;
    MusicalTime period = 0;          // 0 or depth 0: off
    int depthPermille = 0;           // −1000 … 1000: ±1000 swings the macro ±500 around where it is set
    bool active() const { return period > 0 && depthPermille != 0; }
};
// A macro modulator's contribution to macro k at t, in macro units (−500 … 500).
int macroModValue(const MacroMod& m, int k, MusicalTime t, uint64_t seed);

struct ModulationConfig {
    std::vector<ModSource> sources;
    std::vector<ModRoute> routes;
    std::array<int, kMacroCount> macros{500, 500, 500, 500, 500, 500, 500, 500, 500};   // 0 … 1000; 500 = as written
    std::array<bool, kMacroCount> macroCustom{};                              // own targets replace the factory mapping
    std::array<MacroMod, kMacroCount> macroMods{};                            // a modulator on each macro (off by default)
};

// The factory mapping of each macro: what it reaches in every voice and in the scene.
struct MacroTarget { ParamId param; int depthPermille; };
std::vector<MacroTarget> macroDefaults(int k);

// A source's value at t: −1000 … 1000 (envelopes 0 … 1000). lastTrigger < 0: never triggered.
int modSourceValue(const ModSource& s, MusicalTime t, uint64_t seed, MusicalTime lastTrigger);
// Integer sine of phase/65536 of a turn, −1000 … 1000 (rational approximation, error < 0.2%).
int fixedSine(int64_t phase16);
// A macro's value as a modulation source: −1000 … 1000 around its neutral middle.
inline int macroSourceValue(int macroPermille) { return (macroPermille - 500) * 2; }
// A route's contribution to its parameter, in the parameter's units.
inline int64_t modContribution(int sourceValue, int depthPermille, const ParamDesc& d) {
    return static_cast<int64_t>(sourceValue) * depthPermille * (d.hi - d.lo) / 1000000;
}

} // namespace genseq
