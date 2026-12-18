#include "genseq/host.hpp"
#include "genseq/phrase.hpp"
#include "genseq/notation.hpp"
#include "genseq/harmonize.hpp"
#include "genseq/ostinato.hpp"
#include "genseq/keymotion.hpp"
#include "genseq/vocabulary.hpp"
#include <vector>
#include <algorithm>
#include <array>
#include <sstream>
#include <string>
#include <cmath>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <thread>
#include "genseq/modulation.hpp"
#include "genseq/pitch.hpp"
#include "genseq/scene.hpp"

namespace genseq {
namespace { int meterCode(const SceneConfig& s) { return s.beatsPerBar | (s.beatUnit == 8 ? 0x8000 : 0); } }

EngineHost::EngineHost() = default;

EngineHost::~EngineHost() {
    delete eng_;
    delete pending_.exchange(nullptr);
    delete retired_.exchange(nullptr);
}

bool EngineHost::load(const SceneConfig& scene, std::string* error, bool keep) {
    if (playReq_.load(std::memory_order_acquire) || playing_) { if (error) *error = "stop the transport before loading a scene"; return false; }
    auto e = std::make_unique<Engine>();
    if (!e->prepare(scene, error)) return false;
    delete retired_.exchange(nullptr);              // the engine the real-time thread let go of last time
    describe(scene);
    tempoReq_.store(scene.bpm, std::memory_order_release);
    inheritWanted_.store(keep, std::memory_order_release);
    delete pending_.exchange(e.release());          // a scene loaded before this one and never taken
    return true;
}

void EngineHost::describe(const SceneConfig& scene) {
    name_ = scene.name;
    sceneTonic_ = scene.tonic;
    sceneScale_ = std::max(0, ScaleLibrary::builtin().indexOf(scene.scale));
    names_.clear(); ids_.clear();
    for (const auto& v : scene.voices) { ids_.push_back(v.id); names_.push_back(v.name.empty() ? v.id : v.name); }
    sections_.clear(); sectionBars_.clear();
    for (const auto& f : scene.form.sections) { sections_.push_back(f.name); sectionBars_.push_back(f.bars); }
}

bool EngineHost::change(const SceneConfig& scene, int formSection, std::string* error, int bars, bool harmonyInPlace) {
    Engine* e = live_.load(std::memory_order_acquire);
    if (cutWanted_.load(std::memory_order_acquire)) { if (error) *error = "the last change is still arriving"; return false; }
    if (!playReq_.load(std::memory_order_acquire) || !e || pending_.load(std::memory_order_acquire)) return load(scene, error);
    if (changing_.load(std::memory_order_acquire) || e->transitionPhase() != 0) { if (error) *error = "the last change is still arriving"; return false; }
    if (!scene.sameMeter(e->scene())) {   // another meter: a fresh engine, from its start at the next bar line
        auto n = std::make_unique<Engine>();
        if (!n->prepare(scene, error)) return false;
        delete retired_.exchange(nullptr);
        changing_.store(true, std::memory_order_release);
        delete pending_.exchange(n.release());
        cutWanted_.store(true, std::memory_order_release);
        describe(scene);
        return true;
    }
    TransitionConfig tc;
    tc.quantize = static_cast<int32_t>(HarmonyQuantize::Bar);
    tc.bars = bars < 0 ? 0 : (bars > 256 ? 256 : bars);   // 0: at once, at the bar line
    tc.switchPermille = tc.bars > 0 ? 500 : 0;              // over bars: the structure changes halfway
    tc.formSection = formSection;
    tc.harmonyInPlace = harmonyInPlace;
    if (!e->prepareTransition(scene, tc, error)) return false;
    changing_.store(true, std::memory_order_release);
    beginWanted_.store(true, std::memory_order_release);
    describe(scene);
    return true;
}

bool EngineHost::loadJson(std::string_view json, std::string* error, bool keep) {
    Json j; SceneConfig sc;
    if (!Json::parse(std::string(json), j, error) || !parseScene(j, sc, error)) return false;
    return load(sc, error, keep);
}

int EngineHost::requestCapture() {
    if (!playReq_.load(std::memory_order_acquire)) return 0;
    capToken_ = capToken_ % 1'000'000 + 1;
    capWant_.store(capToken_, std::memory_order_release);
    return capToken_;
}

bool EngineHost::takeCapture(int token, std::string& state, int64_t& bar) {
    if (token == 0 || capDone_.load(std::memory_order_acquire) != token) return false;
    state = capState_;
    bar = capBar_;
    capWant_.store(0, std::memory_order_release);
    return true;
}

bool EngineHost::loadResumed(std::string_view json, std::string_view state, std::string* error) {
    if (playReq_.load(std::memory_order_acquire) || playing_) { if (error) *error = "stop the transport before loading a scene"; return false; }
    Json j, st; SceneConfig sc;
    if (!Json::parse(std::string(json), j, error) || !parseScene(j, sc, error)) return false;
    if (!Json::parse(std::string(state), st, error)) return false;
    auto e = std::make_unique<Engine>();
    if (!e->prepare(sc, error) || !loadRuntimeState(*e, st, error)) return false;
    delete retired_.exchange(nullptr);
    describe(sc);
    tempoReq_.store(sc.bpm, std::memory_order_release);
    inheritWanted_.store(false, std::memory_order_release);
    resumeWanted_.store(true, std::memory_order_release);
    delete pending_.exchange(e.release());
    return true;
}

bool EngineHost::loadFile(const std::string& path, std::string* error) {
    SceneConfig sc;
    if (!loadSceneFile(path, sc, nullptr, error)) return false;
    return load(sc, error);
}

bool EngineHost::send(const Command& c) { return cmds_.push(c); }

void EngineHost::midiIn(uint64_t hostNs, int port, const uint8_t* bytes, int len) {
    if (len < 1 || (bytes[0] & 0x80) == 0) return;
    if (bytes[0] >= 0xF0) {                          // system: the clock and its Start, Continue and Stop, when followed
        if (!clockInOn_.load(std::memory_order_acquire) || (bytes[0] != 0xF8 && bytes[0] != 0xFA && bytes[0] != 0xFB && bytes[0] != 0xFC && bytes[0] != 0xF2)) return;
        if (bytes[0] == 0xF2 && len < 3) return;
        in_.push({hostNs, static_cast<uint8_t>(port), bytes[0], static_cast<uint8_t>(bytes[0] == 0xF2 ? bytes[1] & 0x7F : 0), static_cast<uint8_t>(bytes[0] == 0xF2 ? bytes[2] & 0x7F : 0)});
        return;
    }
    in_.push({hostNs, static_cast<uint8_t>(port), bytes[0], static_cast<uint8_t>(len > 1 ? bytes[1] & 0x7F : 0), static_cast<uint8_t>(len > 2 ? bytes[2] & 0x7F : 0)});
}

MusicalTime EngineHost::musicalAt(uint64_t ns) const {
    const double dt = static_cast<double>(static_cast<int64_t>(ns - anchorNs_));
    return anchorT_ + static_cast<MusicalTime>(dt * bpm_ * static_cast<double>(kQuarter) / 60e9);
}

uint64_t EngineHost::hostAt(MusicalTime t) const {
    const double dt = static_cast<double>(t - anchorT_) * 60e9 / (bpm_ * static_cast<double>(kQuarter));
    return anchorNs_ + static_cast<uint64_t>(static_cast<int64_t>(dt));
}

void EngineHost::adoptPending() {
    if (retired_.load(std::memory_order_acquire)) return;   // the last one is not freed yet: wait
    Engine* e = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (!e) return;
    resumed_ = resumeWanted_.exchange(false, std::memory_order_acq_rel);   // a passage: Play goes on from its state
    const bool same = eng_ && inheritWanted_.exchange(false, std::memory_order_acq_rel);   // the same piece written again
    if (same) e->inherit(*eng_);                         // what its Markov voices heard, kept
    retired_.store(eng_, std::memory_order_release);
    eng_ = e;
    live_.store(e, std::memory_order_release);
    bpm_ = e->scene().bpm;
    if (!same) handMask_ = 0;                            // the same piece: the hand's macros stay where they are
    lfoMask_ = 0;
    for (int k = 0; k < kMacroCount; ++k)
        if (handMask_ & (1u << k)) e->apply(cmdSetMacro(static_cast<Macro>(k), handMacro_[static_cast<std::size_t>(k)] / 1000.0), buf_);
    stickyMask_ = 0;
    voiceMask_.fill(0);
    txBegun_ = false; changing_.store(false, std::memory_order_release); beginWanted_.store(false, std::memory_order_release);
    cutWanted_.store(false, std::memory_order_release); cutAt_ = -1;   // a cut not reached: this engine plays from its start
    ++generation_; adoptSeen_ = e->adoptions();
    for (auto& s : sounding_) s = {};
    shown_.clear();
}

void EngineHost::remember(const Command& c) {
    if (c.type == CommandType::BeginTransition) {   // the new scene has the voices' settings written in; the hand's macros stay
        voiceMask_.fill(0); txBegun_ = true;
        if (eng_) eng_->keepMacros(handMask_);
        return;
    }
    if (c.type == CommandType::SetMacro && c.a >= 0 && c.a < kMacroCount) {
        handMacro_[static_cast<std::size_t>(c.a)] = c.b;
        handMask_ = static_cast<uint16_t>(handMask_ | (1u << c.a));
    } else if (c.type == CommandType::MacroMod && c.a >= -1 && c.a < kMacroCount) {
        for (int k = 0; k < kMacroCount; ++k) {
            if (c.a >= 0 && k != c.a) continue;
            Command one = c; one.a = k;
            handLfo_[static_cast<std::size_t>(k)] = one;
            lfoMask_ = static_cast<uint16_t>(lfoMask_ | (1u << k));
        }
    } else if (c.voice >= 0 && c.voice < kMaxVoices) {
        int slot = -1;
        switch (c.type) {
            case CommandType::SetVoicePerf: if (c.a >= 0 && c.a < 5) slot = c.a; else if (c.a == 5) slot = 14; else if (c.a == 6) slot = 15; break;
            case CommandType::SetMute: slot = 5; break;
            case CommandType::SetChordFollow: slot = 6; break;
            case CommandType::SetTuringKnob: slot = 7; break;
            case CommandType::SetEuclidPulses: slot = 8; break;
            case CommandType::SetMotifLock: slot = 9; break;
            case CommandType::SetLayerLock: if (c.a >= 0 && c.a < 3) slot = 10 + c.a; break;
            case CommandType::VaryMemory: if (c.a == static_cast<int32_t>(VaryMemOp::Freeze)) slot = 13; break;   // also after a new load
            default: break;
        }
        if (slot < 0) return;
        const auto v = static_cast<std::size_t>(c.voice);
        voiceSet_[v][static_cast<std::size_t>(slot)] = c;
        voiceMask_[v] = static_cast<uint16_t>(voiceMask_[v] | (1u << slot));
    } else {
        int slot = -1;
        switch (c.type) {
            case CommandType::SetHarmony: slot = 0; break;
            case CommandType::SetGravity: slot = 1; break;
            case CommandType::SetChromaticism: slot = 2; break;
            case CommandType::SetTensionBudget: slot = 3; break;
            case CommandType::HarmonyTension: slot = 4; break;
            case CommandType::HarmonyRate: slot = 5; break;
            default: break;
        }
        if (slot < 0) return;
        Command k = c;
        if (slot == 0) k.c = static_cast<int32_t>(HarmonyQuantize::Now);   // on play: at once
        sticky_[static_cast<std::size_t>(slot)] = k;
        stickyMask_ = static_cast<uint8_t>(stickyMask_ | (1u << slot));
    }
}

void EngineHost::flush(gs_sink sink, void* ctx) {
    if (block_)                                      // a plug-in's block: the sample offset within it
        for (int i = 0; i < nBatch_; ++i) {
            auto& m = batch_[static_cast<std::size_t>(i)];
            const double off = m.host_ns > blockNs_ ? static_cast<double>(m.host_ns - blockNs_) / nsPerFrame_ : 0.0;
            m.host_ns = static_cast<uint64_t>(std::min(off + 0.5, static_cast<double>(blockFrames_ ? blockFrames_ - 1 : 0)));
        }
    if (nBatch_ && sink) sink(ctx, batch_.data(), nBatch_);
    nBatch_ = 0;
}

void EngineHost::emit(const OutEvent& e, uint64_t nowNs, gs_sink sink, void* ctx) {
    gs_midi m{};
    const MusicalTime lat = eng_->outputLatency();      // the engine delays everything so humanised notes may fall early
    uint64_t ns = hostAt(e.time - lat);
    if (ns < nowNs) { ns = nowNs; m.late = 1; ++late_; }
    m.host_ns = ns;
    m.port = e.port;
    m.bytes[0] = e.status; m.bytes[1] = e.d1; m.bytes[2] = e.d2;
    const uint8_t kind = e.status & 0xF0;
    m.len = kind == 0xC0 || kind == 0xD0 ? 2 : 3;
    if (nBatch_ == static_cast<int>(batch_.size())) flush(sink, ctx);
    batch_[static_cast<std::size_t>(nBatch_++)] = m;
    if (recState_.load(std::memory_order_relaxed) == 2 && ns >= recZeroNs_)
        recPush({ns, 0, e.port, e.status, e.d1, e.d2, e.voice, 0, 0.0});
    if ((kind == 0x90 || kind == 0x80) && e.voice >= 0 && e.voice < kMaxVoices && !shown_.full())
        shown_.push_back({ns, e.voice, e.d1, kind == 0x90 && e.d2 > 0});
}

void EngineHost::system(uint8_t status, uint64_t ns, uint64_t nowNs, gs_sink sink, void* ctx) {
    gs_midi m{};
    if (ns < nowNs) { ns = nowNs; m.late = 1; }
    m.host_ns = ns; m.len = 1; m.bytes[0] = status;
    for (uint8_t p = 0; p < 1; ++p) {                  // port 0: Core MIDI sends it to every destination
        m.port = p;
        if (nBatch_ == static_cast<int>(batch_.size())) flush(sink, ctx);
        batch_[static_cast<std::size_t>(nBatch_++)] = m;
    }
}

void EngineHost::clocksTo(MusicalTime upTo, uint64_t nowNs, gs_sink sink, void* ctx) {
    constexpr MusicalTime kClock = kQuarter / 24;
    if (!clockOn_.load(std::memory_order_relaxed)) { clockNext_ = (upTo + kClock - 1) / kClock * kClock; return; }
    for (; clockNext_ < upTo; clockNext_ += kClock) system(0xF8, hostAt(clockNext_), nowNs, sink, ctx);
}

void EngineHost::recPush(const RecEvent& r) {
    RecEvent* b = recBuf_.load(std::memory_order_acquire);
    const uint32_t n = recN_.load(std::memory_order_relaxed);
    if (!b || n >= kRecCap) { recState_.store(3, std::memory_order_release); return; }
    b[n] = r;
    recN_.store(n + 1, std::memory_order_release);
}

void EngineHost::recTick(uint64_t nowNs) {
    const bool on = recOn_.load(std::memory_order_acquire);
    const uint8_t st = recState_.load(std::memory_order_relaxed);
    if (!on) { if (st == 1 || st == 2) recState_.store(0, std::memory_order_release); return; }
    if (st == 0 || st == 3 || !playing_ || !eng_) return;
    if (st == 1) {                                   // the next bar line from what is heard now
        const MusicalTime b = eng_->barLength(), t = std::max<MusicalTime>(0, musicalAt(nowNs));
        const MusicalTime bar = (t + b - 1) / b * b;
        recZeroNs_ = hostAt(bar);
        recBpm_ = bpm_; recBeats_ = meterCode(eng_->scene());
        recPush({recZeroNs_, 1, 0, 0, 0, 0, -1, 0, bpm_});
        recPush({recZeroNs_, 2, 0, 0, 0, 0, -1, static_cast<uint16_t>(recBeats_), 0.0});
        recState_.store(2, std::memory_order_release);
        return;
    }
    if (std::abs(bpm_ - recBpm_) >= 0.05) { recBpm_ = bpm_; recPush({std::max(recZeroNs_, hostAt(anchorT_)), 1, 0, 0, 0, 0, -1, 0, bpm_}); }
    if (meterCode(eng_->scene()) != recBeats_) { recBeats_ = meterCode(eng_->scene()); recPush({std::max(recZeroNs_, anchorNs_), 2, 0, 0, 0, 0, -1, static_cast<uint16_t>(recBeats_), 0.0}); }
}

void EngineHost::record(bool on) {
    if (on) {
        recOn_.store(false, std::memory_order_release);
        recState_.store(0, std::memory_order_release);
        if (inProcess_.load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::milliseconds(3));   // a push under way finishes
        if (!rec_) { rec_.reset(new RecEvent[kRecCap]); recBuf_.store(rec_.get(), std::memory_order_release); }
        recN_.store(0, std::memory_order_release);
        recState_.store(1, std::memory_order_release);
        recOn_.store(true, std::memory_order_release);
    } else {
        recOn_.store(false, std::memory_order_release);
        uint8_t st = recState_.load(std::memory_order_acquire);
        if (st == 1 || st == 2) recState_.store(0, std::memory_order_release);
    }
}

std::vector<uint8_t> EngineHost::recordingSmf() const {
    const RecEvent* b = recBuf_.load(std::memory_order_acquire);
    const uint32_t n = recN_.load(std::memory_order_acquire);
    if (!b || n == 0) return {};
    std::vector<RecEvent> ev(b, b + n);
    std::stable_sort(ev.begin(), ev.end(), [](const RecEvent& x, const RecEvent& y) { return x.ns < y.ns; });
    const uint64_t zero = ev.front().ns;
    constexpr int kPpq = 480;
    // ticks from nanoseconds, through the tempo changes
    struct Seg { uint64_t ns; double tick, bpm; };
    std::vector<Seg> segs;
    for (const auto& e : ev) if (e.kind == 1) {
        if (segs.empty()) { segs.push_back({e.ns, 0.0, e.bpm}); continue; }
        const Seg& l = segs.back();
        segs.push_back({e.ns, l.tick + static_cast<double>(e.ns - l.ns) * l.bpm * kPpq / 60e9, e.bpm});
    }
    if (segs.empty()) segs.push_back({zero, 0.0, 120.0});
    auto tickAt = [&](uint64_t ns) {
        std::size_t i = 0;
        while (i + 1 < segs.size() && segs[i + 1].ns <= ns) ++i;
        const Seg& s = segs[i];
        const double t = s.tick + (static_cast<double>(ns) - static_cast<double>(s.ns)) * s.bpm * kPpq / 60e9;
        return static_cast<uint32_t>(std::max<long long>(0, std::llround(t)));
    };
    // a track per voice (in the order first heard), and one for messages of no voice
    std::vector<int> voices;
    for (const auto& e : ev) if (e.kind == 0 && std::find(voices.begin(), voices.end(), e.voice) == voices.end()) voices.push_back(e.voice);
    auto vlq = [](std::vector<uint8_t>& o, uint32_t v) {
        uint8_t tmp[5]; int k = 0;
        tmp[k++] = v & 0x7F;
        while (v >>= 7) tmp[k++] = static_cast<uint8_t>((v & 0x7F) | 0x80);
        while (k) o.push_back(tmp[--k]);
    };
    auto be32 = [](std::vector<uint8_t>& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s)); };
    std::vector<uint8_t> out = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1};
    const auto nTracks = static_cast<uint16_t>(1 + voices.size());
    out.push_back(static_cast<uint8_t>(nTracks >> 8)); out.push_back(static_cast<uint8_t>(nTracks));
    out.push_back(kPpq >> 8); out.push_back(kPpq & 0xFF);
    auto track = [&](const std::vector<uint8_t>& body) {
        out.insert(out.end(), {'M', 'T', 'r', 'k'});
        be32(out, static_cast<uint32_t>(body.size()));
        out.insert(out.end(), body.begin(), body.end());
    };
    auto meta = [&](std::vector<uint8_t>& o, uint32_t& last, uint32_t tick, uint8_t type, const std::vector<uint8_t>& data) {
        vlq(o, tick - last); last = tick;
        o.push_back(0xFF); o.push_back(type); vlq(o, static_cast<uint32_t>(data.size()));
        o.insert(o.end(), data.begin(), data.end());
    };
    {   // the conductor: name, tempo, meter
        std::vector<uint8_t> t; uint32_t last = 0;
        meta(t, last, 0, 0x03, std::vector<uint8_t>(name_.begin(), name_.end()));
        for (const auto& e : ev) {
            if (e.kind == 1) {
                const auto us = static_cast<uint32_t>(std::llround(60e6 / std::max(1.0, e.bpm)));
                meta(t, last, tickAt(e.ns), 0x51, {static_cast<uint8_t>(us >> 16), static_cast<uint8_t>(us >> 8), static_cast<uint8_t>(us)});
            } else if (e.kind == 2) {
                meta(t, last, tickAt(e.ns), 0x58, {static_cast<uint8_t>(std::clamp<int>(e.beats & 0xFF, 1, 255)), static_cast<uint8_t>(e.beats & 0x8000 ? 3 : 2), static_cast<uint8_t>(e.beats & 0x8000 ? 12 : 24), 8});
            }
        }
        meta(t, last, last, 0x2F, {});
        track(t);
    }
    const uint32_t end = tickAt(ev.back().ns);
    for (int v : voices) {
        std::vector<uint8_t> t; uint32_t last = 0;
        const std::string nm = v >= 0 && v < static_cast<int>(names_.size()) ? names_[static_cast<std::size_t>(v)] : (v < 0 ? std::string("Other") : "Voice " + std::to_string(v % kMaxVoices + 1));
        meta(t, last, 0, 0x03, std::vector<uint8_t>(nm.begin(), nm.end()));
        std::array<uint16_t, 16 * 128> on{};                     // notes sounding, by channel and key
        for (const auto& e : ev) {
            if (e.kind != 0 || e.voice != v) continue;
            const uint8_t kind = e.status & 0xF0;
            const uint32_t tk = tickAt(e.ns);
            vlq(t, tk - last); last = tk;
            t.push_back(e.status); t.push_back(e.d1);
            if (kind != 0xC0 && kind != 0xD0) t.push_back(e.d2);
            const std::size_t k = static_cast<std::size_t>(e.status & 15) * 128 + (e.d1 & 127);
            if (kind == 0x90 && e.d2 > 0) ++on[k];
            else if ((kind == 0x80 || kind == 0x90) && on[k]) --on[k];
        }
        for (std::size_t k = 0; k < on.size(); ++k)
            for (; on[k]; --on[k]) { vlq(t, end - last); last = end; t.push_back(static_cast<uint8_t>(0x80 | (k / 128))); t.push_back(static_cast<uint8_t>(k % 128)); t.push_back(0); }
        meta(t, last, last, 0x2F, {});
        track(t);
    }
    return out;
}

