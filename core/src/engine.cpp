// The render loop and voice graph (ARCHITECTURE §9.4, §12, §13).
#include "genseq/engine.hpp"
#include <algorithm>

namespace genseq {

Engine::Engine() : voices_(std::make_unique<std::array<Voice, kMaxVoices>>()) {}
Engine::~Engine() = default;

int Engine::voiceIndex(std::string_view id) const {
    for (int i = 0; i < nVoices_; ++i) if (voice(i).cfg.id == id) return i;
    return -1;
}

HarmonicContext Engine::voiceContext(const VoiceConfig& c) const {
    HarmonicContext h = global_;
    if (c.tonicOverride >= 0 || !c.scaleOverride.empty()) {
        int tonic = c.tonicOverride >= 0 ? c.tonicOverride : global_.tonic;
        h = c.scaleOverride.empty()
            ? [&] { HarmonicContext x = global_; x.tonic = static_cast<int8_t>(tonic); return x; }()
            : makeContext(tonic, c.scaleOverride);
        h.epoch = global_.epoch;
    }
    return h;
}

namespace {
const NoteException* findException(const VoiceConfig& c, uint32_t ordinal, MusicalTime t) {
    for (const NoteException& x : c.exceptions)
        if (x.note > 0 ? static_cast<uint32_t>(x.note) == ordinal : x.at == t) return &x;
    return nullptr;
}
} // namespace

bool Engine::prepare(const SceneConfig& scene, std::string* error) {
    auto fail = [&](std::string m) { if (error) *error = std::move(m); return false; };
    if (scene.voices.size() > static_cast<std::size_t>(kMaxVoices)) return fail("too many voices (max 16)");
    if (ScaleLibrary::builtin().indexOf(scene.scale) < 0) return fail("unknown scale: " + scene.scale);
    scene_ = scene;
    nVoices_ = static_cast<int>(scene.voices.size());
    barLen_ = kQuarter * std::max(1, scene.beatsPerBar);
    owners_.policy = scene.overlap;

    for (int i = 0; i < nVoices_; ++i) {
        VoiceConfig& c = scene_.voices[static_cast<std::size_t>(i)];
        if (c.id.empty()) return fail("voice without id");
        for (int j = 0; j < i; ++j) if (scene_.voices[static_cast<std::size_t>(j)].id == c.id) return fail("duplicate voice id: " + c.id);
        if (c.uuid == 0) c.uuid = fnv1a64(c.id);
        if (c.port >= kMaxPortsMidi) return fail("port out of range in voice " + c.id);
        if (!c.scaleOverride.empty() && ScaleLibrary::builtin().indexOf(c.scaleOverride) < 0) return fail("unknown scale: " + c.scaleOverride);
        if (c.stepLen <= 0 || c.rateNum <= 0 || c.rateDen <= 0) return fail("invalid step/rate in voice " + c.id);
        for (NoteException& x : c.exceptions)
            if (x.note <= 0) x.at = barLen_ * (x.bar - 1) + x.beatOffset;
    }
    // Tintinnabuli sources (immediate edges) and mutation connections (delayed).
    std::array<FixedVector<int8_t, kMaxVoices>, kMaxVoices> succ{};
    std::array<int, kMaxVoices> indeg{};
    for (int i = 0; i < nVoices_; ++i) {
        VoiceConfig& c = scene_.voices[static_cast<std::size_t>(i)];
        if (c.engine != EngineType::Tintinnabuli) continue;
        int s = -1;
        for (int j = 0; j < nVoices_; ++j) if (scene_.voices[static_cast<std::size_t>(j)].id == c.tint.sourceId) s = j;
        if (s < 0) return fail("tintinnabuli voice " + c.id + ": unknown source '" + c.tint.sourceId + "'");
        if (s == i) return fail("tintinnabuli voice " + c.id + " cannot follow itself");
        c.tint.sourceIndex = s;
        if (c.tint.positions.empty()) c.tint.positions.push_back(-1);
        if (!c.tint.extended && c.tint.triadTonic < 0) c.tint.triadTonic = scene.tonic;   // fixed central triad
        succ[static_cast<std::size_t>(s)].push_back(static_cast<int8_t>(i));
        ++indeg[static_cast<std::size_t>(i)];
    }
    for (auto& m : mutateTargets_) m.clear();
    for (const auto& cn : scene_.connections) {
        int a = -1, b = -1;
        for (int j = 0; j < nVoices_; ++j) {
            if (scene_.voices[static_cast<std::size_t>(j)].id == cn.from) a = j;
            if (scene_.voices[static_cast<std::size_t>(j)].id == cn.to) b = j;
        }
        if (a < 0 || b < 0) return fail("connection refers to unknown voice: " + cn.from + " → " + cn.to);
        if (a == b) return fail("a voice cannot connect to itself: " + cn.from);
        mutateTargets_[static_cast<std::size_t>(a)].push_back(static_cast<int8_t>(b));
    }
    // Kahn's algorithm, ties broken by declaration order → stable, deterministic.
    int placed = 0;
    std::array<bool, kMaxVoices> done{};
    while (placed < nVoices_) {
        int pick = -1;
        for (int i = 0; i < nVoices_; ++i) if (!done[static_cast<std::size_t>(i)] && indeg[static_cast<std::size_t>(i)] == 0) { pick = i; break; }
        if (pick < 0) return fail("circular immediate dependency between voices (make one connection delayed)");
        done[static_cast<std::size_t>(pick)] = true;
        topo_[static_cast<std::size_t>(placed++)] = pick;
        for (auto s : succ[static_cast<std::size_t>(pick)]) --indeg[static_cast<std::size_t>(s)];
    }
    start();
    return true;
}

void Engine::start() {
    global_ = makeContext(scene_.tonic, scene_.scale);
    harmonyPending_ = false;
    now_ = 0;
    heap_.clear();
    owners_ = NoteOwnership{};
    owners_.policy = scene_.overlap;
    nextToken_ = 1; seq_ = 0;
    for (int k = 0; k < nVoices_; ++k) {
        int i = topo_[static_cast<std::size_t>(k)];
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        v = Voice{};
        v.cfg = scene_.voices[static_cast<std::size_t>(i)];
        v.index = i;
        v.topo = k;
        v.ctx = voiceContext(v.cfg);
        v.clock = VoiceClock{};
        v.clock.rateNum = v.cfg.rateNum; v.clock.rateDen = v.cfg.rateDen;
        seedVoiceStreams(v, scene_.seed);
        generatePattern(v, barLen_);
        v.nextVoiceTime = v.cfg.engine == EngineType::Tintinnabuli ? kNever : 0;
    }
}

uint32_t Engine::schedule(Voice& v, int pitch, int vel, MusicalTime on, MusicalTime off) {
    uint32_t tok = nextToken_++;
    PendingEvent e;
    e.time = on; e.kind = 2; e.topo = static_cast<uint8_t>(v.topo); e.seq = seq_++; e.token = tok;
    e.port = v.cfg.port; e.channel = v.cfg.channel; e.note = static_cast<uint8_t>(pitch);
    e.velocity = static_cast<uint8_t>(clampv(vel, 1, 127)); e.voice = static_cast<int8_t>(v.index);
    heap_.push(e);
    if (off != kNever) {
        e.time = std::max(off, on); e.kind = 0; e.seq = seq_++; e.velocity = 0;
        heap_.push(e);
    }
    return tok;
}

static void pushRelease(PendingQueue& h, const Voice& v, int pitch, uint32_t token, MusicalTime t, uint32_t& seq) {
    PendingEvent e;
    e.time = t; e.kind = 0; e.topo = static_cast<uint8_t>(v.topo); e.seq = seq++; e.token = token;
    e.port = v.cfg.port; e.channel = v.cfg.channel; e.note = static_cast<uint8_t>(pitch); e.voice = static_cast<int8_t>(v.index);
    h.push(e);
}

void Engine::stepVoice(Voice& v, MusicalTime t) {
    const VoiceConfig& c = v.cfg;
    const MusicalTime vt = v.nextVoiceTime;

    // --- structural boundaries ---------------------------------------------
    if (v.cycleWrapped) {
        v.mutationsThisCycle = 0;
        if (c.engine == EngineType::Euclidean && v.pendingPulses >= 0) {
            v.mem.capture();
            v.cfg.euclid.pulses = v.pendingPulses;
            v.pendingPulses = -1;
            FixedVector<uint8_t, kMaxSteps> e;
            euclidPattern(v.cfg.euclid.pulses, v.cfg.euclid.steps, v.cfg.euclid.rotation, e);
            Pattern& p = v.mem.currentMutable();
            for (int i = 0; i < p.rhythm.length && i < static_cast<int>(e.size()); ++i)
                if (!p.rhythm.isLocked(i)) p.rhythm.at(i).type = e[static_cast<std::size_t>(i)] ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest;
        }
    }
    bool due = false;
    switch (c.mutation.every) {
        case MutationBoundary::Never: case MutationBoundary::External: break;
        case MutationBoundary::Step: due = true; break;
        case MutationBoundary::Cycle: due = v.cycleWrapped; break;
        case MutationBoundary::Bars: {
            MusicalTime span = barLen_ * std::max(1, c.mutation.bars);
            due = v.lastStepMaster >= 0 && floorDiv(t, span) != floorDiv(v.lastStepMaster, span);
            break;
        }
    }
    v.cycleWrapped = false;
    if (due) {
        bool pass = v.rMutWhen.chance(c.mutation.prob);           // always one draw when due
        if (pass && v.mutationsThisCycle < c.mutation.maxPerCycle) { mutateVoice(v); ++v.mutationsThisCycle; }
    }
    for (; v.pendingMutations > 0; --v.pendingMutations) mutateVoice(v);

    if (c.engine == EngineType::Turing && !c.turing.extended) turingClock(v);

    const Pattern& p = v.mem.current();
    const RhythmStep rs = p.rhythm.at(v.rpos);
    bool hold = c.engine == EngineType::Drone && rs.duration == 0;
    int dur = std::max<int>(1, rs.duration);

    if (rs.type == RhythmStep::Type::Trigger) {
        const PitchStep& ps = p.pitch.at(v.ppos % p.pitch.length);
        const VelocityStep& vs = p.velocity.at(v.vpos % p.velocity.length);
        const ArticStep& as = p.artic.at(v.apos % p.artic.length);
        const ProbStep& prs = p.prob.at(v.prpos % p.prob.length);
        bool pass = v.rProb.chance(prs.threshold);                // always one draw per trigger
        int total = dur;
        for (int j = 1; j < p.rhythm.length; ++j) {
            const RhythmStep& n = p.rhythm.at((v.rpos + j) % p.rhythm.length);
            if (n.type != RhythmStep::Type::Tie) break;
            total += std::max<int>(1, n.duration);
        }
        const NoteException* ex = nullptr;
        if (pass && !ps.notes.empty()) ex = findException(c, ++v.eventCount, t);
        const bool sounds = pass && !ps.notes.empty() && !(ex && ex->rest);
        if (pass && !ps.notes.empty()) {
            MusicalTime swing = 0;
            if (c.swingPermille != 500 && (floorDiv(vt, c.stepLen) & 1))
                swing = c.stepLen * (2 * c.swingPermille - 1000) / 1000;
            MusicalTime onV = vt + swing;
            MusicalTime perfOn = v.clock.masterTimeOf(onV) + c.microOffset;
            MusicalTime durV = std::max<MusicalTime>(kTick, c.stepLen * total * as.gatePermille / 1000);
            MusicalTime perfOff = hold ? kNever : v.clock.masterTimeOf(onV + durV) + c.microOffset;
            RealizeArgs ra{c.registerBase, c.remap, v.prevPitch, v.prevDir};
            bool first = true;
            const int pidx = v.ppos % p.pitch.length;
            const bool phraseStart = (c.engine == EngineType::TintMelody && !c.explicitLayers.hasPitch)
                                         ? v.phraseStart.test(static_cast<std::size_t>(pidx)) : pidx == 0;
            const uint8_t evFlags = phraseStart ? kEvPhraseStart : 0;
            if (hold) { v.droneHeld.clear(); v.droneTokens.clear(); }
            for (const PitchRef& ref : ps.notes) {
                int m = realize(ref, p.authored, v.ctx, ra);   // the rule's pitch: drives all state below
                if (m < 0) continue;
                int sm = m;                                    // what sounds (a deliberate exception may differ)
                int vel = clampv(static_cast<int>(vs.value), 1, 127);
                if (ex && first) {
                    if (ex->pitch >= 0) sm = ex->pitch;
                    if (ex->velocity >= 0) vel = clampv(static_cast<int>(ex->velocity), 1, 127);
                }
                if (sounds) {
                    bus_.push_back({t, perfOn, perfOff, static_cast<int16_t>(sm), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index), 0, evFlags});
                    if (!c.muted && !(c.engine == EngineType::Euclidean && c.euclid.controlOnly)) {
                        uint32_t tok = schedule(v, sm, vel, perfOn, perfOff);
                        if (hold) { v.droneHeld.push_back(static_cast<int8_t>(sm)); v.droneTokens.push_back(tok); }
                    }
                }
                if (first) {
                    v.prevDir = v.prevPitch < 0 ? 0 : (m > v.prevPitch) - (m < v.prevPitch);
                    v.prevPitch = m;
                    v.stepsSinceTonic = floorMod(m - tonicMidi(c.registerBase, v.ctx.tonic), 12) == 0 ? 0 : v.stepsSinceTonic + 1;
                    first = false;
                }
            }
            if (hold) v.droneEpoch = v.ctx.epoch;
            if (sounds) for (auto tgt : mutateTargets_[static_cast<std::size_t>(v.index)]) mutReqs_.push_back(tgt);
        }
        if (!sounds) bus_.push_back({t, t, t, -1, 0, static_cast<int8_t>(v.index), 0, kEvRest});
        if (p.pitch.advance == AdvanceMode::PerTrigger) v.ppos = (v.ppos + 1) % p.pitch.length;
        if (p.velocity.advance == AdvanceMode::PerTrigger) v.vpos = (v.vpos + 1) % p.velocity.length;
        if (p.artic.advance == AdvanceMode::PerTrigger) v.apos = (v.apos + 1) % p.artic.length;
        if (p.prob.advance == AdvanceMode::PerTrigger) v.prpos = (v.prpos + 1) % p.prob.length;
    }
    else if (rs.type == RhythmStep::Type::Rest) bus_.push_back({t, t, t, -1, 0, static_cast<int8_t>(v.index), 0, kEvRest});
    if (p.pitch.advance == AdvanceMode::PerStep) v.ppos = (v.ppos + 1) % p.pitch.length;
    if (p.velocity.advance == AdvanceMode::PerStep) v.vpos = (v.vpos + 1) % p.velocity.length;
    if (p.artic.advance == AdvanceMode::PerStep) v.apos = (v.apos + 1) % p.artic.length;
    if (p.prob.advance == AdvanceMode::PerStep) v.prpos = (v.prpos + 1) % p.prob.length;
    v.rpos = (v.rpos + 1) % p.rhythm.length;
    if (v.rpos == 0) { v.cycleWrapped = true; ++v.cycles; }
    ++v.stepIndex;
    v.lastStepMaster = t;
    v.nextVoiceTime = hold ? kNever : vt + c.stepLen * dur;
}

