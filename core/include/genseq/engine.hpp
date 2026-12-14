// genseq — the engine: voice graph, render loop, commands (ARCHITECTURE §9, §13).
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "genseq/midi.hpp"
#include "genseq/modulation.hpp"
#include "genseq/voice.hpp"

namespace genseq {

constexpr int kMaxLineage = 8;
constexpr int kSmoothSegments = 32;   // smooth phasing: constant-rate segments per transition

enum class ConnKind : uint8_t { Mutate };       // tintinnabuli sources are declared in the voice
struct ConnectionConfig { std::string from, to; ConnKind kind = ConnKind::Mutate; };

// The external delay the music will be played through, so generators can leave room for its echoes.
struct DelayConfig {
    bool active = false;
    MusicalTime time = 0;            // between echoes (a note value, or ms at the scene tempo)
    int timeMs10 = 0;
    int feedbackPermille = 450;      // level of each echo relative to the one before
    int levelPermille = 600;         // level of the first echo
    int thresholdPermille = 50;      // echoes below this level are inaudible
    std::vector<std::string> voiceIds;   // voices sent to the delay (empty: all)
    uint32_t voiceMask = 0;          // resolved at prepare
};

// A MIDI controller stream driven by a modulation source or a macro (Phase 5).
enum class CcKind : uint8_t { Control, Control14, PitchBend, Pressure };
struct CcLaneConfig {
    CcKind kind = CcKind::Control;
    int cc = 1;                      // controller number (Control: 0–119; Control14: 0–31, with cc+32 as the fine part)
    int8_t source = 0;               // as in a modulation route: ≥ 0 a source, −1 − k macro k
    std::string voiceId;             // optional: the voice's port and channel, silent while it is muted
    int voice = -1;
    uint8_t port = 0, channel = 0;   // without a voice
    int lo = 0, hi = 127;            // output range (14-bit kinds: 0 … 16383)
    int rateHz = 30;                 // at most this many values per second
};

// Live MIDI input (Phase 5b) ---------------------------------------------------
// One message from a MIDI input, at the master time it arrived (the platform converts its timestamp).
struct InputEvent {
    MusicalTime time = 0;
    uint8_t port = 0, status = 0, d1 = 0, d2 = 0;
};
// What an incoming controller (or a learned one) moves.
enum class InputTarget : uint8_t {
    Macro,            // a macro, 0 … 1000
    HarmonyTension,   // live tension, 0 … 1000
    HarmonyRate,      // speed of harmonic change: ¼ … 4 (500 = as written)
    TuringKnob,       // a Turing voice's knob, −1000 … 1000
    Hold,             // ≥ 64 holds the current chord, < 64 lets the timeline go on (a sustain pedal)
    Gravity,          // Harmonic Gravity, 0 … 1000
    Chromaticism      // the scene's chromaticism, 0 … 1000
};
struct CcBindingConfig {
    int cc = 1;
    int8_t channel = -1, port = -1;  // −1 any
    InputTarget target = InputTarget::Macro;
    int8_t macro = 0;                // Macro
    std::string voiceId; int voice = -1;   // TuringKnob
    int lo = 0, hi = 1000;           // the target range the controller sweeps (in the target's units)
    bool pickup = true;              // soft takeover: nothing moves until the controller meets the current value
};
// A note on a pad or footswitch that performs an action.
enum class InputAction : uint8_t { Advance, Hold, Sustain, Resolve, Mutate, Undo, Capture };
struct NoteTriggerConfig {
    int note = 36;
    int8_t channel = -1, port = -1;
    InputAction action = InputAction::Advance;
    std::string voiceId; int voice = -1;   // Mutate, Undo, Capture
    int32_t quantize = 1;            // HarmonyQuantize, for harmonic actions (default the bar)
};
// Harmony from what is played: chords (detected and chosen at the next quantise point) or the key.
struct InputHarmonyConfig {
    bool active = false;
    enum class Mode : uint8_t { Chord, Key } mode = Mode::Chord;
    int8_t channel = -1, port = -1;
    int low = 0, high = 127;         // only notes in this range (a keyboard split)
    int32_t quantize = 1;            // HarmonyQuantize (default the bar)
    int gatherMs = 40;               // a chord's notes arriving this close together count as one chord
    bool holdTimeline = true;        // chord mode: the harmony timeline waits after a played chord
    bool detectScale = true;         // key mode: major or minor from the chord's third
    MusicalTime gather = 0;          // resolved at prepare
};
struct InputConfig {
    InputHarmonyConfig harmony;
    std::vector<CcBindingConfig> cc;
    std::vector<NoteTriggerConfig> notes;
};

// Harmonic Gravity (docs/SATIE.md): the strength of tonal attraction, independent of tension,
// resolution and chromaticism. amount −1: off (the scene behaves exactly as without it).
struct GravityConfig {
    int amountPermille = -1;
    uint8_t anchor = 0;               // 0 the key's tonic, 1 the current chord's root, 2 anchorPc
    int8_t anchorPc = -1;
    int pullPermille = 500;           // return grows more likely the longer a line stays away
    int harmonyPermille = -1;         // the harmony's own; −1 the same as amount
    uint16_t stableMask = 0;          // extensions heard as stable (gravity.stable)
};
// Contextual chromaticism, scene-wide (docs/SATIE.md).
struct ChromaticConfig {
    int amountPermille = 0;           // chance a chromatic form is used where one exists (0: the scale only)
    int budgetPermille = -1;          // the ensemble tension budget (−1: none)
};

// Long-form development (docs/FORM.md): the piece as a series of sections, each a number of bars,
// moving the macros toward its own values, bringing voices in or out, and perhaps changing key.
struct FormSection {
    std::string name;
    int bars = 8;
    std::array<int16_t, kMacroCount> macros = [] { std::array<int16_t, kMacroCount> a{}; a.fill(-1); return a; }();   // −1: left as it is
    int rampBars = -1;                       // bars to reach the section's values (−1: the whole section; 0: at once)
    std::vector<std::string> muteIds, unmuteIds;
    FixedVector<int8_t, kMaxVoices> mute, unmute;   // resolved at prepare
    int tonic = -1, scale = -1;              // a key change at the section's start (−1: none)
};
struct FormConfig {
    std::vector<FormSection> sections;
    enum class End : uint8_t { Loop, Hold, Stop } end = End::Loop;   // after the last section: again, stay, or fall silent
    bool active() const { return !sections.empty(); }
};

// Automation (docs/AUTOMATION.md): a macro's movements over a number of bars, played in a loop.
// Recorded live from the hand (screen or controller), or written in the scene.
constexpr int kAutoPoints = 256;
struct AutoPoint { MusicalTime at = 0; int16_t value = 0; };   // ticks from the loop's start; 0 … 1000
struct AutomationLaneConfig {
    int macro = 0;
    int bars = 4;
    std::vector<AutoPoint> points;           // in time order; the first at 0
};

struct SceneConfig {
    int schemaVersion = 1;
    std::string name;
    uint64_t seed = 1;
    double bpm = 100.0;
    int beatsPerBar = 4;                    // the meter's count …
    int beatUnit = 4;                       // … of quarters (4) or eighths (8): 6/8 is {6, 8}
    MusicalTime barTime() const { return kQuarter * 4 / (beatUnit == 8 ? 8 : 4) * (beatsPerBar < 1 ? 1 : beatsPerBar); }
    bool sameMeter(const SceneConfig& o) const { return beatsPerBar == o.beatsPerBar && beatUnit == o.beatUnit; }
    int tonic = 0;
    std::string scale = "major";
    std::array<OverlapPolicy, kMaxPortsMidi> overlap{};    // default Retrigger
    std::vector<VoiceConfig> voices;
    std::vector<ConnectionConfig> connections;
    HarmonyConfig harmony;                                   // the harmonic timeline (Phase 3)
    uint64_t keyHash = 0;                                    // what was written of the key and harmony (an edit keeps them live when unchanged)
    int8_t chordFollow = 1;                                  // default for voices (ChordFollow): the chord root
    ModulationConfig mod;                                    // sources, routes and macros (Phase 4)
    DelayConfig delay;                                       // the delay unit after the sequencer (Phase 4)
    std::vector<CcLaneConfig> cc;                            // controller output (Phase 5)
    int ccPortRate = 500;                                    // at most this many controller messages per second per port
    InputConfig input;                                       // live MIDI input (Phase 5b)
    GravityConfig gravity;                                   // Harmonic Gravity (Satie addendum)
    struct Take { int voice = -1; MusicalTime period = 0; std::vector<TakeNote> notes; };
    std::vector<Take> takes;                                 // takes written in the scene: each voice plays its own from the start
    ChromaticConfig chromatic;                               // contextual chromaticism (Satie addendum)
    FormConfig form;                                         // long-form development
    std::vector<AutomationLaneConfig> automation;            // macro lanes that loop (docs/AUTOMATION.md)
};

// What a dependent voice sees from its source (§9).
struct VoiceEvent {
    MusicalTime time = 0;        // logical
    MusicalTime perfTime = 0;    // performed (after swing / micro-offset)
    MusicalTime offTime = 0;     // performed note-off, or kNever (held)
    int16_t pitch = 0;
    uint8_t velocity = 0;
    int8_t voice = -1;
    uint8_t lineage = 0;
    uint8_t flags = 0;           // kEvPhraseStart
};
constexpr uint8_t kEvPhraseStart = 1;   // first note of an M-phrase (or of the source's pitch cycle)
constexpr uint8_t kEvRest = 2;          // a rhythmic event that did not sound (pitch −1)
constexpr uint8_t kEvEcho = 4;          // a MIDI echo: other transformers ignore it
constexpr uint8_t kEvRelease = 8;       // a live note ended (pitch as published); transformers holding an answer release it

enum class CommandType : uint8_t {
    MutateNow, Undo, RestoreOriginal, Capture, Recall, SetMute, SetLayerLock, SetStepLock,
    SetHarmony, SetTuringKnob, SetTuringBitLock, SetEuclidPulses, TuringRotate, TuringInvert, Panic,
    // live harmony (Phase 3.1): see the helpers below
    HarmonyAdvance, HarmonySelect, HarmonyHold, HarmonyResume, HarmonyResolve, HarmonyTension, HarmonyRate,
    SetChordFollow,
    SetMacro,         // a = macro (Macro), b = value 0 … 1000
    LearnCc,          // a = InputTarget, b = macro or voice, c = 1 cancels: the next incoming controller is bound to it
    ClearCc,          // a = InputTarget, b = macro or voice: remove its bindings
    BeginTransition,  // start the transition made ready by prepareTransition
    SetGravity,       // a = 0 … 1000, or −1 for the scene's
    SetChromaticism,  // a = 0 … 1000, or −1 for the scene's
    SetTensionBudget, // a = 0 … 1000, −1 the scene's, −2 none
    SetMotifLock,     // a motif voice: a = 1 locked (never developed), 0 free
    SetResolution,    // a = part (0 melodic, 1 harmonic, 2 ornamental), b = permille or −1 the scene's; voice −1 every voice
    Take,             // a > 0: loop the last a bars the voice sounded, from the next bar line; 0 release; −1 play the kept take again
    OrnamentCommit,   // a = 1: write the ornaments last heard into the pattern; 0: remove written ones (a snapshot is taken first)
    Markov,           // a = MarkovOp; b, c as below
    FormGoto,         // a = section (0-based): it begins at the next bar line (−1: the next section)
    AutoRecord,       // a = macro (−1: every macro), b = bars: record the hand's moves from the next bar line, then loop them
    AutoLane,         // a = macro (−1: every macro), b = AutoOp
    RecordPattern,    // a = source voice (−1 the voice itself), b = bars: what it sounded, quantised to the voice's steps, as its pattern
    MacroMod,         // a = macro (−1: every macro), b = shape | (depth + 1000) << 8, c = period in 1/96 of a quarter (0: off)
    SetVoicePerf,     // a voice's performance value, beneath its modulation: a = VoicePerf, b = value
    Vary,             // a = packVary(spec, when), b = intensity, c = amount (docs/VARIATION.md)
    VaryMemory,       // a = VaryMemOp, b = slot or on/off, c = VaryWhen (undo, redo, original, recall)
    PhaseControl      // a = PhaseOp, b = value (docs/DIRECTION.md §2.2: a phasing voice directed live)
};
// The performance values a voice can be set to live (the ranges are the modulation's).
enum class VoicePerf : int32_t {
    Density = 0,      // 0 … 2000 permille of its triggers (1000 as written)
    Octave = 1,       // −3 … 3
    Velocity = 2,     // −64 … 64 added
    Length = 3,       // 100 … 2000 permille of each note's length
    Swing = 4,        // 500 … 750
    Channel = 5,      // the MIDI channel it plays on, 0 … 15 (its sounding notes end on the old one first)
    Gate = 6          // 0 as written, else 50 … 1500 per mille of each note's value sounds (VoiceConfig::noteGate)
};
// What a Markov command does.
enum class MarkovOp : int32_t {
    Forget = 0,       // back to what the scene taught it (written phrases, a MIDI file)
    Clear = 1,        // forget everything, the scene's material included
    Learn = 2,        // b = voice, c = bars: learn what that voice sounded in the last c bars, now
    Listen = 3        // b = 1: keep learning from the scene's source voice from now on; 0: stop
};
// When a harmonic command takes effect.
enum class HarmonyQuantize : int32_t {
    Now = 0,        // at once
    Bar = 1,        // the next bar line
    Beat = 2,       // the next beat
    Chord = 3,      // when the current chord would have changed anyway (else the next bar)
    Phrase = 4      // the next phrase boundary (harmony.phrase bars, default 4)
};
// How a voice follows the harmony.
enum class ChordFollow : int8_t {
    Auto = -1,      // the scene's default
    Key = 0,        // key and scale changes only; the chord is ignored
    Root = 1,       // move with the chord root
    Tones = 2,      // move with the root and favour chord tones
    Fixed = 3       // ignore the harmony entirely: the voice keeps its own tonal centre and scale
};
struct Command {
    CommandType type;
    int8_t voice = -1;
    int32_t a = 0, b = 0, c = 0;   // meaning depends on type (see Engine::apply)
};

// Building commands for the interface. All harmonic actions are quantised; tension and rate act at once.
inline Command cmdSetKey(int tonicPc, int scaleIndex, HarmonyQuantize q) { return {CommandType::SetHarmony, -1, tonicPc, scaleIndex, static_cast<int32_t>(q)}; }
inline Command cmdHarmonyAdvance(HarmonyQuantize q) { return {CommandType::HarmonyAdvance, -1, 0, 0, static_cast<int32_t>(q)}; }
inline Command cmdHarmonyHold(HarmonyQuantize q) { return {CommandType::HarmonyHold, -1, 0, 0, static_cast<int32_t>(q)}; }
inline Command cmdHarmonyResume(HarmonyQuantize q) { return {CommandType::HarmonyResume, -1, 0, 0, static_cast<int32_t>(q)}; }
inline Command cmdHarmonyResolve(HarmonyQuantize q) { return {CommandType::HarmonyResolve, -1, 0, 0, static_cast<int32_t>(q)}; }
// 0 = resolution … 1 = tension; a negative value returns to the scene's own tension.
inline Command cmdChromaticism(double x) { return {CommandType::SetChromaticism, -1, x < 0 ? -1 : static_cast<int32_t>(x * 1000 + 0.5), 0, 0}; }
inline Command cmdTensionBudget(double x) { return {CommandType::SetTensionBudget, -1, x < 0 ? static_cast<int32_t>(x <= -2 ? -2 : -1) : static_cast<int32_t>(x * 1000 + 0.5), 0, 0}; }
inline Command cmdGravity(double g) { return {CommandType::SetGravity, -1, g < 0 ? -1 : static_cast<int32_t>(g * 1000 + 0.5), 0, 0}; }
inline Command cmdHarmonyTension(double t) { return {CommandType::HarmonyTension, -1, t < 0 ? -1 : static_cast<int32_t>(t * 1000 + 0.5), 0, 0}; }
// 1 = as written, 2 = twice as often, 0.5 = half as often (0.125 … 8).
inline Command cmdHarmonyRate(double r) { return {CommandType::HarmonyRate, -1, static_cast<int32_t>(r * 1000 + 0.5), 0, 0}; }
// A motif voice: lock its motif (stated as it stands), or free it; return to the original at the next phrase.
inline Command cmdMotifLock(int voice, bool on) { return {CommandType::SetMotifLock, static_cast<int8_t>(voice), on ? 1 : 0, 0, 0}; }
// Resolution, one part at a time (the Resolution macro moves all three around these values).
enum class ResolutionPart : int32_t { Melodic, Harmonic, Ornamental };
inline Command cmdResolution(ResolutionPart p, double value, int voice = -1) {
    return {CommandType::SetResolution, static_cast<int8_t>(voice), static_cast<int32_t>(p), value < 0 ? -1 : static_cast<int32_t>(value * 1000 + 0.5), 0};
}
// Capture a take: the last `bars` bars the voice sounded, exactly, looped in its place from the next bar
// line (the voice's own generation runs on silently). 0 releases it; −1 plays the kept take again.
inline Command cmdVary(int voice, const VarySpec& s, VaryWhen w) { return {CommandType::Vary, static_cast<int8_t>(voice), packVary(s, w), s.intensity, 0}; }
// Directing a phasing voice. Go: transitions follow by themselves; Hold: it stays where it is (mid-way included);
// Forward / Back: one transition ahead or behind, then it holds; Return: back into alignment (a glide when
// continuous, at once when discrete); Mode: b = 0 continuous, 1 discrete; Transition / HoldTime: b in 1/96 of a
// quarter; Reverse: the other direction.
enum class PhaseOp : int32_t { Go = 0, Hold, Forward, Back, Return, Mode, Transition, HoldTime, Reverse, Target };   // Target: value in 1/1000 step

inline Command cmdVaryMemory(int voice, VaryMemOp op, int b = 0, VaryWhen w = VaryWhen::Step) {
    return {CommandType::VaryMemory, static_cast<int8_t>(voice), static_cast<int32_t>(op), b, static_cast<int32_t>(w)};
}
inline Command cmdTake(int voice, int bars) { return {CommandType::Take, static_cast<int8_t>(voice), bars, 0, 0}; }
inline Command cmdOrnamentCommit(int voice, bool commit) { return {CommandType::OrnamentCommit, static_cast<int8_t>(voice), commit ? 1 : 0, 0, 0}; }
inline Command cmdMarkov(int voice, MarkovOp op, int b = 0, int c = 0) { return {CommandType::Markov, static_cast<int8_t>(voice), static_cast<int32_t>(op), b, c}; }
// Record into pattern memory: the last `bars` bars that `source` sounded (−1: the voice itself, e.g. a take
// or what a live voice played) become this voice's pattern, quantised to its steps. Undo brings back the old one.
inline Command cmdRecordPattern(int voice, int source, int bars) { return {CommandType::RecordPattern, static_cast<int8_t>(voice), source, bars, 0}; }
// Long form: go to a section at the next bar line (−1: the next one).
inline Command cmdFormGoto(int section) { return {CommandType::FormGoto, -1, section, 0, 0}; }
// Automation: record a macro (or every macro: −1) for some bars from the next bar line; afterwards the
// moves loop. A recording in which the hand did not move the macro leaves its lane as it was.
inline Command cmdAutoRecord(int macro, int bars) { return {CommandType::AutoRecord, -1, macro, bars, 0}; }
enum class AutoOp : int32_t { Stop = 0, Play = 1, Clear = 2 };
inline Command cmdAutoLane(int macro, AutoOp op) { return {CommandType::AutoLane, -1, macro, static_cast<int32_t>(op), 0}; }
// A modulator on a macro (−1: every macro): shape, period, depth −1 … 1 (±1 swings it ±0.5). Period 0 or depth 0: off.
constexpr MusicalTime kMacroModUnit = kQuarter / 96;
inline Command cmdMacroMod(int macro, ModShape shape, MusicalTime period, double depth) {
    const int d = static_cast<int>(std::clamp(depth, -1.0, 1.0) * 1000 + (depth < 0 ? -0.5 : 0.5));
    return {CommandType::MacroMod, -1, macro, static_cast<int32_t>(shape) | (d + 1000) << 8, static_cast<int32_t>(std::clamp<MusicalTime>(period / kMacroModUnit, 0, 1 << 30))};
}
inline Command cmdVoicePerf(int voice, VoicePerf p, int value) { return {CommandType::SetVoicePerf, static_cast<int8_t>(voice), static_cast<int32_t>(p), value, 0}; }
inline Command cmdMotifReturn(int voice) { return {CommandType::RestoreOriginal, static_cast<int8_t>(voice), 0, 0, 0}; }
inline Command cmdChordFollow(int voice, ChordFollow f) { return {CommandType::SetChordFollow, static_cast<int8_t>(voice), static_cast<int32_t>(f), 0, 0}; }
// A macro, 0 … 1 (0.5 = the scene as written).
inline Command cmdSetMacro(Macro m, double value) { return {CommandType::SetMacro, -1, static_cast<int32_t>(m), static_cast<int32_t>(value * 1000 + 0.5), 0}; }
// Bind the next controller that moves to a target (voice: the Turing voice for TuringKnob).
inline Command cmdLearnCc(InputTarget t, int macroOrVoice = 0) { return {CommandType::LearnCc, -1, static_cast<int32_t>(t), macroOrVoice, 0}; }
inline Command cmdBeginTransition() { return {CommandType::BeginTransition, -1, 0, 0, 0}; }
inline Command cmdLearnCancel() { return {CommandType::LearnCc, -1, 0, 0, 1}; }
inline Command cmdClearCc(InputTarget t, int macroOrVoice = 0) { return {CommandType::ClearCc, -1, static_cast<int32_t>(t), macroOrVoice, 0}; }
// A chord symbol such as "IV", "ii7", "bVII", "V7"; false if it cannot be read.
bool cmdHarmonySelect(std::string_view symbol, HarmonyQuantize q, Command& out);

// A harmonic action waiting for its time.
struct HarmonyAction {
    MusicalTime at = 0;
    CommandType kind = CommandType::HarmonyAdvance;
    int32_t a = 0, b = 0;
    bool fromInput = false;          // made by the input harmony: a newer played chord replaces it
    bool operator==(const HarmonyAction&) const = default;
};

// Lock-free single-producer/single-consumer queue (interface → render thread).
template <typename T, std::size_t N>
class SpscQueue {
public:
    bool push(const T& v) {
        auto h = head_.load(std::memory_order_relaxed), n = (h + 1) % N;
        if (n == tail_.load(std::memory_order_acquire)) return false;
        buf_[h] = v;
        head_.store(n, std::memory_order_release);
        return true;
    }
    bool pop(T& v) {
        auto t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;
        v = buf_[t];
        tail_.store((t + 1) % N, std::memory_order_release);
        return true;
    }
private:
    std::array<T, N> buf_{};
    std::atomic<std::size_t> head_{0}, tail_{0};
};

// A move from the scene playing to another (Phase 5c; ARCHITECTURE §14.4).
struct TransitionConfig {
    int32_t quantize = 1;            // HarmonyQuantize: when it begins (default the next bar)
    int alignBars = 0;               // > 0: begin on a multiple of this many bars instead (4, 8)
    int bars = 4;                    // its length (0: switch at once)
    int switchPermille = 500;        // where in it the scenes change places (rounded down to a bar)
    enum class Curve : uint8_t { Linear, Smooth } curve = Curve::Smooth;
    int formSection = 0;             // where the target's form starts at the switch; −1: stays in the section
                                     // playing, at its place in it (an edit to the scene, not a new scene)
    bool harmonyInPlace = false;     // an edit of the written chords (docs/SECTION_HARMONY.md, D3): with a progression
                                     // in both, in the same key, it goes on from the chord it is at, not its first
};

struct EngineAccess;   // serialization (scene.cpp)

// The voices in play, by index: pointers into a pool, so a transition rearranges them without copying.
struct VoiceTable {
    std::array<Voice*, kMaxVoices> slot{};
    Voice& operator[](std::size_t i) { return *slot[i]; }
    const Voice& operator[](std::size_t i) const { return *slot[i]; }
};

class Engine {
public:
    Engine();
    ~Engine();
    // Non-real-time: builds all voices and generates initial patterns.
    bool prepare(const SceneConfig& scene, std::string* error = nullptr);
    // Transport start from t = 0 (re-applies scene start state).
    void start();
    // Real-time thread, before this engine takes over from `old` (a scene loaded while stopped, or another
    // meter): each Markov voice taught the same material as one of the same id in `old` keeps what that one
    // learned by listening.
    void inherit(const Engine& old);
    // Real-time thread, before a transition begins: the macros the hand holds (bit k: macro k) stay where they are
    // through it rather than going to the target scene's values.
    void keepMacros(uint16_t mask) { txKeep_ = mask; }
    // Render all events with performed time < t1. Real-time safe.
    void render(MusicalTime t1, OutBuffer& out);
    // What is already scheduled before t1, without generating anything more: for a scene ending at a bar line,
    // its last notes (humanised late, or echoes) out, and nothing of the bar after it.
    void drain(MusicalTime t1, OutBuffer& out);
    // Stop: releases every owned note at the current time.
    void stop(OutBuffer& out);
    void panic(OutBuffer& out);
    // Apply a command at the current time (call from the render thread).
    void apply(const Command& c, OutBuffer& out);
    // A phrase handed in for a voice (the real-time thread, or with none running): kept as the voice's incoming
    // material, adopted by a VaryMemory Phrase command. landPending: a request waiting lands now (stopped).
    bool stagePhrase(int voice, const Pattern& p);
    // The chords a voice follows (or holds, for others to follow): at once, or (withPending) with the phrase waiting
    // to land, if one is.
    bool setChordTrack(int voice, const Pattern::ChordTrack& t, bool withPending);
    void landPending(int voice);
    // The phrase waiting on a voice goes on from the step the one before had reached (modulo its length), rather
    // than from its beginning: a change heard on the beat without moving the line against the bar.
    void setPhraseInPlace(int voice, bool on);
    SpscQueue<Command, 1024>& commands() { return queue_; }
    // Live MIDI input: the platform pushes messages here (from its MIDI thread); render reads them.
    SpscQueue<InputEvent, 1024>& input() { return inputQ_; }
    // Controller bindings as they stand (written in the scene, then learned), and whether learning.
    struct CcBinding {
        uint8_t cc; int8_t channel, port; InputTarget target; int8_t arg; int lo, hi; bool pickup, caught; int last;
        bool operator==(const CcBinding&) const = default;
    };
    const FixedVector<CcBinding, 32>& ccBindings() const { return binds_; }
    bool learning() const { return learn_.active; }
    void drainCommands(OutBuffer& out);
    // Scene transitions. Not real-time: builds the target scene beside the one playing (refused while
    // a transition is under way, or if the target changes the meter). Then cmdBeginTransition starts it.
    bool prepareTransition(const SceneConfig& target, const TransitionConfig& tc, std::string* error = nullptr);
    bool transitionReady() const { return next_ && txPhase_.load(std::memory_order_acquire) == 0; }
    // 0 none, 1 waiting to begin, 2 fading out / interpolating, 3 switched, fading in.
    int transitionPhase() const { return txPhase_.load(std::memory_order_relaxed); }
    uint32_t adoptions() const { return adoptions_; }   // scenes a transition has switched to (real-time thread)
    MusicalTime transitionStart() const { return txT0_; }
    MusicalTime transitionSwitch() const { return txTs_; }
    MusicalTime transitionEnd() const { return txT1_; }
    // The voice an output event belongs to, also for notes of a voice that left in a transition.
    const VoiceConfig* eventVoice(int v) const;

