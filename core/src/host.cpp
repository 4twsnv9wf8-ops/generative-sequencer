#include "genseq/host.hpp"
#include <chrono>
#include <cstring>
#include <thread>
#include "genseq/modulation.hpp"
#include "genseq/pitch.hpp"
#include "genseq/scene.hpp"

namespace genseq {

EngineHost::EngineHost() = default;

EngineHost::~EngineHost() {
    delete eng_;
    delete pending_.exchange(nullptr);
    delete retired_.exchange(nullptr);
}

bool EngineHost::load(const SceneConfig& scene, std::string* error) {
    if (playReq_.load(std::memory_order_acquire) || playing_) { if (error) *error = "stop the transport before loading a scene"; return false; }
    auto e = std::make_unique<Engine>();
    if (!e->prepare(scene, error)) return false;
    delete retired_.exchange(nullptr);              // the engine the real-time thread let go of last time
    describe(scene);
    tempoReq_.store(scene.bpm, std::memory_order_release);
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

bool EngineHost::change(const SceneConfig& scene, int formSection, std::string* error) {
    Engine* e = live_.load(std::memory_order_acquire);
    if (cutWanted_.load(std::memory_order_acquire)) { if (error) *error = "the last change is still arriving"; return false; }
    if (!playReq_.load(std::memory_order_acquire) || !e || pending_.load(std::memory_order_acquire)) return load(scene, error);
    if (changing_.load(std::memory_order_acquire) || e->transitionPhase() != 0) { if (error) *error = "the last change is still arriving"; return false; }
    if (scene.beatsPerBar != e->scene().beatsPerBar) {   // another meter: a fresh engine, from its start at the next bar line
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
    tc.bars = 0;                                     // at once, at the bar line
    tc.switchPermille = 0;
    tc.formSection = formSection;
    if (!e->prepareTransition(scene, tc, error)) return false;
    changing_.store(true, std::memory_order_release);
    if (!cmds_.push(cmdBeginTransition())) { changing_.store(false, std::memory_order_release); if (error) *error = "the engine is busy: try again"; return false; }
    describe(scene);
    return true;
}

bool EngineHost::loadJson(std::string_view json, std::string* error) {
    Json j; SceneConfig sc;
    if (!Json::parse(std::string(json), j, error) || !parseScene(j, sc, error)) return false;
    return load(sc, error);
}

bool EngineHost::loadFile(const std::string& path, std::string* error) {
    SceneConfig sc;
    if (!loadSceneFile(path, sc, nullptr, error)) return false;
    return load(sc, error);
}

bool EngineHost::send(const Command& c) { return cmds_.push(c); }

void EngineHost::midiIn(uint64_t hostNs, int port, const uint8_t* bytes, int len) {
    if (len < 1 || (bytes[0] & 0x80) == 0 || bytes[0] >= 0xF0) return;   // channel messages only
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
    retired_.store(eng_, std::memory_order_release);
    eng_ = e;
    live_.store(e, std::memory_order_release);
    bpm_ = e->scene().bpm;
    handMask_ = lfoMask_ = 0;
    stickyMask_ = 0;
    voiceMask_.fill(0);
    txBegun_ = false; changing_.store(false, std::memory_order_release);
    cutWanted_.store(false, std::memory_order_release); cutAt_ = -1;   // a cut not reached: this engine plays from its start
    ++generation_; adoptSeen_ = e->adoptions();
    for (auto& s : sounding_) s = {};
    shown_.clear();
}

void EngineHost::remember(const Command& c) {
    if (c.type == CommandType::BeginTransition) { voiceMask_.fill(0); txBegun_ = true; return; }   // the new scene has them written in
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
            case CommandType::SetVoicePerf: if (c.a >= 0 && c.a < 5) slot = c.a; break;
            case CommandType::SetMute: slot = 5; break;
            case CommandType::SetChordFollow: slot = 6; break;
            case CommandType::SetTuringKnob: slot = 7; break;
            case CommandType::SetEuclidPulses: slot = 8; break;
            case CommandType::SetMotifLock: slot = 9; break;
            case CommandType::SetLayerLock: if (c.a >= 0 && c.a < 3) slot = 10 + c.a; break;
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
    if ((kind == 0x90 || kind == 0x80) && e.voice >= 0 && e.voice < kMaxVoices && !shown_.full())
        shown_.push_back({ns, e.voice, e.d1, kind == 0x90 && e.d2 > 0});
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

bool EngineHost::voicePattern(int v, Pattern& out, EngineType& engine) {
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
    if (!patChanged_) return false;
    out = patCopy_;
    return true;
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

void EngineHost::process(uint64_t nowNs, gs_sink sink, void* ctx) {
    struct Busy { std::atomic<bool>& b; explicit Busy(std::atomic<bool>& x) : b(x) { b.store(true, std::memory_order_release); } ~Busy() { b.store(false, std::memory_order_release); } } busy(inProcess_);
    const bool want = playReq_.load(std::memory_order_acquire);
    if (!playing_) adoptPending();
    if (!eng_) return;
    answerPattern();
    buf_.clear();
    if (want && !playing_) {                             // play: from the start, a lookahead from now
        eng_->start();
        reapply();
        bpm_ = tempoReq_.load(std::memory_order_acquire);
        anchorNs_ = nowNs + lookaheadNs_.load(std::memory_order_acquire);
        anchorT_ = rendered_ = 0;
        late_ = 0;
        for (auto& s : sounding_) s = {};
        shown_.clear();
        playing_ = true;
    } else if (!want && playing_) {                      // stop: every note off, now
        eng_->stop(buf_);
        playing_ = false;
        for (const auto& e : buf_) emit(e, nowNs, sink, ctx);
        flush(sink, ctx);
        buf_.clear();
    }
    if (playing_) {
        if (const double b = tempoReq_.load(std::memory_order_acquire); b != bpm_ && b >= 10 && b <= 400) {
            anchorNs_ = hostAt(rendered_);               // continue from the point rendered, at the new tempo
            anchorT_ = rendered_;
            bpm_ = b;
        }
    }
    Command c;
    while (cmds_.pop(c)) { remember(c); eng_->apply(c, buf_); }   // at the engine's time: the point rendered so far
    In in;
    while (in_.pop(in)) {
        if (!playing_) continue;
        InputEvent ie;
        ie.time = std::max(rendered_, musicalAt(in.ns) + eng_->outputLatency());
        ie.port = in.port; ie.status = in.status; ie.d1 = in.d1; ie.d2 = in.d2;
        eng_->input().push(ie);
    }
    if (playing_ && cutWanted_.load(std::memory_order_acquire) && pending_.load(std::memory_order_acquire)) {
        if (cutAt_ < 0) { const MusicalTime b = eng_->barLength(); cutAt_ = (rendered_ + b - 1) / b * b; }
        if (rendered_ >= cutAt_ && !retired_.load(std::memory_order_acquire)) {   // the bar line: the old scene ends here
            if (cutAt_ > eng_->now()) eng_->render(cutAt_, buf_);
            eng_->stop(buf_);
            for (const auto& e : buf_) emit(e, nowNs, sink, ctx);
            buf_.clear();
            Engine* n = pending_.exchange(nullptr, std::memory_order_acq_rel);
            const uint64_t at = hostAt(cutAt_);
            retired_.store(eng_, std::memory_order_release);
            eng_ = n;
            live_.store(n, std::memory_order_release);
            voiceMask_.fill(0);                          // voices may sit elsewhere: the scene carries their settings
            eng_->start();
            reapply();
            anchorNs_ = at; anchorT_ = rendered_ = 0;
            ++generation_; adoptSeen_ = eng_->adoptions();
            cutAt_ = -1;
            cutWanted_.store(false, std::memory_order_release);
            changing_.store(false, std::memory_order_release);
        }
    }
    if (playing_) {
        const uint64_t horizon = nowNs + lookaheadNs_.load(std::memory_order_acquire);
        MusicalTime t1 = musicalAt(horizon) + eng_->outputLatency();
        if (cutAt_ >= 0) t1 = std::min(t1, cutAt_);       // the old scene is rendered up to its last bar line
        if (t1 > rendered_) {
            eng_->render(t1, buf_);
            rendered_ = t1;
        }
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
        o.euclid_pulses = static_cast<uint8_t>(std::clamp(v.cfg.euclid.pulses, 0, 255));
        o.euclid_steps = static_cast<uint8_t>(std::clamp(v.cfg.euclid.steps, 0, 255));
        o.turing_knob = static_cast<int16_t>(v.mb.knob);
        o.undo = static_cast<uint16_t>(std::min<std::size_t>(v.mem.historySize(), 65535));
        o.density = static_cast<int16_t>(v.mb.density); o.octave = static_cast<int16_t>(v.mb.octave);
        o.velocity = static_cast<int16_t>(v.mb.velOffset); o.length = static_cast<int16_t>(v.mb.gateScale);
        o.swing = static_cast<int16_t>(v.mb.swing);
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
    if (what < 0 || what > 4) return 0;
    return voiceCmd(h, genseq::CommandType::SetVoicePerf, v, what, value);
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
int gs_host_voice_lock(gs_host* h, int v, int layer, int on) {
    if (layer < 0 || layer > 2) return 0;
    return voiceCmd(h, genseq::CommandType::SetLayerLock, v, layer, on ? 1 : 0);
}
int gs_host_voice_follow(gs_host* h, int v, int mode) { return mode < 0 || mode > 3 ? 0 : voiceCmd(h, genseq::CommandType::SetChordFollow, v, mode); }
int gs_host_voice_take(gs_host* h, int v, int bars) { return voiceCmd(h, genseq::CommandType::Take, v, std::clamp(bars, -1, 64)); }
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