void Engine::runTransformer(Voice& v) {
    const TintConfig& tc = v.cfg.tint;
    const std::size_t n = bus_.size();
    for (std::size_t i = 0; i < n; ++i) {
        const VoiceEvent e = bus_[i];
        if (e.voice != tc.sourceIndex || e.lineage >= kMaxLineage) continue;
        auto forwardRest = [&] {
            bus_.push_back({e.time, e.perfTime, e.perfTime, -1, 0, static_cast<int8_t>(v.index),
                            static_cast<uint8_t>(e.lineage + 1), kEvRest});
        };
        if (e.flags & kEvRest) {
            if (tc.advance == AltAdvance::Events) ++v.tintPosIdx;   // rests advance the alternation too
            forwardRest();
            continue;
        }
        if (tc.phraseReset && (e.flags & kEvPhraseStart)) { v.tintPosIdx = 0; v.tintPrev = kNoTPitch; }
        uint32_t k = v.tintCount++;
        if (tc.followEvery > 1 && (k % static_cast<uint32_t>(tc.followEvery)) != 0) { forwardRest(); continue; }
        // The position advances with every accepted M-note, before the register policy:
        // a rest caused by the policy does not shift the alternation.
        int pos = tc.positions[v.tintPosIdx % tc.positions.size()];
        ++v.tintPosIdx;
        int tonic = tc.triadTonic >= 0 ? tc.triadTonic : global_.tonic;
        TintRule rule;
        rule.triad = tc.triad.transposed(tonic);
        rule.position = pos;
        rule.allowUnison = tc.allowUnison;
        rule.octaveShift = tc.octaveShift;
        rule.octaves = tc.octaves;
        rule.policy = tc.registerPolicy;
        rule.low = v.cfg.constraints.low; rule.high = v.cfg.constraints.high;
        rule.extended = tc.extended;
        int tp;
        if (tc.process == TintProcess::Step) {
            v.tintPrev = tintinnabuliStep(e.pitch, v.tintPrev, rule.triad, pos);   // logical state, before shift / register
            tp = tintinnabuliEmitLogical(e.pitch, v.tintPrev, rule);
        } else {
            tp = tintinnabuliEmit(e.pitch, rule);
        }
        int vel = clampv(static_cast<int>(e.velocity) * tc.velocityPermille / 1000, 1, 127);
        if (const NoteException* ex = findException(v.cfg, ++v.eventCount, e.time)) {   // deliberate exception
            if (ex->rest) tp = -1;
            else if (ex->pitch >= 0) tp = ex->pitch;
            if (ex->velocity >= 0) vel = clampv(static_cast<int>(ex->velocity), 1, 127);
        }
        if (tp < 0) { forwardRest(); continue; }
        MusicalTime on = tc.followPerformed ? e.perfTime : e.time;
        MusicalTime off = kNever;
        bool untilNext = tc.duration == TintDuration::UntilNext || e.offTime == kNever;
        if (!untilNext) {
            if (tc.duration == TintDuration::Source) off = on + (e.offTime - e.perfTime);
            else off = v.clock.masterTimeOf(v.clock.voiceTime(on) + v.cfg.stepLen * v.cfg.gatePermille / 1000);
        }
        bus_.push_back({e.time, on, off, static_cast<int16_t>(tp), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index),
                        static_cast<uint8_t>(e.lineage + 1), e.flags});
        if (v.cfg.muted) continue;
        if (untilNext && v.heldToken) { pushRelease(heap_, v, v.heldPitch, v.heldToken, on, seq_); v.heldToken = 0; }
        uint32_t tok = schedule(v, tp, vel, on, off);
        if (untilNext) { v.heldToken = tok; v.heldPitch = tp; }
        v.prevPitch = tp;
    }
}