void EngineHost::answerPattern() {
    const int w = patWant_.load(std::memory_order_acquire);
    if (w < 0 || patDone_.load(std::memory_order_relaxed) == w || !eng_) return;
    const int v = w & 31;
    patChanged_ = false;
    patLive_.known = false;
    if (v < eng_->voiceCount()) {
        const Voice& voice = eng_->voice(v);
        patCopy_ = voice.mem.current();              // plain arrays: no allocation
        patEngine_ = voice.cfg.engine;
        patChanged_ = !(voice.mem.current() == voice.mem.original());
        VoiceLiveState& st = patLive_;
        st.regMoved = voice.cfg.engine == EngineType::Turing && voice.reg != voice.regInitial && voice.reg != 0;
        st.reg = voice.reg;
        const CellularConfig& cc = voice.cfg.cell;
        st.caMoved = voice.cfg.engine == EngineType::Cellular && voice.caGen > 0;
        st.caRows = cc.kind == CellularConfig::Kind::Life ? std::clamp(cc.rows, 1, kMaxCellRows) : 1;
        st.caWidth = std::clamp(cc.width, 1, std::min(64, kMaxSteps));
        st.ca = voice.caRows;
        st.mkMoved = voice.cfg.engine == EngineType::Markov && voice.mk.learned != voice.mkTrained;
        if (st.mkMoved) st.mk = voice.mk;            // fixed-size tables: no allocation
        st.known = true;
        st.takeOn = voice.takePlaying && voice.takePeriod > 0;
        st.takePeriod = voice.takePeriod; st.barLen = eng_->barLength();
        st.take.clear();
        if (st.takeOn) for (const auto& n : voice.take) st.take.push_back(n);
        st.motifMoved = voice.cfg.engine == EngineType::Motif && !(voice.motifCur == voice.motifOrig);
        if (st.motifMoved) st.motif = voice.motifCur;
    }
    patDone_.store(w, std::memory_order_release);
}

