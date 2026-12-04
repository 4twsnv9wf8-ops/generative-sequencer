// genseq — the engine: voice graph, render loop, commands (ARCHITECTURE §9, §13).
#pragma once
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

struct SceneConfig {
    int schemaVersion = 1;
    std::string name;
    uint64_t seed = 1;
    double bpm = 100.0;
    int beatsPerBar = 4;
    int tonic = 0;
    std::string scale = "major";
    std::array<OverlapPolicy, kMaxPortsMidi> overlap{};    // default Retrigger
    std::vector<VoiceConfig> voices;
    std::vector<ConnectionConfig> connections;
    HarmonyConfig harmony;                                   // the harmonic timeline (Phase 3)
    int8_t chordFollow = 1;                                  // default for voices (ChordFollow): the chord root
    ModulationConfig mod;                                    // sources, routes and macros (Phase 4)
    DelayConfig delay;                                       // the delay unit after the sequencer (Phase 4)
    std::vector<CcLaneConfig> cc;                            // controller output (Phase 5)
    int ccPortRate = 500;                                    // at most this many controller messages per second per port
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

enum class CommandType : uint8_t {
    MutateNow, Undo, RestoreOriginal, Capture, Recall, SetMute, SetLayerLock, SetStepLock,
    SetHarmony, SetTuringKnob, SetTuringBitLock, SetEuclidPulses, TuringRotate, TuringInvert, Panic,
    // live harmony (Phase 3.1): see the helpers below
    HarmonyAdvance, HarmonySelect, HarmonyHold, HarmonyResume, HarmonyResolve, HarmonyTension, HarmonyRate,
    SetChordFollow,
    SetMacro          // a = macro (Macro), b = value 0 … 1000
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
inline Command cmdHarmonyTension(double t) { return {CommandType::HarmonyTension, -1, t < 0 ? -1 : static_cast<int32_t>(t * 1000 + 0.5), 0, 0}; }
// 1 = as written, 2 = twice as often, 0.5 = half as often (0.125 … 8).
inline Command cmdHarmonyRate(double r) { return {CommandType::HarmonyRate, -1, static_cast<int32_t>(r * 1000 + 0.5), 0, 0}; }
inline Command cmdChordFollow(int voice, ChordFollow f) { return {CommandType::SetChordFollow, static_cast<int8_t>(voice), static_cast<int32_t>(f), 0, 0}; }
// A macro, 0 … 1 (0.5 = the scene as written).
inline Command cmdSetMacro(Macro m, double value) { return {CommandType::SetMacro, -1, static_cast<int32_t>(m), static_cast<int32_t>(value * 1000 + 0.5), 0}; }
// A chord symbol such as "IV", "ii7", "bVII", "V7"; false if it cannot be read.
bool cmdHarmonySelect(std::string_view symbol, HarmonyQuantize q, Command& out);

// A harmonic action waiting for its time.
struct HarmonyAction {
    MusicalTime at = 0;
    CommandType kind = CommandType::HarmonyAdvance;
    int32_t a = 0, b = 0;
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

struct EngineAccess;   // serialization (scene.cpp)

class Engine {
public:
    Engine();
    ~Engine();
    // Non-real-time: builds all voices and generates initial patterns.
    bool prepare(const SceneConfig& scene, std::string* error = nullptr);
    // Transport start from t = 0 (re-applies scene start state).
    void start();
    // Render all events with performed time < t1. Real-time safe.
    void render(MusicalTime t1, OutBuffer& out);
    // Stop: releases every owned note at the current time.
    void stop(OutBuffer& out);
    void panic(OutBuffer& out);
    // Apply a command at the current time (call from the render thread).
    void apply(const Command& c, OutBuffer& out);
    SpscQueue<Command, 1024>& commands() { return queue_; }
    void drainCommands(OutBuffer& out);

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
    int macro(Macro m) const { return macros_[static_cast<std::size_t>(m)]; }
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
    void deriveCanonPattern(Voice& v);                     // canon, Pattern mode
    void canonInput(Voice& v);                             // canon, Events mode: read source events
    void canonEmit(Voice& v, const VoiceEventLite& e);
    void canonEmitDue(Voice& v, MusicalTime t);
    void phasingInit(Voice& v);
    void phasingBoundary(Voice& v, MusicalTime t);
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

    SceneConfig scene_;
    std::unique_ptr<std::array<Voice, kMaxVoices>> voices_;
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
};

} // namespace genseq
