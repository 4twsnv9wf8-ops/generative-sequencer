// genseq — EngineHost: the engine in a real-time host (docs/APPLE.md). The C API in host_c.h wraps it.
//
// Host time is nanoseconds on a monotonic clock. Musical time follows it linearly at the current
// tempo from an anchor; a tempo change moves the anchor to the point already rendered, so it is never
// retroactive. Floating point is used only for this conversion.
#pragma once
#include <atomic>
#include <memory>
#include <algorithm>
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/host_c.h"
#include "genseq/scene.hpp"

namespace genseq {

class EngineHost {
public:
    EngineHost();
    ~EngineHost();

    // Interface thread, transport stopped.
    // With `keep`, the same piece written again: each Markov voice taught the same material as one of the same
    // id in the scene before keeps what that one learned by listening (Engine::inherit).
    bool load(const SceneConfig& scene, std::string* error, bool keep = false);
    bool loadJson(std::string_view json, std::string* error, bool keep = false);
    bool loadFile(const std::string& path, std::string* error);
    // An edited scene in place of the one playing, without stopping: it takes over at the next bar line
    // (voices written as before play straight on; the form stays in its section, or goes to `formSection`).
    // Stopped, it is a load. Refused if a change is still arriving. With `bars` > 0 it is a transition over that
    // many bars from the next bar line (voices leaving fade out, voices arriving fade in, the structure changing
    // halfway); another meter is always a cut at the bar line, the music from its start.
    // `harmonyInPlace`: an edit of the written chords: the progression goes on from where it is (D3).
    bool change(const SceneConfig& scene, int formSection, std::string* error, int bars = 0, bool harmonyInPlace = false);
    const std::string& sceneName() const { return name_; }
    int voiceCount() const { return static_cast<int>(ids_.size()); }
    const std::string& voiceName(int i) const { return names_[static_cast<std::size_t>(i)]; }
    const std::string& voiceId(int i) const { return ids_[static_cast<std::size_t>(i)]; }
    int sceneTonic() const { return sceneTonic_; }
    int sceneScale() const { return sceneScale_; }
    int sectionCount() const { return static_cast<int>(sections_.size()); }
    const std::string& sectionName(int i) const { return sections_[static_cast<std::size_t>(i)]; }
    int sectionBars(int i) const { return sectionBars_[static_cast<std::size_t>(i)]; }

    // Interface thread: requests the real-time thread carries out on its next call.
    void play() { playReq_.store(true, std::memory_order_release); }
    void stop() { playReq_.store(false, std::memory_order_release); }
    // 10 … 400 bpm, as a scene allows; anything else (0, negative, NaN) is ignored rather than stopping the clock
    void setTempo(double bpm) { if (bpm >= 10 && bpm <= 400) tempoReq_.store(bpm, std::memory_order_release); }
    void setLookahead(double ms) { lookaheadNs_.store(static_cast<uint64_t>(std::clamp(ms, 2.0, 100.0) * 1e6), std::memory_order_release); }
    bool send(const Command& c);                 // false: the queue is full or no scene is loaded

    // Interface thread: voice v's pattern as it stands, copied by the real-time thread on its next call
    // (or here, if it is not running). False when it is as the scene made it, or there is no such voice.
    bool voicePattern(int v, Pattern& out, EngineType& engine, bool always = false);   // always: what plays, changed or not
    // A phrase for voice v, adopted at `when` (VaryWhen; at once while stopped). False if it was not taken.
    bool setVoicePhrase(int v, const Pattern& p, int when, bool inPlace = false);
    // and with it (from the same answer), what a Turing, cellular or Markov voice has become
    const VoiceLiveState& lastLiveState() const { return patLive_; }

    // MIDI input thread.
    void midiIn(uint64_t hostNs, int port, const uint8_t* bytes, int len);

    // Real-time thread: renders up to now + lookahead and hands the MIDI to `sink`.
    void process(uint64_t nowNs, gs_sink sink, void* ctx);
    // A plug-in's render block (gs_block in host_c.h): the host's samples and transport drive the music.
    void processBlock(const gs_block& b, gs_sink sink, void* ctx);
    // process led by a shared beat (gs_follow in host_c.h; Ableton Link); null: no longer led.
    void processFollow(uint64_t nowNs, const gs_follow* f, gs_sink sink, void* ctx);
    // the music's beat at ns as gs_follow counts it; NaN when not playing (real-time thread)
    double beatAt(uint64_t ns) const;

    // Interface thread: the latest snapshot; true if newer than the last read.
    bool snapshot(gs_snapshot& out);
    // A passage kept (docs/LISTENING.md): the engine's whole state at the next bar line while playing, written by the
    // real-time thread as its render reaches that bar line (not during a scene transition). requestCapture: a token,
    // 0 when not playing; takeCapture: true once that token's state is there, with the bar it was taken at.
    int requestCapture();
    bool takeCapture(int token, std::string& state, int64_t& bar);
    // The scene with an engine state taken from it: Play then goes on from that state, once, instead of the start.
    bool loadResumed(std::string_view json, std::string_view state, std::string* error);

