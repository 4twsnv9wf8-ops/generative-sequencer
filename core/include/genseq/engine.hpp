// genseq — the engine: voice graph, render loop, commands (ARCHITECTURE §9, §13).
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "genseq/midi.hpp"
#include "genseq/voice.hpp"

namespace genseq {

constexpr int kMaxLineage = 8;
constexpr int kSmoothSegments = 32;   // smooth phasing: constant-rate segments per transition

enum class ConnKind : uint8_t { Mutate };       // tintinnabuli sources are declared in the voice
struct ConnectionConfig { std::string from, to; ConnKind kind = ConnKind::Mutate; };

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

enum class CommandType : uint8_t {
    MutateNow, Undo, RestoreOriginal, Capture, Recall, SetMute, SetLayerLock, SetStepLock,
    SetHarmony, SetTuringKnob, SetTuringBitLock, SetEuclidPulses, TuringRotate, TuringInvert, Panic
};
struct Command {
    CommandType type;
    int8_t voice = -1;
    int32_t a = 0, b = 0, c = 0;   // meaning depends on type (see Engine::apply)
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
    const SceneConfig& scene() const { return scene_; }
    const NoteOwnership& ownership() const { return owners_; }
    std::size_t pendingCount() const { return heap_.size(); }
    const std::array<int, kMaxVoices>& topoOrder() const { return topo_; }

private:
    friend struct EngineAccess;
    void stepVoice(Voice& v, MusicalTime t);
    void runTransformer(Voice& v);
    void counterpointInput(Voice& v);
    uint32_t schedule(Voice& v, int pitch, int vel, MusicalTime on, MusicalTime off);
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

    SceneConfig scene_;
    std::unique_ptr<std::array<Voice, kMaxVoices>> voices_;
    int nVoices_ = 0;
    std::array<int, kMaxVoices> topo_{};                    // evaluation order
    std::array<FixedVector<int8_t, kMaxVoices>, kMaxVoices> mutateTargets_{};
    HarmonicContext global_;
    bool harmonyPending_ = false;
    MusicalTime harmonyTime_ = 0;
    HarmonicContext harmonyNext_;
    HarmonyState hstate_;
    Rng hrng_;
    MusicalTime now_ = 0;
    MusicalTime barLen_ = 0;
    PendingQueue heap_;
    NoteOwnership owners_;
    uint32_t nextToken_ = 1, seq_ = 0;
    FixedVector<VoiceEvent, 512> bus_;
    FixedVector<int8_t, 256> mutReqs_;
    SpscQueue<Command, 1024> queue_;
};

} // namespace genseq