    MusicalTime now() const { return now_; }
    MusicalTime barLength() const { return barLen_; }
    int voiceCount() const { return nVoices_; }
    const Voice& voice(int i) const { return (*voices_)[static_cast<std::size_t>(i)]; }
    int voiceIndex(std::string_view id) const;
    const HarmonicContext& harmony() const { return global_; }
    const HarmonyState& harmonyState() const { return hstate_; }
    std::size_t pendingHarmonyActions() const { return hactions_.size(); }
    const SceneConfig& scene() const { return scene_; }
    const NoteOwnership& ownership() const { return owners_; }
    std::size_t pendingCount() const { return heap_.size(); }
    const std::array<int, kMaxVoices>& topoOrder() const { return topo_; }
    // Every note is scheduled this much after its musical time, so humanised notes can also be early.
    // Zero unless a voice humanises timing. The platform layer (and the render tool) subtract it.
    MusicalTime outputLatency() const { return latency_; }
    // Modulation: macro values (0 … 1000), and the routes the strictness guard refused (one line each).
    // macro(): where the hand, the automation or the form set it; macroLive(): with its modulator, as the music hears it now.
    int macro(Macro m) const { return macros_[static_cast<std::size_t>(m)]; }
    int macroLive(Macro m) const { return macroAt(static_cast<int>(m), now_); }
    int macroLive(Macro m, MusicalTime t) const { return macroAt(static_cast<int>(m), t); }
    const MacroMod& macroMod(Macro m) const { return macroMod_[static_cast<std::size_t>(m)]; }
    // Long-form position: the section playing (−1 none / not started), the bar within it, and whether the form has ended.
    struct FormPosition { int section = -1; int bar = 0; int passes = 0; bool ended = false; };
    FormPosition formPosition() const;
    // Automation: each macro's lane. Empty, armed (recording from the next bar line), recording, playing, or
    // stopped (kept, not playing). `held`: a hand has taken the macro until the loop starts again.
    enum class AutoState : uint8_t { Empty, Armed, Recording, Playing, Stopped };
    struct AutoInfo { AutoState state = AutoState::Empty; int points = 0; MusicalTime length = 0, position = 0; bool held = false; int lo = 0, hi = 0; };   // lo, hi: the lane's range
    AutoInfo automation(Macro m) const;
    // Harmonic Gravity in force for the scene (live, else as written): 0 … 1000, −1 off.
    int gravity() const { return sceneGravity(); }
    int chromaticism() const { return sceneChromatic(); }
    int tensionBudget() const { return budgetLive_ == -1 ? scene_.chromatic.budgetPermille : (budgetLive_ == -2 ? -1 : budgetLive_); }
    int tensionUsed() const { return ornUsed_; }
    // Where the long form is taking a macro in the current section (0 … 1000), or −1: the form is not moving it
    // (no section, the section leaves it alone, it has arrived, or a hand has taken it).
    int formTarget(Macro m) const;
    const std::vector<std::string>& guardLog() const { return guardLog_; }
    // A source's current value (−1000 … 1000), for display.
    int modSourceNow(int source) const { return sourceValue(static_cast<int8_t>(source), now_); }
    // The occupancy map: predicted echo energy (velocity × level) and pitch classes in [t0, t1).
    struct Occupancy { int energy = 0; uint16_t pcs = 0; };
    Occupancy occupancy(MusicalTime t0, MusicalTime t1) const;
    static constexpr int kOccSlots = 2048;                 // 128 quarter notes of look-ahead and history
    static constexpr MusicalTime kOccSlot = kQuarter / 16;

private:
    friend struct EngineAccess;
    void stepVoice(Voice& v, MusicalTime t);
    int chordTrackShift(const Pattern& p, MusicalTime t) const;   // degrees the chord track moves the pitches now
    void landVariation(Voice& v, MusicalTime t);                          // a variation (or a recall) whose moment has come
    void runTransformer(Voice& v);
    void counterpointInput(Voice& v);
    uint32_t schedule(Voice& v, int pitch, int vel, MusicalTime on, MusicalTime off);
    void release(const Voice& v, int pitch, uint32_t token, MusicalTime t);
    void flushVoice(Voice& v, OutBuffer& out);
    void applyHarmony(const HarmonicContext& h, MusicalTime t);
    void updateDrone(Voice& v, MusicalTime t);
    HarmonicContext voiceContext(const VoiceConfig& c) const;
    // Phase 2
    MusicalTime voiceNext(const Voice& v) const;           // next master time this voice acts
    static MusicalTime takeNextTime(const Voice& v);
    void takeEmitDue(Voice& v, MusicalTime t);
    void deriveCanonPattern(Voice& v);                     // canon, Pattern mode
    void canonInput(Voice& v);                             // canon, Events mode: read source events
    void coincideInput(Voice& v, MusicalTime t);           // coincidence: a note where its two sources meet
    void canonEmit(Voice& v, const VoiceEventLite& e);
    void canonEmitDue(Voice& v, MusicalTime t);
    void phasingInit(Voice& v);
    void phasingBoundary(Voice& v, MusicalTime t);
    void phaseControl(Voice& v, PhaseOp op, int32_t value, MusicalTime t);
public:
    // How far a phasing voice is from its unphased self, in its own steps (+ ahead).
    double phaseOffsetSteps(const Voice& v) const;
private:
    MusicalTime smoothSegment(Voice& v, int k);
    // Phase 3
    void refreshHarmonyPattern(Voice& v);                  // chords / chord drones: voice the current chord
    void harmonyChange(MusicalTime t, bool advance);       // move to the next (or the chosen) chord at t
    void runHarmonyAction(const HarmonyAction& a, MusicalTime t);
    MusicalTime quantizeTime(int32_t q) const;
    void applyFollow(VoiceConfig& c, int mode) const;
    // Phase 4
    bool buildModulation(std::string* error);
    int sourceValue(int8_t source, MusicalTime t) const;
    void modulate(Voice& v, MusicalTime t);
    int64_t sceneMod(ParamId p, MusicalTime t) const;
    void modTriggers();
    void echoInput(Voice& v);
    void occAdd(MusicalTime t, int energy, int pitch);
    void occAdvance(MusicalTime t);
    void predictEchoes(const Voice& v, int pitch, int vel, MusicalTime on);
    void runCc(MusicalTime t);
    MusicalTime ccNext() const;
    // Phase 5c
    int txProgress(MusicalTime t, MusicalTime a, MusicalTime b) const;   // 0 … 1000 along the curve
    void txUpdate(Voice& v, MusicalTime t);
    void txBegin(MusicalTime t);
    void txAdopt(MusicalTime t, bool sideEffects);
    void txSwitchVoice(Voice& v, MusicalTime t, bool sideEffects);
    void txFinish();
    void txComplete();                       // Stop or Play during a transition: the target takes over now
    // Phase 5b
    void processInput(MusicalTime t, OutBuffer& out);
    void liveNote(Voice& v, const InputEvent& e, bool on, MusicalTime t);
    void inputHarmony(const InputEvent& e, bool on, MusicalTime t);
    void inputCc(const InputEvent& e);
    void inputTrigger(const NoteTriggerConfig& n, bool on, OutBuffer& out);
    int targetValue(InputTarget t, int arg) const;
    void setTarget(InputTarget t, int arg, int value);