    // Recording (docs/APPLE.md): what was sent, from a bar line, as a MIDI file.
    void record(bool on);
    void clockOut(bool on) { clockOn_.store(on, std::memory_order_release); }
    // Following MIDI clock from input: Start, Continue and Stop play and stop; the tempo and the beat follow the clocks.
    void clockIn(bool on) { clockInOn_.store(on, std::memory_order_release); }
    std::vector<uint8_t> recordingSmf() const;
    struct RecEvent { uint64_t ns; uint8_t kind, port, status, d1, d2; int8_t voice; uint16_t beats; double bpm; };   // kind 0 MIDI, 1 tempo, 2 meter

    // Conversions at the current anchor (real-time thread; exposed for tests).
    MusicalTime musicalAt(uint64_t ns) const;
    uint64_t hostAt(MusicalTime t) const;

private:
    struct In { uint64_t ns; uint8_t port, status, d1, d2; };
    struct Shown { uint64_t ns; int8_t voice; uint8_t note; bool on; };

    // engines: a newly loaded one waiting for the real-time thread, and the one it replaced, to free
    std::atomic<Engine*> pending_{nullptr};
    std::atomic<Engine*> retired_{nullptr};
    std::atomic<Engine*> live_{nullptr};
    std::atomic<bool> changing_{false};          // a change sent and not yet finished (cleared by the real-time thread)
    bool txBegun_ = false;
    // A prepared transition waiting to begin: a flag, not a command, because the plug-in sends its commands from the
    // real-time thread while a scene change comes from the interface thread, and the command queue takes one producer.
    std::atomic<bool> beginWanted_{false};
    // A change of meter: a new engine taken at the next bar line, from its start (real-time thread swaps)
    std::atomic<bool> cutWanted_{false};
    std::atomic<bool> inheritWanted_{false};   // the engine waiting takes what the one playing learned
    MusicalTime cutAt_ = -1;                     // real-time thread: the bar line it is taken at (−1: not set)
    void reapply();                              // the hand's settings onto a fresh engine
    uint32_t generation_ = 0, adoptSeen_ = 0;    // real-time thread: scenes taken; the engine's adoptions counted
    void describe(const SceneConfig& scene);     // names, ids, sections, key: the interface's copy
    std::string name_;
    int sceneTonic_ = 0, sceneScale_ = 0;
    std::vector<std::string> names_, ids_, sections_;
    std::vector<int> sectionBars_;

    std::atomic<bool> playReq_{false};
    std::atomic<double> tempoReq_{120.0};
    std::atomic<uint64_t> lookaheadNs_{15'000'000};
    SpscQueue<Command, 1024> cmds_;              // interface → real-time
    SpscQueue<In, 1024> in_;                     // MIDI input → real-time

    // real-time thread state
    Engine* eng_ = nullptr;                      // the engine playing: the real-time thread's alone
    std::atomic<int> capWant_{0}, capDone_{0};   // a capture asked for, and the last one taken
    int capToken_ = 0;
    std::string capState_;                       // written by the real-time thread before capDone_ is set
    int64_t capBar_ = 0;
    std::atomic<bool> resumeWanted_{false};      // the engine loaded next carries a state to go on from
    bool resumed_ = false;                       // the engine adopted does: its next Play goes on from it
    std::atomic<bool> playing_{false};           // written by the real-time thread; load() reads it on the interface thread
    double bpm_ = 120.0;
    uint64_t anchorNs_ = 0;
    MusicalTime anchorT_ = 0, rendered_ = 0;
    uint32_t late_ = 0;
    OutBuffer buf_;
    std::array<gs_midi, 256> batch_{};
    int nBatch_ = 0;
    FixedVector<Shown, 4096> shown_;             // rendered notes waiting for their time, for the snapshot
    std::array<std::array<uint64_t, 2>, kMaxVoices> sounding_{};
    uint64_t lastSnapNs_ = 0;
    std::array<gs_note_event, GS_NOTE_LOG> log_{};
    uint32_t logEnd_ = 0;
    // what the interface set on the macros and their modulators: kept when play starts the engine again,
    // forgotten when another scene is loaded
    std::array<int, kMacroCount> handMacro_{};
    std::array<Command, kMacroCount> handLfo_{};
    uint16_t handMask_ = 0, lfoMask_ = 0;
    // and the scene-wide settings: key, gravity, chromaticism, tension budget, harmony tension and rate
    std::array<Command, 6> sticky_{};
    // Per voice, what was set on its page (perf ×5, mute, follow, Turing knob, Euclid pulses, motif lock,
    // layer locks ×3): the engine rebuilds voices from the scene on play, the hand's settings go back on.
    static constexpr int kVoiceSlots = 16;
    std::array<std::array<Command, kVoiceSlots>, kMaxVoices> voiceSet_{};
    std::array<uint16_t, kMaxVoices> voiceMask_{};
    uint8_t stickyMask_ = 0;
    void remember(const Command& c);
    void startPlaying(uint64_t at, uint64_t nowNs, gs_sink sink, void* ctx);   // from the start, heard from `at`
    void stopPlaying(uint64_t nowNs, gs_sink sink, void* ctx);                 // every note off, now