void Engine::updateDrone(Voice& v, MusicalTime t) {
    if (v.droneHeld.empty() || !v.cfg.drone.followHarmony || v.cfg.muted) return;
    const Pattern& p = v.mem.current();
    FixedVector<int8_t, kMaxChord> next;
    RealizeArgs ra{v.cfg.registerBase, v.cfg.remap, -1, 0};
    for (const PitchRef& r : p.pitch.at(0).notes) {
        int m = realize(r, p.authored, v.ctx, ra);
        if (m >= 0) next.push_back(static_cast<int8_t>(m));
    }
    FixedVector<int8_t, kMaxChord> held; FixedVector<uint32_t, kMaxChord> toks;
    for (std::size_t i = 0; i < v.droneHeld.size(); ++i) {          // common tones are kept
        bool keep = std::find(next.begin(), next.end(), v.droneHeld[i]) != next.end();
        if (keep) { held.push_back(v.droneHeld[i]); toks.push_back(v.droneTokens[i]); }
        else pushRelease(heap_, v, v.droneHeld[i], v.droneTokens[i], t, seq_);
    }
    for (auto m : next) {
        if (std::find(held.begin(), held.end(), m) != held.end()) continue;
        int vel = clampv(static_cast<int>(p.velocity.at(0).value), 1, 127);
        held.push_back(m);
        toks.push_back(schedule(v, m, vel, t, kNever));
    }
    v.droneHeld = held; v.droneTokens = toks;
    v.droneEpoch = v.ctx.epoch;
}