bool EngineHost::voicePattern(int v, Pattern& out, EngineType& engine, bool always) {
    if (v < 0 || v >= 32) return false;
    const int w = (++patToken_ & 0xFFFF) << 5 | v;
    patWant_.store(w, std::memory_order_release);
    bool answered = false;
    for (int k = 0; k < 100 && !answered; ++k) {
        if (patDone_.load(std::memory_order_acquire) == w) { answered = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (!answered && !inProcess_.load(std::memory_order_acquire)) {   // no real-time thread: answer here
        answerPattern();
        answered = patDone_.load(std::memory_order_acquire) == w;
    }
    patWant_.store(-1, std::memory_order_release);
    if (!answered) { patLive_ = VoiceLiveState{}; return false; }
    engine = patEngine_;
    if (!patChanged_ && !always) return false;
    out = patCopy_;
    return true;
}

void EngineHost::answerPhrase() {
    int w = phrWant_.load(std::memory_order_acquire);
    if (w < 0 || !eng_ || !phrWant_.compare_exchange_strong(w, -2, std::memory_order_acq_rel)) return;   // −2: being taken
    const int v = w & 31, when = (w >> 5) & 7;
    if (when >= 6) {                                  // the chords alone (7 at once, 6 with a phrase waiting): what plays carries on
        const bool ok = eng_->setChordTrack(v, phrIn_.chords, when == 6);
        phrDone_.store(ok ? (w >> 8) : -(w >> 8), std::memory_order_release);
        phrWant_.store(-1, std::memory_order_release);
        return;
    }
    bool ok = eng_->stagePhrase(v, phrIn_);
    if (ok) {
        eng_->apply(cmdVaryMemory(v, VaryMemOp::Phrase, 0, playing_ ? static_cast<VaryWhen>(when) : VaryWhen::Step), buf_);
        eng_->setPhraseInPlace(v, playing_ && phrInPlace_);
        if (!playing_) eng_->landPending(v);
    }
    phrDone_.store(ok ? (w >> 8) : -(w >> 8), std::memory_order_release);
    phrWant_.store(-1, std::memory_order_release);
}

bool EngineHost::setVoicePhrase(int v, const Pattern& p, int when, bool inPlace) {
    if (v < 0 || v >= 32 || when < 0 || when == 5 || when > 7) return false;
    for (int k = 0; k < 100 && phrWant_.load(std::memory_order_acquire) != -1; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (phrWant_.load(std::memory_order_acquire) != -1) return false;
    phrInPlace_ = inPlace;
    phrIn_ = p;                                       // the real-time thread reads it only once phrWant_ is set
    const int token = (++phrToken_ & 0x3FFFFF) + 1;
    phrWant_.store(token << 8 | when << 5 | v, std::memory_order_release);
    for (int k = 0; k < 100 && phrWant_.load(std::memory_order_acquire) != -1; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (phrWant_.load(std::memory_order_acquire) >= 0 && !inProcess_.load(std::memory_order_acquire)) answerPhrase();   // no real-time thread
    for (int k = 0; k < 100 && phrWant_.load(std::memory_order_acquire) != -1; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return phrDone_.load(std::memory_order_acquire) == token;
}

void EngineHost::reapply() {
    for (int k = 0; k < kMacroCount; ++k) {              // the knobs and modulators stay where the hand left them
        if (lfoMask_ & (1u << k)) eng_->apply(handLfo_[static_cast<std::size_t>(k)], buf_);
        if (handMask_ & (1u << k)) eng_->apply(cmdSetMacro(static_cast<Macro>(k), handMacro_[static_cast<std::size_t>(k)] / 1000.0), buf_);
    }
    for (std::size_t k = 0; k < sticky_.size(); ++k)
        if (stickyMask_ & (1u << k)) eng_->apply(sticky_[k], buf_);
    for (std::size_t v = 0; v < voiceSet_.size(); ++v)
        for (int k = 0; k < kVoiceSlots; ++k)
            if (voiceMask_[v] & (1u << k)) eng_->apply(voiceSet_[v][static_cast<std::size_t>(k)], buf_);
}

void EngineHost::startPlaying(uint64_t at, uint64_t nowNs, gs_sink sink, void* ctx) {
    const bool resumed = resumed_;               // a passage: from the state it was kept with, at its bar line
    resumed_ = false;
    if (!resumed) eng_->start();
    reapply();
    if (const double b = tempoReq_.load(std::memory_order_acquire); clkPeriod_ == 0 && b >= 10 && b <= 400) bpm_ = b;
    anchorNs_ = at;
    anchorT_ = rendered_ = resumed ? eng_->now() : 0;
    late_ = 0;
    clockNext_ = 0;
    seeking_ = false;
    if (clockOn_.load(std::memory_order_relaxed)) system(0xFA, anchorNs_, nowNs, sink, ctx);
    for (auto& s : sounding_) s = {};
    shown_.clear();
    playing_ = true;
}

void EngineHost::stopPlaying(uint64_t nowNs, gs_sink sink, void* ctx) {
    eng_->stop(buf_);
    playing_ = false;
    clkCount_ = -1;
    for (const auto& e : buf_) emit(e, nowNs, sink, ctx);
    if (clockOn_.load(std::memory_order_relaxed)) system(0xFC, nowNs, nowNs, sink, ctx);
    flush(sink, ctx);
    buf_.clear();
    // nothing sounds now: notes rendered ahead but not yet heard never will be, and none stays lit
    std::size_t k = 0;
    for (std::size_t i = 0; i < shown_.size(); ++i) if (shown_[i].ns <= nowNs) shown_[k++] = shown_[i];
    shown_.resize(k);
    for (auto& s : sounding_) s = {};
}

// MIDI clock in. Start (and Continue: there is no song position to continue from) plays from the start at the
// first clock after it; Stop stops. Each clock's time sets the tempo (smoothed over about ten clocks) and pulls
// the beat a quarter of the way to where the clock says it is, so the notes stay with the sender's.
// To a song position: the music from its start played through in silence (it is the same music each time
// from the same seed), so the scene arrives at `t` as it would have, form and all.
void EngineHost::seek(MusicalTime t) {
    anchorT_ = t;                                // the music's time runs from t now; the render catches up to it
    clockNext_ = t;
    seeking_ = rendered_ < t + eng_->outputLatency();
}

// A bounded stretch of the way to the song position. The target is where the music is by now (it went on while
// the render caught up), so nothing skipped is sent late; the clocks out start from there too.
bool EngineHost::seekStep(uint64_t nowNs) {
    const MusicalTime lat = eng_->outputLatency(), step = kQuarter / 4;
    const MusicalTime target = std::max(anchorT_, musicalAt(nowNs)) + lat;
    const MusicalTime stop = std::min(target, rendered_ + kSeekPerCall);
    while (rendered_ < stop) {
        const MusicalTime x = std::min(rendered_ + step, stop);
        eng_->render(x, seekBuf_);
        seekBuf_.clear();
        rendered_ = x;
    }
    if (rendered_ < target) return false;
    seeking_ = false;
    constexpr MusicalTime kClock = kQuarter / 24;
    clockNext_ = (rendered_ - lat + kClock - 1) / kClock * kClock;
    return true;
}

void EngineHost::followClock(const In& in, uint64_t nowNs, gs_sink sink, void* ctx) {
    constexpr MusicalTime kClock = kQuarter / 24;
    if (in.status == 0xF2) {                         // Song Position: sixteenths from the start, for the next Continue
        if (!playing_) sppClocks_ = (static_cast<int64_t>(in.d1) | static_cast<int64_t>(in.d2) << 7) * 6;
        return;
    }
    if (in.status == 0xFC) {
        if (playing_ && clkCount_ >= 0) sppClocks_ = clkCount_;   // a Continue goes on from here
        clkWaiting_ = false;
        playReq_.store(false, std::memory_order_release);
        if (playing_) stopPlaying(nowNs, sink, ctx);
        return;
    }
    if (in.status == 0xFA || in.status == 0xFB) {    // play waits for the next clock: Start from the top, Continue from the song position
        if (playing_) stopPlaying(nowNs, sink, ctx);
        clkFrom_ = in.status == 0xFA ? 0 : sppClocks_;
        clkWaiting_ = true;
        playReq_.store(true, std::memory_order_release);
        return;
    }
    // a clock
    if (clkLast_ != 0 && in.ns > clkLast_) {
        const double dt = static_cast<double>(in.ns - clkLast_);
        if (dt > 60e9 / (400.0 * 24) && dt < 60e9 / (20.0 * 24))
            clkPeriod_ = clkPeriod_ > 0 ? clkPeriod_ * 0.9 + dt * 0.1 : dt;
        else if (dt >= 60e9 / (20.0 * 24)) clkPeriod_ = 0;   // after a pause: start the average again
    }
    clkLast_ = in.ns;
    if (clkWaiting_ && !playing_) {                  // the first clock after Start or Continue: play from here
        if (clkPeriod_ > 0) bpm_ = 60e9 / (clkPeriod_ * 24);
        startPlaying(in.ns, nowNs, sink, ctx);
        clkWaiting_ = false;
        clkCount_ = clkFrom_;
        if (clkFrom_ > 0) seek(clkFrom_ * kClock);
    }
    if (clkPeriod_ > 0 && playing_) {
        const double bpm = std::clamp(60e9 / (clkPeriod_ * 24), 20.0, 400.0);
        const MusicalTime here = musicalAt(in.ns);
        MusicalTime at = here;
        if (clkCount_ >= 0) {
            const MusicalTime said = clkCount_ * kClock;
            at = std::abs(said - here) > kQuarter ? said : here + (said - here) / 4;
        }
        anchorNs_ = in.ns; anchorT_ = at;
        bpm_ = bpm;
    }
    if (clkCount_ >= 0) ++clkCount_;
}

// Play with the host: the music's time is the host's beat, so from where the host starts, the music is what
// the song has there (played through in silence to it); before beat 0 (a count-in), it waits for 0.
void EngineHost::startWithHost(uint64_t nowNs, gs_sink sink, void* ctx) {
    originBeat_ = 0;
    if (hostBeat_ <= 0) { startPlaying(nowNs + static_cast<uint64_t>(-hostBeat_ * 60e9 / bpm_), nowNs, sink, ctx); return; }
    startPlaying(nowNs, nowNs, sink, ctx);
    seek(static_cast<MusicalTime>(std::llround(hostBeat_ * static_cast<double>(kQuarter))));
}

void EngineHost::processBlock(const gs_block& b, gs_sink sink, void* ctx) {
    if (b.sample_rate <= 0 || b.frames == 0) return;
    block_ = true;
    nsPerFrame_ = 1e9 / b.sample_rate;
    blockFrames_ = b.frames;
    const uint64_t nowNs = static_cast<uint64_t>(static_cast<double>(std::max<int64_t>(0, b.sample_time)) * nsPerFrame_) + 1'000'000'000;
    blockNs_ = nowNs;
    lookaheadNs_.store(static_cast<uint64_t>(b.frames * nsPerFrame_), std::memory_order_relaxed);   // exactly this block
    blockBeat_ = b.has_beat && b.bpm >= 10 && b.bpm <= 400;
    if (blockBeat_) meetBeat(b.beat, b.bpm, b.playing != 0, nowNs, sink, ctx);
    process(nowNs, sink, ctx);
}

void EngineHost::meetBeat(double beat, double bpm, bool playing, uint64_t nowNs, gs_sink sink, void* ctx) {
    hostBeat_ = beat;
    playReq_.store(playing, std::memory_order_release);
    tempoReq_.store(bpm, std::memory_order_release);
    if (!playing_) bpm_ = bpm;
    if (playing_ && eng_ && playing) {
        const MusicalTime t = static_cast<MusicalTime>(std::llround((beat - originBeat_) * static_cast<double>(kQuarter)));
        const MusicalTime expected = musicalAt(nowNs);
        if (std::abs(t - expected) > kQuarter / 8) stopPlaying(nowNs, sink, ctx);   // a loop or a jump: again, from the new position
        else { anchorNs_ = nowNs; anchorT_ = t; bpm_ = bpm; }
    }
}

// Led by a shared beat on the process clock (Ableton Link), as a plug-in by its host's beat. The beat is given at
// f->ns and carried to now at its tempo. When it stops leading, the anchor and tempo stay as they are: the music goes
// on without a jump, at the tempo it had.
void EngineHost::processFollow(uint64_t nowNs, const gs_follow* f, gs_sink sink, void* ctx) {
    if (!f || !(f->bpm >= 10 && f->bpm <= 400) || !std::isfinite(f->beat)) {
        if (follow_) { follow_ = false; tempoReq_.store(bpm_, std::memory_order_release); }
        process(nowNs, sink, ctx);
        return;
    }
    if (!follow_) { follow_ = true; originBeat_ = 0; }   // the beat counts from the music's start
    const double beat = f->beat + static_cast<double>(static_cast<int64_t>(nowNs - f->ns)) * f->bpm / 60e9;
    meetBeat(beat, f->bpm, f->playing != 0, nowNs, sink, ctx);
    process(nowNs, sink, ctx);
}

double EngineHost::beatAt(uint64_t ns) const {
    if (!playing_ || !eng_) return std::nan("");
    return static_cast<double>(musicalAt(ns)) / static_cast<double>(kQuarter) + (follow_ ? originBeat_ : 0.0);
}

void EngineHost::process(uint64_t nowNs, gs_sink sink, void* ctx) {
    struct Busy { std::atomic<bool>& b; explicit Busy(std::atomic<bool>& x) : b(x) { b.store(true, std::memory_order_release); } ~Busy() { b.store(false, std::memory_order_release); } } busy(inProcess_);
    const bool want = playReq_.load(std::memory_order_acquire);
    if (!playing_) adoptPending();
    if (!eng_) return;
    answerPattern();
    buf_.clear();
    const bool waitClock = clkWaiting_ && !playing_ && clockInOn_.load(std::memory_order_relaxed);   // Start came: play at its first clock
    if (!want && waitClock) clkWaiting_ = false;
    if (want && !playing_ && !waitClock) {
        if (beatLeads()) startWithHost(nowNs, sink, ctx);
        else startPlaying(nowNs + lookaheadNs_.load(std::memory_order_acquire), nowNs, sink, ctx);   // play: from the start, a lookahead from now
    }
    else if (!want && playing_) stopPlaying(nowNs, sink, ctx);
    if (clkPeriod_ > 0 && (!clockInOn_.load(std::memory_order_relaxed) || (nowNs > clkLast_ && nowNs - clkLast_ > 500'000'000))) {
        clkPeriod_ = 0; clkLast_ = 0;                // the clock stopped coming: the tempo is ours again
        tempoReq_.store(bpm_, std::memory_order_release);
    }
    if (playing_) {
        if (const double b = tempoReq_.load(std::memory_order_acquire); clkPeriod_ == 0 && b != bpm_ && b >= 10 && b <= 400) {
            anchorNs_ = hostAt(rendered_);               // continue from the point rendered, at the new tempo
            anchorT_ = rendered_;
            bpm_ = b;
        }
    } else if (const double b = tempoReq_.load(std::memory_order_acquire); clkPeriod_ == 0 && b >= 10 && b <= 400) {
        bpm_ = b;                                    // stopped: the tempo asked for is the tempo shown, and the one Play starts at
    }
    if (beginWanted_.exchange(false, std::memory_order_acq_rel)) { const Command b = cmdBeginTransition(); remember(b); eng_->apply(b, buf_); }
    Command c;
    while (cmds_.pop(c)) { remember(c); eng_->apply(c, buf_); }
    answerPhrase();   // at the engine's time: the point rendered so far
    In in;
    while (in_.pop(in)) {
        if (in.status >= 0xF0) { followClock(in, nowNs, sink, ctx); continue; }
        if (!playing_) continue;
        InputEvent ie;
        ie.time = std::max(rendered_, musicalAt(in.ns) + eng_->outputLatency());
        ie.port = in.port; ie.status = in.status; ie.d1 = in.d1; ie.d2 = in.d2;
        eng_->input().push(ie);
    }
    if (playing_ && cutWanted_.load(std::memory_order_acquire) && pending_.load(std::memory_order_acquire)) {
        if (cutAt_ < 0) { const MusicalTime b = eng_->barLength(); cutAt_ = (rendered_ + b - 1) / b * b; }
        const MusicalTime cutEnd = cutAt_ + eng_->outputLatency();   // render time runs a latency ahead of heard time
        if (rendered_ >= cutEnd && !retired_.load(std::memory_order_acquire)) {   // the bar line: the old scene ends here
            if (cutAt_ > eng_->now()) eng_->render(cutAt_, buf_);   // the old scene's notes before the bar line…
            eng_->drain(cutEnd, buf_);                            // …out, late ones too; none of the bar after
            clocksTo(cutAt_, nowNs, sink, ctx);           // the old scene's clocks, to the bar line
            eng_->stop(buf_);
            for (const auto& e : buf_) emit(e, nowNs, sink, ctx);
            buf_.clear();
            Engine* n = pending_.exchange(nullptr, std::memory_order_acq_rel);
            n->inherit(*eng_);
            const uint64_t at = hostAt(cutAt_);
            retired_.store(eng_, std::memory_order_release);
            eng_ = n;
            live_.store(n, std::memory_order_release);
            voiceMask_.fill(0);                          // voices may sit elsewhere: the scene carries their settings
            eng_->start();
            reapply();
            anchorNs_ = at; anchorT_ = rendered_ = 0;
            if (beatLeads()) originBeat_ += static_cast<double>(cutAt_) / static_cast<double>(kQuarter);   // the host's beat where the new 0 is
            clockNext_ = 0;
            ++generation_; adoptSeen_ = eng_->adoptions();
            cutAt_ = -1;
            cutWanted_.store(false, std::memory_order_release);
            changing_.store(false, std::memory_order_release);
        }
    }
    recTick(nowNs);
    if (playing_ && seeking_ && !seekStep(nowNs)) {}   // still on the way to the song position: silent this time
    else if (playing_) {
        const uint64_t horizon = nowNs + lookaheadNs_.load(std::memory_order_acquire);
        MusicalTime t1 = musicalAt(horizon) + eng_->outputLatency();
        if (cutAt_ >= 0) t1 = std::min(t1, cutAt_ + eng_->outputLatency());   // the old scene: everything heard before its last bar line
        // A passage kept: the engine's state at the next bar line, once the render reaches it. Serialising allocates;
        // it is done once, when asked, and the notes are scheduled a lookahead ahead, so nothing is heard late.
        if (const int cw = capWant_.load(std::memory_order_acquire); cw != 0 && cw != capDone_.load(std::memory_order_relaxed)
                && cutAt_ < 0 && !txBegun_ && eng_->transitionPhase() == 0) {
            const MusicalTime b = eng_->barLength();
            const MusicalTime at = (eng_->now() + b - 1) / b * b;
            if (t1 >= at) {
                if (at > eng_->now()) eng_->render(at, buf_);
                capState_ = saveRuntimeState(*eng_).dump();
                capBar_ = at / b;
                capDone_.store(cw, std::memory_order_release);
            }
        }
        if (t1 > rendered_) {
            if (cutAt_ >= 0 && t1 > cutAt_) {            // generated to the bar line, and what it scheduled out: not the next bar
                if (cutAt_ > eng_->now()) eng_->render(cutAt_, buf_);
                eng_->drain(t1, buf_);
            } else eng_->render(t1, buf_);
            rendered_ = t1;
        }
        clocksTo(rendered_ - eng_->outputLatency(), nowNs, sink, ctx);   // as heard: the notes are delayed by the latency
    }
    for (const auto& e : buf_) emit(e, nowNs, sink, ctx);
    flush(sink, ctx);
    if (eng_->adoptions() != adoptSeen_) { adoptSeen_ = eng_->adoptions(); ++generation_; }
    if (txBegun_ && eng_->transitionPhase() == 0) { txBegun_ = false; changing_.store(false, std::memory_order_release); }   // its events are out: the next change may come
    if (nowNs - lastSnapNs_ >= 16'000'000 || !playing_) publish(nowNs);
}

void EngineHost::publish(uint64_t nowNs) {
    lastSnapNs_ = nowNs;
    std::size_t k = 0;                                   // notes whose time has come
    for (std::size_t i = 0; i < shown_.size(); ++i) {
        const Shown& s = shown_[i];
        if (s.ns > nowNs) { shown_[k++] = s; continue; }
        gs_note_event& ev = log_[logEnd_ % GS_NOTE_LOG];
        ev.beats = static_cast<double>(musicalAt(s.ns)) / static_cast<double>(kQuarter);
        ev.seq = ++logEnd_; ev.voice = s.voice; ev.note = s.note; ev.on = s.on ? 1 : 0;
        auto& bits = sounding_[static_cast<std::size_t>(s.voice)][s.note >> 6];
        const uint64_t bit = uint64_t{1} << (s.note & 63);
        bits = s.on ? (bits | bit) : (bits & ~bit);
    }
    shown_.resize(k);

    gs_snapshot& s = snaps_[static_cast<std::size_t>(back_)];
    s.serial = ++serial_;
    s.playing = playing_;
    s.bpm = bpm_;
    const Engine& e = *eng_;
    s.beats_per_bar = e.scene().beatsPerBar;
    s.beat_unit = e.scene().beatUnit;
    const MusicalTime t = playing_ ? std::max<MusicalTime>(0, musicalAt(nowNs)) : 0;
    s.bar = t / e.barLength();
    s.beat = static_cast<double>(t - s.bar * e.barLength()) / static_cast<double>(kQuarter);
    const HarmonicContext& h = e.harmony();
    s.tonic = h.tonic; s.scale = h.scaleIndex;
    s.chord_pcs = chordPitchClasses(h).mask;
    s.chord_root = h.chordPcs ? h.chordRootPc : (h.scale.n ? (h.tonic + h.scale.offs[static_cast<std::size_t>(floorMod(h.chordRootDegree, h.scale.n))]) % 12 : -1);
    for (int m = 0; m < kMacroCount; ++m) {
        const auto k = static_cast<Macro>(m);
        s.macros[m] = static_cast<int16_t>(e.macro(k));
        s.macros_live[m] = static_cast<int16_t>(e.macroLive(k, t));
        const MacroMod& mm = e.macroMod(k);
        s.lfo_shape[m] = static_cast<uint8_t>(mm.shape);
        s.lfo_depth[m] = static_cast<int16_t>(mm.active() ? mm.depthPermille : 0);
        s.lfo_beats[m] = mm.active() ? static_cast<double>(mm.period) / static_cast<double>(kQuarter) : 0.0;
    }
    for (int m = 0; m < kMacroCount; ++m) {
        const auto a = e.automation(static_cast<Macro>(m));
        s.auto_lo[m] = static_cast<uint16_t>(a.lo); s.auto_hi[m] = static_cast<uint16_t>(a.hi);
        s.form_target[m] = static_cast<int16_t>(e.formTarget(static_cast<Macro>(m)));
    }
    s.gravity = static_cast<int16_t>(e.gravity());
    s.chromaticism = static_cast<int16_t>(e.chromaticism());
    s.harmony_tension = static_cast<int16_t>(e.harmonyState().tensionPermille);
    s.harmony_rate = static_cast<int16_t>(std::min(e.harmonyState().ratePermille, 8000));
    s.tension_budget = static_cast<int16_t>(e.tensionBudget());
    s.position_beats = static_cast<double>(t) / static_cast<double>(kQuarter);
    s.note_log_end = logEnd_;
    s.scene_tonic = e.scene().tonic;
    s.scene_scale = std::max(0, ScaleLibrary::builtin().indexOf(e.scene().scale));
    s.harmony_hold = e.harmonyState().hold ? 1 : 0;
    s.harmony_moves = e.scene().harmony.active() ? 1 : 0;
    s.scene_generation = generation_;
    s.clock_following = clkPeriod_ > 0 ? 1 : 0;
    s.recording = recState_.load(std::memory_order_relaxed);
    s.recorded = recN_.load(std::memory_order_relaxed);
    std::memcpy(s.note_log, log_.data(), sizeof(s.note_log));
    const auto f = e.formPosition();
    s.form_section = f.section; s.form_bar = f.bar; s.form_passes = f.passes; s.form_ended = f.ended;
    s.auto_held = 0;
    for (int m = 0; m < kMacroCount; ++m) {
        const auto a = e.automation(static_cast<Macro>(m));
        s.auto_state[m] = static_cast<uint8_t>(a.state);
        s.auto_pos[m] = static_cast<uint16_t>(a.length > 0 ? std::clamp<MusicalTime>(a.position * 1000 / a.length, 0, 1000) : 0);
        if (a.held) s.auto_held = static_cast<uint16_t>(s.auto_held | (1u << m));
    }
    s.voice_count = std::min(e.voiceCount(), GS_MAX_VOICES);
    for (int i = 0; i < s.voice_count; ++i) {
        const Voice& v = e.voice(i);
        auto& o = s.voices[i];
        o.step = v.stepIndex;
        o.muted = v.cfg.muted;
        o.channel = static_cast<uint8_t>(v.cfg.channel + 1);
        o.notes[0] = sounding_[static_cast<std::size_t>(i)][0];
        o.notes[1] = sounding_[static_cast<std::size_t>(i)][1];
        o.engine = static_cast<uint8_t>(v.cfg.engine);
        o.take = v.takePlaying ? 2 : (v.takePeriod > 0 ? 1 : 0);
        const Pattern& p = v.mem.current();
        o.locks = static_cast<uint8_t>((p.pitch.locked ? 1 : 0) | (p.rhythm.locked ? 2 : 0) | (p.velocity.locked ? 4 : 0));
        o.follow = v.cfg.followMode;
        o.motif_locked = v.cfg.motif.locked ? 1 : 0;
        o.markov_listening = v.mkListening ? 1 : 0;
        o.markov_heard = v.cfg.engine == genseq::EngineType::Markov ? v.mk.learned - v.mkTrained : 0;
        o.motif_phrases = v.motifPhrase;
        o.motif_moved = v.cfg.engine == genseq::EngineType::Motif && !(v.motifCur == v.motifOrig) ? 1 : 0;
        o.euclid_pulses = static_cast<uint8_t>(std::clamp(v.cfg.euclid.pulses, 0, 255));
        o.euclid_steps = static_cast<uint8_t>(std::clamp(v.cfg.euclid.steps, 0, 255));
        o.turing_knob = static_cast<int16_t>(v.mb.knob);
        o.undo = static_cast<uint16_t>(std::min<std::size_t>(v.mem.historySize(), 65535));
        o.varies = genseq::voiceVaries(v) ? 1 : 0;
        o.var_undo = static_cast<uint8_t>(v.var.undoN); o.var_redo = static_cast<uint8_t>(v.var.redoN);
        o.var_pending = v.var.pending ? 1 : 0;
        o.var_slots = v.var.slotMask;
        o.var_frozen = v.var.freeze ? 1 : 0;
        o.var_differs = v.var.differs ? 1 : 0;
        o.var_lanes = genseq::varyLanes(v);
        o.var_serial = v.var.serial;
        o.var_at = !v.var.pending ? -1.0 : (v.var.pendingCycle ? -2.0 : static_cast<double>(v.var.pendingAt) / static_cast<double>(genseq::kQuarter));
        o.phase_offset = eng_->phaseOffsetSteps(v);
        o.phase_goal = v.phaseGoal;
        o.cycles = static_cast<uint32_t>(v.cycles);
        o.register_base = static_cast<int16_t>(v.cfg.registerBase);
        o.cycle_pos = v.rpos; o.cycle_len = v.mem.current().rhythm.length;
        {   // rendering runs ahead of now: a cycle that has begun in the engine may not have begun in the room yet
            const MusicalTime cs = v.cycleStart >= 0 && v.cycleStart <= t ? v.cycleStart
                                 : (v.cycleStartBefore >= 0 && v.cycleStartBefore <= t ? v.cycleStartBefore : -1);
            o.cycle_start = cs < 0 ? -1.0 : static_cast<double>(cs) / static_cast<double>(genseq::kQuarter);
            const auto& rh = v.mem.current().rhythm;                 // a step may last several step lengths
            int64_t steps = 0;
            for (int k = 0; k < rh.length; ++k) steps += std::max<int>(1, rh.at(k).duration);
            o.cycle_beats = static_cast<double>(steps * v.cfg.stepLen) / static_cast<double>(genseq::kQuarter);
        }
        o.phase_state = static_cast<uint8_t>(v.phaseReturn ? 3 : (v.phaseNext == genseq::kNever && v.phaseStage == 0) ? 0 : (v.phaseAuto ? 2 : 1));
        o.phase_mode = static_cast<uint8_t>(v.cfg.phasing.mode);
        o.phase_direction = static_cast<int8_t>(v.cfg.phasing.direction >= 0 ? 1 : -1);
        o.phase_transition = static_cast<double>(v.cfg.phasing.transition) / static_cast<double>(genseq::kQuarter);
        o.phase_hold = static_cast<double>(v.cfg.phasing.hold) / static_cast<double>(genseq::kQuarter);
        o.density = static_cast<int16_t>(v.mb.density); o.octave = static_cast<int16_t>(v.mb.octave);
        o.velocity = static_cast<int16_t>(v.mb.velOffset); o.length = static_cast<int16_t>(v.mb.gateScale);
        o.swing = static_cast<int16_t>(v.mb.swing); o.gate = static_cast<int16_t>(v.cfg.noteGate);
    }
    s.late_events = late_;
    back_ = middle_.exchange(back_ | 4, std::memory_order_acq_rel) & 3;
}

bool EngineHost::snapshot(gs_snapshot& out) {
    if (!(middle_.load(std::memory_order_acquire) & 4)) { out = snaps_[static_cast<std::size_t>(front_)]; return false; }
    front_ = middle_.exchange(front_, std::memory_order_acq_rel) & 3;
    out = snaps_[static_cast<std::size_t>(front_)];
    return true;
}

} // namespace genseq

// ---- the C API

using genseq::EngineHost;
struct gs_host { EngineHost h; };

namespace {
int report(bool ok, const std::string& e, char* err, int len) {
    if (!ok && err && len > 0) { std::strncpy(err, e.c_str(), static_cast<std::size_t>(len - 1)); err[len - 1] = 0; }
    return ok ? 1 : 0;
}
int push(gs_host* h, const genseq::Command& c) { return h->h.send(c) ? 1 : 0; }
}

extern "C" {
gs_host* gs_host_create(void) { return new gs_host; }
void gs_host_destroy(gs_host* h) { delete h; }
int gs_host_load_json(gs_host* h, const char* json, char* err, int len) { std::string e; return report(h->h.loadJson(json, &e), e, err, len); }
int gs_host_reload_json(gs_host* h, const char* json, char* err, int len) { std::string e; return report(h->h.loadJson(json, &e, true), e, err, len); }
int gs_host_load_file(gs_host* h, const char* path, char* err, int len) { std::string e; return report(h->h.loadFile(path, &e), e, err, len); }
const char* gs_host_scene_name(const gs_host* h) { return h->h.sceneName().c_str(); }
int gs_host_voice_count(const gs_host* h) { return h->h.voiceCount(); }
const char* gs_host_voice_name(const gs_host* h, int v) { return v >= 0 && v < h->h.voiceCount() ? h->h.voiceName(v).c_str() : ""; }
const char* gs_host_voice_id(const gs_host* h, int v) { return v >= 0 && v < h->h.voiceCount() ? h->h.voiceId(v).c_str() : ""; }
int gs_host_form_section_count(const gs_host* h) { return h->h.sectionCount(); }
const char* gs_host_form_section_name(const gs_host* h, int i) { return i >= 0 && i < h->h.sectionCount() ? h->h.sectionName(i).c_str() : ""; }
int gs_host_form_section_bars(const gs_host* h, int i) { return i >= 0 && i < h->h.sectionCount() ? h->h.sectionBars(i) : 0; }
const char* gs_scale_name(int i) {
    const auto& lib = genseq::ScaleLibrary::builtin();
    return i >= 0 && i < lib.size() ? lib.at(i).name.c_str() : "";
}
const char* gs_macro_name(int m) { return m >= 0 && m < genseq::kMacroCount ? genseq::macroName(m) : ""; }
void gs_host_play(gs_host* h) { h->h.play(); }
void gs_host_stop(gs_host* h) { h->h.stop(); }
void gs_host_set_tempo(gs_host* h, double bpm) { h->h.setTempo(bpm); }
void gs_host_set_lookahead_ms(gs_host* h, double ms) { h->h.setLookahead(ms); }
void gs_host_process(gs_host* h, uint64_t now, gs_sink sink, void* ctx) { h->h.process(now, sink, ctx); }
void gs_host_process_block(gs_host* h, const gs_block* b, gs_sink sink, void* ctx) { if (h && b) h->h.processBlock(*b, sink, ctx); }
void gs_host_process_follow(gs_host* h, uint64_t now, const gs_follow* f, gs_sink sink, void* ctx) { if (h) h->h.processFollow(now, f, sink, ctx); }
double gs_host_beat_at(gs_host* h, uint64_t ns) { return h ? h->h.beatAt(ns) : std::nan(""); }
void gs_host_midi_in(gs_host* h, uint64_t ns, int port, const uint8_t* b, int len) { h->h.midiIn(ns, port, b, len); }
int gs_host_set_macro(gs_host* h, int m, double v) {
    if (m < 0 || m >= genseq::kMacroCount) return 0;
    return push(h, genseq::cmdSetMacro(static_cast<genseq::Macro>(m), std::clamp(v, 0.0, 1.0)));
}
int gs_host_macro_lfo(gs_host* h, int m, int shape, double beats, double depth) {
    if (m < -1 || m >= genseq::kMacroCount || shape < 0 || shape > static_cast<int>(genseq::ModShape::Smooth)) return 0;
    const auto period = static_cast<genseq::MusicalTime>(std::clamp(beats, 0.0, 1e6) * 96 + 0.5) * genseq::kMacroModUnit;
    return push(h, genseq::cmdMacroMod(m, static_cast<genseq::ModShape>(shape), period, depth));
}
int gs_host_set_gravity(gs_host* h, double v) { return push(h, genseq::cmdGravity(v)); }
int gs_host_set_chromaticism(gs_host* h, double v) { return push(h, genseq::cmdChromaticism(v)); }
int gs_host_set_harmony_tension(gs_host* h, double v) { return push(h, genseq::cmdHarmonyTension(v)); }
int gs_host_set_harmony_rate(gs_host* h, double r) { return push(h, genseq::cmdHarmonyRate(std::clamp(r, 0.125, 8.0))); }
int gs_host_set_tension_budget(gs_host* h, double v) { return push(h, genseq::cmdTensionBudget(v)); }
int gs_scale_count(void) { return genseq::ScaleLibrary::builtin().size(); }
const char* gs_scale_key(int i) {
    const auto& lib = genseq::ScaleLibrary::builtin();
    return i >= 0 && i < lib.size() ? lib.at(i).key.c_str() : "";
}
uint16_t gs_scale_pcs(int i) {
    const auto& lib = genseq::ScaleLibrary::builtin();
    return i >= 0 && i < lib.size() ? lib.at(i).pcs.mask : 0;
}
int gs_scale_phrase_frame(int i) { return genseq::phraseFrameIndex(i); }
int gs_scale_phrase_degree(int i, int degree) { return genseq::phraseDegreeIn(i, degree); }
int gs_scale_canonical(int i) {
    const auto& lib = genseq::ScaleLibrary::builtin();
    if (i < 0 || i >= lib.size() || lib.at(i).aliasOf.empty()) return i;
    const int j = lib.indexOf(lib.at(i).aliasOf);
    return j < 0 ? i : j;
}
int gs_scale_category(int i) {
    const auto& lib = genseq::ScaleLibrary::builtin();
    if (i < 0 || i >= lib.size() || !lib.at(i).aliasOf.empty()) return -1;
    return static_cast<int>(lib.at(i).category);
}
int gs_host_set_key(gs_host* h, int tonic, int scale, int q) {
    if (q < 0 || q > 4) return 0;
    if (tonic < 0 || scale < 0) { tonic = h->h.sceneTonic(); scale = h->h.sceneScale(); }   // the scene's own key
    if (scale >= genseq::ScaleLibrary::builtin().size()) return 0;
    return push(h, genseq::cmdSetKey(tonic, scale, static_cast<genseq::HarmonyQuantize>(q)));
}
int gs_host_harmony(gs_host* h, int op, int q) {
    if (q < 0 || q > 4) return 0;
    const auto hq = static_cast<genseq::HarmonyQuantize>(q);
    switch (op) {
        case 0: return push(h, genseq::cmdHarmonyAdvance(hq));
        case 1: return push(h, genseq::cmdHarmonyHold(hq));
        case 2: return push(h, genseq::cmdHarmonyResume(hq));
        case 3: return push(h, genseq::cmdHarmonyResolve(hq));
        default: return 0;
    }
}
int gs_host_harmony_select(gs_host* h, const char* symbol, int q) {
    genseq::Command c;
    if (!symbol || q < 0 || q > 4 || !genseq::cmdHarmonySelect(symbol, static_cast<genseq::HarmonyQuantize>(q), c)) return 0;
    return push(h, c);
}
int gs_host_auto_record(gs_host* h, int m, int bars) { return push(h, genseq::cmdAutoRecord(m, bars)); }
int gs_host_auto_lane(gs_host* h, int m, int op) { return push(h, genseq::cmdAutoLane(m, static_cast<genseq::AutoOp>(op))); }
int gs_host_form_goto(gs_host* h, int s) { return push(h, genseq::cmdFormGoto(s)); }
int gs_host_mute(gs_host* h, int v, int muted) { return push(h, {genseq::CommandType::SetMute, static_cast<int8_t>(v), muted ? 1 : 0, 0, 0}); }
const char* gs_engine_name(int e) { return e >= 0 && e <= static_cast<int>(genseq::EngineType::Cellular) ? genseq::toString(static_cast<genseq::EngineType>(e)) : ""; }
namespace {
int voiceCmd(gs_host* h, genseq::CommandType t, int v, int32_t a = 0, int32_t b = 0, int32_t c = 0) {
    if (v < 0 || v >= GS_MAX_VOICES) return 0;
    return push(h, {t, static_cast<int8_t>(v), a, b, c});
}
}
int gs_host_voice_set(gs_host* h, int v, int what, int value) {
    if (what < 0 || what > 6) return 0;
    if (what == 5 && (value < 1 || value > 16)) return 0;
    return voiceCmd(h, genseq::CommandType::SetVoicePerf, v, what, what == 5 ? value - 1 : value);
}
int gs_host_voice_pattern(gs_host* h, int v, int op) {
    using T = genseq::CommandType;
    switch (op) {
        case 0: return voiceCmd(h, T::MutateNow, v);
        case 1: return voiceCmd(h, T::Undo, v);
        case 2: return voiceCmd(h, T::RestoreOriginal, v);
        default: return 0;
    }
}
int gs_host_voice_vary(gs_host* h, int v, int op, int targets, int extent, int intensity, int source, int when) {
    if (op < 0 || op >= genseq::kVaryOps || extent < 0 || extent > 4 || when < 0 || when > 4 || (targets & ~genseq::VaryAll)) return 0;
    genseq::VarySpec s;
    s.op = static_cast<genseq::VaryOp>(op);
    s.targets = static_cast<uint8_t>(targets);
    s.extent = static_cast<genseq::VaryExtent>(extent);
    s.intensity = std::clamp(intensity, 0, 1000);
    s.source = source ? genseq::VarySource::Current : genseq::VarySource::Reference;
    const genseq::Command c = genseq::cmdVary(v, s, static_cast<genseq::VaryWhen>(when));
    return voiceCmd(h, c.type, v, c.a, c.b, c.c);
}
int gs_host_voice_vary_memory(gs_host* h, int v, int op, int b, int when) {
    if (op < 0 || op > 9 || op == 8 || when < 0 || when > 4) return 0;
    return voiceCmd(h, genseq::CommandType::VaryMemory, v, op, b, when);
}
int gs_host_voice_lock(gs_host* h, int v, int layer, int on) {
    if (layer < 0 || layer > 2) return 0;
    return voiceCmd(h, genseq::CommandType::SetLayerLock, v, layer, on ? 1 : 0);
}
int gs_host_voice_follow(gs_host* h, int v, int mode) { return mode < 0 || mode > 3 ? 0 : voiceCmd(h, genseq::CommandType::SetChordFollow, v, mode); }
int gs_host_voice_take(gs_host* h, int v, int bars) { return voiceCmd(h, genseq::CommandType::Take, v, std::clamp(bars, -1, 64)); }
namespace {
void toC(const genseq::Phrase& p, gs_phrase* o) {
    *o = gs_phrase{};
    o->count = static_cast<uint16_t>(std::min<std::size_t>(p.notes.size(), GS_PHRASE_NOTES));
    for (int i = 0; i < o->count; ++i) {
        const auto& n = p.notes[static_cast<std::size_t>(i)];
        o->notes[i] = {n.degree, n.alter, n.vel, n.gate, n.at, n.len};
    }
    o->length = p.length; o->bar = p.bar; o->unit = p.unit;
    o->kind = static_cast<uint8_t>(p.kind); o->character = static_cast<uint8_t>(p.character);
    o->shape = p.shape; o->surface = p.surface;
}
void fromC(const gs_phrase* i, genseq::Phrase& p) {
    p = genseq::Phrase{};
    for (int k = 0; k < std::min<int>(i->count, GS_PHRASE_NOTES); ++k) {
        const auto& n = i->notes[k];
        genseq::PhraseNote x;
        x.degree = n.degree; x.alter = n.alter; x.at = n.at; x.len = n.len; x.vel = n.vel; x.gate = n.gate;
        p.notes.push_back(x);
    }
    p.bar = std::clamp<int32_t>(i->bar, 2 * genseq::kPhraseTPQ, 8 * genseq::kPhraseTPQ); p.length = std::clamp<int32_t>(i->length, 1, genseq::kPhraseMaxBars * p.bar);
    p.kind = static_cast<genseq::PhraseKind>(std::min<int>(i->kind, static_cast<int>(genseq::PhraseKind::Count) - 1));
    p.character = static_cast<genseq::PhraseCharacter>(std::min<int>(i->character, static_cast<int>(genseq::PhraseCharacter::Count) - 1));
    p.shape = i->shape; p.surface = i->surface;
    p.unit = i->unit == 8 ? 8 : 4;
}
} // namespace

void gs_phrase_generate(int kind, int character, int bars, int beats, int unit, uint32_t shape, uint32_t surface, gs_phrase* out) {
    if (!out) return;
    genseq::Phrase p;
    genseq::phraseGenerate(static_cast<genseq::PhraseKind>(std::clamp(kind, 0, 2)), static_cast<genseq::PhraseCharacter>(std::clamp(character, 0, 3)),
                           bars, beats, unit, shape, surface, p);
    toC(p, out);
}
void gs_phrase_more(const gs_phrase* in, uint32_t surface, gs_phrase* out) {
    if (!in || !out) return;
    genseq::Phrase a, b;
    fromC(in, a);
    genseq::phraseMore(a, surface, b);
    toC(b, out);
}
int gs_phrase_develop(const gs_phrase* in, uint32_t seed, gs_phrase* out) {
    if (!in || !out) return -1;
    genseq::Phrase a, b;
    fromC(in, a);
    const auto d = genseq::phraseDevelop(a, seed, b);
    toC(b, out);
    return d == genseq::PhraseDev::Count ? -1 : static_cast<int>(d);
}
const char* gs_phrase_develop_name(int step) {
    return step < 0 || step >= static_cast<int>(genseq::PhraseDev::Count) ? "" : genseq::phraseDevName(static_cast<genseq::PhraseDev>(step));
}
int gs_phrase_simplify(const gs_phrase* in, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseSimplify(a, b);
    toC(b, out);
    return ok ? 1 : 0;
}
void gs_phrase_answer(const gs_phrase* in, gs_phrase* out) {
    if (!in || !out) return;
    genseq::Phrase a, b;
    fromC(in, a);
    genseq::phraseAnswer(a, b);
    toC(b, out);
}
int gs_phrase_develop_step(const gs_phrase* in, int step, uint32_t seed, gs_phrase* out) {
    if (!in || !out || step < 0 || step >= static_cast<int>(genseq::PhraseDev::Count)) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseDevelopStep(a, static_cast<genseq::PhraseDev>(step), seed, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_phrase_scale(const gs_phrase* in, int num, int den, int restate, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseScale(a, num, den, restate != 0, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_phrase_syncopate(const gs_phrase* in, uint32_t seed, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseSyncopate(a, seed, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_phrase_displace(const gs_phrase* in, int ticks, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseDisplace(a, ticks, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_phrase_contour(const gs_phrase* in, int from, int to, const float* curve, int n, uint32_t seed, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseContour(a, from, to, curve, n, seed, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_phrase_rhythm(const gs_phrase* in, int from, int to, const int32_t* at, const uint8_t* vel, int n, uint32_t seed, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b;
    fromC(in, a);
    const bool ok = genseq::phraseRhythm(a, from, to, at, vel, n, seed, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_notate(const gs_phrase* p, int tonic, int scale, int register_base, gs_nevent* events, int cap,
              gs_nmeasure* measures, int mcap, gs_ninfo* info) {
    if (!p) return -1;
    genseq::Phrase a; fromC(p, a);
    genseq::NStaff st;
    genseq::notate(a, {tonic, scale}, register_base, st);
    if (info) { info->clef = st.clef; info->fifths = st.fifths; info->measures = static_cast<int32_t>(st.measures.size()); }
    if (static_cast<int>(st.events.size()) > cap || static_cast<int>(st.measures.size()) > mcap) return -1;
    for (std::size_t i = 0; i < st.measures.size() && measures; ++i) {
        const auto& m = st.measures[i];
        measures[i] = {m.start, m.length, m.num, m.den, static_cast<uint8_t>(m.showTime ? 1 : 0)};
    }
    for (std::size_t i = 0; i < st.events.size() && events; ++i) {
        const auto& e = st.events[i];
        gs_nevent& o = events[i];
        o.at = e.at; o.dur = e.dur; o.rest = e.rest; o.whole_rest = e.wholeRest;
        o.type = static_cast<uint8_t>(e.type); o.dots = e.dots; o.tie_start = e.tieStart; o.tie_end = e.tieEnd;
        o.letter = e.letter; o.octave = e.octave; o.alter = e.alter; o.accidental = e.accidental;
        o.midi = e.midi; o.beam = e.beam; o.source = e.source; o.measure = e.measure; o.vel = e.vel;
    }
    return static_cast<int>(st.events.size());
}
namespace {
void partsOf(const gs_phrase* const* phrases, const int* regs, const char* const* names, const int* channels, int n,
             std::vector<genseq::Phrase>& store, std::vector<genseq::NotePart>& parts) {
    store.resize(static_cast<std::size_t>(std::max(0, n)));
    for (int i = 0; i < n; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        fromC(phrases[i], store[ui]);
    }
    for (int i = 0; i < n; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        genseq::NotePart p;
        p.phrase = &store[ui];
        p.registerBase = regs ? regs[i] : 60;
        p.name = names && names[i] ? names[i] : "Voice";
        p.channel = channels ? channels[i] : i + 1;
        parts.push_back(p);
    }
}
} // namespace
int gs_score_recording_musicxml(const unsigned char* smf, int length, int tonic, int scale, int beats_per_bar, int beat_unit,
                                char* out, int cap, int* parts) {
    if (parts) *parts = 0;
    if (!smf || length <= 0) return 0;
    const std::string x = genseq::recordingMusicXML(smf, static_cast<std::size_t>(length), genseq::NotationKey{tonic, scale}, beats_per_bar, beat_unit, parts);
    if (x.empty()) return 0;
    if (out && cap > 0) {
        const std::size_t k = std::min(x.size(), static_cast<std::size_t>(cap - 1));
        std::memcpy(out, x.data(), k);
        out[k] = 0;
    }
    return static_cast<int>(x.size());
}
int gs_score_musicxml(const gs_phrase* const* phrases, const int* register_bases, const char* const* names, int n,
                      int tonic, int scale, double bpm, char* out, int cap) {
    if (!phrases || n <= 0) return 0;
    std::vector<genseq::Phrase> store; std::vector<genseq::NotePart> parts;
    partsOf(phrases, register_bases, names, nullptr, n, store, parts);
    const std::string x = genseq::scoreMusicXML(parts, {tonic, scale}, bpm);
    if (out && cap > static_cast<int>(x.size())) { std::memcpy(out, x.data(), x.size()); out[x.size()] = 0; }
    return static_cast<int>(x.size());
}
int gs_score_midi(const gs_phrase* const* phrases, const int* register_bases, const char* const* names, const int* channels,
                  int n, int tonic, int scale, double bpm, uint8_t* out, int cap) {
    if (!phrases || n <= 0) return 0;
    std::vector<genseq::Phrase> store; std::vector<genseq::NotePart> parts;
    partsOf(phrases, register_bases, names, channels, n, store, parts);
    const std::vector<uint8_t> f = genseq::scoreMidiFile(parts, {tonic, scale}, bpm);
    if (out && cap >= static_cast<int>(f.size())) std::memcpy(out, f.data(), f.size());
    return static_cast<int>(f.size());
}
int gs_phrase_harmonize(const gs_phrase* melody, int scale, int style, int texture, int slot_len, uint32_t seed,
                        gs_phrase* upper, gs_phrase* middle, gs_phrase* bass, gs_harmony_info* info) {
    if (!melody || style < 0 || (style & 15) >= static_cast<int>(genseq::HarmonyStyle::Count) || texture < 0 || texture > 1) return 0;
    const auto& lib = genseq::ScaleLibrary::builtin();
    const genseq::ScaleShape sh = genseq::ScaleShape::fromSet(lib.at(scale >= 0 && scale < lib.size() ? scale : 0).pcs);
    genseq::Phrase m; fromC(melody, m);
    genseq::Harmonization h;
    const bool veiled = (style & 16) != 0;
    style &= 15;
    if (!genseq::harmonize(m, sh.offs.data(), sh.n, static_cast<genseq::HarmonyStyle>(style), static_cast<genseq::HarmonyTexture>(texture), slot_len, seed, h, veiled)) return 0;
    if (upper) toC(h.upper, upper);
    if (middle) toC(h.middle, middle);
    if (bass) toC(h.bass, bass);
    if (info) {
        *info = gs_harmony_info{};
        info->slots = h.slots; info->slot_len = h.slotLen;
        for (int i = 0; i < h.slots && i < 64; ++i) {
            const auto u = static_cast<std::size_t>(i);
            info->root[i] = h.root[u]; info->quality[i] = h.quality[u]; info->seventh[i] = h.seventh[u];
        }
    }
    return 1;
}
void gs_phrase_cells_range(const gs_phrase* in, int* lo, int* hi) {
    if (!in) return;
    genseq::Phrase a; fromC(in, a);
    const genseq::PhraseRange r = genseq::phraseCellsRange(a);
    if (lo) *lo = r.lo;
    if (hi) *hi = r.hi;
}
int gs_phrase_cells(const gs_phrase* in, int level, gs_phrase* out) {
    if (!in || !out) return 0;
    genseq::Phrase a, b; fromC(in, a);
    const bool ok = genseq::phraseCells(a, level, b);
    toC(b, out);
    return ok ? 1 : 0;
}
int gs_phrase_cells_shape(const gs_phrase* in, int level, uint8_t* out, int max) {
    if (!in || !out) return 0;
    genseq::Phrase a; fromC(in, a);
    return genseq::phraseCellsShape(a, level, out, max);
}
void gs_phrase_build(const gs_phrase* in, int count, uint32_t seed, gs_phrase* out) {
    if (!in || !out) return;
    genseq::Phrase a, b; fromC(in, a);
    genseq::phraseBuild(a, count, seed, b);
    toC(b, out);
}
int gs_host_voice_set_phrase(gs_host* h, int v, const gs_phrase* phrase, int when) {
    if (!h || !phrase) return 0;
    genseq::Phrase a;
    fromC(phrase, a);
    auto pat = std::make_unique<genseq::Pattern>();
    genseq::phraseToPattern(a, *pat);
    return h->h.setVoicePhrase(v, *pat, when) ? 1 : 0;
}
int gs_host_voice_set_phrase_in_place(gs_host* h, int v, const gs_phrase* phrase, int when) {
    if (!h || !phrase) return 0;
    genseq::Phrase a;
    fromC(phrase, a);
    auto pat = std::make_unique<genseq::Pattern>();
    genseq::phraseToPattern(a, *pat);
    return h->h.setVoicePhrase(v, *pat, when, true) ? 1 : 0;
}
namespace {
void ostFromC(const gs_ostinato* o, genseq::OstinatoSpec& s) {
    s = genseq::OstinatoSpec{};
    for (int i = 0; i < std::clamp<int>(o->vocab_count, 0, 8); ++i) s.vocab.push_back(o->vocab[i]);
    for (int i = 0; i < std::clamp<int>(o->order_count, 0, 16); ++i) s.order.push_back(o->order[i]);
    s.steps = o->steps; s.pulses = o->pulses; s.rotation = o->rotation; s.syncopation = o->syncopation;
    for (int i = 0; i < std::clamp<int>(o->accent_count, 0, 16); ++i) s.accents.push_back(o->accents[i]);
    for (int i = 0; i < std::clamp<int>(o->octave_count, 0, 8); ++i) s.octaves.push_back(o->octaves[i]);
    s.pedal = o->pedal; s.pedalEvery = o->pedal_every;
    s.delaySteps = o->delay_steps; s.delayRepeats = o->delay_repeats;
    s.velLow = o->vel_low; s.velHigh = o->vel_high; s.gate = o->gate;
    s.drawn = o->drawn; s.avoidEchoes = o->avoid_echoes != 0;
}
void ostToC(const genseq::OstinatoSpec& s, gs_ostinato* o) {
    *o = gs_ostinato{};
    o->vocab_count = static_cast<int32_t>(s.vocab.size()); for (std::size_t i = 0; i < s.vocab.size(); ++i) o->vocab[i] = s.vocab[i];
    o->order_count = static_cast<int32_t>(s.order.size()); for (std::size_t i = 0; i < s.order.size(); ++i) o->order[i] = s.order[i];
    o->steps = s.steps; o->pulses = s.pulses; o->rotation = s.rotation; o->syncopation = s.syncopation;
    o->accent_count = static_cast<int32_t>(s.accents.size()); for (std::size_t i = 0; i < s.accents.size(); ++i) o->accents[i] = s.accents[i];
    o->octave_count = static_cast<int32_t>(s.octaves.size()); for (std::size_t i = 0; i < s.octaves.size(); ++i) o->octaves[i] = s.octaves[i];
    o->pedal = s.pedal; o->pedal_every = s.pedalEvery;
    o->delay_steps = s.delaySteps; o->delay_repeats = s.delayRepeats;
    o->vel_low = s.velLow; o->vel_high = s.velHigh; o->gate = s.gate;
    o->drawn = s.drawn; o->avoid_echoes = s.avoidEchoes ? 1 : 0;
    o->chord_voice = -1;
}
} // namespace
int gs_host_voice_chords(gs_host* h, int v, int chord_voice, int slot, const int8_t* roots, int count, int with_phrase) {
    if (!h || (count > 0 && !roots)) return 0;
    auto pat = std::make_unique<genseq::Pattern>();
    pat->chords.voice = static_cast<int8_t>(std::clamp(chord_voice, -1, 127));
    if (count > 0 && slot > 0) {
        pat->chords.slot = static_cast<uint16_t>(std::min(slot, 65535));
        for (int i = 0; i < std::min(count, 64); ++i) pat->chords.roots.push_back(roots[i]);
    }
    return h->h.setVoicePhrase(v, *pat, with_phrase ? 6 : 7) ? 1 : 0;
}
int gs_host_voice_set_ostinato(gs_host* h, int v, const gs_ostinato* o, int when) {
    if (!h || !o) return 0;
    genseq::OstinatoSpec s; ostFromC(o, s);
    auto pat = std::make_unique<genseq::Pattern>();
    genseq::ostinatoPattern(s, *pat);
    if (o->chord_voice >= 0) {
        pat->chords.voice = static_cast<int8_t>(std::min(o->chord_voice, 127));
        if (o->chord_count > 0 && o->chord_slot > 0) {
            pat->chords.slot = static_cast<uint16_t>(std::min(o->chord_slot, 65535));
            for (int i = 0; i < std::min<int>(o->chord_count, 64); ++i) pat->chords.roots.push_back(o->chord_roots[i]);
        }
    }
    return h->h.setVoicePhrase(v, *pat, when) ? 1 : 0;
}
int64_t gs_ostinato_period(const gs_ostinato* o) {
    if (!o) return 0;
    genseq::OstinatoSpec s; ostFromC(o, s);
    return genseq::ostinatoPeriod(s);
}
int gs_ostinato_onsets(const gs_ostinato* o, uint8_t* on) {
    if (!o || !on) return 0;
    genseq::OstinatoSpec s; ostFromC(o, s);
    return genseq::ostinatoOnsets(s, on);
}
void gs_ostinato_phrase(const gs_ostinato* o, int steps, int bar_ticks, int scale_size, gs_phrase* out) {
    if (!o || !out) return;
    genseq::OstinatoSpec s; ostFromC(o, s);
    genseq::Phrase p;
    genseq::ostinatoPhrase(s, steps, bar_ticks, scale_size, p);
    toC(p, out);
}
void gs_ostinato_develop(const gs_ostinato* in, uint32_t seed, int stage, gs_ostinato* out, char* what, int len) {
    if (!in || !out) return;
    genseq::OstinatoSpec s; ostFromC(in, s);
    const char* w = nullptr;
    ostToC(genseq::ostinatoDevelop(s, seed, stage, &w), out);
    if (what && len > 0) { std::snprintf(what, static_cast<std::size_t>(len), "%s", w ? w : ""); }
}
int gs_key_move_op(int op, int home_tonic, uint16_t home_pcs, int tonic, uint16_t pcs, int away, uint16_t melody_pcs,
                   int distance, int pull, int ambiguity, int rehear, uint64_t seed, gs_key_move* out) {
    if (!out || distance < 0 || distance > 2) return 0;
    genseq::KeyMotionSpec s;
    s.distance = static_cast<genseq::KeyDistance>(distance);
    s.homePull = pull; s.ambiguity = ambiguity; s.rehear = rehear;
    const genseq::KeyPlace home{home_tonic, home_pcs}, now{tonic, pcs};
    const genseq::KeyMove m = op == 1 ? genseq::transposeMove(now, s, seed)
                            : op == 2 ? genseq::reinterpretMove(now, melody_pcs, s, seed)
                                      : genseq::nextKeyMove(home, now, away, melody_pcs, s, seed);
    *out = gs_key_move{};
    out->kind = static_cast<int32_t>(m.kind);
    out->tonic = m.to.tonic;
    out->pcs = m.to.pcs;
    out->level = m.level;
    std::snprintf(out->what, sizeof out->what, "%s", m.what ? m.what : "");
    return m.kind == genseq::KeyMoveKind::Stay ? 0 : 1;
}
uint16_t gs_phrase_pitch_classes(const gs_phrase* p, int tonic, uint16_t pcs) {
    if (!p) return 0;
    genseq::Phrase x; fromC(p, x);
    return genseq::phrasePitchClasses(x, genseq::KeyPlace{tonic, pcs});
}
void gs_phrase_reinterpret(gs_phrase* p, int register_base, int from_tonic, uint16_t from_pcs, int to_tonic, uint16_t to_pcs) {
    if (!p) return;
    genseq::Phrase x; fromC(p, x);
    genseq::reinterpretPhrase(x, register_base, genseq::KeyPlace{from_tonic, from_pcs}, genseq::KeyPlace{to_tonic, to_pcs});
    toC(x, p);
}
namespace {
void profFromC(const gs_profile* c, genseq::PhraseProfile& p) {
    p.phrases = c->phrases;
    std::copy(std::begin(c->intervals), std::end(c->intervals), p.intervals.begin());
    std::copy(std::begin(c->contour), std::end(c->contour), p.contour.begin());
    std::copy(std::begin(c->lengths), std::end(c->lengths), p.lengths.begin());
    std::copy(std::begin(c->endings), std::end(c->endings), p.endings.begin());
    p.endLong = c->end_long; p.centre = c->centre; p.range = c->range; p.density = c->density; p.repeats = c->repeats;
    p.silence = c->silence; p.velocity = c->velocity; p.gate = c->gate;
    std::copy(std::begin(c->onsets), std::end(c->onsets), p.onsets.begin());
}
}
void gs_profile_build(const gs_phrase* phrases, int n, gs_profile* out) {
    if (!out) return;
    *out = gs_profile{};
    if (!phrases || n <= 0) return;
    std::vector<genseq::Phrase> ps(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) fromC(&phrases[i], ps[static_cast<std::size_t>(i)]);
    const genseq::PhraseProfile p = genseq::phraseProfile(ps.data(), n);
    out->phrases = p.phrases;
    std::copy(p.intervals.begin(), p.intervals.end(), out->intervals);
    std::copy(p.contour.begin(), p.contour.end(), out->contour);
    std::copy(p.lengths.begin(), p.lengths.end(), out->lengths);
    std::copy(p.endings.begin(), p.endings.end(), out->endings);
    out->end_long = p.endLong; out->centre = p.centre; out->range = p.range; out->density = p.density; out->repeats = p.repeats;
    out->silence = p.silence; out->velocity = p.velocity; out->gate = p.gate;
    std::copy(p.onsets.begin(), p.onsets.end(), out->onsets);
}
float gs_profile_distance(const gs_profile* p, const gs_phrase* x) {
    if (!p || !x) return 0;
    genseq::Phrase ph; fromC(x, ph);
    genseq::PhraseProfile pr; profFromC(p, pr);
    return genseq::profileDistance(pr, ph);
}
int gs_host_voice_get_phrase(gs_host* h, int v, gs_phrase* out) {
    if (!h || !out) return 0;
    auto pat = std::make_unique<genseq::Pattern>();
    genseq::EngineType e{};
    if (!h->h.voicePattern(v, *pat, e, true)) return 0;
    genseq::Phrase p;
    const bool ok = genseq::phraseFromPattern(*pat, static_cast<int>(h->h.lastLiveState().barLen * genseq::kPhraseTPQ / genseq::kQuarter), p);
    toC(p, out);
    return ok ? 1 : 0;
}

int gs_host_voice_phase(gs_host* h, int v, int op, int value) {
    if (op < 0 || op > static_cast<int>(genseq::PhaseOp::Target)) return 0;
    return voiceCmd(h, genseq::CommandType::PhaseControl, v, op, value);
}
int gs_host_voice_record(gs_host* h, int v, int source, int bars) { return voiceCmd(h, genseq::CommandType::RecordPattern, v, source, std::clamp(bars, 1, 64)); }
int gs_host_voice_turing(gs_host* h, int v, int op, int value) {
    using T = genseq::CommandType;
    switch (op) {
        case 0: return voiceCmd(h, T::SetTuringKnob, v, std::clamp(value, -1000, 1000));
        case 1: return voiceCmd(h, T::TuringRotate, v, value);
        case 2: return voiceCmd(h, T::TuringInvert, v);
        default: return 0;
    }
}
int gs_host_voice_pulses(gs_host* h, int v, int n) { return voiceCmd(h, genseq::CommandType::SetEuclidPulses, v, std::max(0, n)); }
int gs_host_voice_motif_lock(gs_host* h, int v, int on) { return voiceCmd(h, genseq::CommandType::SetMotifLock, v, on ? 1 : 0); }
int gs_host_voice_markov(gs_host* h, int v, int op, int b, int c) {
    if (op < 0 || op > 3) return 0;
    return voiceCmd(h, genseq::CommandType::Markov, v, op, b, c);
}
int gs_host_command(gs_host* h, int type, int v, int32_t a, int32_t b, int32_t c) {
    return push(h, {static_cast<genseq::CommandType>(type), static_cast<int8_t>(v), a, b, c});
}
int gs_host_snapshot(gs_host* h, gs_snapshot* out) { return h->h.snapshot(*out) ? 1 : 0; }
int gs_host_capture_request(gs_host* h) { return h ? h->h.requestCapture() : 0; }
char* gs_host_capture_take(gs_host* h, int token, int64_t* bar) {
    std::string s; int64_t b = 0;
    if (!h || !h->h.takeCapture(token, s, b)) return nullptr;
    if (bar) *bar = b;
    char* out = static_cast<char*>(std::malloc(s.size() + 1));
    if (!out) return nullptr;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}
int gs_host_load_resumed(gs_host* h, const char* json, const char* state, char* err, int len) {
    std::string e;
    if (!h || !json || !state) return report(false, "nothing to load", err, len);
    return report(h->h.loadResumed(json, state, &e), e, err, len);
}
}

char* gs_host_scene_with_live(gs_host* h, const char* json, const char* name, char* err, int err_len) {
    auto fail = [&](const std::string& m) -> char* {
        if (err && err_len > 0) { std::strncpy(err, m.c_str(), static_cast<std::size_t>(err_len - 1)); err[err_len - 1] = 0; }
        return nullptr;
    };
    if (!h || !json || !name) return fail("nothing to save");
    genseq::Json scene;
    std::string why;
    if (!genseq::Json::parse(json, scene, &why)) return fail(why);
    gs_snapshot snap{};
    h->h.snapshot(snap);
    genseq::Json out = genseq::sceneWithLive(scene, snap, name);
    // patterns that moved (mutated, recorded, made from a take): written out, by the voice's id
    if (const genseq::Json* vs = out.get("voices"); vs && vs->isArray()) {
        genseq::Json list = genseq::Json::array();
        auto* pat = new genseq::Pattern;             // large: not on the stack
        for (const auto& v : vs->items()) {
            const genseq::Json* id = v.get("id");
            int idx = -1;
            for (int i = 0; id && id->isString() && i < h->h.voiceCount(); ++i) if (h->h.voiceId(i) == id->asString()) idx = i;
            genseq::EngineType e{};
            if (idx < 0) { list.push(v); continue; }
            const bool moved = h->h.voicePattern(idx, *pat, e);
            genseq::Json nv = moved && (e == genseq::EngineType::Steps || e == genseq::EngineType::Euclidean) ? genseq::withPattern(v, *pat, e) : v;
            list.push(genseq::withLiveState(nv, h->h.lastLiveState()));
        }
        delete pat;
        out.set("voices", list);
    }
    genseq::SceneConfig check;
    if (!genseq::parseScene(out, check, &why)) return fail("the saved scene would not load: " + why);
    const std::string text = out.dump(2);
    char* r = static_cast<char*>(std::malloc(text.size() + 1));
    if (!r) return fail("out of memory");
    std::memcpy(r, text.c_str(), text.size() + 1);
    return r;
}

int gs_host_change_json(gs_host* h, const char* json, int form_section, char* err, int len) {
    genseq::Json j; genseq::SceneConfig sc; std::string e;
    if (!json || !genseq::Json::parse(json, j, &e) || !genseq::parseScene(j, sc, &e)) return report(false, e, err, len);
    return report(h->h.change(sc, form_section, &e), e, err, len);
}
int gs_host_change_json_over(gs_host* h, const char* json, int form_section, int bars, char* err, int len) {
    genseq::Json j; genseq::SceneConfig sc; std::string e;
    if (!json || !genseq::Json::parse(json, j, &e) || !genseq::parseScene(j, sc, &e)) return report(false, e, err, len);
    return report(h->h.change(sc, form_section, &e, bars), e, err, len);
}
int gs_host_edit_json(gs_host* h, const char* json, char* err, int len) {
    genseq::Json j; genseq::SceneConfig sc; std::string e;
    if (!json || !genseq::Json::parse(json, j, &e) || !genseq::parseScene(j, sc, &e)) return report(false, e, err, len);
    return report(h->h.change(sc, -1, &e, 0, true), e, err, len);
}

int gs_host_record(gs_host* h, int on) { if (!h) return 0; h->h.record(on != 0); return 1; }
unsigned char* gs_host_record_smf(gs_host* h, int* length) {
    if (length) *length = 0;
    if (!h) return nullptr;
    const std::vector<uint8_t> f = h->h.recordingSmf();
    if (f.empty()) return nullptr;
    auto* r = static_cast<unsigned char*>(std::malloc(f.size()));
    if (!r) return nullptr;
    std::memcpy(r, f.data(), f.size());
    if (length) *length = static_cast<int>(f.size());
    return r;
}
void gs_host_clock_out(gs_host* h, int on) { if (h) h->h.clockOut(on != 0); }
void gs_host_clock_in(gs_host* h, int on) { if (h) h->h.clockIn(on != 0); }

// --- tapes, and the full score -------------------------------------------------------------------------------
namespace {
int tapeHex(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }
bool tapeApply(gs_host* h, const std::string& line, std::string& why) {
    std::istringstream in(line);
    std::string op;
    in >> op;
    char err[512] = {0};
    if (op == "load" || op == "reload") {
        if (line.size() <= op.size()) { why = "no scene"; return false; }
        const std::string json = line.substr(op.size() + 1);
        const int ok = op == "load" ? gs_host_load_json(h, json.c_str(), err, sizeof err) : gs_host_reload_json(h, json.c_str(), err, sizeof err);
        if (!ok) why = err;
        return ok == 1;
    }
    if (op == "phrase") {
        int v = 0, when = 0, inPlace = 0;
        in >> v >> when >> inPlace;
        gs_phrase p{};
        int count = 0, kind = 0, character = 0;
        in >> count >> p.length >> p.bar >> kind >> character >> p.shape >> p.surface;
        p.count = static_cast<uint16_t>(std::clamp(count, 0, GS_PHRASE_NOTES));
        p.kind = static_cast<uint8_t>(kind);
        p.character = static_cast<uint8_t>(character);
        for (int i = 0; i < count && i < GS_PHRASE_NOTES; ++i) {
            int degree = 0, alter = 0, vel = 0, gate = 0;
            in >> degree >> alter >> vel >> gate >> p.notes[i].at >> p.notes[i].len;
            p.notes[i].degree = static_cast<int16_t>(degree);
            p.notes[i].alter = static_cast<int8_t>(alter);
            p.notes[i].vel = static_cast<uint8_t>(vel);
            p.notes[i].gate = static_cast<uint16_t>(gate);
        }
        return (inPlace ? gs_host_voice_set_phrase_in_place(h, v, &p, when) : gs_host_voice_set_phrase(h, v, &p, when)) == 1;
    }
    if (op == "ostinato") {
        int v = 0, when = 0;
        std::string hex;
        in >> v >> when >> hex;
        gs_ostinato o{};
        if (hex.size() != 2 * sizeof o) { why = "ostinato size"; return false; }
        auto* b = reinterpret_cast<uint8_t*>(&o);
        for (std::size_t i = 0; i < sizeof o; ++i) b[i] = static_cast<uint8_t>(tapeHex(hex[2 * i]) * 16 + tapeHex(hex[2 * i + 1]));
        return gs_host_voice_set_ostinato(h, v, &o, when) == 1;
    }
    if (op == "chords") {
        int v = 0, chordVoice = 0, slot = 0, withPhrase = 0, n = 0;
        in >> v >> chordVoice >> slot >> withPhrase >> n;
        std::vector<int8_t> roots;
        for (int i = 0; i < n; ++i) { int r = 0; in >> r; roots.push_back(static_cast<int8_t>(r)); }
        gs_host_voice_chords(h, v, chordVoice, slot, roots.empty() ? nullptr : roots.data(), n, withPhrase);
        return true;   // following the key alone answers 0 when there is nothing to follow: as in the app, not a failure
    }
    if (op == "select") {
        int q = 0;
        std::string symbol;
        in >> q >> symbol;
        gs_host_harmony_select(h, symbol.c_str(), q);
        return true;
    }
    double a = 0, b = 0, c = 0, d = 0;
    in >> a >> b >> c >> d;
    const int ia = static_cast<int>(a), ib = static_cast<int>(b), ic = static_cast<int>(c), id = static_cast<int>(d);
    if (op == "tempo") gs_host_set_tempo(h, a);
    else if (op == "macro") gs_host_set_macro(h, ia, b);
    else if (op == "lfo") gs_host_macro_lfo(h, ia, ib, c, d);
    else if (op == "autolane") gs_host_auto_lane(h, ia, ib);
    else if (op == "mute") gs_host_mute(h, ia, ib);
    else if (op == "voice") gs_host_voice_set(h, ia, ib, ic);
    else if (op == "phase") gs_host_voice_phase(h, ia, ib, ic);
    else if (op == "pattern") gs_host_voice_pattern(h, ia, ib);
    else if (op == "lock") gs_host_voice_lock(h, ia, ib, ic);
    else if (op == "follow") gs_host_voice_follow(h, ia, ib);
    else if (op == "pulses") gs_host_voice_pulses(h, ia, ib);
    else if (op == "motiflock") gs_host_voice_motif_lock(h, ia, ib);
    else if (op == "markov") gs_host_voice_markov(h, ia, ib, ic, id);
    else if (op == "gravity") gs_host_set_gravity(h, a);
    else if (op == "chromaticism") gs_host_set_chromaticism(h, a);
    else if (op == "tension") gs_host_set_harmony_tension(h, a);
    else if (op == "rate") gs_host_set_harmony_rate(h, a);
    else if (op == "budget") gs_host_set_tension_budget(h, a);
    else if (op == "key") gs_host_set_key(h, ia, ib, ic);
    else if (op == "harmony") gs_host_harmony(h, ia, ib);
    else { why = "unknown op " + op; return false; }
    return true;
}
void collect(void* ctx, const gs_midi* events, int count) {
    auto* out = static_cast<std::vector<gs_midi>*>(ctx);
    out->insert(out->end(), events, events + count);
}
}  // namespace

int gs_host_tape(gs_host* h, const char* line, char* err, int err_len) {
    if (!h || !line) return report(false, "nothing to apply", err, err_len);
    std::string why;
    const bool ok = tapeApply(h, line, why);
    return report(ok, why, err, err_len);
}

static char* renderScore(const char* const* tapes, const char* const* section_names, const int* bars, int n_sections,
                         const int* channels, const char* const* part_names, int n_parts, char* err, int err_len, bool layout) {
    using namespace genseq;
    if (!tapes || n_sections <= 0) { report(false, "no sections", err, err_len); return nullptr; }
    std::vector<ScorePart> parts(static_cast<std::size_t>(std::max(0, n_parts)));
    std::array<int, 16> partOf; partOf.fill(-1);
    for (int i = 0; i < n_parts; ++i) {
        parts[static_cast<std::size_t>(i)].name = part_names && part_names[i] ? part_names[i] : "Part";
        const int ch = channels ? channels[i] : i + 1;
        if (ch >= 1 && ch <= 16 && partOf[static_cast<std::size_t>(ch - 1)] < 0) partOf[static_cast<std::size_t>(ch - 1)] = i;
    }
    std::vector<ScoreSection> sections;
    int32_t start = 0;
    for (int s = 0; s < n_sections; ++s) {
        gs_host* h = gs_host_create();
        std::vector<gs_midi> out;
        constexpr uint64_t t0 = 1000000;                       // as the compatibility test plays a tape
        std::istringstream lines(tapes[s] ? tapes[s] : "");
        std::string line, why;
        while (std::getline(lines, line)) {
            if (line.empty()) continue;
            if (!tapeApply(h, line, why)) {
                gs_host_destroy(h);
                report(false, "section " + std::to_string(s + 1) + ": " + line.substr(0, 12) + " " + why, err, err_len);
                return nullptr;
            }
            if (line.rfind("load", 0) == 0 || line.rfind("reload", 0) == 0) gs_host_process(h, t0, collect, &out);
        }
        out.clear();
        uint64_t ns = t0;
        gs_host_process(h, ns, collect, &out);
        gs_host_play(h);
        gs_host_process(h, ns, collect, &out);
        gs_snapshot snap{};
        gs_host_snapshot(h, &snap);
        const double bpm = snap.bpm > 0 ? snap.bpm : 80;
        const int beatsPerBar = std::max(1, snap.beats_per_bar), unit = snap.beat_unit == 8 ? 8 : 4;
        const int32_t barTicks = beatsPerBar * kPhraseTPQ * 4 / unit;
        const int nBars = std::max(1, bars ? bars[s] : 8);
        const double beatNs = 60e9 / bpm;
        const uint64_t end = t0 + static_cast<uint64_t>(beatNs * barTicks / kPhraseTPQ * nBars);
        while (ns < end) { ns += 4000000; gs_host_process(h, ns, collect, &out); }
        gs_host_destroy(h);

        const int32_t length = nBars * barTicks;
        auto tick = [&](uint64_t t) {
            return start + std::min<int32_t>(length, static_cast<int32_t>(std::llround(static_cast<double>(t - t0) / beatNs * kPhraseTPQ)));
        };
        std::array<int32_t, 16 * 128> on; on.fill(-1);
        auto close = [&](std::size_t k, int32_t at) {
            const int part = partOf[k / 128];
            if (part >= 0 && at > on[k]) parts[static_cast<std::size_t>(part)].notes.push_back({on[k], at - on[k], static_cast<int16_t>(k % 128)});
            on[k] = -1;
        };
        for (const gs_midi& m : out) {
            if (m.host_ns < t0 || m.len < 3) continue;
            const uint8_t kind = m.bytes[0] & 0xF0;
            if (kind != 0x90 && kind != 0x80) continue;
            const std::size_t k = static_cast<std::size_t>(m.bytes[0] & 0x0F) * 128 + (m.bytes[1] & 0x7F);
            if (m.host_ns >= end) { if (on[k] >= 0) close(k, start + length); continue; }
            const int32_t at = tick(m.host_ns);
            if (kind == 0x90 && m.bytes[2] > 0) { if (on[k] >= 0) close(k, at); on[k] = at; }
            else if (on[k] >= 0) close(k, at);
        }
        for (std::size_t k = 0; k < on.size(); ++k) if (on[k] >= 0) close(k, start + length);

        ScoreSection sec;
        sec.name = section_names && section_names[s] ? section_names[s] : std::to_string(s + 1);
        sec.start = start; sec.length = length;
        sec.key = NotationKey{snap.tonic, snap.scale};
        sec.bar = barTicks; sec.unit = unit;
        sec.bpm = bpm;
        sections.push_back(sec);
        start += length;
    }
    const std::string x = layout ? fullScoreJSON(layoutFullScore(parts, sections)) : fullScoreMusicXML(parts, sections);
    if (x.empty()) { report(false, "nothing to write", err, err_len); return nullptr; }
    char* r = static_cast<char*>(std::malloc(x.size() + 1));
    if (!r) return nullptr;
    std::memcpy(r, x.c_str(), x.size() + 1);
    return r;
}

char* gs_render_score(const char* const* tapes, const char* const* section_names, const int* bars, int n_sections,
                      const int* channels, const char* const* part_names, int n_parts, char* err, int err_len) {
    return renderScore(tapes, section_names, bars, n_sections, channels, part_names, n_parts, err, err_len, false);
}

char* gs_render_score_layout(const char* const* tapes, const char* const* section_names, const int* bars, int n_sections,
                             const int* channels, const char* const* part_names, int n_parts, char* err, int err_len) {
    return renderScore(tapes, section_names, bars, n_sections, channels, part_names, n_parts, err, err_len, true);
}