    // block-driven (a plug-in): the block's start in ns of the sample clock, its length, and the host's beat
    bool block_ = false, blockBeat_ = false;
    uint64_t blockNs_ = 0;
    uint32_t blockFrames_ = 0;
    double nsPerFrame_ = 0, hostBeat_ = 0, originBeat_ = 0;   // originBeat_: the host's beat where the music's 0 is
    void startWithHost(uint64_t nowNs, gs_sink sink, void* ctx);
    // a shared beat leads (gs_host_process_follow), as a host's beat leads a block
    bool follow_ = false;
    bool beatLeads() const { return blockBeat_ || follow_; }
    // where the music is against a beat that leads: the same, or moved (a jump), or within an eighth (re-anchored)
    void meetBeat(double beat, double bpm, bool playing, uint64_t nowNs, gs_sink sink, void* ctx);

    // MIDI clock in (real-time thread, but the switch)
    std::atomic<bool> clockInOn_{false};
    void followClock(const In& in, uint64_t nowNs, gs_sink sink, void* ctx);
    uint64_t clkLast_ = 0;                       // the last clock's time
    double clkPeriod_ = 0;                       // smoothed ns between clocks (0: not following)
    int64_t clkCount_ = -1;                      // clocks since the song's start (−1: playing from here, the tempo alone followed)
    bool clkWaiting_ = false;                    // Start or Continue came: play at the next clock
    int64_t clkFrom_ = 0;                        // …from this many clocks into the song
    int64_t sppClocks_ = 0;                      // where Continue goes on from: Song Position, or where Stop left it
    OutBuffer seekBuf_;                          // what is rendered on the way to a song position, and dropped
    // On the way to a song position: rendered in silence a bounded stretch per call, so a jump far into a song never
    // holds the real-time thread for long; the music is heard from where the host is when it arrives.
    bool seeking_ = false;
    static constexpr MusicalTime kSeekPerCall = kQuarter * 64;
    void seek(MusicalTime t);
    bool seekStep(uint64_t nowNs);               // true once arrived

    // snapshots: a triple buffer (the writer fills back_, then swaps it with the middle)
    std::array<gs_snapshot, 3> snaps_{};
    std::atomic<int> middle_{1};                 // bit 2: a fresh snapshot is in the middle
    int back_ = 0, front_ = 2;
    uint64_t serial_ = 0;

    // a pattern asked for by the interface: (token << 5 | voice), answered with the same number
    std::atomic<int> patWant_{-1}, patDone_{-1};
    std::atomic<bool> inProcess_{false};
    int patToken_ = 0;
    Pattern patCopy_;
    bool patChanged_ = false;
    EngineType patEngine_ = EngineType::Steps;
    VoiceLiveState patLive_;
    void answerPattern();
    // a phrase handed to the real-time thread: (token << 8 | when << 5 | voice); −1 when taken
    std::atomic<int> phrWant_{-1};
    std::atomic<int> phrDone_{0};
    int phrToken_ = 0;
    Pattern phrIn_;
    bool phrInPlace_ = false;
    void answerPhrase();

    // recording: a buffer made by the interface before it is switched on, filled by the real-time thread
    static constexpr std::size_t kRecCap = 1u << 19;
    std::unique_ptr<RecEvent[]> rec_;
    std::atomic<RecEvent*> recBuf_{nullptr};
    std::atomic<bool> recOn_{false};
    std::atomic<uint32_t> recN_{0};
    std::atomic<uint8_t> recState_{0};           // as gs_snapshot.recording
    uint64_t recZeroNs_ = 0;
    double recBpm_ = 0; int recBeats_ = 0;       // real-time thread: the tempo and meter last written
    void recPush(const RecEvent& r);
    void recTick(uint64_t nowNs);                // real-time thread: start at the bar line, mark tempo and meter

    // MIDI clock out (real-time thread): the next clock's logical time
    std::atomic<bool> clockOn_{false};
    MusicalTime clockNext_ = 0;
    void clocksTo(MusicalTime upTo, uint64_t nowNs, gs_sink sink, void* ctx);   // clocks in [clockNext_, upTo)
    void system(uint8_t status, uint64_t ns, uint64_t nowNs, gs_sink sink, void* ctx);

    void emit(const OutEvent& e, uint64_t nowNs, gs_sink sink, void* ctx);
    void flush(gs_sink sink, void* ctx);
    void publish(uint64_t nowNs);
    void adoptPending();
};

} // namespace genseq