void Engine::applyHarmony(const HarmonicContext& h, MusicalTime t) {
    int32_t epoch = global_.epoch + 1;
    global_ = h;
    global_.epoch = epoch;
    for (int i = 0; i < nVoices_; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        v.ctx = voiceContext(v.cfg);
        if (v.cfg.engine == EngineType::Drone) updateDrone(v, t);
    }
}

void Engine::render(MusicalTime t1, OutBuffer& out) {
    for (;;) {
        MusicalTime tn = kNever;
        for (int i = 0; i < nVoices_; ++i) {
            const Voice& v = (*voices_)[static_cast<std::size_t>(i)];
            if (v.cfg.engine != EngineType::Tintinnabuli) tn = std::min(tn, v.nextMasterTime());
        }
        if (harmonyPending_) tn = std::min(tn, harmonyTime_);
        if (tn >= t1) break;
        if (harmonyPending_ && harmonyTime_ <= tn) { harmonyPending_ = false; applyHarmony(harmonyNext_, tn); }
        bus_.clear();
        mutReqs_.clear();
        for (int k = 0; k < nVoices_; ++k) {
            Voice& v = (*voices_)[static_cast<std::size_t>(topo_[static_cast<std::size_t>(k)])];
            if (v.cfg.engine == EngineType::Tintinnabuli) runTransformer(v);
            else if (v.nextMasterTime() == tn) stepVoice(v, tn);
        }
        for (auto r : mutReqs_) ++(*voices_)[static_cast<std::size_t>(r)].pendingMutations;   // delayed: next step
    }
    while (!heap_.empty() && heap_.top().time < t1) owners_.process(heap_.pop(), out);
    if (t1 > now_) now_ = t1;
}