    SceneConfig scene_;
    std::unique_ptr<std::array<Voice, kMaxVoices>> pool_;   // the voices' storage
    std::unique_ptr<std::array<Voice, kMaxVoices>> pool2_;  // more, for a transition (made when first needed)
    std::unique_ptr<VoiceTable> voices_;
    std::unique_ptr<VarState> varKeep_;                    // carries a varied voice through Stop then Play (allocated at prepare)
    std::unique_ptr<MarkovModel> mkKeep_;                 // carries what a Markov voice heard through Stop then Play (allocated at prepare)
    int nVoices_ = 0;
    std::array<int, kMaxVoices> topo_{};                    // evaluation order
    std::array<FixedVector<int8_t, kMaxVoices>, kMaxVoices> mutateTargets_{};
    HarmonicContext global_;
    HarmonyState hstate_;
    Rng hrng_;
    FixedVector<HarmonyAction, 16> hactions_;              // quantised harmonic commands, in arrival order
    MusicalTime now_ = 0;
    MusicalTime latency_ = 0;                              // the largest humanised timing deviation
    struct RouteRT { int8_t source; ParamId dest; int32_t depth; bool unipolar; };
    int routeValue(const RouteRT& r, MusicalTime t) const;
    FixedVector<RouteRT, kMaxModRoutes> routes_;
    std::array<FixedVector<uint8_t, kMaxModRoutes>, kMaxVoices> voiceRoutes_{};
    FixedVector<uint8_t, kMaxModRoutes> sceneRoutes_;
    std::array<int, kMacroCount> macros_{};
    std::array<MacroMod, kMacroCount> macroMod_{}, txModB_{};
    int macroAt(int k, MusicalTime t) const;
    // Long-form development: the section playing, where it began, the macros as they were then, the macros
    // a hand has moved since (the form lets go of them until the next section), and when the next begins.
    int formSec_ = -1, formPasses_ = 0;
    MusicalTime formT0_ = 0, formNext_ = kNever;
    std::array<int, kMacroCount> formA_{};
    uint16_t formFree_ = 0;
    bool formEnded_ = false;
    void formEnter(MusicalTime t, OutBuffer& out);
    void formMacros(MusicalTime t);
    struct AutoLaneRT {
        FixedVector<AutoPoint, kAutoPoints> pts, rec;      // the lane, and a recording under way
        AutoState state = AutoState::Empty, before = AutoState::Empty;   // before: the state a recording returns to
        MusicalTime len = 0, t0 = 0;                       // loop length; where the loop began
        MusicalTime recT0 = 0, recLen = 0, next = kNever;  // recording window; the lane's next change
        int64_t loop = -1;                                 // the loop playing (held ends when it changes)
        MusicalTime gap = 0;                               // the smallest spacing kept while recording
        int16_t cur = 0;                                   // a playing lane's value
        bool held = false, moved = false;
    };
    std::array<AutoLaneRT, kMacroCount> auto_{};
    FixedVector<uint32_t, 2048> flushDropped_;             // flushVoice's scratch
    FixedVector<PendingEvent, 2048> flushOffs_;
    MusicalTime autoNext_ = kNever;
    void autoReset(MusicalTime t0);                         // the scene's written lanes, their loops from t0
    void autoStep(MusicalTime t);                          // recordings begin and end, lanes play
    void autoHand(int k, int value, MusicalTime t);        // a hand moved macro k
    void autoPlace(AutoLaneRT& l, MusicalTime t);           // a playing lane: its value at t and its next change
    int gravityLive_ = -1;                          // live Harmonic Gravity; −1: the scene's
    int harmonicResLive_ = -1;                      // live harmonic resolution; −1: the scene's
    std::array<std::array<int, 2>, kMaxVoices> resLive_ = [] { std::array<std::array<int, 2>, kMaxVoices> a{}; for (auto& x : a) x = {-1, -1}; return a; }();
                                                    // per voice: live melodic and ornamental resolution (permille); −1 the scene's
    void applyResolutionLive(Voice& v);
    int sceneGravity() const { return gravityLive_ >= 0 ? gravityLive_ : scene_.gravity.amountPermille; }
    void voiceGravity(Voice& v, const int64_t* modSum) const;
    int chromaticLive_ = -1;                        // live chromaticism; −1: the scene's
    int budgetLive_ = -1;                           // live tension budget; −1 the scene's, −2 none
    int ornUsed_ = 0;                               // the ensemble's outstanding tension (see ornTension)
    MusicalTime ornUsedAt_ = 0;
    int sceneChromatic() const { return chromaticLive_ >= 0 ? chromaticLive_ : scene_.chromatic.amountPermille; }
    // The next note of a voice whose line is written ahead (steps, Euclidean, isorhythm, additive), if it falls
    // in the same cycle: its step time, its performed onset, its pitch, and whether it begins a phrase.
    bool ornPeek(const Voice& v, const Pattern& rp, const Pattern& pp, MusicalTime vt, int dur, int cur,
                 MusicalTime& stepAt, MusicalTime& perfAt, int& pitch, bool& phrase) const;
    std::array<MusicalTime, kMaxModSources> envTrig_{};    // envelopes: the last trigger (−1 none)
    std::vector<std::string> guardLog_;
    struct OccSlot { int32_t energy = 0; uint16_t pcs = 0; bool operator==(const OccSlot&) const = default; };
    std::array<OccSlot, kOccSlots> occ_{};
    int64_t occBase_ = 0;                                  // the earliest slot held
    bool occOn_ = false;                                   // a delay or an echo voice exists
    struct CcLane {
        int8_t source; CcKind kind; uint8_t cc, port, channel; int8_t voice; int lo, hi;
        MusicalTime interval, next; int last;
        bool operator==(const CcLane&) const = default;
    };
    FixedVector<CcLane, 32> cc_;
    std::array<MusicalTime, kMaxPortsMidi> ccPortFree_{};   // the earliest time each port may take another controller
    MusicalTime ccPortGap_ = 0;
    uint32_t ccTurn_ = 0;                                  // round robin: the lane that goes first when a port is shared
    MusicalTime barLen_ = 0;
    PendingQueue heap_;
    NoteOwnership owners_;
    uint32_t nextToken_ = 1, seq_ = 0;
    FixedVector<VoiceEvent, 512> bus_;
    FixedVector<int8_t, 256> mutReqs_;
    SpscQueue<Command, 1024> queue_;
    SpscQueue<InputEvent, 1024> inputQ_;
    FixedVector<InputEvent, 256> inbox_;                   // input read from the queue, waiting for its time
    FixedVector<CcBinding, 32> binds_;
    struct Learn { bool active = false; InputTarget target = InputTarget::Macro; int8_t arg = 0; } learn_;
    std::array<uint64_t, 2> inHeld_{};                     // input harmony: the notes held in its range
    MusicalTime inLastChord_ = -1;                         // when the input harmony last changed the chord
    // Scene transition: the target, built off the real-time thread
    std::unique_ptr<Engine> next_;
    VoiceTable incoming_;                                  // the target's voices, by its index, in free pool slots
    TransitionConfig tx_;
    std::atomic<int> txPhase_{0};
    uint32_t adoptions_ = 0;
    MusicalTime txT0_ = 0, txTs_ = 0, txT1_ = 0;
    std::array<int, kMacroCount> txMacroA_{}, txMacroB_{};
    uint16_t txKeep_ = 0;                                  // macros the hand holds: a transition leaves them where they are
    std::array<int8_t, kMaxVoices> txOld_{};                 // after the switch: each voice's index before it (−1 arrived)
    int txOldCount_ = 0;
};

} // namespace genseq