void Engine::flushVoice(Voice& v, OutBuffer& out) {
    FixedVector<uint32_t, 2048> dropped;
    for (std::size_t i = 0; i < heap_.size(); ++i) {
        const auto& e = heap_.at(i);
        if (e.voice == v.index && e.kind == 2) dropped.push_back(e.token);
    }
    FixedVector<PendingEvent, 2048> offs;
    heap_.removeIf([&](const PendingEvent& e) {
        if (e.voice != v.index) return false;
        if (e.kind == 0 && std::find(dropped.begin(), dropped.end(), e.token) == dropped.end()) offs.push_back(e);
        return true;
    });
    for (auto e : offs) { e.time = now_; owners_.process(e, out); }
    for (std::size_t i = 0; i < v.droneHeld.size(); ++i)
        owners_.releaseNow(v.cfg.port, v.cfg.channel, static_cast<uint8_t>(v.droneHeld[i]), v.droneTokens[i], now_, static_cast<int8_t>(v.index), out);
    v.droneHeld.clear(); v.droneTokens.clear();
    if (v.heldToken) {
        owners_.releaseNow(v.cfg.port, v.cfg.channel, static_cast<uint8_t>(v.heldPitch), v.heldToken, now_, static_cast<int8_t>(v.index), out);
        v.heldToken = 0;
    }
}

void Engine::stop(OutBuffer& out) {
    heap_.clear();
    owners_.releaseAll(now_, out);
    for (int i = 0; i < nVoices_; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        v.droneHeld.clear(); v.droneTokens.clear(); v.heldToken = 0;
    }
}

void Engine::panic(OutBuffer& out) {
    stop(out);
    std::array<bool, kMaxPortsMidi> used{};
    for (int i = 0; i < nVoices_; ++i) used[voice(i).cfg.port] = true;
    for (int p = 0; p < kMaxPortsMidi; ++p) {
        if (!used[static_cast<std::size_t>(p)]) continue;
        for (int ch = 0; ch < 16; ++ch) {
            out.push_back({now_, static_cast<uint8_t>(p), static_cast<uint8_t>(0xB0 | ch), 123, 0, -1});
            out.push_back({now_, static_cast<uint8_t>(p), static_cast<uint8_t>(0xB0 | ch), 120, 0, -1});
        }
    }
}

void Engine::apply(const Command& c, OutBuffer& out) {
    if (c.type == CommandType::Panic) { panic(out); return; }
    if (c.type == CommandType::SetHarmony) {
        const auto& lib = ScaleLibrary::builtin();
        if (c.b < 0 || c.b >= lib.size()) return;
        harmonyNext_ = makeContext(c.a, lib.at(c.b).key);
        MusicalTime q = barLen_ * std::max(0, c.c);
        harmonyTime_ = q > 0 ? ceilDiv(now_, q) * q : now_;
        harmonyPending_ = true;
        return;
    }
    if (c.voice < 0 || c.voice >= nVoices_) return;
    Voice& v = (*voices_)[static_cast<std::size_t>(c.voice)];
    switch (c.type) {
        case CommandType::MutateNow: ++v.pendingMutations; break;
        case CommandType::Undo: undoVoice(v); break;
        case CommandType::RestoreOriginal: restoreVoiceOriginal(v); break;
        case CommandType::Capture: v.mem.capture(); break;
        case CommandType::Recall: v.mem.recall(static_cast<std::size_t>(std::max(0, c.a))); break;
        case CommandType::SetMute:
            if (c.a && !v.cfg.muted) flushVoice(v, out);
            v.cfg.muted = c.a != 0;
            break;
        case CommandType::SetLayerLock: {
            Pattern& p = v.mem.currentMutable();
            bool on = c.b != 0;
            switch (static_cast<LayerKind>(c.a)) {
                case LayerKind::Pitch: p.pitch.locked = on; break;
                case LayerKind::Rhythm: p.rhythm.locked = on; break;
                case LayerKind::Velocity: p.velocity.locked = on; break;
                case LayerKind::Artic: p.artic.locked = on; break;
                case LayerKind::Prob: p.prob.locked = on; break;
                default: break;
            }
            break;
        }
        case CommandType::SetStepLock: {
            Pattern& p = v.mem.currentMutable();
            if (c.b < 0 || c.b >= kMaxSteps) break;
            bool on = c.c != 0;
            switch (static_cast<LayerKind>(c.a)) {
                case LayerKind::Pitch: p.pitch.locks.set(c.b, on); break;
                case LayerKind::Rhythm: p.rhythm.locks.set(c.b, on); break;
                case LayerKind::Velocity: p.velocity.locks.set(c.b, on); break;
                case LayerKind::Artic: p.artic.locks.set(c.b, on); break;
                case LayerKind::Prob: p.prob.locks.set(c.b, on); break;
                default: break;
            }
            break;
        }
        case CommandType::SetTuringKnob: v.cfg.turing.knob = clampv(c.a, -1000, 1000); break;
        case CommandType::SetEuclidPulses: v.pendingPulses = clampv(c.a, 0, v.cfg.euclid.steps); break;
        case CommandType::TuringRotate: if (v.cfg.engine == EngineType::Turing) turingRotate(v, c.a); break;
        case CommandType::SetTuringBitLock:
            if (c.a >= 0 && c.a < 64) { uint64_t m = 1ull << c.a; v.cfg.turing.bitLocks = c.b ? (v.cfg.turing.bitLocks | m) : (v.cfg.turing.bitLocks & ~m); }
            break;
        case CommandType::TuringInvert: if (v.cfg.engine == EngineType::Turing) turingInvert(v); break;
        default: break;
    }
}

void Engine::drainCommands(OutBuffer& out) {
    Command c;
    while (queue_.pop(c)) apply(c, out);
}

} // namespace genseq
