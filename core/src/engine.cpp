// The render loop and voice graph (ARCHITECTURE §9.4, §12, §13).
#include "genseq/engine.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>

namespace genseq {

Engine::Engine() : pool_(std::make_unique<std::array<Voice, kMaxVoices>>()), voices_(std::make_unique<VoiceTable>()) {
    for (int i = 0; i < kMaxVoices; ++i) voices_->slot[static_cast<std::size_t>(i)] = &(*pool_)[static_cast<std::size_t>(i)];
}
Engine::~Engine() = default;

int Engine::voiceIndex(std::string_view id) const {
    for (int i = 0; i < nVoices_; ++i) if (voice(i).cfg.id == id) return i;
    return -1;
}

HarmonicContext Engine::voiceContext(const VoiceConfig& c) const {
    if (c.followMode == static_cast<int8_t>(ChordFollow::Fixed)) {   // its own tonal centre, whatever the harmony does
        HarmonicContext h = makeContext(c.tonicOverride >= 0 ? c.tonicOverride : scene_.tonic, c.scaleOverride.empty() ? scene_.scale : c.scaleOverride);
        h.epoch = 0;
        return h;
    }
    HarmonicContext h = global_;
    if (c.tonicOverride >= 0 || !c.scaleOverride.empty()) {
        int tonic = c.tonicOverride >= 0 ? c.tonicOverride : global_.tonic;
        h = c.scaleOverride.empty()
            ? [&] { HarmonicContext x = global_; x.tonic = static_cast<int8_t>(tonic); return x; }()
            : makeContext(tonic, c.scaleOverride);
        h.epoch = global_.epoch;
        // the chord and pedal of the harmony carry over to a voice with its own key or scale
        h.chordRootDegree = global_.chordRootDegree; h.chordSize = global_.chordSize; h.chordDegs = global_.chordDegs;
        h.chordPcs = global_.chordPcs; h.chordRootPc = global_.chordRootPc; h.pedalDegree = global_.pedalDegree;
        h.inversion = global_.inversion; h.bassDegree = global_.bassDegree;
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

void Engine::applyFollow(VoiceConfig& c, int mode) const {
    mode = clampv(mode, 0, 3);
    // voices whose pitches come from elsewhere (a source, the chord itself) follow the key, or nothing
    if ((c.engine == EngineType::Tintinnabuli || c.engine == EngineType::Canon || c.engine == EngineType::Chords ||
         c.engine == EngineType::Counterpoint) && mode != 3) mode = 0;
    c.followMode = static_cast<int8_t>(mode);
    const bool chord = mode == 1 || mode == 2;
    c.constraints.chordFollow = static_cast<uint8_t>(chord ? mode : 0);
    c.remap = chord && c.remapWritten == RemapPolicy::Auto ? RemapPolicy::ChordRelative : c.remapWritten;
}

bool cmdHarmonySelect(std::string_view symbol, HarmonyQuantize q, Command& out) {
    ChordSymbol c;
    if (!parseChordSymbol(symbol, c)) return false;
    out = {CommandType::HarmonySelect, -1, packChordSymbol(c), 0, static_cast<int32_t>(q)};
    return true;
}

MusicalTime Engine::quantizeTime(int32_t q) const {
    auto up = [&](MusicalTime grid) { return grid > 0 ? ceilDiv(now_, grid) * grid : now_; };
    switch (static_cast<HarmonyQuantize>(q)) {
        case HarmonyQuantize::Now: return now_;
        case HarmonyQuantize::Beat: return up(kQuarter);
        case HarmonyQuantize::Bar: return up(barLen_);
        case HarmonyQuantize::Chord: return hstate_.next != kNever && hstate_.next >= now_ ? hstate_.next : up(barLen_);
        case HarmonyQuantize::Phrase: return up(barLen_ * std::max(1, scene_.harmony.phraseBars));
    }
    return up(barLen_);
}

// Move to the next chord of the timeline (advance) or sound the state as it is (a chosen chord, a
// key change), and schedule the change after it.
void Engine::harmonyChange(MusicalTime t, bool advance) {
    const HarmonyConfig& hc = scene_.harmony;
    // modulated tension and rate act on this change only; the live settings stay as they are
    const int liveT = hstate_.tensionPermille, liveR = hstate_.ratePermille;
    if (!sceneRoutes_.empty()) {
        if (const int64_t mt = sceneMod(ParamId::HarmonyTension, t))
            hstate_.tensionPermille = static_cast<int>(clampv<int64_t>((liveT < 0 ? hc.tensionPermille : liveT) + mt, 0, 1000));
        if (const int64_t mr = clampv<int64_t>(sceneMod(ParamId::HarmonyRate, t), -1000, 1000))
            hstate_.ratePermille = static_cast<int>(clampv<int64_t>(mr > 0 ? liveR * (1000 + mr) / 1000 : liveR * 1000 / (1000 - mr), 125, 8000));
    }
    {   // Harmonic Gravity on the harmony: its own, else the scene's; modulated for this change
        int g = scene_.gravity.harmonyPermille >= 0 && gravityLive_ < 0 ? scene_.gravity.harmonyPermille : sceneGravity();
        if (g >= 0 && !sceneRoutes_.empty()) if (const int64_t mg = sceneMod(ParamId::HarmonyGravity, t)) g = static_cast<int>(clampv<int64_t>(g + mg, 0, 1000));
        hstate_.gravityPermille = g;
        int hr = harmonicResLive_ >= 0 ? harmonicResLive_ : hc.resolutionPermille;   // harmonic resolution, the same way
        if (!sceneRoutes_.empty()) if (const int64_t mr = sceneMod(ParamId::HarmonicResolution, t)) hr = static_cast<int>(clampv<int64_t>(hr + mr, 0, 1000));
        hstate_.resolutionPermille = hr;
    }
    if (advance && !harmonyAdvance(hc, hstate_, hrng_)) { hstate_.next = kNever; hstate_.tensionPermille = liveT; hstate_.ratePermille = liveR; return; }
    applyHarmony(harmonyContext(hc, hstate_), t);
    hstate_.chordStart = t;
    hstate_.chordDur = harmonyTakeDuration(hc, hstate_, barLen_);
    hstate_.next = hstate_.hold || !hc.active() ? kNever : t + hstate_.chordDur;
    hstate_.tensionPermille = liveT; hstate_.ratePermille = liveR;
}

// --- Modulation (Phase 4) ----------------------------------------------------
namespace {
// Whether a parameter reaches a voice: 0 no (nothing to act on), 1 yes, 2 refused by the strictness guard.
int modApplies(const VoiceConfig& c, ParamId p, const char*& why) {
    const bool transformer = isTransformer(c);
    if (c.steady) {                                  // a steady pulse: breath (velocity, gate) reaches it, nothing that moves its time
        switch (p) {
            case ParamId::Density: case ParamId::Swing: case ParamId::RatchetProb: case ParamId::Humanize:
            case ParamId::MutationProb: case ParamId::DelayAware:
                why = "a steady voice keeps its pulse";
                return 2;
            default: break;
        }
    }
    switch (p) {
        case ParamId::Velocity: case ParamId::Gate: return 1;
        case ParamId::Density: case ParamId::Swing: case ParamId::RatchetProb: return transformer ? 0 : 1;
        case ParamId::Humanize: return c.human.enabled() ? 1 : 0;
        case ParamId::MutationProb: return c.mutation.every == MutationBoundary::Never ? 0 : 1;
        case ParamId::TuringKnob: return c.engine == EngineType::Turing ? 1 : 0;
        case ParamId::EuclidPulses: return c.engine == EngineType::Euclidean ? 1 : 0;
        case ParamId::Octave:
            if (c.engine == EngineType::Tintinnabuli) { why = "the register is part of the tintinnabuli rule"; return c.tint.extended ? 0 : 2; }
            if (c.engine == EngineType::TintMelody) { why = "the melody's register is part of its mode"; return 2; }
            if (c.engine == EngineType::Counterpoint) { why = "counterpoint pitches are chosen against their sources"; return 2; }
            if (c.engine == EngineType::Canon) { why = "the interval is part of the canon"; return 2; }
            return transformer ? 0 : 1;
        case ParamId::CpStrictness:
            if (c.engine != EngineType::Counterpoint) return 0;
            why = "a strict line stays strict";
            return c.cp.rules.strictness == Strictness::Strict ? 2 : 1;
        case ParamId::CpChoice: return c.engine == EngineType::Counterpoint ? 1 : 0;
        case ParamId::DelayAware: return !transformer && (c.aware.densityPermille > 0 || c.aware.pitch) ? 1 : 0;
        case ParamId::EchoFeedback: return c.engine == EngineType::Echo ? 1 : 0;
        case ParamId::Chromaticism: return c.orn.enabled ? 1 : 0;
        case ParamId::Development: return c.engine == EngineType::Motif || c.engine == EngineType::Markov ? 1 : 0;   // Markov: change
        case ParamId::Silence: case ParamId::PhraseLength: return c.engine == EngineType::Motif ? 1 : 0;
        case ParamId::OrnamentRate: case ParamId::OrnamentResolution: return c.orn.enabled ? 1 : 0;
        case ParamId::MelodicResolution: return transformer || c.engine == EngineType::Chords ? 0 : 1;
        case ParamId::ChordTension: return c.engine == EngineType::Chords ? 1 : 0;
        case ParamId::Gravity:
            if (c.engine == EngineType::Tintinnabuli && !c.tint.extended) { why = "a strict T-voice keeps its positional rule"; return 2; }
            return transformer ? 0 : 1;
        default: return 0;
    }
}
int permilleOf(Prob p) { return static_cast<int>((static_cast<uint64_t>(p) * 1000 + (1ull << 31)) >> 32); }
} // namespace

bool Engine::buildModulation(std::string* error) {
    auto fail = [&](std::string m) { if (error) *error = std::move(m); return false; };
    auto voiceIndex = [&](const std::string& id) {      // the voices are built later, in start()
        for (int j = 0; j < nVoices_; ++j) if (scene_.voices[static_cast<std::size_t>(j)].id == id) return j;
        return -1;
    };
    ModulationConfig& mc = scene_.mod;
    routes_.clear(); sceneRoutes_.clear(); guardLog_.clear();
    for (auto& r : voiceRoutes_) r.clear();
    if (mc.sources.size() > static_cast<std::size_t>(kMaxModSources)) return fail("too many modulation sources (max 16)");
    for (auto& s : mc.sources) {
        s.stream = fnv1a64("modulation/" + s.id);
        s.triggerVoice = -1;
        if (s.shape == ModShape::Envelope && s.trigger != EnvTrigger::Period) {
            s.triggerVoice = voiceIndex(s.triggerVoiceId);
            if (s.triggerVoice < 0) return fail("modulation source '" + s.id + "': unknown trigger voice '" + s.triggerVoiceId + "'");
        }
    }
    std::vector<ModRoute> all = mc.routes;
    for (int k = 0; k < kMacroCount; ++k) {
        if (mc.macroCustom[static_cast<std::size_t>(k)]) continue;
        for (const MacroTarget& t : macroDefaults(k)) {
            ModRoute r; r.source = static_cast<int8_t>(-1 - k); r.dest = t.param; r.depthPermille = t.depthPermille; r.fromMacroDefault = true;
            all.push_back(r);
        }
    }
    if (all.size() > static_cast<std::size_t>(kMaxModRoutes)) return fail("too many modulation routes (max 96, macros included)");
    for (auto& c : scene_.voices) {                         // pitch awareness moves notes: the same guard as octave
        const char* why = "";
        if (c.aware.pitch && modApplies(c, ParamId::Octave, why) != 1) {
            c.aware.pitch = false;
            guardLog_.push_back(std::string("delayAware.pitch: refused for voice '") + c.id + "' (" + (*why ? why : "it has no pitches of its own") + ")");
        }
    }
    for (const ModRoute& r : all) {
        if (r.source >= static_cast<int>(mc.sources.size())) return fail("modulation route from an unknown source");
        const std::string from = r.source >= 0 ? mc.sources[static_cast<std::size_t>(r.source)].id : std::string("macro ") + macroName(-1 - r.source);
        int only = -1;
        if (!r.voiceId.empty() && (only = voiceIndex(r.voiceId)) < 0) return fail("modulation route " + from + ": unknown voice '" + r.voiceId + "'");
        const auto idx = static_cast<uint8_t>(routes_.size());
        routes_.push_back({r.source, r.dest, r.depthPermille, r.unipolar});
        const ParamDesc& d = paramDesc(r.dest);
        if (d.scene) { sceneRoutes_.push_back(idx); continue; }
        for (int i = 0; i < nVoices_; ++i) {
            if (only >= 0 && i != only) continue;
            const VoiceConfig& c = scene_.voices[static_cast<std::size_t>(i)];
            const char* why = "";
            const int a = modApplies(c, r.dest, why);
            if (a == 2 && !r.fromMacroDefault) guardLog_.push_back(from + " -> " + d.name + ": refused for voice '" + c.id + "' (" + why + ")");
            else if (a == 0 && only >= 0) guardLog_.push_back(from + " -> " + d.name + ": no effect on voice '" + c.id + "'");
            if (a == 1) voiceRoutes_[static_cast<std::size_t>(i)].push_back(idx);
        }
    }
    return true;
}

int Engine::macroAt(int k, MusicalTime t) const {
    const auto i = static_cast<std::size_t>(k);
    const MacroMod& m = macroMod_[i];
    if (!m.active()) return macros_[i];
    return clampv(macros_[i] + macroModValue(m, k, t, scene_.seed), 0, 1000);
}

int Engine::sourceValue(int8_t source, MusicalTime t) const {
    if (source < 0) return macroSourceValue(macroAt(-1 - source, t));
    const auto k = static_cast<std::size_t>(source);
    return modSourceValue(scene_.mod.sources[k], t, scene_.seed, envTrig_[k]);
}

MusicalTime Engine::ccNext() const {
    MusicalTime n = kNever;
    for (const auto& l : cc_) n = std::min(n, l.next);
    return n;
}

// Controller output: each due lane reads its source, maps it to its range and sends it if it changed.
// A port takes at most ccPortRate messages a second; a lane that finds its port busy waits for it.
void Engine::runCc(MusicalTime t) {
    const std::size_t n = cc_.size(), first = ccTurn_ % n;
    for (std::size_t k = 0; k < n; ++k) {
        const std::size_t idx = (first + k) % n;
        CcLane& l = cc_[idx];
        if (l.next > t) continue;
        if (l.voice >= 0 && (*voices_)[static_cast<std::size_t>(l.voice)].cfg.muted) { l.next = t + l.interval; continue; }
        const int x = sourceValue(l.source, t);
        const bool bipolar = l.source < 0 || scene_.mod.sources[static_cast<std::size_t>(l.source)].shape != ModShape::Envelope;
        const int64_t u = bipolar ? x + 1000 : 2 * x;         // 0 … 2000
        const int value = static_cast<int>(l.lo + ((l.hi - l.lo) * u + (u >= 0 ? 1000 : -1000)) / 2000);
        if (value == l.last) { l.next = t + l.interval; continue; }
        if (ccPortFree_[l.port] > t) { l.next = ccPortFree_[l.port]; continue; }
        PendingEvent e;
        e.time = t + latency_; e.kind = 1; e.topo = 0; e.port = l.port; e.channel = l.channel; e.voice = l.voice;
        int sent = 1;
        switch (l.kind) {
            case CcKind::Control: e.status = 0xB0; e.note = l.cc; e.velocity = static_cast<uint8_t>(clampv(value, 0, 127)); break;
            case CcKind::Pressure: e.status = 0xD0; e.note = static_cast<uint8_t>(clampv(value, 0, 127)); e.velocity = 0; break;
            case CcKind::PitchBend: {
                const int v14 = clampv(value, 0, 16383);
                e.status = 0xE0; e.note = static_cast<uint8_t>(v14 & 127); e.velocity = static_cast<uint8_t>(v14 >> 7);
                break;
            }
            case CcKind::Control14: {                           // coarse, then fine (cc + 32)
                const int v14 = clampv(value, 0, 16383);
                e.status = 0xB0; e.note = l.cc; e.velocity = static_cast<uint8_t>(v14 >> 7);
                e.seq = seq_++; heap_.push(e);
                e.note = static_cast<uint8_t>(l.cc + 32); e.velocity = static_cast<uint8_t>(v14 & 127);
                sent = 2;
                break;
            }
        }
        e.seq = seq_++;
        heap_.push(e);
        l.last = value;
        l.next = t + l.interval;
        ccPortFree_[l.port] = t + ccPortGap_ * sent;
        ccTurn_ = static_cast<uint32_t>(idx + 1);           // the next lane goes first next time
    }
}

int Engine::routeValue(const RouteRT& r, MusicalTime t) const {
    const int x = sourceValue(r.source, t);
    const bool bipolar = r.source < 0 || scene_.mod.sources[static_cast<std::size_t>(r.source)].shape != ModShape::Envelope;
    return r.unipolar && bipolar ? (x + 1000) / 2 : x;
}

int64_t Engine::sceneMod(ParamId p, MusicalTime t) const {
    int64_t sum = 0;
    for (auto ri : sceneRoutes_) {
        const RouteRT& r = routes_[ri];
        if (r.dest == p) sum += modContribution(routeValue(r, t), r.depth, paramDesc(p));
    }
    return sum;
}

// Envelopes triggered by a voice's notes (or phrase starts) at this instant; they act from the next.
void Engine::modTriggers() {
    const auto& src = scene_.mod.sources;
    for (std::size_t k = 0; k < src.size(); ++k) {
        const ModSource& s = src[k];
        if (s.triggerVoice < 0) continue;
        for (const VoiceEvent& e : bus_)
            if (e.voice == s.triggerVoice && !(e.flags & (kEvRest | kEvRelease)) && (s.trigger == EnvTrigger::Notes || (e.flags & kEvPhraseStart)))
                envTrig_[k] = e.time;
    }
}

// Recomputes a voice's modulated parameters from their unmodulated values. Step parameters change
// at once; Bar parameters at the bar line; Pattern parameters at the end of a cycle.
void Engine::voiceGravity(Voice& v, const int64_t* sum) const {
    int g = v.cfg.gravityOwn >= 0 ? v.cfg.gravityOwn : sceneGravity();
    if (g >= 0 && sum && sum[static_cast<std::size_t>(ParamId::Gravity)])
        g = static_cast<int>(clampv<int64_t>(g + sum[static_cast<std::size_t>(ParamId::Gravity)], 0, 1000));
    v.cfg.constraints.gravityPermille = g;
    int x = v.cfg.orn.chromaticOwn >= 0 ? v.cfg.orn.chromaticOwn : sceneChromatic();
    if (sum && sum[static_cast<std::size_t>(ParamId::Chromaticism)])
        x = static_cast<int>(clampv<int64_t>(x + sum[static_cast<std::size_t>(ParamId::Chromaticism)], 0, 1000));
    v.cfg.chromaticPermille = x;
}

// Live melodic and ornamental resolution: the base values modulation moves around.
void Engine::applyResolutionLive(Voice& v) {
    const auto& live = resLive_[static_cast<std::size_t>(v.index)];
    const VoiceConfig& w = scene_.voices[static_cast<std::size_t>(v.index)];
    v.mb.resolution = live[0] >= 0 ? live[0] : w.constraints.resolutionPermille;
    v.cfg.constraints.resolutionPermille = v.mb.resolution;
    const OrnResolution r = live[1] >= 0 ? ornResolutionOf(live[1]) : w.orn.resolution;
    v.mb.ornRes = static_cast<int>(r); v.cfg.orn.resolution = r;
}

void Engine::modulate(Voice& v, MusicalTime t) {
    if (v.txLerp || v.txFade) txUpdate(v, t);
    if (!v.modMask) { voiceGravity(v, nullptr); return; }
    std::array<int64_t, static_cast<std::size_t>(ParamId::Count)> sum{};
    for (auto ri : voiceRoutes_[static_cast<std::size_t>(v.index)]) {
        const RouteRT& r = routes_[ri];
        sum[static_cast<std::size_t>(r.dest)] += modContribution(routeValue(r, t), r.depth, paramDesc(r.dest));
    }
    const int64_t bar = floorDiv(t, barLen_);
    const bool atBar = bar != v.modBar;
    v.modBar = bar;
    const bool atPattern = v.cycleWrapped || v.stepIndex == 0;
    auto has = [&](ParamId p) { return (v.modMask >> static_cast<int>(p)) & 1u; };
    auto val = [&](ParamId p, int base) {
        const int64_t s = sum[static_cast<std::size_t>(p)];
        if (!s) return base;                                    // unmodulated: exactly as written
        const ParamDesc& d = paramDesc(p);
        return static_cast<int>(clampv<int64_t>(base + s, d.lo, d.hi));
    };
    auto prob = [&](ParamId p, Prob base) { return sum[static_cast<std::size_t>(p)] ? probFromPermille(val(p, permilleOf(base))) : base; };
    voiceGravity(v, sum.data());
    VoiceConfig& c = v.cfg;
    const ModBase& b = v.mb;
    if (has(ParamId::Density)) c.densityPermille = val(ParamId::Density, b.density);
    if (has(ParamId::Velocity)) c.velOffset = val(ParamId::Velocity, b.velOffset);
    if (has(ParamId::Gate)) c.gateScale = val(ParamId::Gate, b.gateScale);
    if (has(ParamId::Swing)) c.swingPermille = val(ParamId::Swing, b.swing);
    if (has(ParamId::Humanize)) c.human.scalePermille = val(ParamId::Humanize, b.human);
    if (has(ParamId::RatchetProb)) c.ratchet.prob = prob(ParamId::RatchetProb, b.ratchet);
    if (has(ParamId::MutationProb)) c.mutation.prob = prob(ParamId::MutationProb, b.mutation);
    if (has(ParamId::TuringKnob)) c.turing.knob = val(ParamId::TuringKnob, b.knob);
    if (has(ParamId::CpChoice)) c.cp.rules.choicePermille = val(ParamId::CpChoice, b.choice);
    if (has(ParamId::DelayAware)) c.aware.densityPermille = val(ParamId::DelayAware, b.aware);
    if (has(ParamId::EchoFeedback)) c.echo.feedbackPermille = val(ParamId::EchoFeedback, b.echoFeedback);
    if (atPattern && has(ParamId::Development)) {
        if (c.engine == EngineType::Markov) c.markov.changePermille = val(ParamId::Development, b.develop);
        else c.motif.developPermille = val(ParamId::Development, b.develop);
    }
    if (atPattern && has(ParamId::Silence)) c.motif.silencePermille = val(ParamId::Silence, b.silence);
    if (atPattern && has(ParamId::PhraseLength)) c.motif.phrasePermille = val(ParamId::PhraseLength, b.phrase);
    if (has(ParamId::OrnamentRate)) c.orn.ratePermille = val(ParamId::OrnamentRate, b.ornRate);
    if (has(ParamId::OrnamentResolution)) {                     // sooner … later: immediate, delayed, harmony, phrase, none
        static constexpr OrnResolution kOrder[] = {OrnResolution::Immediate, OrnResolution::Delayed, OrnResolution::Harmony, OrnResolution::Phrase, OrnResolution::None};
        int at = 0;
        for (int k = 0; k < 5; ++k) if (static_cast<int>(kOrder[k]) == b.ornRes) at = k;
        const int64_t s = sum[static_cast<std::size_t>(ParamId::OrnamentResolution)];
        c.orn.resolution = kOrder[clampv<int64_t>(at + s, 0, 4)];
    }
    if (has(ParamId::MelodicResolution)) c.constraints.resolutionPermille = val(ParamId::MelodicResolution, b.resolution);
    if (has(ParamId::ChordTension)) c.chords.tensionPermille = val(ParamId::ChordTension, b.chordTension);
    if (atBar && has(ParamId::Octave)) c.octave = val(ParamId::Octave, b.octave);
    if (atBar && has(ParamId::CpStrictness)) c.cp.rules.strictness = static_cast<Strictness>(val(ParamId::CpStrictness, b.strictness));
    if (atPattern && has(ParamId::EuclidPulses) && v.pendingPulses < 0) {
        const int pulses = clampv(val(ParamId::EuclidPulses, b.pulses), 0, c.euclid.steps);
        if (pulses != c.euclid.pulses) {                        // a new pattern for the new cycle (not an edit: no undo step)
            c.euclid.pulses = pulses;
            FixedVector<uint8_t, kMaxSteps> e;
            euclidPattern(c.euclid.pulses, c.euclid.steps, c.euclid.rotation, e);
            Pattern& p = v.mem.currentMutable();
            for (int i = 0; i < p.rhythm.length && i < static_cast<int>(e.size()); ++i)
                if (!p.rhythm.isLocked(i)) p.rhythm.at(i).type = e[static_cast<std::size_t>(i)] ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest;
        }
    }
}

void Engine::runHarmonyAction(const HarmonyAction& a, MusicalTime t) {
    const HarmonyConfig& hc = scene_.harmony;
    switch (a.kind) {
        case CommandType::SetHarmony:                   // key or scale: the numerals continue in the new key
            if (a.fromInput) inLastChord_ = t;
            hstate_.tonic = hstate_.baseTonic = floorMod(a.a, 12);
            hstate_.scaleIndex = hstate_.baseScaleIndex = a.b;
            if (!(hc.active() && !hstate_.hold && hstate_.next == t)) applyHarmony(harmonyContext(hc, hstate_), t);
            break;
        case CommandType::HarmonyAdvance: harmonyChange(t, true); break;
        case CommandType::HarmonySelect:
            if (a.fromInput) inLastChord_ = t;
            harmonySelect(hc, hstate_, unpackChordSymbol(a.a), !a.fromInput);   // a played chord does not use up the progression's next
            if (a.b & 1) { hstate_.hold = true; hstate_.next = kNever; }        // and the timeline waits for the next one
            harmonyChange(t, false);
            break;
        case CommandType::HarmonyHold: hstate_.hold = true; hstate_.next = kNever; break;
        case CommandType::HarmonyResume:
            if (!hstate_.hold) break;
            hstate_.hold = false;
            if (hc.active()) hstate_.next = std::max(t, hstate_.chordStart + hstate_.chordDur);
            break;
        case CommandType::HarmonyResolve: {             // a cadence: V7 – I, or straight to I from the dominant
            const HarmonicContext key = harmonyContext(HarmonyConfig{}, hstate_);
            const int dominant = floorMod(key.tonic + key.scale.offset(4), 12);
            ChordSymbol c;
            if (chordRootPitchClass(global_) == dominant) {
                harmonySelect(hc, hstate_, c, false);    // I
                if (hc.mode == HarmonyConfig::Mode::Progression && !hc.items.empty()) hstate_.index = 0;   // and the progression starts again
            } else {
                parseChordSymbol("V7", c);
                harmonySelect(hc, hstate_, c, false);
                hstate_.resolveNext = true;
            }
            harmonyChange(t, false);
            break;
        }
        default: break;
    }
}

bool Engine::prepare(const SceneConfig& scene, std::string* error) {
    auto fail = [&](std::string m) { if (error) *error = std::move(m); return false; };
    if (scene.voices.size() > static_cast<std::size_t>(kMaxVoices)) return fail("too many voices (max 16)");
    if (ScaleLibrary::builtin().indexOf(scene.scale) < 0) return fail("unknown scale: " + scene.scale);
    scene_ = scene;
    if (!varKeep_) varKeep_ = std::make_unique<VarState>();
    if (!mkKeep_) mkKeep_ = std::make_unique<MarkovModel>();
    gravityLive_ = -1; chromaticLive_ = -1; budgetLive_ = -1; ornUsed_ = 0; ornUsedAt_ = 0;
    nVoices_ = static_cast<int>(scene.voices.size());
    barLen_ = scene.barTime();
    for (int i = 0; i < kMaxVoices; ++i) voices_->slot[static_cast<std::size_t>(i)] = &(*pool_)[static_cast<std::size_t>(i)];
    txPhase_.store(0);
    next_.reset();
    owners_.policy = scene.overlap;

    for (int i = 0; i < nVoices_; ++i) {
        VoiceConfig& c = scene_.voices[static_cast<std::size_t>(i)];
        if (c.id.empty()) return fail("voice without id");
        for (int j = 0; j < i; ++j) if (scene_.voices[static_cast<std::size_t>(j)].id == c.id) return fail("duplicate voice id: " + c.id);
        if (c.uuid == 0) c.uuid = fnv1a64(c.streamId.empty() ? c.id : c.streamId);
        if (c.port >= kMaxPortsMidi) return fail("port out of range in voice " + c.id);
        if (!c.scaleOverride.empty() && ScaleLibrary::builtin().indexOf(c.scaleOverride) < 0) return fail("unknown scale: " + c.scaleOverride);
        if (c.stepLen <= 0 || c.rateNum <= 0 || c.rateDen <= 0) return fail("invalid step/rate in voice " + c.id);
        for (NoteException& x : c.exceptions)
            if (x.note <= 0) x.at = barLen_ * (x.bar - 1) + x.beatOffset;
        // Following the harmony: the voice's own choice, else the scene's default (the chord root).
        c.remapWritten = c.remap;
        applyFollow(c, c.chordFollow >= 0 ? c.chordFollow : scene_.chordFollow);
        // Harmonic Gravity: the voice's own, else the scene's (−1 off: choices exactly as without it)
        c.constraints.anchor = static_cast<uint8_t>(c.gravityAnchor >= 0 ? c.gravityAnchor : scene_.gravity.anchor);
        c.constraints.anchorPc = c.gravityAnchor >= 0 ? c.gravityAnchorPc : scene_.gravity.anchorPc;
        c.constraints.pullPermille = c.gravityPull >= 0 ? c.gravityPull : scene_.gravity.pullPermille;
        c.constraints.stableMask = static_cast<uint16_t>(c.gravityStable >= 0 ? c.gravityStable : scene_.gravity.stableMask);
        c.constraints.gravityPermille = c.gravityOwn >= 0 ? c.gravityOwn : scene_.gravity.amountPermille;
        if (c.engine == EngineType::Chords) {
            VoicingSpec& vs = c.chords.voicing;
            vs.low = c.constraints.low; vs.high = c.constraints.high;
            if (!c.chords.bassRangeGiven) { vs.bassLow = std::max(0, c.constraints.low - 15); vs.bassHigh = c.constraints.low + 4; }
        }
    }
    // Tintinnabuli sources (immediate edges) and mutation connections (delayed).
    std::array<FixedVector<int8_t, kMaxVoices>, kMaxVoices> succ{};
    std::array<int, kMaxVoices> indeg{};
    auto find = [&](const std::string& id) {
        for (int j = 0; j < nVoices_; ++j) if (scene_.voices[static_cast<std::size_t>(j)].id == id) return j;
        return -1;
    };
    auto edge = [&](int from, int to) {
        succ[static_cast<std::size_t>(from)].push_back(static_cast<int8_t>(to));
        ++indeg[static_cast<std::size_t>(to)];
    };
    for (auto& sec : scene_.form.sections) {               // long form: the voices each section brings in or out
        sec.mute.clear(); sec.unmute.clear();
        for (const auto& id : sec.muteIds) { const int k = find(id); if (k < 0) return fail("form section '" + sec.name + "': unknown voice '" + id + "'"); sec.mute.push_back(static_cast<int8_t>(k)); }
        for (const auto& id : sec.unmuteIds) { const int k = find(id); if (k < 0) return fail("form section '" + sec.name + "': unknown voice '" + id + "'"); sec.unmute.push_back(static_cast<int8_t>(k)); }
    }
    for (int i = 0; i < nVoices_; ++i) {
        VoiceConfig& c = scene_.voices[static_cast<std::size_t>(i)];
        if (c.phasing.mode != PhasingConfig::Mode::None) {
            if (isTransformer(c))
                return fail("voice " + c.id + ": phasing needs a voice with its own pattern");
            if (c.phasing.mode == PhasingConfig::Mode::Discrete && c.phasing.hold <= 0) return fail("voice " + c.id + ": discrete phasing needs a hold time between shifts");
            if (c.phasing.mode == PhasingConfig::Mode::Discrete && c.phasing.shift % c.stepLen != 0) return fail("voice " + c.id + ": a discrete shift must be a whole number of steps");
            if (c.phasing.mode == PhasingConfig::Mode::Continuous && c.phasing.transition <= 0) return fail("voice " + c.id + ": continuous phasing needs a transition time");
            if (c.phasing.mode == PhasingConfig::Mode::Continuous && c.phasing.direction < 0) {
                const MusicalTime s = c.phasing.shift > 0 ? c.phasing.shift : c.stepLen;
                if (c.phasing.transition <= (c.phasing.smooth ? 2 * s : s)) return fail("voice " + c.id + ": a backward drift needs a transition longer than " + std::string(c.phasing.smooth ? "twice " : "") + "the shift");
            }
        }
        if (c.engine == EngineType::Isorhythm) {
            for (auto [id, idx] : {std::pair<const std::string*, int*>{&c.iso.colorFrom, &c.iso.colorFromIndex},
                                   std::pair<const std::string*, int*>{&c.iso.taleaFrom, &c.iso.taleaFromIndex}}) {
                if (id->empty()) continue;
                int s = find(*id);
                if (s < 0) return fail("isorhythm voice " + c.id + ": unknown voice '" + *id + "'");
                if (s == i) return fail("isorhythm voice " + c.id + " cannot follow itself");
                const EngineType se = scene_.voices[static_cast<std::size_t>(s)].engine;
                if (se == EngineType::Tintinnabuli || se == EngineType::Canon || se == EngineType::Live || se == EngineType::Echo) return fail("isorhythm voice " + c.id + ": '" + *id + "' has no layers of its own to follow");
                *idx = s;
                edge(s, i);
            }
        }
        if (c.engine == EngineType::Canon) {
            int s = find(c.canon.sourceId);
            if (s < 0) return fail("canon voice " + c.id + ": unknown source '" + c.canon.sourceId + "'");
            if (s == i) return fail("canon voice " + c.id + " cannot imitate itself");
            c.canon.sourceIndex = s;
            const EngineType se = scene_.voices[static_cast<std::size_t>(s)].engine;
            if (c.canon.mode == CanonConfig::Mode::Pattern) {
                if (se == EngineType::Tintinnabuli || se == EngineType::Canon || se == EngineType::Pendulum || se == EngineType::Live || se == EngineType::Echo)
                    return fail("canon voice " + c.id + ": pattern mode needs a source with a stored pattern (use events mode)");
                edge(s, i);
            } else if (c.canon.delay == 0) {
                edge(s, i);                  // simultaneous imitation: evaluated after its source
            }                                // delayed imitation: no ordering needed, cycles allowed
        }
        if (!c.markov.learnFromId.empty()) {
            const int s = find(c.markov.learnFromId);
            if (s < 0) return fail("markov voice " + c.id + ": from: unknown voice '" + c.markov.learnFromId + "'");
            if (s == i) return fail("markov voice " + c.id + ": from: a voice cannot learn from itself");
            c.markov.learnFrom = static_cast<int8_t>(s);
        }
        if (c.engine == EngineType::Chords && !c.chords.fitVoiceId.empty()) {
            const int s = find(c.chords.fitVoiceId);
            if (s < 0) return fail("chords voice " + c.id + ": collection: unknown voice '" + c.chords.fitVoiceId + "'");
            c.chords.fitVoice = static_cast<int8_t>(s);
        }
        if (c.engine == EngineType::Counterpoint) {
            CounterpointConfig& cc = c.cp;
            if (cc.nSources == 0) return fail("counterpoint voice " + c.id + " needs a source");
            for (int k = 0; k < cc.nSources; ++k) {
                const int s = find(cc.sourceIds[static_cast<std::size_t>(k)]);
                if (s < 0) return fail("counterpoint voice " + c.id + ": unknown source '" + cc.sourceIds[static_cast<std::size_t>(k)] + "'");
                if (s == i) return fail("counterpoint voice " + c.id + " cannot follow itself");
                cc.sourceIndex[static_cast<std::size_t>(k)] = static_cast<int8_t>(s);
                edge(s, i);                  // the sources sound first at each instant
            }
            cc.rules.low = c.constraints.low; cc.rules.high = c.constraints.high;
            if (!cc.positionGiven) {         // above or below the primary source, by register
                const VoiceConfig& sc = scene_.voices[static_cast<std::size_t>(cc.sourceIndex[0])];
                cc.rules.position = c.registerBase >= sc.registerBase ? 1 : -1;
            }
            if (!cc.chordTonesGiven && !scene_.harmony.active()) cc.rules.chordTonePermille = 1000;
            continue;
        }
        if (c.engine == EngineType::Coincide) {
            for (int k = 0; k < 2; ++k) {
                const std::string& id = c.coincide.sourceIds[static_cast<std::size_t>(k)];
                const int s = find(id);
                if (s < 0) return fail("coincide voice " + c.id + ": unknown source '" + id + "'");
                if (s == i) return fail("coincide voice " + c.id + " cannot follow itself");
                c.coincide.sourceIndex[static_cast<std::size_t>(k)] = s;
                edge(s, i);                  // both sources sound first at each instant
            }
            if (c.coincide.sourceIndex[0] == c.coincide.sourceIndex[1]) return fail("coincide voice " + c.id + " needs two different sources");
            continue;
        }
        if (c.engine == EngineType::Echo) {
            const int s = find(c.echo.sourceId);
            if (s < 0) return fail("echo voice " + c.id + ": unknown source '" + c.echo.sourceId + "'");
            if (s == i) return fail("echo voice " + c.id + " cannot echo itself");
            c.echo.sourceIndex = s;          // echoes lie in the future: no ordering needed
            continue;
        }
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
    // The delay after the sequencer, and whether anything fills the occupancy map.
    scene_.delay.voiceMask = 0;
    if (scene_.delay.active) {
        if (scene_.delay.voiceIds.empty()) scene_.delay.voiceMask = (1u << nVoices_) - 1;
        for (const auto& id : scene_.delay.voiceIds) {
            const int s = find(id);
            if (s < 0) return fail("delay: unknown voice '" + id + "'");
            scene_.delay.voiceMask |= 1u << s;
        }
    }
    if (scene_.cc.size() > 32) return fail("too many controller lanes (max 32)");
    for (auto& l : scene_.cc) {
        if (l.source >= static_cast<int>(scene_.mod.sources.size())) return fail("controller lane from an unknown source");
        l.voice = -1;
        if (!l.voiceId.empty()) {
            if ((l.voice = find(l.voiceId)) < 0) return fail("controller lane: unknown voice '" + l.voiceId + "'");
            const VoiceConfig& vc = scene_.voices[static_cast<std::size_t>(l.voice)];
            l.port = vc.port; l.channel = vc.channel;
        }
    }
    {   // live input: the voices its bindings and pads act on
        InputConfig& in = scene_.input;
        if (in.cc.size() > 32) return fail("too many controller bindings (max 32)");
        for (auto& b : in.cc) {
            b.voice = -1;
            if (b.target != InputTarget::TuringKnob) continue;
            if ((b.voice = find(b.voiceId)) < 0) return fail("input controller: unknown voice '" + b.voiceId + "'");
            if (scene_.voices[static_cast<std::size_t>(b.voice)].engine != EngineType::Turing) return fail("input controller: voice '" + b.voiceId + "' has no Turing knob");
        }
        in.harmony.gather = static_cast<MusicalTime>(static_cast<double>(kQuarter) * scene_.bpm / 60.0 * in.harmony.gatherMs / 1000.0);
        for (auto& n : in.notes) {
            n.voice = -1;
            const bool needsVoice = n.action == InputAction::Mutate || n.action == InputAction::Undo || n.action == InputAction::Capture;
            if (!needsVoice) continue;
            if ((n.voice = find(n.voiceId)) < 0) return fail("input note: unknown voice '" + n.voiceId + "'");
        }
    }
    occOn_ = scene_.delay.active;
    for (const auto& c : scene_.voices) occOn_ |= c.engine == EngineType::Echo;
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
    if (!buildModulation(error)) return false;
    start();
    return true;
}

void Engine::start() {
    txComplete();                                   // a change stopped half way: Play starts the scene it was going to
    global_ = makeContext(scene_.tonic, scene_.scale);
    hstate_ = HarmonyState{};
    hactions_.clear();
    hrng_ = Rng(scene_.seed, fnv1a64("harmony/timeline"));
    harmonyStart(scene_.harmony, hstate_, scene_.tonic, global_.scaleIndex, hrng_);   // also without a timeline: live control
    if (scene_.harmony.active()) {
        global_ = harmonyContext(scene_.harmony, hstate_);
        hstate_.chordDur = harmonyTakeDuration(scene_.harmony, hstate_, barLen_);
        hstate_.next = hstate_.chordDur;
    }
    now_ = 0;
    heap_.clear();
    owners_ = NoteOwnership{};
    owners_.policy = scene_.overlap;
    nextToken_ = 1; seq_ = 0;
    macros_ = scene_.mod.macros;
    macroMod_ = scene_.mod.macroMods;
    formSec_ = -1; formPasses_ = 0; formT0_ = 0; formFree_ = 0; formEnded_ = false;
    formNext_ = scene_.form.active() ? 0 : kNever;
    autoReset(0);
    envTrig_.fill(-1);
    occ_.fill(OccSlot{});
    occBase_ = 0;
    {   // controller lanes: each sends at most rateHz values a second, and only when its value changes
        const double ticksPerSecond = static_cast<double>(kQuarter) * scene_.bpm / 60.0;
        cc_.clear();
        for (const auto& l : scene_.cc) {
            const auto interval = std::max<MusicalTime>(kQuarter / 96, static_cast<MusicalTime>(ticksPerSecond / std::max(1, l.rateHz)));
            cc_.push_back({l.source, l.kind, static_cast<uint8_t>(l.cc), l.port, l.channel, static_cast<int8_t>(l.voice), l.lo, l.hi, interval, 0, -1});
        }
        ccPortFree_.fill(0);
        ccTurn_ = 0;
        ccPortGap_ = static_cast<MusicalTime>(ticksPerSecond / std::max(1, scene_.ccPortRate));
    }
    {   // live input: the written bindings; nothing held, nothing learning
        binds_.clear();
        for (const auto& b : scene_.input.cc)
            binds_.push_back({static_cast<uint8_t>(b.cc), b.channel, b.port, b.target,
                              static_cast<int8_t>(b.target == InputTarget::TuringKnob ? b.voice : b.macro), b.lo, b.hi, b.pickup, !b.pickup, INT32_MIN});
        learn_ = Learn{};
        inHeld_ = {};
        inLastChord_ = -1;
        inbox_.clear();
    }
    latency_ = 0;
    for (int k = 0; k < nVoices_; ++k) {
        int i = topo_[static_cast<std::size_t>(k)];
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        // In place: a Voice is close to a megabyte, and `v = Voice{}` would build one on the stack first
        // (an unoptimised build does), more than a real-time thread's stack holds.
        // The settings are kept across the reset so that copying the scene's back in reuses their strings' and
        // lists' capacity: after the first start, starting again (Play, on the real-time thread) allocates nothing.
        // A varied voice keeps its material, reference, history and slots through Stop then Play (docs/VARIATION.md).
        const bool carry = varKeep_ && voiceVaries(v) && (v.var.touched || v.var.freeze) &&
                           v.cfg.uuid == scene_.voices[static_cast<std::size_t>(i)].uuid && v.cfg.engine == scene_.voices[static_cast<std::size_t>(i)].engine;
        if (carry) { varyKeep(v); *varKeep_ = v.var; }
        // what a Markov voice learned by listening stays through Stop then Play, while its material is the same
        const bool mkCarry = mkKeep_ && v.cfg.uuid == scene_.voices[static_cast<std::size_t>(i)].uuid &&
                             markovSameMaterial(v.cfg, scene_.voices[static_cast<std::size_t>(i)]) && v.mk.learned != v.mkTrained;
        const uint32_t mkTrained = v.mkTrained;
        if (mkCarry) *mkKeep_ = v.mk;
        VoiceConfig keep = std::move(v.cfg);
        std::destroy_at(&v);
        std::construct_at(&v);
        v.cfg = std::move(keep);
        v.cfg = scene_.voices[static_cast<std::size_t>(i)];
        v.index = i;
        v.topo = k;
        v.ctx = voiceContext(v.cfg);
        v.clock = VoiceClock{};
        v.clock.rateNum = v.cfg.rateNum; v.clock.rateDen = v.cfg.rateDen;
        seedVoiceStreams(v, scene_.seed);
        {   // modulation: the unmodulated values, and which parameters have routes
            const VoiceConfig& c = v.cfg;
            v.mb = ModBase{c.densityPermille, c.velOffset, c.gateScale, c.swingPermille, c.human.scalePermille,
                           c.turing.knob, c.euclid.pulses, c.octave, static_cast<int>(c.cp.rules.strictness), c.cp.rules.choicePermille,
                           c.aware.densityPermille, c.echo.feedbackPermille, c.ratchet.prob, c.mutation.prob};
            v.mb.develop = c.engine == EngineType::Markov ? c.markov.changePermille : c.motif.developPermille; v.mb.silence = c.motif.silencePermille;
            v.mb.ornRate = c.orn.ratePermille; v.mb.ornRes = static_cast<int>(c.orn.resolution); v.mb.resolution = c.constraints.resolutionPermille;
            v.mb.phrase = c.motif.phrasePermille; v.mb.chordTension = c.chords.tensionPermille;
            applyResolutionLive(v);
            v.modMask = 0;
            for (auto ri : voiceRoutes_[static_cast<std::size_t>(i)]) v.modMask |= 1u << static_cast<int>(routes_[ri].dest);
            const MusicalTime reach = (v.modMask >> static_cast<int>(ParamId::Humanize)) & 1u ? c.human.timing * 2 : c.human.timing;
            latency_ = std::max(latency_, reach);   // room for humanised notes to fall early
        }
        if (v.cfg.engine == EngineType::Canon && v.cfg.canon.mode == CanonConfig::Mode::Pattern) {
            // the follower plays the source's step grid, scaled and delayed
            const VoiceConfig& sc = scene_.voices[static_cast<std::size_t>(v.cfg.canon.sourceIndex)];
            v.cfg.stepLen = sc.stepLen;
            int64_t num = sc.rateNum * v.cfg.canon.scaleDen, den = sc.rateDen * v.cfg.canon.scaleNum;
            int64_t g = std::gcd(num, den);
            v.clock.rateNum = num / g; v.clock.rateDen = den / g;
            v.cfg.rateNum = v.clock.rateNum; v.cfg.rateDen = v.clock.rateDen;
            v.clock.anchorMaster = v.cfg.canon.delay;
        }
        generatePattern(v, barLen_);
        if (carry) { const uint64_t seed = v.var.seed; v.var = *varKeep_; v.var.seed = seed; varyCarry(v); }
        if (mkCarry) markovAdopt(v, *mkKeep_, mkTrained);
        refreshHarmonyPattern(v);
        if (v.cfg.engine == EngineType::Canon && v.cfg.canon.mode == CanonConfig::Mode::Pattern) deriveCanonPattern(v);
        v.nextVoiceTime = isTransformer(v.cfg) ? kNever : 0;
        phasingInit(v);
        for (const auto& tk : scene_.takes) if (tk.voice == i) {   // a take written in the scene plays from the start
            for (const auto& n : tk.notes) if (!v.take.full()) v.take.push_back(n);
            v.takePeriod = tk.period; v.takeStart = 0; v.takePlaying = tk.period > 0;
        }
    }
}

uint32_t Engine::schedule(Voice& v, int pitch, int vel, MusicalTime on, MusicalTime off) {
    if (v.takePlaying && !v.takeEmit) return 0;      // a take plays in the voice's place; its generation runs on silently
    if (v.txFade) {                                    // a voice leaving or arriving in a transition
        const int x = v.txFade < 0 ? 1000 - txProgress(on, txT0_, txTs_) : txProgress(on, txTs_, txT1_);
        vel = vel * x / 1000;
        if (vel < 1) return 0;
    }
    if (scene_.delay.active && ((scene_.delay.voiceMask >> v.index) & 1u)) predictEchoes(v, pitch, vel, on);
    uint32_t tok = nextToken_++;
    PendingEvent e;
    on += latency_; if (off != kNever) off += latency_;
    e.time = on; e.kind = 2; e.topo = static_cast<uint8_t>(v.topo); e.seq = seq_++; e.token = tok;
    e.port = v.cfg.port; e.channel = v.cfg.channel; e.note = static_cast<uint8_t>(pitch);
    e.velocity = static_cast<uint8_t>(clampv(vel, 1, 127)); e.voice = static_cast<int8_t>(v.index);
    heap_.push(e);
    if (off != kNever) {
        e.time = std::max(off, on); e.kind = 0; e.seq = seq_++; e.velocity = 0;
        heap_.push(e);
    }
    if (!v.takeEmit)                                   // heard: ready to be captured as a take
        v.heard.push({on - latency_, off == kNever ? -1 : std::max(off, on) - on, tok, static_cast<uint8_t>(pitch), e.velocity ? e.velocity : static_cast<uint8_t>(clampv(vel, 1, 127))});
    return tok;
}

MusicalTime Engine::takeNextTime(const Voice& v) {
    if (!v.takePlaying || v.take.empty() || v.takePeriod <= 0) return kNever;
    return v.takeStart + static_cast<MusicalTime>(v.takeCycle) * v.takePeriod + v.take[v.takeNext].on;
}

void Engine::takeEmitDue(Voice& v, MusicalTime t) {
    while (takeNextTime(v) == t) {
        const TakeNote& n = v.take[v.takeNext];
        if (!v.cfg.muted) { v.takeEmit = true; schedule(v, n.pitch, n.vel, t, t + std::max<MusicalTime>(kTick, n.len)); v.takeEmit = false; }
        if (++v.takeNext >= v.take.size()) { v.takeNext = 0; ++v.takeCycle; }
    }
}

void Engine::release(const Voice& v, int pitch, uint32_t token, MusicalTime t) {
    if (!token) return;                                // never sounded (a take played instead)
    {   // a held note's length, for takes
        Voice& w = (*voices_)[static_cast<std::size_t>(v.index)];
        for (std::size_t i = w.heard.size(); i-- > 0;) if (w.heard[i].token == token) { if (w.heard[i].len < 0) w.heard[i].len = std::max<MusicalTime>(kTick, t - w.heard[i].on); break; }
    }
    PendingEvent e;
    e.time = t + latency_; e.kind = 0; e.topo = static_cast<uint8_t>(v.topo); e.seq = seq_++; e.token = token;
    e.port = v.cfg.port; e.channel = v.cfg.channel; e.note = static_cast<uint8_t>(pitch); e.voice = static_cast<int8_t>(v.index);
    heap_.push(e);
}

namespace {
// One note's humanisation: four draws, always, so the stream never depends on the music.
struct HumanDraw { MusicalTime dt = 0; int dv = 0, dg = 0; };
HumanDraw humanDraw(Voice& v) {
    const HumanizeConfig& h = v.cfg.human;
    const int step = v.rHuman.range(-250, 250);
    const int white = v.rHuman.range(-1000, 1000);
    const int vr = h.velocity * h.scalePermille / 1000, gr = h.gatePermille * h.scalePermille / 1000;
    const int dv = v.rHuman.range(-vr, vr);
    const int dg = v.rHuman.range(-gr, gr);
    int w = v.humanWalk - v.humanWalk / 16 + step;          // a walk, drawn gently back toward the centre
    if (w > 1000) w = 2000 - w;
    if (w < -1000) w = -2000 - w;
    v.humanWalk = w;
    const int64_t mix = (static_cast<int64_t>(h.driftPermille) * w + static_cast<int64_t>(1000 - h.driftPermille) * white) / 1000;
    const MusicalTime timing = h.scalePermille == 1000 ? h.timing : h.timing * h.scalePermille / 1000;
    return {timing * mix / 1000, dv, dg};
}
// Applies a draw to a performed note.
void humanApply(const HumanDraw& d, MusicalTime& on, MusicalTime& off, int& vel) {
    const MusicalTime len = off == kNever ? 0 : off - on;
    on += d.dt;
    if (off != kNever) off = d.dg == 0 ? off + d.dt : on + std::max<MusicalTime>(kTick, len * (1000 + d.dg) / 1000);
    vel = clampv(vel + d.dv, 1, 127);
}
// Everything between a note's rule and its sounding: velocity offset, the gate, gate scale, humanisation.
// written: the share of its value the note was given (per mille), so that a gate set outright replaces it; a note
// whose length is its source's (a canon, a T-voice) passes 1000, and the gate is a share of that.
void performNote(const Voice& v, const HumanDraw& d, MusicalTime& on, MusicalTime& off, int& vel, int written) {
    const VoiceConfig& c = v.cfg;
    vel += c.velOffset;
    if (c.noteGate > 0 && written > 0 && off != kNever) off = on + std::max<MusicalTime>(kTick, (off - on) * c.noteGate / written);
    if (c.gateScale != 1000 && off != kNever) off = on + std::max<MusicalTime>(kTick, (off - on) * c.gateScale / 1000);
    humanApply(d, on, off, vel);
}
// A pitch a semitone from an echo that no longer belongs to the scale (left over from an earlier
// harmony) moves to the nearest scale pitch clear of all such echoes, if one lies within a tone.
uint16_t scaleMask(const HarmonicContext& h) {
    uint16_t m = 0;
    for (int i = 0; i < h.scale.n; ++i) m = static_cast<uint16_t>(m | (1u << floorMod(h.tonic + h.scale.offs[i], 12)));
    return m;
}
int avoidStaleEchoes(int pitch, uint16_t echoPcs, const HarmonicContext& h) {
    const uint16_t scale = scaleMask(h), stale = static_cast<uint16_t>(echoPcs & ~scale);
    if (!stale) return pitch;
    auto clashes = [&](int p) { return ((stale >> floorMod(p + 1, 12)) & 1u) || ((stale >> floorMod(p - 1, 12)) & 1u) || ((stale >> floorMod(p, 12)) & 1u); };
    if (!clashes(pitch)) return pitch;
    for (int d : {1, -1, 2, -2}) {
        const int q = pitch + d;
        if (q >= 0 && q <= 127 && ((scale >> floorMod(q, 12)) & 1u) && !clashes(q)) return q;
    }
    return pitch;
}
// Position of repeat r of n within a ratcheted note, as a fraction num/den of its span.
MusicalTime ratchetAt(MusicalTime span, int r, int n, RatchetSpacing sp) {
    const int64_t nn = static_cast<int64_t>(n) * n;
    switch (sp) {
        case RatchetSpacing::Even: return span * r / n;
        case RatchetSpacing::Accelerando: return span * (nn - static_cast<int64_t>(n - r) * (n - r)) / nn;   // gaps shrink
        case RatchetSpacing::Ritardando: return span * (static_cast<int64_t>(r) * r) / nn;                 // gaps grow
    }
    return span * r / n;
}
} // namespace

void Engine::landVariation(Voice& v, MusicalTime t) {
    VarState& s = v.var;
    s.pending = false;
    const bool phrase = s.pendingMem && static_cast<VaryMemOp>(s.pendingA) == VaryMemOp::Phrase;
    const bool inPlace = phrase && s.pendingInPlace;
    const int64_t was = v.rpos;                              // where the phrase before had reached
    s.pendingInPlace = false;
    const bool changed = s.pendingMem ? varyMemory(v, static_cast<VaryMemOp>(s.pendingA), s.pendingB)
                                      : varyVoice(v, unpackVary(s.pendingA, s.pendingB), barLen_, t);
    if (phrase) {
        // The phrase begins at the moment asked for, in the time the voice would keep unphased. A phasing voice is
        // ahead (or behind) of that by its drift and its skipped steps: it starts as far into the phrase.
        int64_t k = s.pendingCycle ? 0 : v.phaseSkips;          // at its own cycle it is already where it should be
        if (!s.pendingCycle && s.pendingAt != kNever && v.cfg.stepLen > 0)
            k += floorDiv(v.nextVoiceTime - v.phaseRef.voiceTime(s.pendingAt), v.cfg.stepLen);
        if (inPlace) k = was % std::max<int64_t>(1, v.mem.current().rhythm.length);   // on from there, in the new line
        for (int64_t i = 0; i < k; ++i) skipStepSilently(v);
        for (int64_t i = 0; i < -k; ++i) rewindStep(v);
    }
    if (!changed) return;
    for (int i = 0; i < nVoices_; ++i) {                     // a canon that copies this voice's pattern copies it again
        Voice& d = (*voices_)[static_cast<std::size_t>(i)];
        if (&d != &v && d.cfg.engine == EngineType::Canon && d.cfg.canon.mode == CanonConfig::Mode::Pattern && d.cfg.canon.sourceIndex == v.index)
            deriveCanonPattern(d);
    }
}

bool Engine::setChordTrack(int voice, const Pattern::ChordTrack& ct, bool withPending) {
    if (voice < 0 || voice >= nVoices_) return false;
    Voice& v = (*voices_)[static_cast<std::size_t>(voice)];
    v.var.incoming.p.chords = ct;
    if (!withPending || !v.var.pending) v.mem.currentMutable().chords = ct;
    return true;
}

bool Engine::stagePhrase(int voice, const Pattern& p) {
    if (voice < 0 || voice >= nVoices_) return false;
    Voice& v = (*voices_)[static_cast<std::size_t>(voice)];
    if (!voiceVaries(v)) return false;
    VarSnap& in = v.var.incoming;
    in.p = p;
    in.p.authored = v.ctx;
    in.p.authored.scale = phraseFrame(v.ctx.scale);  // written in seven degrees: played at the nearest note (pitch.hpp)
    in.reg = v.reg; in.ov = v.var.ov; in.step = v.stepIndex;
    return true;
}

void Engine::setPhraseInPlace(int voice, bool on) {
    if (voice < 0 || voice >= nVoices_) return;
    (*voices_)[static_cast<std::size_t>(voice)].var.pendingInPlace = on;
}

void Engine::landPending(int voice) {
    if (voice < 0 || voice >= nVoices_) return;
    Voice& v = (*voices_)[static_cast<std::size_t>(voice)];
    if (v.var.pending) landVariation(v, now_);
}

int Engine::chordTrackShift(const Pattern& p, MusicalTime t) const {
    if (p.chords.voice < 0 || p.chords.voice >= nVoices_) return 0;
    const Voice& f = (*voices_)[static_cast<std::size_t>(p.chords.voice)];
    const auto& ct = p.chords.roots.empty() ? f.mem.current().chords : p.chords;   // its own roots, else the voice's
    if (ct.roots.empty() || ct.slot == 0 || f.cycleStart < 0 || f.cfg.stepLen <= 0) return 0;
    const MusicalTime cs = f.cycleStart <= t ? f.cycleStart : (f.cycleStartBefore >= 0 && f.cycleStartBefore <= t ? f.cycleStartBefore : -1);
    if (cs < 0) return 0;
    const auto& rh = f.mem.current().rhythm;
    int64_t len = 0;
    for (int k = 0; k < rh.length; ++k) len += std::max<int>(1, rh.at(k).duration);
    if (len <= 0) return 0;
    const int64_t pos = ((t - cs) / f.cfg.stepLen) % len;
    const int root = ct.roots[static_cast<std::size_t>((pos / ct.slot) % static_cast<int64_t>(ct.roots.size()))];
    const int n = std::max<int>(1, global_.scale.n);
    int d = ((root % n) + n) % n;
    if (d > n / 2) d -= n;                                   // the smaller way round
    return d;
}

void Engine::stepVoice(Voice& v, MusicalTime t) {
    modulate(v, t);
    const VoiceConfig& c = v.cfg;
    const MusicalTime vt = v.nextVoiceTime;

    // --- structural boundaries ---------------------------------------------
    if (v.cycleWrapped) {
        v.mutationsThisCycle = 0;
        if (c.engine == EngineType::Euclidean && v.pendingPulses >= 0) {
            v.mem.capture();
            v.cfg.euclid.pulses = v.mb.pulses = v.pendingPulses;
            v.pendingPulses = -1;
            FixedVector<uint8_t, kMaxSteps> e;
            euclidPattern(v.cfg.euclid.pulses, v.cfg.euclid.steps, v.cfg.euclid.rotation, e);
            Pattern& p = v.mem.currentMutable();
            for (int i = 0; i < p.rhythm.length && i < static_cast<int>(e.size()); ++i)
                if (!p.rhythm.isLocked(i)) p.rhythm.at(i).type = e[static_cast<std::size_t>(i)] ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest;
        }
        if (c.engine == EngineType::Additive) {                 // each stage repeats, then develops
            const auto& rep = c.add.repeats;
            uint32_t need = rep.empty() ? 2u : std::max<uint32_t>(1, rep[v.addStage % rep.size()]);
            if (++v.addRepeat >= need) { v.addRepeat = 0; additiveAdvance(v); }
        }
        if (c.engine == EngineType::Canon && c.canon.mode == CanonConfig::Mode::Pattern && c.canon.live) deriveCanonPattern(v);
        if (c.engine == EngineType::Motif) motifAdvance(v);     // the phrase and its silence have sounded
        if (c.engine == EngineType::Cellular && v.cycles % std::max(1, c.cell.every) == 0) cellularAdvance(v);
    }
    if (v.var.pending && (v.var.pendingCycle ? v.cycleWrapped : t >= v.var.pendingAt)) landVariation(v, t);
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
        if (pass && v.mutationsThisCycle < c.mutation.maxPerCycle) {
            // frozen: the mutation still draws (so unfreezing shifts nothing), and is taken back at once
            if (mutateVoice(v) && v.var.freeze) undoVoice(v);
            ++v.mutationsThisCycle;
        }
    }
    for (; v.pendingMutations > 0; --v.pendingMutations) mutateVoice(v);

    if (c.engine == EngineType::Turing && !c.turing.extended) turingClock(v);
    if (c.engine == EngineType::Pendulum) pendulumClock(v);
    if (c.engine == EngineType::Markov) {
        if (v.mkListening && c.markov.learnFrom >= 0)            // what the source has played so far
            markovHear(v, (*voices_)[static_cast<std::size_t>(c.markov.learnFrom)], 0, t, true);
        markovClock(v);
    }

    const Pattern& p = v.mem.current();
    // Isorhythm may take its talea and/or color from another voice's current layers.
    const bool isoFrom = c.engine == EngineType::Isorhythm;
    const Pattern& rp = isoFrom && c.iso.taleaFromIndex >= 0 ? (*voices_)[static_cast<std::size_t>(c.iso.taleaFromIndex)].mem.current() : p;
    const Pattern& pp = isoFrom && c.iso.colorFromIndex >= 0 ? (*voices_)[static_cast<std::size_t>(c.iso.colorFromIndex)].mem.current() : p;
    if (v.rpos % rp.rhythm.length == 0 && v.cycleStart != t) { v.cycleStartBefore = v.cycleStart; v.cycleStart = t; }
    const RhythmStep rs = rp.rhythm.at(v.rpos % rp.rhythm.length);
    bool hold = (c.engine == EngineType::Drone || c.engine == EngineType::Chords) && rs.duration == 0;
    const bool parts = c.engine == EngineType::Chords && c.chords.nParts > 0;
    int dur = std::max<int>(1, rs.duration);

    if (rs.type == RhythmStep::Type::Trigger) {
        const PitchStep& ps = pp.pitch.at(v.ppos % pp.pitch.length);
        const VelocityStep& vs = p.velocity.at(v.vpos % p.velocity.length);
        const ArticStep& as = p.artic.at(v.apos % p.artic.length);
        const ProbStep& prs = p.prob.at(v.prpos % p.prob.length);
        Prob thr = prs.threshold;
        // A held note (a drone, a held chord) steps once and then waits for the harmony: one failed draw would
        // silence it for good. Density does not thin it; only density 0 does.
        if (hold) { if (c.densityPermille <= 0) thr = 0; }
        else if (c.densityPermille != 1000) thr = static_cast<Prob>(std::min<uint64_t>(kProbOne, static_cast<uint64_t>(thr) * static_cast<uint64_t>(c.densityPermille) / 1000));
        if (!hold && c.aware.densityPermille > 0 && occOn_) {                // leave room where echoes are predicted
            const Occupancy o = occupancy(t - c.stepLen / 2, t + c.stepLen / 2);
            if (o.energy > 0) {
                const int64_t r = std::min<int64_t>(1000, static_cast<int64_t>(o.energy) * 1000 / 64);   // an echo at half velocity fills the step
                thr = static_cast<Prob>(static_cast<uint64_t>(thr) * static_cast<uint64_t>(1000 - c.aware.densityPermille * r / 1000) / 1000);
            }
        }
        bool pass = v.rProb.chance(thr);                          // always one draw per trigger
        const bool ornForced = v.ornTargetAt == t && v.ornTargetPitch >= 0;   // a planned resolution claims this step
        if (v.ornTargetAt != kNever && v.ornTargetAt <= t) v.ornTargetAt = kNever;
        if (ornForced) pass = true;
        HumanDraw hd;
        if (c.human.enabled()) hd = humanDraw(v);                 // four draws per trigger when humanised
        int nRat = rs.ratchet;
        if (c.ratchet.prob > 0) {                                  // two draws per trigger when generated
            const bool r = v.rRatchet.chance(c.ratchet.prob);
            const int k = v.rRatchet.range(c.ratchet.minCount, c.ratchet.maxCount);
            if (nRat <= 1 && r) nRat = k;
        }
        int total = dur;
        for (int j = 1; j < rp.rhythm.length; ++j) {
            const RhythmStep& n = rp.rhythm.at((v.rpos + j) % rp.rhythm.length);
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
            const int chordShift = chordTrackShift(pp, t);
            const int pidx = v.ppos % pp.pitch.length;
            const bool phraseStart = (c.engine == EngineType::TintMelody && !c.explicitLayers.hasPitch)
                                         ? v.phraseStart.test(static_cast<std::size_t>(pidx)) : pidx == 0;
            const uint8_t evFlags = phraseStart ? kEvPhraseStart : 0;
            if (hold) { v.droneHeld.clear(); v.droneTokens.clear(); }
            int noteIndex = -1, ornLast = -1, motifShift = 0;
            for (const PitchRef& ref : ps.notes) {
                ++noteIndex;
                PitchRef moved = ref;
                moved.degree = static_cast<int16_t>(moved.degree + chordShift);
                int m = realize(moved, pp.authored, v.ctx, ra);  // the rule's pitch: drives all state below
                if (c.engine == EngineType::Motif) {           // a developed motif: its line stays in range; a chord under it moves with it
                    if (noteIndex == 0 && m >= 0) {
                        const int m0 = m;
                        while (m > c.constraints.high && m - 12 >= c.constraints.low) m -= 12;
                        while (m < c.constraints.low && m + 12 <= c.constraints.high) m += 12;
                        motifShift = m - m0;
                    } else if (m >= 0) m = clampv(m + motifShift, 0, 127);
                } else if (m >= 0 && ((c.constraints.chordFollow && pp.authored.chordRootDegree != v.ctx.chordRootDegree) || chordShift)) {   // moved with the chord: stay in range
                    while (m > c.constraints.high && m - 12 >= c.constraints.low) m -= 12;
                    while (m < c.constraints.low && m + 12 <= c.constraints.high) m += 12;
                }
                if (c.engine == EngineType::Counterpoint) {    // own rhythm: the pitch is chosen against the sources now
                    int src[kMaxCpSources];
                    for (int k = 0; k < c.cp.nSources; ++k) src[k] = v.cpSrc[static_cast<std::size_t>(k)];
                    const bool opening = (c.cp.opening == CounterpointConfig::Opening::Cycle && v.rpos == 0) ||
                                         (c.cp.opening == CounterpointConfig::Opening::Composition && v.cp.prev < 0);
                    m = counterpointChoose(c.cp.rules, v.cp, v.ctx, src, c.cp.nSources, CpBeat::Strong, opening, v.rChoice);
                }
                if (m < 0) continue;
                MusicalTime noteOff = perfOff;
                if (parts) {                                   // each chord voice follows its own rhythm
                    if (noteIndex >= c.chords.nParts) continue;
                    const auto& pr = c.chords.parts[static_cast<std::size_t>(noteIndex)];
                    if (pr.empty()) continue;
                    const std::size_t at = v.chordStep % pr.size();
                    if (pr[at] != 'x') continue;
                    int len = 1;
                    while (len < static_cast<int>(pr.size()) && pr[(at + static_cast<std::size_t>(len)) % pr.size()] == '-') ++len;
                    noteOff = v.clock.masterTimeOf(onV + std::max<MusicalTime>(kTick, c.stepLen * len * as.gatePermille / 1000)) + c.microOffset;
                }
                int sm = m;                                    // what sounds (a deliberate exception may differ)
                if (c.octave && m + 12 * c.octave >= 0 && m + 12 * c.octave <= 127) sm = m + 12 * c.octave;
                if (c.aware.pitch && occOn_) sm = avoidStaleEchoes(sm, occupancy(t - c.stepLen / 2, t + c.stepLen / 2).pcs, v.ctx);
                int vel = clampv(static_cast<int>(vs.value), 1, 127);
                if (ex && first) {
                    if (ex->pitch >= 0) sm = ex->pitch;
                    if (ex->velocity >= 0) vel = clampv(static_cast<int>(ex->velocity), 1, 127);
                }
                if (ornForced && first) sm = v.ornTargetPitch;
                // Contextual chromaticism: an ornament planned around this note (target first). It is written
                // into the pattern only when committed; a written one is replayed exactly, with no draws.
                OrnPlan plan;
                const bool ornable = first && !hold && !parts && ps.notes.size() == 1 && nRat <= 1 && !ornForced;
                if (ornable && ps.orn.state != 0) {
                    if (ps.orn.state == 2) {
                        MusicalTime nStep = kNever, nPerf = kNever; int nPitch = -1; bool nPhrase = false;
                        MusicalTime span = noteOff - perfOn;
                        if (ornPeek(v, rp, pp, vt, dur, m, nStep, nPerf, nPitch, nPhrase) && nPerf > perfOn) span = nPerf - perfOn;
                        else nStep = kNever;
                        const WrittenOrn& w = ps.orn;
                        plan.kind = static_cast<OrnKind>(w.kind);
                        bool fits = w.n > 0 && w.n <= 4;
                        for (std::size_t k = 0; fits && k < w.n; ++k) {
                            const int p = sm + w.offset[k];
                            fits = p >= 0 && p <= 127;
                            plan.add(span * w.at[k] / 240, std::max<MusicalTime>(kTick, span * w.len[k] / 240), p, (w.accents >> k) & 1u);
                        }
                        if (!fits) plan = OrnPlan{};
                        else if (w.target != -128 && nStep != kNever) { v.ornTargetAt = nStep; v.ornTargetPitch = clampv(sm + w.target, 0, 127); }
                    }
                    if (c.orn.enabled) v.ornHeard[static_cast<std::size_t>(pidx)] = ps.orn;
                } else if (c.orn.enabled && ornable && v.rOrn.chance(probFromPermille(c.orn.ratePermille))) {
                    OrnInput in;
                    in.prev = v.ornPrev; in.cur = sm; in.dur = noteOff - perfOn;
                    in.unit = c.orn.length > 0 ? c.orn.length : noteValue(1, 16);
                    in.harmonyChanged = v.ornEpoch >= 0 && v.ornEpoch != v.ctx.epoch;
                    in.low = c.constraints.low + 12 * c.octave; in.high = c.constraints.high + 12 * c.octave;
                    in.chromaticPermille = c.chromaticPermille;
                    MusicalTime nStep = kNever, nPerf = kNever; int nPitch = -1; bool nPhrase = false;
                    if (ornPeek(v, rp, pp, vt, dur, m, nStep, nPerf, nPitch, nPhrase) && (hstate_.next == kNever || nStep < hstate_.next)) {
                        in.next = nPitch + 12 * c.octave; in.gap = nPerf - perfOn; in.phraseEnd = nPhrase;
                        if (in.gap <= 0) in.next = -1;
                    }
                    plan = planOrnament(in, v.ctx, c.orn.mode, c.orn.resolution, v.rOrn);
                    if (plan.kind != OrnKind::None) {
                        const int cap = tensionBudget();
                        if (cap >= 0) {                        // the ensemble's tension budget: it drains a beat's worth per beat
                            ornUsed_ = static_cast<int>(std::max<int64_t>(0, ornUsed_ - (perfOn - ornUsedAt_) * 1000 / kQuarter));
                            ornUsedAt_ = std::max(ornUsedAt_, perfOn);
                            const int cost = ornTension(plan, v.ctx);
                            if (ornUsed_ + cost > cap * 4) plan = OrnPlan{};
                            else ornUsed_ += cost;
                        }
                    }
                    if (plan.kind != OrnKind::None && plan.target >= 0) { v.ornTargetAt = nStep; v.ornTargetPitch = plan.target; }
                    // what was heard here, ready to be committed (a plan that cannot be written is not offered)
                    WrittenOrn w; w.state = 1;
                    if (plan.kind != OrnKind::None) {
                        const MusicalTime span = in.gap > 0 ? in.gap : in.dur;
                        w.state = 2; w.kind = static_cast<uint8_t>(plan.kind); w.n = plan.n;
                        if (plan.target >= 0) w.target = static_cast<int8_t>(clampv(plan.target - sm, -127, 127));
                        for (std::size_t k = 0; k < plan.n && w.state; ++k) {
                            const OrnNote& x = plan.notes[k];
                            const int64_t a = span > 0 ? (x.at * 240 + span / 2) / span : -1, l = span > 0 ? (x.len * 240 + span / 2) / span : -1;
                            const int off = x.pitch - sm;
                            if (a < 0 || a > 255 || l < 0 || l > 255 || off < -127 || off > 127) { w.state = 0; break; }
                            w.at[k] = static_cast<uint8_t>(a); w.len[k] = static_cast<uint8_t>(l); w.offset[k] = static_cast<int8_t>(off);
                            if (x.accent) w.accents = static_cast<uint8_t>(w.accents | (1u << k));
                        }
                    }
                    v.ornHeard[static_cast<std::size_t>(pidx)] = w;
                } else if (c.orn.enabled && ornable) {
                    v.ornHeard[static_cast<std::size_t>(pidx)] = WrittenOrn{1};   // heard plain
                }
                if (sounds) {
                    const bool play = !c.muted && !(c.engine == EngineType::Euclidean && c.euclid.controlOnly);
                    if (nRat <= 1 || hold || parts) {
                        MusicalTime on = perfOn, off = noteOff;
                        performNote(v, hd, on, off, vel, as.gatePermille);
                        bus_.push_back({t, on, off, static_cast<int16_t>(sm), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index), 0, evFlags});
                        ornLast = sm;
                        if (plan.kind != OrnKind::None) {      // the note as ornamented: followers still hear it as written
                            if (play) { ++v.ornCount[static_cast<std::size_t>(plan.kind)]; v.ornUnresolved += plan.unresolved; }
                            const MusicalTime sh = on - perfOn;
                            for (std::size_t k = 0; k < plan.n; ++k) {
                                const OrnNote& x = plan.notes[k];
                                const int ov = x.pitch == sm ? vel : clampv(x.accent ? vel * 11 / 10 : vel * 85 / 100, 1, 127);
                                if (play) schedule(v, x.pitch, ov, perfOn + sh + x.at, perfOn + sh + x.at + x.len);
                            }
                            ornLast = plan.notes[plan.n - 1].pitch;
                        } else if (play) {
                            uint32_t tok = schedule(v, sm, vel, on, off);
                            if (hold) { v.droneHeld.push_back(static_cast<int8_t>(sm)); v.droneTokens.push_back(tok); }
                        }
                    } else {                                   // ratchet: repeats subdivide the note; followers hear the first
                        const MusicalTime span = c.stepLen * total;
                        for (int r = 0; r < nRat; ++r) {
                            const MusicalTime a = ratchetAt(span, r, nRat, c.ratchet.spacing), b = ratchetAt(span, r + 1, nRat, c.ratchet.spacing);
                            MusicalTime on = v.clock.masterTimeOf(onV + a) + c.microOffset;
                            MusicalTime off = v.clock.masterTimeOf(onV + a + std::max<MusicalTime>(kTick, (b - a) * as.gatePermille / 1000)) + c.microOffset;
                            int rv = clampv(vel + vel * c.ratchet.rampPermille * r / ((nRat - 1) * 1000), 1, 127);
                            performNote(v, hd, on, off, rv, as.gatePermille);
                            if (r == 0) bus_.push_back({t, on, off, static_cast<int16_t>(sm), static_cast<uint8_t>(rv), static_cast<int8_t>(v.index), 0, evFlags});
                            if (play) schedule(v, sm, rv, on, off);
                        }
                    }
                }
                if (first) {
                    if (sounds && c.orn.enabled) { v.ornPrev = ornLast >= 0 ? ornLast : sm; v.ornEpoch = v.ctx.epoch; }
                    v.prevDir = v.prevPitch < 0 ? 0 : (m > v.prevPitch) - (m < v.prevPitch);
                    v.prevPitch = m;
                    v.stepsSinceTonic = floorMod(m - tonicMidi(c.registerBase, v.ctx.tonic), 12) == 0 ? 0 : v.stepsSinceTonic + 1;
                    first = false;
                }
            }
            if (hold) v.droneEpoch = v.ctx.epoch;
            if (parts) ++v.chordStep;
            if (sounds) for (auto tgt : mutateTargets_[static_cast<std::size_t>(v.index)]) mutReqs_.push_back(tgt);
        }
        if (!sounds) bus_.push_back({t, t, t, -1, 0, static_cast<int8_t>(v.index), 0, kEvRest});
        if (pp.pitch.advance == AdvanceMode::PerTrigger) v.ppos = (v.ppos + 1) % pp.pitch.length;
        if (p.velocity.advance == AdvanceMode::PerTrigger) v.vpos = (v.vpos + 1) % p.velocity.length;
        if (p.artic.advance == AdvanceMode::PerTrigger) v.apos = (v.apos + 1) % p.artic.length;
        if (p.prob.advance == AdvanceMode::PerTrigger) v.prpos = (v.prpos + 1) % p.prob.length;
    }
    else if (rs.type == RhythmStep::Type::Rest) {
        // Density above its middle fills rests with quiet repetitions of the coming pitch; the layers do not advance,
        // so the melody is the same, only fuller. One draw per rest, and only while density is raised.
        bool filled = false;
        if (c.densityPermille > 1000 && c.engine != EngineType::Drone && c.engine != EngineType::Chords && c.engine != EngineType::Counterpoint &&
            v.rFill.chance(probFromPermille(c.densityPermille - 1000))) {
            const PitchStep& ps = pp.pitch.at(v.ppos % pp.pitch.length);
            RealizeArgs ra{c.registerBase, c.remap, v.prevPitch, v.prevDir};
            int m = ps.notes.empty() ? -1 : realize(ps.notes[0], pp.authored, v.ctx, ra);
            if (c.constraints.chordFollow && m >= 0 && pp.authored.chordRootDegree != v.ctx.chordRootDegree) {   // as for a trigger
                while (m > c.constraints.high && m - 12 >= c.constraints.low) m -= 12;
                while (m < c.constraints.low && m + 12 <= c.constraints.high) m += 12;
            }
            if (m >= 0 && c.octave && m + 12 * c.octave >= 0 && m + 12 * c.octave <= 127) m += 12 * c.octave;
            if (m >= 0) {
                const ArticStep& as = p.artic.at(v.apos % p.artic.length);
                MusicalTime on = v.clock.masterTimeOf(vt) + c.microOffset;
                MusicalTime off = v.clock.masterTimeOf(vt + std::max<MusicalTime>(kTick, c.stepLen * as.gatePermille / 1000)) + c.microOffset;
                int vel = clampv(static_cast<int>(p.velocity.at(v.vpos % p.velocity.length).value) * 7 / 10, 1, 127);
                performNote(v, c.human.enabled() ? humanDraw(v) : HumanDraw{}, on, off, vel, as.gatePermille);
                bus_.push_back({t, on, off, static_cast<int16_t>(m), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index), 0, 0});
                if (!c.muted && !(c.engine == EngineType::Euclidean && c.euclid.controlOnly)) schedule(v, m, vel, on, off);
                filled = true;
            }
        }
        if (!filled) bus_.push_back({t, t, t, -1, 0, static_cast<int8_t>(v.index), 0, kEvRest});
    }
    if (pp.pitch.advance == AdvanceMode::PerStep) v.ppos = (v.ppos + 1) % pp.pitch.length;
    if (p.velocity.advance == AdvanceMode::PerStep) v.vpos = (v.vpos + 1) % p.velocity.length;
    if (p.artic.advance == AdvanceMode::PerStep) v.apos = (v.apos + 1) % p.artic.length;
    if (p.prob.advance == AdvanceMode::PerStep) v.prpos = (v.prpos + 1) % p.prob.length;
    v.rpos = (v.rpos + 1) % rp.rhythm.length;
    if (v.rpos == 0) { v.cycleWrapped = true; ++v.cycles; }
    ++v.stepIndex;
    v.lastStepMaster = t;
    v.nextVoiceTime = hold ? kNever : vt + c.stepLen * dur;
}

bool Engine::ornPeek(const Voice& v, const Pattern& rp, const Pattern& pp, MusicalTime vt, int dur, int cur,
                     MusicalTime& stepAt, MusicalTime& perfAt, int& pitch, bool& phrase) const {
    const VoiceConfig& c = v.cfg;
    const bool written = c.engine == EngineType::Steps || c.engine == EngineType::Euclidean || c.engine == EngineType::Additive || c.engine == EngineType::Motif ||
                         (c.engine == EngineType::Isorhythm && c.iso.colorFromIndex < 0 && c.iso.taleaFromIndex < 0);
    if (!written || rp.rhythm.length <= 0 || pp.pitch.length <= 0) return false;
    MusicalTime vn = vt + c.stepLen * dur;
    for (int j = 1; v.rpos + j < rp.rhythm.length; ++j) {       // within this cycle only: the next may be rewritten at its end
        const RhythmStep& s = rp.rhythm.at(v.rpos + j);
        if (s.type == RhythmStep::Type::Trigger) {
            const int idx = pp.pitch.advance == AdvanceMode::PerStep ? (v.ppos + j) % pp.pitch.length : (v.ppos + 1) % pp.pitch.length;
            const PitchStep& ps = pp.pitch.at(idx);
            if (ps.notes.size() != 1) return false;
            RealizeArgs ra{c.registerBase, c.remap, cur, v.prevPitch < 0 ? 0 : (cur > v.prevPitch) - (cur < v.prevPitch)};
            int m = realize(ps.notes[0], pp.authored, v.ctx, ra);
            if (m < 0) return false;
            if ((c.constraints.chordFollow && pp.authored.chordRootDegree != v.ctx.chordRootDegree) || c.engine == EngineType::Motif) {   // as when it sounds
                while (m > c.constraints.high && m - 12 >= c.constraints.low) m -= 12;
                while (m < c.constraints.low && m + 12 <= c.constraints.high) m += 12;
            }
            MusicalTime swing = 0;
            if (c.swingPermille != 500 && (floorDiv(vn, c.stepLen) & 1)) swing = c.stepLen * (2 * c.swingPermille - 1000) / 1000;
            stepAt = v.clock.masterTimeOf(vn);
            perfAt = v.clock.masterTimeOf(vn + swing) + c.microOffset;
            pitch = m;
            phrase = idx == 0;
            return true;
        }
        vn += c.stepLen * std::max<int>(1, s.duration);
    }
    return false;
}

void Engine::runTransformer(Voice& v) {
    const TintConfig& tc = v.cfg.tint;
    const std::size_t n = bus_.size();
    for (std::size_t i = 0; i < n; ++i) {
        const VoiceEvent e = bus_[i];
        if (e.voice != tc.sourceIndex || e.lineage >= kMaxLineage || (e.flags & kEvEcho)) continue;
        auto forwardRest = [&] {
            bus_.push_back({e.time, e.perfTime, e.perfTime, -1, 0, static_cast<int8_t>(v.index),
                            static_cast<uint8_t>(e.lineage + 1), kEvRest});
        };
        if (e.flags & kEvRelease) {                          // a live source let go: so does the answer it holds
            if (v.heldToken && v.heldSrc == e.pitch) {
                release(v, v.heldPitch, v.heldToken, e.perfTime);
                bus_.push_back({e.time, e.perfTime, e.perfTime, static_cast<int16_t>(v.heldPitch), 0, static_cast<int8_t>(v.index),
                                static_cast<uint8_t>(e.lineage + 1), kEvRelease});
                v.heldToken = 0;
                v.heldSrc = -1;
            }
            continue;
        }
        if (e.flags & kEvRest) {
            if (tc.advance == AltAdvance::Events) ++v.tintPosIdx;   // rests advance the alternation too
            forwardRest();
            continue;
        }
        modulate(v, e.time);
        if (tc.phraseReset && (e.flags & kEvPhraseStart)) { v.tintPosIdx = 0; v.tintPrev = kNoTPitch; }
        uint32_t k = v.tintCount++;
        if (tc.followEvery > 1 && (k % static_cast<uint32_t>(tc.followEvery)) != 0) { forwardRest(); continue; }
        // The position advances with every accepted M-note, before the register policy:
        // a rest caused by the policy does not shift the alternation.
        int pos = tc.randomOrder ? tc.positions[static_cast<std::size_t>(v.rChoice.below(tc.positions.size()))]
                                 : tc.positions[v.tintPosIdx % tc.positions.size()];
        ++v.tintPosIdx;
        int tonic = tc.triadTonic >= 0 ? tc.triadTonic : global_.tonic;
        TintRule rule;
        rule.triad = tc.followChord ? chordPitchClasses(global_) : tc.triad.transposed(tonic);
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
        performNote(v, v.cfg.human.enabled() ? humanDraw(v) : HumanDraw{}, on, off, vel,
                    tc.duration == TintDuration::Source ? 1000 : v.cfg.gatePermille);
        bus_.push_back({e.time, on, off, static_cast<int16_t>(tp), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index),
                        static_cast<uint8_t>(e.lineage + 1), e.flags});
        if (v.cfg.muted) continue;
        if (untilNext && v.heldToken) { release(v, v.heldPitch, v.heldToken, on); v.heldToken = 0; }
        uint32_t tok = schedule(v, tp, vel, on, off);
        if (untilNext) { v.heldToken = tok; v.heldPitch = tp; v.heldSrc = e.pitch; }
        v.prevPitch = tp;
    }
}

// Counterpoint: track what the sources sound at this instant; against them (rhythm "against"),
// answer each note of the primary source with `ratio` notes of the line.
void Engine::counterpointInput(Voice& v) {
    const CounterpointConfig& cc = v.cfg.cp;
    const std::size_t n = bus_.size();
    auto sourceSlot = [&](int voice) {
        for (int k = 0; k < cc.nSources; ++k) if (cc.sourceIndex[static_cast<std::size_t>(k)] == voice) return k;
        return -1;
    };
    for (std::size_t i = 0; i < n; ++i) {            // secondary sources first: the primary note is answered against them
        const VoiceEvent& e = bus_[i];
        const int k = sourceSlot(e.voice);
        if (k <= 0 || (e.flags & kEvEcho)) continue;
        if (e.flags & kEvRelease) {                      // a live source fell silent (unless already replaced)
            if (v.cpSrc[static_cast<std::size_t>(k)] == e.pitch) v.cpSrc[static_cast<std::size_t>(k)] = -1;
            continue;
        }
        v.cpSrc[static_cast<std::size_t>(k)] = static_cast<int16_t>((e.flags & kEvRest) ? -1 : e.pitch);
    }
    for (std::size_t i = 0; i < n; ++i) {
        const VoiceEvent e = bus_[i];
        if (sourceSlot(e.voice) != 0 || (e.flags & kEvEcho)) continue;
        if (e.flags & kEvRelease) { if (v.cpSrc[0] == e.pitch) v.cpSrc[0] = -1; continue; }
        v.cpSrc[0] = static_cast<int16_t>((e.flags & kEvRest) ? -1 : e.pitch);
        if (cc.rhythm != CounterpointConfig::Rhythm::Against || e.lineage >= kMaxLineage) continue;
        if (e.flags & kEvRest) {
            bus_.push_back({e.time, e.perfTime, e.perfTime, -1, 0, static_cast<int8_t>(v.index), static_cast<uint8_t>(e.lineage + 1), kEvRest});
            continue;
        }
        modulate(v, e.time);
        int src[kMaxCpSources];
        for (int k = 0; k < cc.nSources; ++k) src[k] = v.cpSrc[static_cast<std::size_t>(k)];
        const MusicalTime on0 = cc.followPerformed ? e.perfTime : e.time;
        const MusicalTime vt0 = v.clock.voiceTime(on0);
        const int ratio = clampv(cc.ratio, 1, 8);
        for (int r = 0; r < ratio; ++r) {
            const bool phrase = r == 0 && ((cc.opening == CounterpointConfig::Opening::Cycle && (e.flags & kEvPhraseStart)) ||
                                           (cc.opening == CounterpointConfig::Opening::Composition && v.cp.prev < 0));
            int tp = counterpointChoose(cc.rules, v.cp, v.ctx, src, cc.nSources, r == 0 ? CpBeat::Strong : (r + 1 < ratio ? CpBeat::Inner : CpBeat::Last), phrase, v.rChoice);
            int vel = clampv(static_cast<int>(e.velocity) * cc.velocityPermille / 1000, 1, 127);
            if (const NoteException* ex = findException(v.cfg, ++v.eventCount, e.time)) {
                if (ex->rest) tp = -1;
                else if (ex->pitch >= 0) tp = ex->pitch;
                if (ex->velocity >= 0) vel = clampv(static_cast<int>(ex->velocity), 1, 127);
            }
            if (tp < 0) continue;
            MusicalTime on = r == 0 ? on0 : v.clock.masterTimeOf(vt0 + v.cfg.stepLen * r);
            MusicalTime off;
            const bool fromSource = ratio == 1 && cc.durationSource && e.offTime != kNever;
            if (fromSource) off = on + (e.offTime - e.perfTime);
            else off = v.clock.masterTimeOf(vt0 + v.cfg.stepLen * r + std::max<MusicalTime>(kTick, v.cfg.stepLen * v.cfg.gatePermille / 1000));
            performNote(v, v.cfg.human.enabled() ? humanDraw(v) : HumanDraw{}, on, off, vel, fromSource ? 1000 : v.cfg.gatePermille);
            bus_.push_back({e.time, on, off, static_cast<int16_t>(tp), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index),
                            static_cast<uint8_t>(e.lineage + 1), r == 0 ? e.flags : static_cast<uint8_t>(0)});
            if (!v.cfg.muted) schedule(v, tp, vel, on, off);
            v.prevPitch = tp;
        }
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
        else release(v, v.droneHeld[i], v.droneTokens[i], t);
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
        refreshHarmonyPattern(v);
        if (v.cfg.engine == EngineType::Drone || v.cfg.engine == EngineType::Chords) updateDrone(v, t);
    }
}

// Chords and chord drones: voice the current chord into the (single-step) pitch layer.
void Engine::refreshHarmonyPattern(Voice& v) {
    const VoiceConfig& c = v.cfg;
    const bool droneChord = c.engine == EngineType::Drone && (c.drone.mode == DroneConfig::Mode::Chord || c.drone.mode == DroneConfig::Mode::Bass);
    if (!droneChord && c.engine != EngineType::Chords) return;
    HarmonicContext h = v.ctx;
    if (c.engine == EngineType::Chords) {
        const bool draw = v.rGen.chance(probFromPermille(c.chords.tensionPermille));   // one draw per chord, always
        if (c.chords.custom.mask) setChromaticChord(h, chordRootPitchClass(h), c.chords.custom);
        else if (c.chords.ownShape && !h.chordPcs) setDiatonicChord(h, h.chordRootDegree, c.chords.shape);
        if (draw && !h.chordPcs && h.chordSize == 3 && h.chordDegs[1] == 2) setDiatonicChord(h, h.chordRootDegree, ChordShape::Seventh);
    }
    PitchClassSet pcs = chordPitchClasses(h);
    int root = chordRootPitchClass(h);
    if (c.engine == EngineType::Chords && c.chords.fitPermille > 0 &&
        (c.chords.fitPermille >= 1000 || v.rFit.chance(probFromPermille(c.chords.fitPermille)))) {
        // Fit the chord to a collection: each tone outside it moves to the nearest member (up first on a tie).
        HarmonicContext col = v.ctx;
        if (c.chords.fitVoice >= 0) col = voiceContext((*voices_)[static_cast<std::size_t>(c.chords.fitVoice)].cfg);
        else if (c.chords.fitScale >= 0) col = makeContext(v.ctx.tonic, ScaleLibrary::builtin().at(c.chords.fitScale).key);
        uint16_t member = 0;
        for (int d = 0; d < col.scale.n; ++d) member |= static_cast<uint16_t>(1u << floorMod(col.tonic + col.scale.offs[static_cast<std::size_t>(d)], 12));
        auto fit = [&](int pc) {
            for (int k = 0; k <= 6; ++k) {
                if (member >> floorMod(pc + k, 12) & 1u) return floorMod(pc + k, 12);
                if (member >> floorMod(pc - k, 12) & 1u) return floorMod(pc - k, 12);
            }
            return pc;
        };
        if (member) {
            PitchClassSet f;
            for (int pc = 0; pc < 12; ++pc) if (pcs.mask >> pc & 1u) f.mask |= static_cast<uint16_t>(1u << fit(pc));
            pcs = f; root = fit(root);
        }
    }
    int pedal = h.pedalDegree != kNoPedal && h.scale.n ? floorMod(h.tonic + h.scale.offset(h.pedalDegree), 12) : -1;
    std::array<int, kMaxVoicing> out{};
    std::array<int, kMaxVoicing> prev{};
    for (std::size_t i = 0; i < v.chordPrev.size(); ++i) prev[i] = v.chordPrev[i];
    int n = 0;
    if (c.engine == EngineType::Drone && c.drone.mode == DroneConfig::Mode::Bass) {
        const int pc = pedal >= 0 ? pedal : root;
        const int target = v.chordPrev.empty() ? c.registerBase : v.chordPrev[0];
        int best = -1;
        for (int widen = 0; widen <= 12 && best < 0; widen += 12)   // inside the range (widened only if it holds no such note)
            for (int m = std::max(0, c.constraints.low - widen); m <= std::min(127, c.constraints.high + widen); ++m)
                if (floorMod(m - pc, 12) == 0 && (best < 0 || std::abs(m - target) < std::abs(best - target))) best = m;
        if (best >= 0) out[static_cast<std::size_t>(n++)] = best;
    } else {
        VoicingSpec spec;
        if (c.engine == EngineType::Chords) {
            spec = c.chords.voicing;
            if (h.inversion >= 0) spec.inversion = h.inversion;   // the written chord's own inversion and bass, for it alone
            if (h.bassDegree != kNoPedal && h.scale.n && spec.voices >= 2) {
                spec.bass = VoicingSpec::Bass::Pedal;
                pedal = floorMod(h.tonic + h.scale.offset(h.bassDegree), 12);
            }
        } else {
            spec.voices = std::min(kMaxChord, pcs.count());
            spec.bass = VoicingSpec::Bass::None;
            spec.low = c.constraints.low; spec.high = c.constraints.high;
            spec.maxMove = 12;
        }
        spec.voices = std::min(spec.voices, kMaxChord);
        n = voiceLead(pcs, root, pedal, prev.data(), static_cast<int>(v.chordPrev.size()), spec, out.data());
    }
    Pattern& p = v.mem.currentMutable();
    PitchStep ps;
    v.chordPrev.clear();
    for (int i = 0; i < n; ++i) {
        PitchRef r; r.kind = PitchRef::Kind::Absolute; r.degree = static_cast<int16_t>(out[static_cast<std::size_t>(i)]);
        ps.notes.push_back(r);
        v.chordPrev.push_back(out[static_cast<std::size_t>(i)]);
    }
    p.pitch.length = 1;
    p.pitch.at(0) = ps;
}

void Engine::render(MusicalTime t1, OutBuffer& out) {
    {   // live input: read what arrived, in order and never in the past
        InputEvent ie;
        while (!inbox_.full() && inputQ_.pop(ie)) {   // in time order (stable), never in the past
            ie.time = std::max(ie.time, now_);
            std::size_t at = inbox_.size();
            inbox_.push_back(ie);
            while (at > 0 && inbox_[at - 1].time > ie.time) { inbox_[at] = inbox_[at - 1]; --at; }
            inbox_[at] = ie;
        }
    }
    for (;;) {
        MusicalTime tn = kNever;
        if (!inbox_.empty()) tn = inbox_[0].time;
        for (int i = 0; i < nVoices_; ++i) {
            const Voice& v = (*voices_)[static_cast<std::size_t>(i)];
            tn = std::min({tn, voiceNext(v), v.phaseNext, takeNextTime(v)});
        }
        for (const auto& a : hactions_) tn = std::min(tn, a.at);
        tn = std::min(tn, hstate_.next);
        switch (txPhase_.load(std::memory_order_relaxed)) {
            case 1: tn = std::min(tn, std::max(now_, txT0_)); break;
            case 2: tn = std::min(tn, std::max(now_, txTs_)); break;
            case 3: tn = std::min(tn, std::max(now_, txT1_)); break;
            default: break;
        }
        if (!cc_.empty()) tn = std::min(tn, ccNext());
        tn = std::min({tn, formNext_, autoNext_});
        if (tn >= t1) break;
        bus_.clear();
        mutReqs_.clear();
        if (!inbox_.empty() && inbox_[0].time <= tn) processInput(tn, out);   // before anything else at this instant
        if (formNext_ <= tn) formEnter(tn, out);                // long form: the next section begins
        if (formSec_ >= 0) formMacros(tn);
        if (const int ph = txPhase_.load(std::memory_order_relaxed)) {           // a scene transition
            if (ph == 1 && tn >= txT0_) txBegin(tn);
            if (txPhase_.load(std::memory_order_relaxed) == 2 && tn >= txTs_) { txAdopt(tn, true); txPhase_.store(3, std::memory_order_relaxed); }
            if (txPhase_.load(std::memory_order_relaxed) == 3 && tn >= txT1_) txFinish();
            if (txPhase_.load(std::memory_order_relaxed) >= 2) {
                const int x = txProgress(tn, txT0_, txT1_);
                for (int k = 0; k < kMacroCount; ++k)
                    macros_[static_cast<std::size_t>(k)] = txMacroA_[static_cast<std::size_t>(k)] + (txMacroB_[static_cast<std::size_t>(k)] - txMacroA_[static_cast<std::size_t>(k)]) * x / 1000;
            }
        }
        autoStep(tn);                                           // automation lanes: after the form and the transition
        if (!hactions_.empty()) {                               // commands from the interface whose time has come
            FixedVector<HarmonyAction, 16> later;
            FixedVector<HarmonyAction, 16> due;
            for (const auto& a : hactions_) (a.at <= tn ? due : later).push_back(a);
            hactions_ = later;
            for (const auto& a : due) runHarmonyAction(a, tn);
        }
        if (!hstate_.hold && hstate_.next == tn) harmonyChange(tn, true);   // the next chord of the timeline
        if (occOn_) occAdvance(tn);
        for (int i = 0; i < nVoices_; ++i) {                    // phasing acts before the voice steps
            Voice& v = (*voices_)[static_cast<std::size_t>(i)];
            if (v.phaseNext == tn) phasingBoundary(v, tn);
        }
        for (int k = 0; k < nVoices_; ++k) {
            Voice& v = (*voices_)[static_cast<std::size_t>(topo_[static_cast<std::size_t>(k)])];
            if (v.cfg.engine == EngineType::Live) continue;      // its notes came with the input
            if (v.cfg.engine == EngineType::Tintinnabuli) { runTransformer(v); continue; }
            if (v.cfg.engine == EngineType::Echo) { canonEmitDue(v, tn); continue; }
            if (v.cfg.engine == EngineType::Coincide) { coincideInput(v, tn); continue; }
            if (v.cfg.engine == EngineType::Counterpoint) {
                counterpointInput(v);
                if (v.cfg.cp.rhythm == CounterpointConfig::Rhythm::Own && v.nextMasterTime() == tn) stepVoice(v, tn);
                continue;
            }
            if (v.cfg.engine == EngineType::Canon && v.cfg.canon.mode == CanonConfig::Mode::Events) {
                canonEmitDue(v, tn);
                if (v.cfg.canon.delay == 0) canonInput(v);      // immediate: in dependency order
                continue;
            }
            if (v.txSwitch && v.nextMasterTime() == tn && v.rpos == 0 && v.ppos == 0 && v.stepIndex > 0) txSwitchVoice(v, tn, true);   // where its rhythm and pitch cycles begin again
            if (v.nextMasterTime() == tn) stepVoice(v, tn);
        }
        // Delayed canons read everything this instant produced; their notes lie in the future,
        // so they may form cycles (bounded by the lineage limit).
        for (int k = 0; k < nVoices_; ++k) {
            Voice& v = (*voices_)[static_cast<std::size_t>(topo_[static_cast<std::size_t>(k)])];
            if (v.cfg.engine == EngineType::Canon && v.cfg.canon.mode == CanonConfig::Mode::Events && v.cfg.canon.delay > 0) canonInput(v);
            if (v.cfg.engine == EngineType::Echo) echoInput(v);
        }
        for (int k = 0; k < nVoices_; ++k) {                    // takes playing in their voices' place
            Voice& v = (*voices_)[static_cast<std::size_t>(topo_[static_cast<std::size_t>(k)])];
            if (v.takePlaying) takeEmitDue(v, tn);
        }
        if (!cc_.empty()) runCc(tn);
        if (!scene_.mod.sources.empty()) modTriggers();
        for (auto r : mutReqs_) ++(*voices_)[static_cast<std::size_t>(r)].pendingMutations;   // delayed: next step
    }
    while (!heap_.empty() && heap_.top().time < t1) owners_.process(heap_.pop(), out);
    if (t1 > now_) now_ = t1;
}

void Engine::drain(MusicalTime t1, OutBuffer& out) {
    while (!heap_.empty() && heap_.top().time < t1) owners_.process(heap_.pop(), out);
    if (t1 > now_) now_ = t1;
}

MusicalTime Engine::voiceNext(const Voice& v) const {
    if (v.cfg.engine == EngineType::Echo) return v.canonPending.empty() ? kNever : v.canonPending[0].on;
    if (v.cfg.engine == EngineType::Tintinnabuli || v.cfg.engine == EngineType::Live || v.cfg.engine == EngineType::Coincide) return kNever;
    if (v.cfg.engine == EngineType::Counterpoint && v.cfg.cp.rhythm == CounterpointConfig::Rhythm::Against) return kNever;
    if (v.cfg.engine == EngineType::Canon && v.cfg.canon.mode == CanonConfig::Mode::Events)
        return v.canonPending.empty() ? kNever : v.canonPending[0].on;
    return v.nextMasterTime();
}

// --- Canon -----------------------------------------------------------------
void Engine::canonEmit(Voice& v, const VoiceEventLite& e) {
    modulate(v, e.time);
    MusicalTime on = e.on, off = e.off;
    int vel = e.velocity;
    performNote(v, v.cfg.human.enabled() ? humanDraw(v) : HumanDraw{}, on, off, vel, 1000);
    bus_.push_back({e.time, on, off, e.pitch, static_cast<uint8_t>(vel), static_cast<int8_t>(v.index), e.lineage,
                    v.cfg.engine == EngineType::Echo ? kEvEcho : static_cast<uint8_t>(0)});
    if (!v.cfg.muted) schedule(v, e.pitch, vel, on, off);
    v.prevPitch = e.pitch;
}

void Engine::canonEmitDue(Voice& v, MusicalTime t) {
    std::size_t n = 0;
    while (n < v.canonPending.size() && v.canonPending[n].on <= t) canonEmit(v, v.canonPending[n++]);
    if (!n) return;
    FixedVector<VoiceEventLite, 256> rest;
    for (std::size_t i = n; i < v.canonPending.size(); ++i) rest.push_back(v.canonPending[i]);
    v.canonPending = rest;
}

// --- Coincidence (docs/INTERFERENCE.md) ------------------------------------------
// Each source's onsets at this instant are noted (a chord counts as one onset: its highest and lowest notes and
// its loudest velocity). Where an onset of one meets an onset of the other that has not met anything yet, within
// the tolerance, one note sounds: at the later of the two, the chord's root or the higher or lower note that met.
// Rests, echoes and releases are not onsets. A muted source still counts: its rhythm is heard through this voice.
void Engine::coincideInput(Voice& v, MusicalTime t) {
    const CoincideConfig& cc = v.cfg.coincide;
    std::array<bool, 2> fresh{false, false};
    for (std::size_t i = 0, n = bus_.size(); i < n; ++i) {
        const VoiceEvent e = bus_[i];
        if (e.lineage >= kMaxLineage || e.pitch < 0 || (e.flags & (kEvRest | kEvEcho | kEvRelease))) continue;
        for (std::size_t k = 0; k < 2; ++k) {
            if (e.voice != cc.sourceIndex[k]) continue;
            if (fresh[k] && v.coAt[k] == e.time) {               // another note of the same onset
                v.coHi[k] = std::max(v.coHi[k], e.pitch);
                v.coLo[k] = std::min(v.coLo[k], e.pitch);
                v.coVel[k] = std::max(v.coVel[k], e.velocity);
                v.coPerf[k] = std::max(v.coPerf[k], e.perfTime);
                continue;
            }
            fresh[k] = true;
            v.coAt[k] = e.time; v.coPerf[k] = e.perfTime;
            v.coHi[k] = v.coLo[k] = e.pitch;
            v.coVel[k] = e.velocity; v.coLineage[k] = e.lineage;
            v.coUsed[k] = false;
        }
    }
    if (!fresh[0] && !fresh[1]) return;
    if (v.coAt[0] == kNever || v.coAt[1] == kNever || v.coUsed[0] || v.coUsed[1]) return;
    const MusicalTime gap = v.coAt[0] > v.coAt[1] ? v.coAt[0] - v.coAt[1] : v.coAt[1] - v.coAt[0];
    if (gap > cc.tolerance) return;
    v.coUsed[0] = v.coUsed[1] = true;
    modulate(v, t);
    const int lo = v.cfg.constraints.low, hi = v.cfg.constraints.high;
    int p = 0;
    switch (cc.pitch) {
        case CoincideConfig::Pitch::Root: {
            const int pc = chordRootPitchClass(v.ctx);
            p = v.cfg.registerBase + floorMod(pc - v.cfg.registerBase + 6, 12) - 6;
            break;
        }
        case CoincideConfig::Pitch::Higher: p = std::max(v.coHi[0], v.coHi[1]); break;
        case CoincideConfig::Pitch::Lower: p = std::min(v.coLo[0], v.coLo[1]); break;
    }
    if (hi - lo >= 11) { while (p > hi) p -= 12; while (p < lo) p += 12; }
    if (p < 0 || p > 127) return;
    const int vel = clampv(static_cast<int>(std::max(v.coVel[0], v.coVel[1])) * cc.velocityPermille / 1000, 1, 127);
    const MusicalTime len = cc.length > 0 ? cc.length : std::max<MusicalTime>(kTick, v.cfg.stepLen * v.cfg.gatePermille / 1000);
    const MusicalTime on = std::max({t, v.coPerf[0], v.coPerf[1]});
    const VoiceEventLite ev{t, on, on + len, static_cast<int16_t>(p), static_cast<uint8_t>(vel),
                            static_cast<uint8_t>(std::max(v.coLineage[0], v.coLineage[1]) + 1)};
    canonEmit(v, ev);
}

// --- MIDI echo and the occupancy map (Phase 4) ----------------------------------
// Each note of the source becomes up to `repeats` later notes, each quieter by the feedback, moved
// by `transpose` scale degrees per repeat, and played with the repeat probability.
void Engine::echoInput(Voice& v) {
    const EchoConfig& ec = v.cfg.echo;
    const std::size_t n = bus_.size();
    for (std::size_t i = 0; i < n; ++i) {
        const VoiceEvent e = bus_[i];
        if (e.voice != ec.sourceIndex || e.lineage >= kMaxLineage || (e.flags & (kEvRest | kEvRelease))) continue;
        if ((e.flags & kEvEcho) && !ec.acceptEchoes) continue;
        modulate(v, e.time);
        const MusicalTime base = ec.followPerformed ? e.perfTime : e.time;
        const MusicalTime len = e.offTime == kNever ? std::max<MusicalTime>(kTick, v.cfg.stepLen * v.cfg.gatePermille / 1000) : e.offTime - e.perfTime;
        int vel = e.velocity;
        for (int k = 1; k <= ec.repeats; ++k) {
            const bool play = v.rChoice.chance(probFromPermille(ec.probPermille));   // one draw per repeat, always
            vel = vel * v.cfg.echo.feedbackPermille / 1000;
            if (!play || vel < 1) continue;
            const int pitch = ec.transpose ? diatonicShift(e.pitch, ec.transpose * k, v.ctx, v.cfg.registerBase) : e.pitch;
            if (pitch < 0 || pitch > 127) continue;
            const MusicalTime on = std::max(e.time + kTick, base + ec.time * k);
            const VoiceEventLite ev{e.time + ec.time * k, on, on + std::max<MusicalTime>(kTick, len), static_cast<int16_t>(pitch),
                                   static_cast<uint8_t>(vel), static_cast<uint8_t>(e.lineage + 1)};
            if (v.canonPending.full()) break;                       // bounded: the oldest echoes keep their place
            std::size_t at = v.canonPending.size();
            v.canonPending.push_back(ev);
            while (at > 0 && v.canonPending[at - 1].on > ev.on) { v.canonPending[at] = v.canonPending[at - 1]; --at; }
            v.canonPending[at] = ev;
            if (!v.cfg.muted) occAdd(on, vel, pitch);               // known future energy, like a predicted echo
        }
    }
}

void Engine::occAdd(MusicalTime t, int energy, int pitch) {
    const int64_t s = floorDiv(t, kOccSlot);
    if (s < occBase_ || s >= occBase_ + kOccSlots) return;          // beyond the horizon
    OccSlot& x = occ_[static_cast<std::size_t>(s % kOccSlots)];
    x.energy += energy;
    x.pcs = static_cast<uint16_t>(x.pcs | (1u << floorMod(pitch, 12)));
}

void Engine::occAdvance(MusicalTime t) {
    const int64_t keep = floorDiv(t, kOccSlot) - 128;              // eight beats of history stay readable
    if (keep - occBase_ >= kOccSlots) { occ_.fill(OccSlot{}); occBase_ = keep; return; }
    while (occBase_ < keep) { occ_[static_cast<std::size_t>(occBase_ % kOccSlots)] = OccSlot{}; ++occBase_; }
}

// The echoes an external delay will make of a note, entered in the occupancy map.
void Engine::predictEchoes(const Voice& v, int pitch, int vel, MusicalTime on) {
    (void)v;
    const DelayConfig& d = scene_.delay;
    int64_t level = d.levelPermille;
    for (int k = 1; k <= 16 && level >= d.thresholdPermille; ++k) {
        occAdd(on + d.time * k, static_cast<int>(vel * level / 1000), pitch);
        level = level * d.feedbackPermille / 1000;
    }
}

Engine::Occupancy Engine::occupancy(MusicalTime t0, MusicalTime t1) const {
    Occupancy o;
    const int64_t a = std::max(floorDiv(t0, kOccSlot), occBase_), b = std::min(floorDiv(t1 - 1, kOccSlot), occBase_ + kOccSlots - 1);
    for (int64_t s = a; s <= b; ++s) {
        const OccSlot& x = occ_[static_cast<std::size_t>(s % kOccSlots)];
        o.energy += x.energy;
        o.pcs = static_cast<uint16_t>(o.pcs | x.pcs);
    }
    return o;
}

void Engine::canonInput(Voice& v) {
    const CanonConfig& cc = v.cfg.canon;
    const std::size_t n = bus_.size();
    for (std::size_t i = 0; i < n; ++i) {
        const VoiceEvent e = bus_[i];
        if (e.voice != cc.sourceIndex || e.lineage >= kMaxLineage || (e.flags & (kEvRest | kEvEcho | kEvRelease))) continue;
        int pitch = e.pitch;
        if (cc.eventOffset > 0) {                                   // imitate the pitch of an earlier event
            v.canonHistory.push(static_cast<int16_t>(pitch));
            if (v.canonHistory.size() <= static_cast<std::size_t>(cc.eventOffset)) continue;
            pitch = v.canonHistory[v.canonHistory.size() - 1 - static_cast<std::size_t>(cc.eventOffset)];
        }
        const uint32_t k = v.canonCount++;
        const bool pass = v.rProb.chance(probFromPermille(cc.probPermille));   // always one draw per event
        if (!cc.partial.empty() && !cc.partial[k % cc.partial.size()]) continue;
        if (!pass) continue;
        int tp = canonPitch(pitch, cc, v.ctx, v.cfg.registerBase);
        const int lo = v.cfg.constraints.low, hi = v.cfg.constraints.high;
        if (tp < lo || tp > hi) {
            if (cc.range == CanonConfig::Range::Rest) continue;
            if (cc.range == CanonConfig::Range::Fold && hi - lo >= 11) { while (tp > hi) tp -= 12; while (tp < lo) tp += 12; }
        }
        int vel = e.velocity;
        if (const NoteException* ex = findException(v.cfg, ++v.eventCount, e.time + cc.delay)) {
            if (ex->rest) continue;
            if (ex->pitch >= 0) tp = ex->pitch;
            if (ex->velocity >= 0) vel = ex->velocity;
        }
        if (tp < 0 || tp > 127) continue;
        const MusicalTime on = std::max(e.time, (cc.followPerformed ? e.perfTime : e.time) + cc.delay);   // never before this instant
        const MusicalTime len = e.offTime == kNever ? v.cfg.stepLen * v.cfg.gatePermille / 1000 : e.offTime - e.perfTime;
        const VoiceEventLite ev{e.time + cc.delay, on, on + std::max<MusicalTime>(kTick, len), static_cast<int16_t>(tp),
                                static_cast<uint8_t>(clampv(vel, 1, 127)), static_cast<uint8_t>(e.lineage + 1)};
        if (cc.delay == 0) { canonEmit(v, ev); continue; }
        if (v.canonPending.full()) continue;                        // bounded: the newest note is dropped
        std::size_t at = v.canonPending.size();
        v.canonPending.push_back(ev);
        while (at > 0 && v.canonPending[at - 1].on > ev.on) { v.canonPending[at] = v.canonPending[at - 1]; --at; }
        v.canonPending[at] = ev;
    }
}

// Pattern mode: one full period of the source (until its pitch and rhythm cycles realign,
// within 128 steps) is realised, transformed and written into this voice's layers.
void Engine::deriveCanonPattern(Voice& v) {
    const CanonConfig& cc = v.cfg.canon;
    const Voice& src = (*voices_)[static_cast<std::size_t>(cc.sourceIndex)];
    const Pattern& sp = src.mem.current();
    struct El { bool note; uint16_t dur; PitchStep ps; uint8_t vel; };
    static thread_local FixedVector<El, kMaxSteps> els;
    els.clear();
    const RealizeArgs ra{src.cfg.registerBase, src.cfg.remap, -1, 0};
    int q = 0, stepCount = 0;
    for (int cycle = 0; cycle < kMaxSteps; ++cycle) {
        for (int i = 0; i < sp.rhythm.length; ++i, ++stepCount) {
            const RhythmStep& r = sp.rhythm.at(i);
            const uint16_t d = static_cast<uint16_t>(std::max<int>(1, r.duration));
            if (r.type == RhythmStep::Type::Tie) { if (!els.empty()) els.back().dur = static_cast<uint16_t>(els.back().dur + d); continue; }
            if (els.full()) break;
            if (r.type == RhythmStep::Type::Rest) { els.push_back({false, d, PitchStep{}, 0}); continue; }
            const PitchStep& ps = sp.pitch.at(q % sp.pitch.length);
            PitchStep out;
            for (const PitchRef& ref : ps.notes) {
                int m = realize(ref, sp.authored, src.ctx, ra);
                if (m < 0) continue;
                int tp = canonPitch(m, cc, v.ctx, v.cfg.registerBase);
                const int lo = v.cfg.constraints.low, hi = v.cfg.constraints.high;
                if ((tp < lo || tp > hi) && cc.range == CanonConfig::Range::Rest) continue;
                if ((tp < lo || tp > hi) && cc.range == CanonConfig::Range::Fold && hi - lo >= 11) { while (tp > hi) tp -= 12; while (tp < lo) tp += 12; }
                if (tp < 0 || tp > 127 || out.notes.full()) continue;
                PitchRef a; a.kind = PitchRef::Kind::Absolute; a.degree = static_cast<int16_t>(tp);
                out.notes.push_back(a);
            }
            const int vi = (sp.velocity.advance == AdvanceMode::PerTrigger ? q : stepCount) % sp.velocity.length;
            els.push_back({!out.notes.empty(), d, out, sp.velocity.at(vi).value});
            ++q;
        }
        if (q % sp.pitch.length == 0 || els.full() || static_cast<int>(els.size()) + sp.rhythm.length > kMaxSteps) break;
    }
    if (cc.retrograde) std::reverse(els.begin(), els.end());
    Pattern& fp = v.mem.currentMutable();
    int r = 0, n = 0;
    for (const El& e : els) {
        fp.rhythm.steps[static_cast<std::size_t>(r++)] = {e.note ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, e.dur};
        if (e.note) { fp.pitch.steps[static_cast<std::size_t>(n)] = e.ps; fp.velocity.steps[static_cast<std::size_t>(n)] = {e.vel, false}; ++n; }
    }
    if (r == 0) { fp.rhythm.steps[0] = {RhythmStep::Type::Rest, 1}; r = 1; }
    if (n == 0) { fp.pitch.steps[0] = PitchStep{}; fp.velocity.steps[0] = {64, false}; n = 1; }
    fp.rhythm.length = static_cast<uint16_t>(r);
    fp.pitch.length = fp.velocity.length = static_cast<uint16_t>(n);
    fp.pitch.advance = fp.velocity.advance = AdvanceMode::PerTrigger;
    v.rpos = v.ppos = v.vpos = 0;
}

// --- Phasing ---------------------------------------------------------------
namespace {
// Smooth phasing: the tempo difference follows a raised cosine (0 at both ends, greatest in the
// middle). Cumulative displacement F(x) = x − sin(2πx)/2π, tabulated at 32 points in units of 2^-30,
// so the result is identical on every platform. Each segment runs at a constant rate.
constexpr int64_t kSmoothF[kSmoothSegments + 1] = {
    0, 215190, 1711588, 5721166, 13379318, 25681221, 43443600, 67273334, 97544137, 134382198, 177661328,
    227007813, 281814774, 341265486, 404364772, 469977238, 536870912, 603764586, 669377052, 732476338,
    791927050, 846734011, 896080496, 939359626, 976197687, 1006468490, 1030298224, 1048060603, 1060362506,
    1068020658, 1072030236, 1073526634, 1073741824};
} // namespace

// Sets the clock for segment k of a smooth transition; returns the time the segment ends.
// The segments' displacements sum to exactly the shift.
MusicalTime Engine::smoothSegment(Voice& v, int k) {
    const PhasingConfig& pc = v.cfg.phasing;
    const MusicalTime s = pc.shift > 0 ? pc.shift : v.cfg.stepLen;
    const MusicalTime D = std::max<MusicalTime>(kTick * kSmoothSegments, pc.transition);
    const int64_t rn = v.cfg.rateNum, rd = v.cfg.rateDen;
    auto at = [&](int i) { return v.phaseT0 + static_cast<MusicalTime>(static_cast<i128>(D) * i / kSmoothSegments); };
    auto gain = [&](int i) { return static_cast<MusicalTime>(static_cast<i128>(s) * kSmoothF[i] >> 30); };
    const MusicalTime t0 = at(k), t1 = at(k + 1);
    const MusicalTime L = t1 - t0, g = gain(k + 1) - gain(k);
    v.clock.setRate(t0, L * rn + v.phaseDir * g * rd, L * rd);
    return t1;
}

void Engine::phasingInit(Voice& v) {
    const PhasingConfig& pc = v.cfg.phasing;
    v.phaseNext = kNever;
    v.phaseRef = v.clock;
    v.phaseSkips = 0;
    v.phaseReturn = false;
    v.phaseAuto = !pc.manual;
    if (pc.mode == PhasingConfig::Mode::None) return;
    for (int i = 0; i < pc.offsetSteps; ++i) skipStepSilently(v);
    for (int i = 0; i < -pc.offsetSteps; ++i) rewindStep(v);
    v.phaseSkips = pc.offsetSteps;
    v.phaseDir = static_cast<int8_t>(pc.direction >= 0 ? 1 : -1);
    v.phaseDone = 0;
    v.phaseStage = 0;
    v.phaseNext = pc.manual ? kNever : pc.start;
}

double Engine::phaseOffsetSteps(const Voice& v) const {
    const MusicalTime drift = v.clock.voiceTime(now_) - v.phaseRef.voiceTime(now_);
    const MusicalTime step = std::max<MusicalTime>(1, v.cfg.stepLen);
    return static_cast<double>(drift) / static_cast<double>(step) + v.phaseSkips;
}

void Engine::phaseControl(Voice& v, PhaseOp op, int32_t value, MusicalTime t) {
    PhasingConfig& pc = v.cfg.phasing;
    const int64_t rn = v.cfg.rateNum, rd = v.cfg.rateDen;
    const MusicalTime step = std::max<MusicalTime>(1, v.cfg.stepLen);
    auto settle = [&] {                                       // the tempo back to its own, where it is now
        if (v.phaseStage == 1) { v.clock.setRate(t, rn, rd); v.phaseStage = 0; }
        v.phaseReturn = false;
        v.phaseNext = kNever;
    };
    auto ensureMode = [&] { if (pc.mode == PhasingConfig::Mode::None) pc.mode = PhasingConfig::Mode::Continuous; };
    switch (op) {
        case PhaseOp::Go:
            ensureMode();
            v.phaseAuto = true;
            if (v.phaseReturn) settle();
            if (v.phaseStage == 0) { v.phaseDir = static_cast<int8_t>(pc.direction >= 0 ? 1 : -1); v.phaseDone = 0; v.phaseNext = t; }
            break;
        case PhaseOp::Hold:
            v.phaseAuto = false;
            settle();
            break;
        case PhaseOp::Forward: case PhaseOp::Back:
            ensureMode();
            v.phaseAuto = false;
            settle();
            v.phaseDir = static_cast<int8_t>(op == PhaseOp::Forward ? 1 : -1);
            v.phaseNext = t;
            break;
        case PhaseOp::Return: case PhaseOp::Target: {
            v.phaseAuto = false;
            settle();
            const bool discrete = pc.mode == PhasingConfig::Mode::Discrete;
            // where it goes, in voice time ahead of the reference (by whole steps when it moves by steps)
            MusicalTime goal = op == PhaseOp::Target ? static_cast<MusicalTime>(static_cast<i128>(clampv(value, -64000, 64000)) * step / 1000) : 0;
            if (discrete) goal = static_cast<MusicalTime>(std::llround(static_cast<double>(goal) / static_cast<double>(step))) * step;
            v.phaseGoal = op == PhaseOp::Target ? static_cast<double>(goal) / static_cast<double>(step) : 0.0;
            const MusicalTime drift = v.clock.voiceTime(t) - v.phaseRef.voiceTime(t);
            const int want = static_cast<int>(goal / step);
            if (discrete || drift == goal - want * step) {               // whole steps: at once
                for (; v.phaseSkips > want; --v.phaseSkips) rewindStep(v);
                for (; v.phaseSkips < want; ++v.phaseSkips) skipStepSilently(v);
            }
            const MusicalTime off = v.clock.voiceTime(t) - v.phaseRef.voiceTime(t) + v.phaseSkips * step - goal;
            if (off == 0) break;
            // a glide at the drift's own pace: as long as a transition takes for each step to undo
            const MusicalTime per = std::max<MusicalTime>(kQuarter, pc.transition);
            MusicalTime D = static_cast<MusicalTime>(static_cast<i128>(per) * (off < 0 ? -off : off) / step);
            D = std::max<MusicalTime>({D, kQuarter, 2 * (off < 0 ? -off : off) * rd / std::max<int64_t>(1, rn) + 1});
            v.clock.setRate(t, D * rn - off * rd, D * rd);
            v.phaseStage = 1;
            v.phaseReturn = true;
            v.phaseNext = t + D;
            break;
        }
        case PhaseOp::Mode: {
            const auto mode = value ? PhasingConfig::Mode::Discrete : PhasingConfig::Mode::Continuous;
            if (pc.mode == mode) break;                           // as it is: nothing interrupted
            const bool moving = v.phaseAuto;
            settle();
            pc.mode = value ? PhasingConfig::Mode::Discrete : PhasingConfig::Mode::Continuous;
            if (moving) v.phaseNext = t;
            break;
        }
        // from a sixteenth to 1024 quarters a step (256 bars of 4/4: minutes a step at any tempo). Drifting by itself,
        // a new pace is taken at once: a glide under way stops where it is and the next begins at the new pace; a
        // hold under way is counted again from where it began.
        case PhaseOp::Transition: {
            const MusicalTime old = pc.transition;
            pc.transition = clampv<MusicalTime>(static_cast<MusicalTime>(value) * kQuarter / 96, kQuarter / 4, 1024 * kQuarter);
            if (pc.transition != old && v.phaseAuto && v.phaseStage == 1 && !v.phaseReturn) { settle(); v.phaseNext = t; }
            break;
        }
        case PhaseOp::HoldTime: {
            const MusicalTime old = pc.hold;
            pc.hold = clampv<MusicalTime>(static_cast<MusicalTime>(value) * kQuarter / 96, 0, 1024 * kQuarter);
            if (v.phaseAuto && v.phaseStage == 0 && !v.phaseReturn && v.phaseNext != kNever) v.phaseNext = std::max(t, v.phaseNext - old + pc.hold);
            break;
        }
        case PhaseOp::Reverse: {
            pc.direction = pc.direction >= 0 ? -1 : 1;
            const bool moving = v.phaseStage == 1 && !v.phaseReturn;
            if (moving) settle();
            v.phaseDir = static_cast<int8_t>(pc.direction);
            if (moving && v.phaseAuto) v.phaseNext = t;
            break;
        }
    }
}

void Engine::phasingBoundary(Voice& v, MusicalTime t) {
    const PhasingConfig& pc = v.cfg.phasing;
    const MusicalTime s = pc.shift > 0 ? pc.shift : v.cfg.stepLen;
    const int64_t rn = v.cfg.rateNum, rd = v.cfg.rateDen;
    if (v.phaseReturn) {                                          // back in alignment: it stays there
        v.clock.setRate(t, rn, rd);
        v.phaseStage = 0; v.phaseReturn = false; v.phaseNext = kNever;
        return;
    }
    for (int guard = 0; guard < 4; ++guard) {
        if (v.phaseStage == 1 && pc.smooth && v.phaseSeg + 1 < kSmoothSegments) {   // next segment of a smooth transition
            ++v.phaseSeg;
            v.phaseNext = smoothSegment(v, v.phaseSeg);
            return;
        }
        if (v.phaseStage == 1) {                                  // a continuous transition ends
            v.clock.setRate(t, rn, rd);
            v.phaseStage = 0;
            ++v.phaseDone;
        } else if (pc.mode == PhasingConfig::Mode::Discrete) {    // an instant displacement
            const int64_t steps = std::max<int64_t>(1, s / v.cfg.stepLen);
            for (int64_t i = 0; i < steps; ++i) { if (v.phaseDir > 0) skipStepSilently(v); else rewindStep(v); }
            v.phaseSkips += static_cast<int32_t>(v.phaseDir > 0 ? steps : -steps);
            ++v.phaseDone;
        } else {                                                  // a continuous transition begins
            const MusicalTime D = std::max<MusicalTime>(kTick, pc.transition);
            v.phaseStage = 1;
            if (pc.smooth) {
                v.phaseT0 = t; v.phaseSeg = 0;
                v.phaseNext = smoothSegment(v, 0);
                return;
            }
            v.clock.setRate(t, D * rn + v.phaseDir * s * rd, D * rd);
            v.phaseNext = t + D;
            return;
        }
        // a transition has completed: what next?
        if (!v.phaseAuto) { v.phaseNext = kNever; return; }       // one step asked for, and taken
        if (pc.after != PhasingConfig::After::Continue && v.phaseDone >= std::max(1, pc.transitions)) {
            const bool outward = v.phaseDir == (pc.direction >= 0 ? 1 : -1);
            if (pc.after == PhasingConfig::After::Stabilize || (pc.after == PhasingConfig::After::Return && !outward)) {
                v.phaseNext = kNever;
                return;
            }
            v.phaseDir = static_cast<int8_t>(-v.phaseDir);           // Return (outward) or Cycle
            v.phaseDone = 0;
        }
        if (pc.hold > 0) { v.phaseNext = t + pc.hold; return; }
    }
    v.phaseNext = t;   // with no hold, the next transition begins at once (picked up next pass)
}


// --- Scene transitions (Phase 5c) ------------------------------------------------
// Before the switch point, voices that leave fade out, and voices in both scenes move their
// performance values toward the target's. At the switch point the target scene takes over: voices
// that arrive fade in; a voice in both takes the target's pattern at once if it depends on other
// voices, or at the end of its own cycle if not; a voice written identically in both keeps playing.
namespace {
bool txIndependent(const VoiceConfig& c) {
    switch (c.engine) {
        case EngineType::Steps: case EngineType::Turing: case EngineType::Euclidean: case EngineType::Drone:
        case EngineType::TintMelody: case EngineType::Pendulum: case EngineType::Additive: case EngineType::Chords:
        case EngineType::Motif:
            return true;
        case EngineType::Isorhythm: return c.iso.colorFrom.empty() && c.iso.taleaFrom.empty();
        default: return false;
    }
}
void txShift(Voice& v, MusicalTime t) {                     // a voice built to start at 0 starts at t
    v.clock.anchorMaster += t;
    v.phaseRef.anchorMaster += t;                            // in line with where it comes in
    if (v.phaseNext != kNever) v.phaseNext += t;
    v.phaseT0 += t;
    for (auto& e : v.canonPending) { e.time += t; e.on += t; e.off += t; }
}
} // namespace

bool Engine::prepareTransition(const SceneConfig& target, const TransitionConfig& tc, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (txPhase_.load(std::memory_order_acquire) != 0) return fail("a transition is under way");
    if (!target.sameMeter(scene_)) return fail("a transition keeps the meter: change beats per bar with a new start");
    auto n = std::make_unique<Engine>();
    if (!n->prepare(target, error)) return false;
    if (!pool2_) pool2_ = std::make_unique<std::array<Voice, kMaxVoices>>();
    // the target's voices go into pool slots no playing voice uses
    std::array<Voice*, 2 * kMaxVoices> all{};
    for (int k = 0; k < kMaxVoices; ++k) { all[static_cast<std::size_t>(k)] = &(*pool_)[static_cast<std::size_t>(k)]; all[static_cast<std::size_t>(kMaxVoices + k)] = &(*pool2_)[static_cast<std::size_t>(k)]; }
    std::size_t f = 0;
    for (int i = 0; i < n->nVoices_; ++i) {
        auto used = [&](const Voice* p) { for (int j = 0; j < nVoices_; ++j) if (voices_->slot[static_cast<std::size_t>(j)] == p) return true; return false; };
        while (used(all[f])) ++f;
        *all[f] = std::move((*n->voices_)[static_cast<std::size_t>(i)]);
        incoming_.slot[static_cast<std::size_t>(i)] = all[f++];
    }
    tx_ = tc;
    tx_.bars = clampv(tc.bars, 0, 256);
    tx_.switchPermille = clampv(tc.switchPermille, 0, 1000);
    next_ = std::move(n);
    return true;
}

int Engine::txProgress(MusicalTime t, MusicalTime a, MusicalTime b) const {
    if (t >= b) return 1000;
    if (t <= a) return 0;
    const int64_t x = static_cast<int64_t>(static_cast<i128>(t - a) * 1000 / (b - a));
    if (tx_.curve == TransitionConfig::Curve::Smooth) return static_cast<int>(x * x * (3000 - 2 * x) / 1000000);
    return static_cast<int>(x);
}

// Performance values on their way to the target's; a fading voice's density follows its level.
void Engine::txUpdate(Voice& v, MusicalTime t) {
    VoiceConfig& c = v.cfg;
    if (v.txLerp) {
        const int x = txProgress(t, txT0_, txT1_);
        auto mix = [&](int a, int b) { return a + (b - a) * x / 1000; };
        v.mb.density = mix(v.txA.density, v.txB.density);
        v.mb.velOffset = mix(v.txA.velOffset, v.txB.velOffset);
        v.mb.gateScale = mix(v.txA.gateScale, v.txB.gateScale);
        v.mb.swing = mix(v.txA.swing, v.txB.swing);
        v.mb.human = mix(v.txA.human, v.txB.human);
        c.densityPermille = v.mb.density; c.velOffset = v.mb.velOffset; c.gateScale = v.mb.gateScale;
        c.swingPermille = v.mb.swing; c.human.scalePermille = v.mb.human;
    }
    if (v.txFade) {
        const int g = v.txFade < 0 ? 1000 - txProgress(t, txT0_, txTs_) : txProgress(t, txTs_, txT1_);
        c.densityPermille = v.mb.density * g / 1000;
    }
}

void Engine::txBegin(MusicalTime t) {
    (void)t;
    Engine& n = *next_;
    txMacroA_ = macros_;
    txMacroB_ = n.macros_;
    for (int k = 0; k < kMacroCount; ++k) if ((txKeep_ >> k) & 1u) txMacroB_[static_cast<std::size_t>(k)] = macros_[static_cast<std::size_t>(k)];
    txModB_ = n.macroMod_;
    for (int j = 0; j < nVoices_; ++j) {
        Voice& v = (*voices_)[static_cast<std::size_t>(j)];
        int i = -1;                                 // (the target's voices are already in this engine's pool)
        for (int k = 0; k < n.nVoices_; ++k) if (n.scene_.voices[static_cast<std::size_t>(k)].id == v.cfg.id) i = k;
        if (i < 0) { v.txFade = -1; continue; }
        const Voice& tg = incoming_[static_cast<std::size_t>(i)];
        v.txA = v.mb;
        const bool kept = tx_.formSection < 0 && tg.cfg.sourceHash == v.cfg.sourceHash && n.scene_.bpm == scene_.bpm;
        v.txB = kept ? v.mb : tg.mb;                // an edit: what was set live on an unchanged voice stays
        v.txLerp = true;
    }
    txPhase_.store(2, std::memory_order_relaxed);
}

// The target scene takes over at t. With sideEffects off (restoring a saved state) nothing is
// scheduled: the saved state already holds what this did.
void Engine::txAdopt(MusicalTime t, bool sideEffects) {
    ++adoptions_;
    Engine& n = *next_;
    const int nNew = n.nVoices_;
    std::array<int8_t, kMaxVoices> oldOf{}, newOf{};
    newOf.fill(-1);
    for (int i = 0; i < nNew; ++i) {
        oldOf[static_cast<std::size_t>(i)] = static_cast<int8_t>(voiceIndex(n.scene_.voices[static_cast<std::size_t>(i)].id));
        if (oldOf[static_cast<std::size_t>(i)] >= 0) newOf[static_cast<std::size_t>(oldOf[static_cast<std::size_t>(i)])] = static_cast<int8_t>(i);
    }
    // voices that leave: their held notes end here
    if (sideEffects)
        for (int j = 0; j < nVoices_; ++j) {
            if (newOf[static_cast<std::size_t>(j)] >= 0) continue;
            Voice& v = (*voices_)[static_cast<std::size_t>(j)];
            for (std::size_t k = 0; k < v.droneHeld.size(); ++k) release(v, v.droneHeld[k], v.droneTokens[k], t);
            v.droneHeld.clear(); v.droneTokens.clear();
            if (v.heldToken) { release(v, v.heldPitch, v.heldToken, t); v.heldToken = 0; }
            for (const auto& h : v.liveHeld) if (h.token) release(v, h.out, h.token, t);
            v.liveHeld.clear();
        }
    // notes already scheduled keep their voice: a departed one is labelled kMaxVoices + its old index
    heap_.forEach([&](PendingEvent& e) {
        if (e.voice < 0 || e.voice >= kMaxVoices) return;
        const int8_t to = newOf[static_cast<std::size_t>(e.voice)];
        e.voice = static_cast<int8_t>(to >= 0 ? to : kMaxVoices + e.voice);
    });
    owners_.forEachEntry([&](NoteOwnership::Entry& e) {   // and so do the notes sounding, for their note-offs
        if (e.voice < 0 || e.voice >= kMaxVoices) return;
        const int8_t to = newOf[static_cast<std::size_t>(e.voice)];
        e.voice = static_cast<int8_t>(to >= 0 ? to : kMaxVoices + e.voice);
    });
    // the voices, by the target's order
    std::array<int, kMaxVoices> topoPos{};
    for (int k = 0; k < nNew; ++k) topoPos[static_cast<std::size_t>(n.topo_[static_cast<std::size_t>(k)])] = k;
    VoiceTable table;
    for (int i = 0; i < nNew; ++i) {
        const int j = oldOf[static_cast<std::size_t>(i)];
        table.slot[static_cast<std::size_t>(i)] = j >= 0 ? voices_->slot[static_cast<std::size_t>(j)] : incoming_.slot[static_cast<std::size_t>(i)];
    }
    const int keep = formSec_;
    std::swap(scene_, n.scene_);                    // the scene left behind stays readable (eventVoice)
    const int nSec = static_cast<int>(scene_.form.sections.size());
    formFree_ = 0; formEnded_ = false;
    if (tx_.formSection < 0 && scene_.form.active() && keep >= 0 && keep < nSec) {
        // an edit: the section playing goes on, its end as the edited form now has it
        formSec_ = keep;
        formNext_ = std::max(t, formT0_ + barLen_ * std::max(1, scene_.form.sections[static_cast<std::size_t>(keep)].bars));
    } else {                                        // the target scene's form starts here (at a section, if asked)
        formPasses_ = 0;
        formSec_ = tx_.formSection > 0 && tx_.formSection < nSec ? tx_.formSection - 1 : -1;   // formEnter moves on by one
        formNext_ = scene_.form.active() ? t : kNever;
    }
    {   // and its automation, from the switch; a lane written as before goes on where it was in its loop
        std::array<bool, kMacroCount> same{};
        std::array<MusicalTime, kMacroCount> t0s{};
        std::array<int64_t, kMacroCount> loops{};
        std::array<AutoState, kMacroCount> states{};
        for (const auto& c : scene_.automation) {
            if (c.macro < 0 || c.macro >= kMacroCount) continue;
            const AutoLaneRT& o = auto_[static_cast<std::size_t>(c.macro)];
            if ((o.state != AutoState::Playing && o.state != AutoState::Stopped) || o.len != barLen_ * std::max(1, c.bars) ||
                o.pts.size() != c.points.size()) continue;
            bool eq = true;
            for (std::size_t i = 0; i < c.points.size() && eq; ++i) eq = o.pts[i].at == c.points[i].at && o.pts[i].value == c.points[i].value;
            if (!eq) continue;
            const auto k = static_cast<std::size_t>(c.macro);
            same[k] = true; t0s[k] = o.t0; loops[k] = o.loop; states[k] = o.state;
        }
        autoReset(t);
        for (std::size_t k = 0; k < same.size(); ++k)
            if (same[k]) { auto_[k].t0 = t0s[k]; auto_[k].loop = loops[k]; auto_[k].state = states[k]; }
    }
    *voices_ = table;
    nVoices_ = nNew;
    txOld_ = oldOf;
    // room for the target's humanised notes to fall early; only ever more while playing, since notes rendered
    // with less would otherwise fall behind what has already been sent (Stop then Play sets it afresh)
    latency_ = std::max(latency_, n.latency_);
    for (int i = 0; i < nNew; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        v.index = i;
        v.topo = topoPos[static_cast<std::size_t>(i)];
        if (oldOf[static_cast<std::size_t>(i)] < 0) { txShift(v, t); v.txFade = 1; continue; }   // arrives
        const VoiceConfig& written = scene_.voices[static_cast<std::size_t>(i)];
        if (written.sourceHash == v.cfg.sourceHash && n.scene_.bpm == scene_.bpm) {
            // written identically: it keeps playing; only its references move to the new order
            auto remap = [&](int& x) { if (x >= 0 && x < kMaxVoices) x = newOf[static_cast<std::size_t>(x)]; };
            remap(v.cfg.tint.sourceIndex); remap(v.cfg.canon.sourceIndex); remap(v.cfg.echo.sourceIndex);
            remap(v.cfg.coincide.sourceIndex[0]); remap(v.cfg.coincide.sourceIndex[1]);
            remap(v.cfg.iso.colorFromIndex); remap(v.cfg.iso.taleaFromIndex);
            for (auto& x : v.cfg.cp.sourceIndex) if (x >= 0) x = newOf[static_cast<std::size_t>(x)];
            continue;
        }
        if (txIndependent(v.cfg) && txIndependent(written)) v.txSwitch = true;   // at the end of its cycle
        else txSwitchVoice(v, t, sideEffects);
    }
    // the rest of the target scene
    topo_ = n.topo_;
    mutateTargets_ = n.mutateTargets_;
    routes_ = n.routes_;
    voiceRoutes_ = n.voiceRoutes_;
    sceneRoutes_ = n.sceneRoutes_;
    std::swap(guardLog_, n.guardLog_);
    envTrig_ = n.envTrig_;
    cc_ = n.cc_;
    for (auto& l : cc_) { l.next = t; l.last = -1; }
    ccPortGap_ = n.ccPortGap_;
    ccTurn_ = 0;
    binds_ = n.binds_;
    occOn_ = occOn_ || n.occOn_;
    const bool keyKept = tx_.formSection < 0 && n.scene_.keyHash == scene_.keyHash;   // (scenes swapped above)
    // An edit of the written chords (D3, docs/SECTION_HARMONY.md): with a progression in both, in the same key, the
    // progression goes on from the chord it is at, begun when it began; its length as now written says when it ends
    // (already over: the next chord now). What is set live (a hold, tension, rate) stays. Anything else, a section
    // with chords of its own included, starts the target's harmony from its first chord, as before.
    const HarmonyConfig& nh = scene_.harmony;
    const HarmonyConfig& oh = n.scene_.harmony;
    const bool carry = !keyKept && tx_.harmonyInPlace && nh.mode == HarmonyConfig::Mode::Progression &&
                       oh.mode == HarmonyConfig::Mode::Progression && !nh.items.empty() && !oh.items.empty() &&
                       n.hstate_.baseTonic == hstate_.baseTonic && n.hstate_.baseScaleIndex == hstate_.baseScaleIndex;
    if (carry) {
        HarmonyState h = hstate_;
        if (h.index >= static_cast<int>(nh.items.size())) h.index = 0;   // its place gone: the first chord
        h.chordDur = harmonyTakeDuration(nh, h, barLen_);
        if (h.chordStart + h.chordDur <= t) {
            progressionStep(nh, h);
            h.chordStart = t;
            h.chordDur = harmonyTakeDuration(nh, h, barLen_);
        }
        h.next = h.hold ? kNever : h.chordStart + h.chordDur;
        hstate_ = h;
    } else if (!keyKept) {
        hstate_ = n.hstate_;
        if (hstate_.next != kNever) hstate_.next += t;
        hstate_.chordStart += t;
        hrng_ = n.hrng_;
    }
    if (sideEffects) applyHarmony(harmonyContext(scene_.harmony, hstate_), t);
}

// A voice in both scenes takes the target's pattern, engine and settings. Its earlier patterns stay
// in its snapshots; its mute, live notes and waiting echoes (same engine) carry over.
void Engine::txSwitchVoice(Voice& v, MusicalTime t, bool sideEffects) {
    const int i = v.index;
    Voice& tg = incoming_[static_cast<std::size_t>(i)];
    if (sideEffects) {
        const bool keepLive = v.cfg.engine == EngineType::Live && tg.cfg.engine == EngineType::Live;
        for (std::size_t k = 0; k < v.droneHeld.size(); ++k) release(v, v.droneHeld[k], v.droneTokens[k], t);
        if (v.heldToken) release(v, v.heldPitch, v.heldToken, t);
        if (!keepLive) for (const auto& h : v.liveHeld) if (h.token) release(v, h.out, h.token, t);
    }
    txShift(tg, t);
    for (std::size_t k = 0; k < v.mem.snapshotCount(); ++k) tg.mem.pushSnapshot(v.mem.snapshot(k));
    tg.mem.pushSnapshot(v.mem.current());
    tg.index = i;
    tg.topo = v.topo;
    tg.cfg.muted = v.cfg.muted;
    tg.txA = v.txA; tg.txB = v.txB; tg.txLerp = v.txLerp;
    if (v.cfg.engine == EngineType::Live && tg.cfg.engine == EngineType::Live) tg.liveHeld = v.liveHeld;
    if (markovSameMaterial(v.cfg, tg.cfg)) {          // its settings changed, not its material: it goes on from what it heard
        markovAdopt(tg, v.mk, v.mkTrained);
        tg.mkHear = v.mkHear; tg.mkSeen = v.mkSeen; tg.mkPend = v.mkPend;
        tg.mkShift = v.mkShift; tg.mkShiftSet = v.mkShiftSet;
    }
    if (v.cfg.engine == EngineType::Motif && tg.cfg.engine == EngineType::Motif && tg.motifOrig == v.motifOrig) {
        // the same motif, developed otherwise: it keeps what it has become and its place in the form
        tg.motifCur = v.motifCur; tg.motifPhrase = v.motifPhrase; tg.motifAway = v.motifAway; tg.rMotif = v.rMotif;
    }
    const bool sameEvents = v.cfg.engine == tg.cfg.engine && (v.cfg.engine == EngineType::Echo ||
                            (v.cfg.engine == EngineType::Canon && v.cfg.canon.mode == CanonConfig::Mode::Events && tg.cfg.canon.mode == CanonConfig::Mode::Events));
    if (sameEvents) tg.canonPending = v.canonPending;
    v.droneHeld.clear(); v.droneTokens.clear(); v.heldToken = 0; v.liveHeld.clear(); v.txSwitch = false;
    std::swap(voices_->slot[static_cast<std::size_t>(i)], incoming_.slot[static_cast<std::size_t>(i)]);   // the old voice is left in the pool
    tg.txSwitch = false;
    if (tg.txLerp) txUpdate(tg, t);
    tg.ctx = voiceContext(tg.cfg);
    refreshHarmonyPattern(tg);
    if (sideEffects && (tg.cfg.engine == EngineType::Drone || tg.cfg.engine == EngineType::Chords)) updateDrone(tg, t);
}

void Engine::inherit(const Engine& old) {
    for (int i = 0; i < nVoices_; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        if (v.cfg.engine != EngineType::Markov) continue;
        const int j = old.voiceIndex(v.cfg.id);
        if (j < 0) continue;
        const Voice& o = old.voice(j);
        if (markovSameMaterial(o.cfg, v.cfg)) markovAdopt(v, o.mk, o.mkTrained);
    }
}

// A transition cut short by Stop (or a Play after one): it completes at once, so the next Play starts the scene the
// change was going to, and no time saved from the earlier run is left armed.
void Engine::txComplete() {
    if (!next_ || txPhase_.load(std::memory_order_relaxed) == 0) return;
    const MusicalTime t = now_;
    if (txPhase_.load(std::memory_order_relaxed) == 1) { txT0_ = txTs_ = t; txBegin(t); }
    if (txPhase_.load(std::memory_order_relaxed) == 2) { txTs_ = t; txAdopt(t, true); txPhase_.store(3, std::memory_order_relaxed); }
    txT1_ = t;
    txFinish();
}

void Engine::txFinish() {
    const MusicalTime t = txT1_;
    for (int i = 0; i < nVoices_; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        if (v.txSwitch) txSwitchVoice(v, t, true);   // a cycle longer than the transition: switch now
    }
    for (int i = 0; i < nVoices_; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        if (v.txLerp) { v.mb = v.txB; txUpdate(v, t); }
        v.txLerp = false;
        if (v.txFade) { v.txFade = 0; v.cfg.densityPermille = v.mb.density; }
    }
    macros_ = txMacroB_;
    macroMod_ = txModB_;
    txPhase_.store(0, std::memory_order_release);
}

const VoiceConfig* Engine::eventVoice(int v) const {
    if (v >= 0 && v < nVoices_) return &voice(v).cfg;
    if (v >= kMaxVoices && next_ && v - kMaxVoices < static_cast<int>(next_->scene_.voices.size())) return &next_->scene_.voices[static_cast<std::size_t>(v - kMaxVoices)];
    return nullptr;
}

// --- Live MIDI input (Phase 5b) ------------------------------------------------
namespace {
bool inputMatches(int8_t channel, int8_t port, const InputEvent& e) {
    return (channel < 0 || channel == (e.status & 15)) && (port < 0 || port == e.port);
}
// The nearest pitch whose pitch class is in the set (ties: the lower).
int snapTo(int p, uint16_t pcs) {
    if (!pcs) return p;
    for (int d = 0; d <= 6; ++d) {
        if (p - d >= 0 && ((pcs >> floorMod(p - d, 12)) & 1)) return p - d;
        if (p + d <= 127 && ((pcs >> floorMod(p + d, 12)) & 1)) return p + d;
    }
    return p;
}
// The live rate as a controller sweeps it: 0 → ¼, 500 → as written, 1000 → 4 (an octave every 250).
int rateFromSweep(int u) {
    const int e = clampv(u, 0, 1000) - 500;
    const int oct = static_cast<int>(floorDiv(e, 250)), fr = e - 250 * oct;
    int64_t r = 1000LL * (250 + fr) / 250;
    r = oct >= 0 ? r << oct : r >> -oct;
    return static_cast<int>(clampv<int64_t>(r, 125, 8000));
}
int sweepFromRate(int r) {
    int e = 0;
    r = clampv(r, 250, 4000);
    while (r >= 2000 && e < 500) { r /= 2; e += 250; }
    while (r < 1000 && e > -500) { r *= 2; e -= 250; }
    return clampv(500 + e + (r - 1000) * 250 / 1000, 0, 1000);
}
} // namespace

// ---------------------------------------------------------------------------
// Long-form development (docs/FORM.md)
void Engine::formEnter(MusicalTime t, OutBuffer& out) {
    const auto& f = scene_.form;
    int next = formSec_ + 1;
    if (next >= static_cast<int>(f.sections.size())) {
        if (f.end == FormConfig::End::Loop) { next = 0; ++formPasses_; }
        else {
            formNext_ = kNever; formEnded_ = true;
            if (f.end == FormConfig::End::Stop)
                for (int i = 0; i < nVoices_; ++i) { Voice& v = (*voices_)[static_cast<std::size_t>(i)]; if (!v.cfg.muted) { flushVoice(v, out); v.cfg.muted = true; } }
            return;   // Hold: the last section's values stay
        }
    }
    const FormSection& s = f.sections[static_cast<std::size_t>(next)];
    formSec_ = next; formT0_ = t; formA_ = macros_; formFree_ = 0;
    formNext_ = t + barLen_ * std::max(1, s.bars);
    for (auto i : s.mute) { Voice& v = (*voices_)[static_cast<std::size_t>(i)]; if (!v.cfg.muted) { flushVoice(v, out); v.cfg.muted = true; } }
    for (auto i : s.unmute) (*voices_)[static_cast<std::size_t>(i)].cfg.muted = false;
    if (s.tonic >= 0 && s.scale >= 0) {
        const MusicalTime saved = now_;
        now_ = t;
        apply(cmdSetKey(s.tonic, s.scale, HarmonyQuantize::Now), out);
        now_ = saved;
    }
}

void Engine::formMacros(MusicalTime t) {
    const FormSection& s = scene_.form.sections[static_cast<std::size_t>(formSec_)];
    const MusicalTime ramp = s.rampBars < 0 ? barLen_ * std::max(1, s.bars) : barLen_ * s.rampBars;
    // smooth: slow at both ends (3x² − 2x³), in permille
    int x = ramp <= 0 ? 1000 : static_cast<int>(std::min<MusicalTime>(1000, (t - formT0_) * 1000 / ramp));
    x = static_cast<int>(static_cast<int64_t>(x) * x * (3000 - 2 * x) / 1000000);
    for (int k = 0; k < kMacroCount; ++k) {
        const int b = s.macros[static_cast<std::size_t>(k)];
        if (b < 0 || ((formFree_ >> k) & 1u)) continue;
        const int a = formA_[static_cast<std::size_t>(k)];
        macros_[static_cast<std::size_t>(k)] = a + (b - a) * x / 1000;
    }
}

int Engine::formTarget(Macro m) const {
    if (formSec_ < 0 || formEnded_) return -1;
    const int k = static_cast<int>(m);
    const int b = scene_.form.sections[static_cast<std::size_t>(formSec_)].macros[static_cast<std::size_t>(k)];
    if (b < 0 || ((formFree_ >> k) & 1u) || macros_[static_cast<std::size_t>(k)] == b) return -1;
    return b;
}

Engine::FormPosition Engine::formPosition() const {
    FormPosition p;
    p.section = formSec_; p.passes = formPasses_; p.ended = formEnded_;
    if (formSec_ >= 0) p.bar = static_cast<int>(floorDiv(now_ - formT0_, barLen_));
    return p;
}

void Engine::autoReset(MusicalTime t0) {
    for (auto& l : auto_) l = AutoLaneRT{};
    autoNext_ = kNever;
    for (const auto& c : scene_.automation) {
        if (c.macro < 0 || c.macro >= kMacroCount || c.points.empty()) continue;
        AutoLaneRT& l = auto_[static_cast<std::size_t>(c.macro)];
        l.pts.clear();
        for (const auto& p : c.points) if (!l.pts.full()) l.pts.push_back(p);
        l.len = barLen_ * std::max(1, c.bars);
        l.t0 = t0;
        l.state = AutoState::Playing;
        autoNext_ = t0;
    }
}

void Engine::autoPlace(AutoLaneRT& l, MusicalTime t) {
    const MusicalTime rel = t - l.t0;
    const int64_t loop = floorDiv(rel, l.len);
    const MusicalTime ph = rel - loop * l.len;
    if (loop != l.loop) { l.loop = loop; l.held = false; }   // a new pass: the hand lets go
    std::size_t lo = 0, hi = l.pts.size();                  // the last point at or before ph
    while (hi - lo > 1) { const std::size_t m = (lo + hi) / 2; (l.pts[m].at <= ph ? lo : hi) = m; }
    l.cur = l.pts[lo].value;
    l.next = l.t0 + loop * l.len + (lo + 1 < l.pts.size() ? l.pts[lo + 1].at : l.len);
}

void Engine::autoStep(MusicalTime t) {
    autoNext_ = kNever;
    for (int k = 0; k < kMacroCount; ++k) {
        AutoLaneRT& l = auto_[static_cast<std::size_t>(k)];
        if (l.state == AutoState::Armed && t >= l.recT0) {
            l.rec.clear();
            l.rec.push_back({0, static_cast<int16_t>(macros_[static_cast<std::size_t>(k)])});
            l.moved = false;
            l.gap = kQuarter / 96;
            l.state = AutoState::Recording;
        }
        if (l.state == AutoState::Recording && t >= l.recT0 + l.recLen) {
            if (l.moved) {
                l.pts = l.rec;
                l.len = l.recLen; l.t0 = l.recT0; l.loop = -1; l.held = false;
                l.state = AutoState::Playing;
            } else l.state = l.before;                      // nothing moved: the lane stays as it was
        }
        if (l.state == AutoState::Playing && !l.pts.empty() && l.len > 0) {
            autoPlace(l, t);
            if (!l.held) macros_[static_cast<std::size_t>(k)] = l.cur;
        }
        switch (l.state) {
            case AutoState::Armed: autoNext_ = std::min(autoNext_, l.recT0); break;
            case AutoState::Recording: autoNext_ = std::min(autoNext_, l.recT0 + l.recLen); break;
            case AutoState::Playing: autoNext_ = std::min(autoNext_, l.next); break;
            default: break;
        }
    }
}

void Engine::autoHand(int k, int value, MusicalTime t) {
    AutoLaneRT& l = auto_[static_cast<std::size_t>(k)];
    if (l.state == AutoState::Armed && t >= l.recT0) autoStep(t);   // the recording begins at this very instant
    if (l.state == AutoState::Playing) { l.held = true; return; }
    if (l.state != AutoState::Recording) return;
    const MusicalTime at = t - l.recT0;
    const auto v = static_cast<int16_t>(value);
    l.moved = true;
    if (at - l.rec.back().at < l.gap) {                     // close to the last point: it takes the new value
        if (l.rec.size() > 1 || at == 0) { l.rec.back().value = v; return; }
    }
    if (l.rec.full()) {                                     // thin the recording: every other point, keeping the first and last
        std::size_t j = 1;
        for (std::size_t i = 2; i + 1 < l.rec.size(); i += 2) l.rec[j++] = l.rec[i];
        l.rec[j++] = l.rec.back();
        l.rec.resize(j);
        l.gap *= 2;
    }
    l.rec.push_back({at, v});
}

Engine::AutoInfo Engine::automation(Macro m) const {
    const AutoLaneRT& l = auto_[static_cast<std::size_t>(m)];
    AutoInfo a;
    a.state = l.state; a.held = l.held;
    a.points = static_cast<int>(l.state == AutoState::Recording ? l.rec.size() : l.pts.size());
    a.length = l.state == AutoState::Recording || l.state == AutoState::Armed ? l.recLen : l.len;
    if (!l.pts.empty()) {
        a.lo = 1000; a.hi = 0;
        for (const auto& p : l.pts) { a.lo = std::min<int>(a.lo, p.value); a.hi = std::max<int>(a.hi, p.value); }
    }
    if (l.state == AutoState::Recording) a.position = now_ - l.recT0;
    else if (l.len > 0 && l.state != AutoState::Empty) a.position = now_ - l.t0 - floorDiv(now_ - l.t0, l.len) * l.len;
    return a;
}

void Engine::processInput(MusicalTime t, OutBuffer& out) {
    const MusicalTime saved = now_;
    now_ = t;                                          // pads' commands are quantised from this instant
    std::size_t n = 0;
    while (n < inbox_.size() && inbox_[n].time <= t) {
        const InputEvent e = inbox_[n++];
        const uint8_t kind = e.status & 0xF0;
        if (kind == 0xB0) { if (e.d1 < 128 && e.d2 < 128) inputCc(e); continue; }
        const bool on = kind == 0x90 && e.d2 > 0;
        if (!(on || kind == 0x80 || kind == 0x90) || e.d1 > 127) continue;
        bool pad = false;                              // a pad's note does nothing else
        for (const auto& nt : scene_.input.notes)
            if (nt.note == e.d1 && inputMatches(nt.channel, nt.port, e)) { inputTrigger(nt, on, out); pad = true; }
        if (pad) continue;
        if (scene_.input.harmony.active) inputHarmony(e, on, t);
        for (int i = 0; i < nVoices_; ++i) {
            Voice& v = (*voices_)[static_cast<std::size_t>(i)];
            if (v.cfg.engine == EngineType::Live) liveNote(v, e, on, t);
        }
    }
    FixedVector<InputEvent, 256> rest;
    for (std::size_t i = n; i < inbox_.size(); ++i) rest.push_back(inbox_[i]);
    inbox_ = rest;
    now_ = saved;
}

// A played note: published to the graph (a held note, off at kNever, until its release), and
// sounded on the voice's output when it passes notes through.
void Engine::liveNote(Voice& v, const InputEvent& e, bool on, MusicalTime t) {
    const LiveConfig& lc = v.cfg.live;
    if (!inputMatches(lc.channel, lc.port, e) || e.d1 < lc.low || e.d1 > lc.high) return;
    for (std::size_t k = 0; k < v.liveHeld.size(); ++k) {   // its release (a repeated note-on also ends the one held)
        const Voice::LiveNote h = v.liveHeld[k];
        if (h.in != e.d1) continue;
        if (h.token) release(v, h.out, h.token, t);
        bus_.push_back({t, t, t, h.out, 0, static_cast<int8_t>(v.index), 0, kEvRelease});
        for (std::size_t j = k + 1; j < v.liveHeld.size(); ++j) v.liveHeld[j - 1] = v.liveHeld[j];
        v.liveHeld.pop_back();
        break;
    }
    if (!on || v.liveHeld.full()) return;
    modulate(v, t);
    int p = e.d1;
    if (lc.quantize == LiveConfig::Quantize::Scale) {
        uint16_t m = 0;
        for (int k = 0; k < v.ctx.scale.n; ++k) m = static_cast<uint16_t>(m | (1u << floorMod(v.ctx.tonic + v.ctx.scale.offset(k), 12)));
        p = snapTo(p, m);
    } else if (lc.quantize == LiveConfig::Quantize::Chord) {
        p = snapTo(p, chordPitchClasses(v.ctx).mask);
    }
    p += lc.transpose;
    if (p < 0 || p > 127) return;
    const int vel = clampv((lc.velocity >= 0 ? lc.velocity : e.d2) + v.cfg.velOffset, 1, 127);
    const uint8_t flags = v.liveHeld.empty() ? kEvPhraseStart : 0;   // a phrase begins after silence
    bus_.push_back({t, t, kNever, static_cast<int16_t>(p), static_cast<uint8_t>(vel), static_cast<int8_t>(v.index), 0, flags});
    for (auto tgt : mutateTargets_[static_cast<std::size_t>(v.index)]) mutReqs_.push_back(tgt);
    uint32_t tok = 0;
    if (lc.thru && !v.cfg.muted) {
        for (auto& h : v.liveHeld)                     // two keys quantised to one pitch: the newer takes it over
            if (h.out == p && h.token) { release(v, p, h.token, t); h.token = 0; }
        tok = schedule(v, p, vel, t, kNever);
    }
    v.liveHeld.push_back({e.d1, static_cast<uint8_t>(p), tok});
    v.prevPitch = p;
    ++v.eventCount;
}

// Harmony from the keyboard: each new note re-reads what is held. The result is chosen at the next
// quantise point; notes arriving just after a played chord sounded correct it at once.
void Engine::inputHarmony(const InputEvent& e, bool on, MusicalTime t) {
    const InputHarmonyConfig& ih = scene_.input.harmony;
    if (!inputMatches(ih.channel, ih.port, e) || e.d1 < ih.low || e.d1 > ih.high) return;
    uint64_t& w = inHeld_[static_cast<std::size_t>(e.d1 >> 6)];
    const uint64_t bit = 1ull << (e.d1 & 63);
    if (!on) { w &= ~bit; return; }
    w |= bit;
    PitchClassSet pcs;
    int bass = -1;
    for (int m = 0; m < 128; ++m)
        if ((inHeld_[static_cast<std::size_t>(m >> 6)] >> (m & 63)) & 1) { pcs.mask = static_cast<uint16_t>(pcs.mask | (1u << (m % 12))); if (bass < 0) bass = m % 12; }
    const HarmonicContext key = harmonyContext(HarmonyConfig{}, hstate_);
    const DetectedChord d = detectChord(pcs, bass, key);
    if (d.root < 0) return;
    MusicalTime at;
    if (inLastChord_ >= 0 && t - inLastChord_ < ih.gather) at = t;   // a late note of the chord that just sounded
    else if (ih.quantize == static_cast<int32_t>(HarmonyQuantize::Now)) at = t + ih.gather;
    else at = quantizeTime(ih.quantize);
    FixedVector<HarmonyAction, 16> keep;              // the newest reading replaces one still waiting
    for (const auto& a : hactions_) if (!a.fromInput) keep.push_back(a);
    hactions_ = keep;
    if (hactions_.full()) return;
    if (ih.mode == InputHarmonyConfig::Mode::Key) {
        int scale = hstate_.scaleIndex;
        if (ih.detectScale && d.third) {
            const int s = ScaleLibrary::builtin().indexOf(d.third == 3 ? "natural-minor" : "major");
            if (s >= 0) scale = s;
        }
        hactions_.push_back({at, CommandType::SetHarmony, d.root, scale, true});
    } else {
        hactions_.push_back({at, CommandType::HarmonySelect, packChordSymbol(d.symbol), ih.holdTimeline ? 1 : 0, true});
    }
}

int Engine::targetValue(InputTarget t, int arg) const {
    switch (t) {
        case InputTarget::Macro: return macros_[static_cast<std::size_t>(arg)];
        case InputTarget::HarmonyTension: return hstate_.tensionPermille < 0 ? scene_.harmony.tensionPermille : hstate_.tensionPermille;
        case InputTarget::Gravity: return std::max(0, sceneGravity());
        case InputTarget::Chromaticism: return sceneChromatic();
        case InputTarget::HarmonyRate: return sweepFromRate(hstate_.ratePermille);
        case InputTarget::TuringKnob: return voice(arg).mb.knob;
        case InputTarget::Hold: return 0;
    }
    return 0;
}

void Engine::setTarget(InputTarget t, int arg, int value) {
    switch (t) {
        case InputTarget::Macro:
            macros_[static_cast<std::size_t>(arg)] = clampv(value, 0, 1000); formFree_ = static_cast<uint16_t>(formFree_ | (1u << arg));
            autoHand(arg, macros_[static_cast<std::size_t>(arg)], now_);
            break;
        case InputTarget::HarmonyTension: hstate_.tensionPermille = clampv(value, 0, 1000); break;
        case InputTarget::Gravity: gravityLive_ = clampv(value, 0, 1000); break;
        case InputTarget::Chromaticism: chromaticLive_ = clampv(value, 0, 1000); break;
        case InputTarget::HarmonyRate: hstate_.ratePermille = rateFromSweep(value); break;
        case InputTarget::TuringKnob: {
            Voice& v = (*voices_)[static_cast<std::size_t>(arg)];
            v.cfg.turing.knob = v.mb.knob = clampv(value, -1000, 1000);
            break;
        }
        case InputTarget::Hold: break;
    }
}

void Engine::inputCc(const InputEvent& e) {
    const int ch = e.status & 15;
    if (learn_.active) {                               // bind this controller; it replaces what either had
        FixedVector<CcBinding, 32> keep;
        for (const auto& b : binds_)
            if (!(b.target == learn_.target && b.arg == learn_.arg) && !(b.cc == e.d1 && (b.channel < 0 || b.channel == ch) && (b.port < 0 || b.port == e.port)))
                keep.push_back(b);
        binds_ = keep;
        int lo = 0, hi = 1000;
        if (learn_.target == InputTarget::TuringKnob) lo = -1000;
        if (!binds_.full()) binds_.push_back({e.d1, static_cast<int8_t>(ch), static_cast<int8_t>(e.port), learn_.target, learn_.arg, lo, hi, true, false, INT32_MIN});
        learn_.active = false;
    }
    for (auto& b : binds_) {
        if (b.cc != e.d1 || (b.channel >= 0 && b.channel != ch) || (b.port >= 0 && b.port != e.port)) continue;
        if (b.target == InputTarget::Hold) {           // a pedal: down holds the chord, up lets the timeline go on
            const bool down = e.d2 >= 64, was = b.last != INT32_MIN && b.last >= 64;
            if (down != was && !hactions_.full()) hactions_.push_back({now_, down ? CommandType::HarmonyHold : CommandType::HarmonyResume, 0, 0});
            b.last = e.d2;
            continue;
        }
        const int x = b.lo + (b.hi - b.lo) * e.d2 / 127;
        if (!b.caught) {                               // soft takeover: wait until the controller meets the value
            const int cur = targetValue(b.target, b.arg);
            const int tol = std::max(1, std::abs(b.hi - b.lo) / 64);
            const bool crossed = b.last != INT32_MIN && ((b.last < cur) != (x < cur));
            b.last = x;
            if (std::abs(x - cur) > tol && !crossed) continue;
            b.caught = true;
        }
        b.last = x;
        setTarget(b.target, b.arg, x);
    }
}

void Engine::inputTrigger(const NoteTriggerConfig& n, bool on, OutBuffer& out) {
    const int32_t q = n.quantize;
    if (!on) {                                         // only a sustain pad acts on release
        if (n.action == InputAction::Sustain) apply(cmdHarmonyResume(HarmonyQuantize::Now), out);
        return;
    }
    switch (n.action) {
        case InputAction::Advance: apply({CommandType::HarmonyAdvance, -1, 0, 0, q}, out); break;
        case InputAction::Resolve: apply({CommandType::HarmonyResolve, -1, 0, 0, q}, out); break;
        case InputAction::Sustain: apply(cmdHarmonyHold(HarmonyQuantize::Now), out); break;
        case InputAction::Hold: {                      // a toggle: the state as it will be once what waits has run
            bool held = hstate_.hold;
            for (const auto& a : hactions_) {
                if (a.kind == CommandType::HarmonyHold) held = true;
                if (a.kind == CommandType::HarmonyResume) held = false;
            }
            apply({held ? CommandType::HarmonyResume : CommandType::HarmonyHold, -1, 0, 0, q}, out);
            break;
        }
        case InputAction::Mutate: apply({CommandType::MutateNow, static_cast<int8_t>(n.voice), 0, 0, 0}, out); break;
        case InputAction::Undo: apply({CommandType::Undo, static_cast<int8_t>(n.voice), 0, 0, 0}, out); break;
        case InputAction::Capture: apply({CommandType::Capture, static_cast<int8_t>(n.voice), 0, 0, 0}, out); break;
    }
}

void Engine::flushVoice(Voice& v, OutBuffer& out) {
    auto& dropped = flushDropped_;                    // members, not locals: 72 KB is too much for a real-time stack
    auto& offs = flushOffs_;
    dropped.clear(); offs.clear();
    for (std::size_t i = 0; i < heap_.size(); ++i) {
        const auto& e = heap_.at(i);
        if (e.voice == v.index && e.kind == 2) dropped.push_back(e.token);
    }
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
    for (const auto& n : v.liveHeld) owners_.releaseNow(v.cfg.port, v.cfg.channel, n.out, n.token, now_, static_cast<int8_t>(v.index), out);
    for (auto& n : v.liveHeld) n.token = 0;          // still held on the input: its note-off finds nothing to end
}

void Engine::stop(OutBuffer& out) {
    txComplete();
    heap_.clear();
    owners_.releaseAll(now_, out);
    for (int i = 0; i < nVoices_; ++i) {
        Voice& v = (*voices_)[static_cast<std::size_t>(i)];
        v.droneHeld.clear(); v.droneTokens.clear(); v.heldToken = 0;
        for (auto& n : v.liveHeld) n.token = 0;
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
    switch (c.type) {
        case CommandType::SetHarmony:
            if (c.b < 0 || c.b >= ScaleLibrary::builtin().size()) return;
            [[fallthrough]];
        case CommandType::HarmonyAdvance: case CommandType::HarmonySelect: case CommandType::HarmonyHold:
        case CommandType::HarmonyResume: case CommandType::HarmonyResolve:
            if (hactions_.size() < hactions_.capacity()) hactions_.push_back({quantizeTime(c.c), c.type, c.a, c.b});
            return;
        case CommandType::SetGravity: gravityLive_ = c.a < 0 ? -1 : clampv(c.a, 0, 1000); return;
        case CommandType::SetChromaticism: chromaticLive_ = c.a < 0 ? -1 : clampv(c.a, 0, 1000); return;
        case CommandType::SetTensionBudget: budgetLive_ = c.a < -1 ? -2 : (c.a < 0 ? -1 : clampv(c.a, 0, 1000)); return;
        case CommandType::HarmonyTension: hstate_.tensionPermille = c.a < 0 ? -1 : clampv(c.a, 0, 1000); return;
        case CommandType::HarmonyRate: hstate_.ratePermille = clampv(c.a, 125, 8000); return;
        case CommandType::SetResolution: {
            if (c.a == 1) { harmonicResLive_ = c.b < 0 ? -1 : clampv(c.b, 0, 1000); return; }
            if (c.a != 0 && c.a != 2) return;
            for (int i = 0; i < nVoices_; ++i) {
                if (c.voice >= 0 && i != c.voice) continue;
                resLive_[static_cast<std::size_t>(i)][c.a == 0 ? 0 : 1] = c.b < 0 ? -1 : clampv(c.b, 0, 1000);
                if (voices_) applyResolutionLive((*voices_)[static_cast<std::size_t>(i)]);
            }
            return;
        }
        case CommandType::FormGoto: {
            const int n = static_cast<int>(scene_.form.sections.size());
            if (!n || c.a >= n) return;
            if (c.a >= 0) formSec_ = c.a - 1;                  // formEnter moves on by one
            formEnded_ = false;
            const MusicalTime b = floorDiv(now_, barLen_) * barLen_;
            formNext_ = b == now_ ? now_ : b + barLen_;
            return;
        }
        case CommandType::SetMacro:
            if (c.a >= 0 && c.a < kMacroCount) {
                macros_[static_cast<std::size_t>(c.a)] = clampv(c.b, 0, 1000); formFree_ = static_cast<uint16_t>(formFree_ | (1u << c.a));
                autoHand(c.a, macros_[static_cast<std::size_t>(c.a)], now_);
            }
            return;
        case CommandType::MacroMod: {
            if (c.a < -1 || c.a >= kMacroCount) return;
            const int shape = c.b & 0xFF, depth = (c.b >> 8) - 1000;
            if (shape > static_cast<int>(ModShape::Smooth) || depth < -1000 || depth > 1000 || c.c < 0) return;
            MacroMod m;
            m.shape = static_cast<ModShape>(shape);
            m.period = c.c == 0 ? 0 : std::clamp<MusicalTime>(c.c * kMacroModUnit, kQuarter / 4, 4096 * barLen_);
            m.depthPermille = depth;
            for (int k = 0; k < kMacroCount; ++k)
                if (c.a < 0 || k == c.a) macroMod_[static_cast<std::size_t>(k)] = m;
            return;
        }
        case CommandType::AutoRecord: {
            if (c.a < -1 || c.a >= kMacroCount || c.b < 1 || c.b > 256) return;
            const MusicalTime b = floorDiv(now_, barLen_) * barLen_;
            for (int k = 0; k < kMacroCount; ++k) {
                if (c.a >= 0 && k != c.a) continue;
                AutoLaneRT& l = auto_[static_cast<std::size_t>(k)];
                if (l.state != AutoState::Armed && l.state != AutoState::Recording) l.before = l.state;
                l.state = AutoState::Armed;
                l.recT0 = b == now_ ? now_ : b + barLen_;
                l.recLen = barLen_ * c.b;
            }
            autoNext_ = now_;
            return;
        }
        case CommandType::AutoLane: {
            if (c.a < -1 || c.a >= kMacroCount) return;
            for (int k = 0; k < kMacroCount; ++k) {
                if (c.a >= 0 && k != c.a) continue;
                AutoLaneRT& l = auto_[static_cast<std::size_t>(k)];
                if (l.state == AutoState::Armed || l.state == AutoState::Recording) l.state = l.before;   // a recording is abandoned
                switch (static_cast<AutoOp>(c.b)) {
                    case AutoOp::Stop: if (l.state == AutoState::Playing) l.state = AutoState::Stopped; break;
                    case AutoOp::Play: if (l.state != AutoState::Empty) { l.state = AutoState::Playing; l.held = false; l.loop = -1; } break;
                    case AutoOp::Clear: l.pts.clear(); l.state = AutoState::Empty; l.held = false; break;
                }
            }
            autoNext_ = now_;
            return;
        }
        case CommandType::BeginTransition:
            if (next_ && txPhase_.load(std::memory_order_relaxed) == 0) {
                MusicalTime t0 = quantizeTime(tx_.quantize);
                if (tx_.alignBars > 0) { const MusicalTime g = barLen_ * tx_.alignBars; t0 = ceilDiv(now_, g) * g; }
                txT0_ = t0;
                txTs_ = t0 + barLen_ * (static_cast<int64_t>(tx_.bars) * tx_.switchPermille / 1000);
                txT1_ = t0 + barLen_ * tx_.bars;
                txPhase_.store(1, std::memory_order_release);
            }
            return;
        case CommandType::LearnCc: {
            const auto t = static_cast<InputTarget>(c.a);
            if (c.c == 1) { learn_.active = false; return; }
            if (c.a < 0 || c.a > static_cast<int>(InputTarget::Chromaticism)) return;
            if (t == InputTarget::Macro && (c.b < 0 || c.b >= kMacroCount)) return;
            if (t == InputTarget::TuringKnob && (c.b < 0 || c.b >= nVoices_ || voice(c.b).cfg.engine != EngineType::Turing)) return;
            learn_ = {true, t, static_cast<int8_t>(t == InputTarget::Macro || t == InputTarget::TuringKnob ? c.b : 0)};
            return;
        }
        case CommandType::ClearCc: {
            const auto t = static_cast<InputTarget>(c.a);
            const int8_t arg = static_cast<int8_t>(t == InputTarget::Macro || t == InputTarget::TuringKnob ? c.b : 0);
            FixedVector<CcBinding, 32> keep;
            for (const auto& b : binds_) if (b.target != t || b.arg != arg) keep.push_back(b);
            binds_ = keep;
            return;
        }
        default: break;
    }
    if (c.voice < 0 || c.voice >= nVoices_) return;
    Voice& v = (*voices_)[static_cast<std::size_t>(c.voice)];
    switch (c.type) {
        case CommandType::SetChordFollow:
            applyFollow(v.cfg, c.a);
            v.ctx = voiceContext(v.cfg);
            refreshHarmonyPattern(v);
            if (v.cfg.engine == EngineType::Drone || v.cfg.engine == EngineType::Chords) updateDrone(v, now_);
            break;
        case CommandType::MutateNow: ++v.pendingMutations; break;
        case CommandType::Undo: undoVoice(v); break;
        case CommandType::RestoreOriginal: restoreVoiceOriginal(v); break;
        case CommandType::SetMotifLock: v.cfg.motif.locked = c.a != 0; break;
        case CommandType::Markov: {
            if (v.cfg.engine != EngineType::Markov) break;
            switch (static_cast<MarkovOp>(c.a)) {
                case MarkovOp::Forget: { const MusicalTime seen = v.mkSeen; const bool l = v.mkListening; markovTrain(v); v.mkSeen = seen; v.mkListening = l; break; }
                case MarkovOp::Clear: v.mk.clear(); v.mkGen.reset(); v.mkHear.reset(); v.mkPend = TakeNote{}; v.mkPend.len = -2; break;
                case MarkovOp::Learn:
                    if (c.b >= 0 && c.b < nVoices_ && c.b != v.index)
                        markovHear(v, (*voices_)[static_cast<std::size_t>(c.b)], now_ - barLen_ * std::clamp(c.c, 1, 64), now_, false);
                    break;
                case MarkovOp::Listen:
                    if (v.cfg.markov.learnFrom < 0) break;
                    if (c.b && !v.mkListening) { v.mkSeen = now_ - 1; v.mkHear.reset(); v.mkPend = TakeNote{}; v.mkPend.len = -2; }
                    v.mkListening = c.b != 0;
                    break;
            }
            break;
        }
        case CommandType::RecordPattern: {
            // Only voices that play a stored pattern take a recording (the others rebuild theirs).
            const EngineType et = v.cfg.engine;
            if (!(et == EngineType::Steps || et == EngineType::Euclidean || (et == EngineType::Turing && v.cfg.turing.extended))) break;
            const Voice& src = c.a < 0 || c.a >= nVoices_ ? v : (*voices_)[static_cast<std::size_t>(c.a)];
            const MusicalTime b = floorDiv(now_, barLen_) * barLen_, period = barLen_ * std::clamp(c.b, 1, 64);
            static FixedVector<TakeNote, kMaxTake> notes;         // real-time thread only: no allocation
            notes.clear();
            if (&src == &v && v.takePlaying && v.takePeriod > 0) {   // the voice is playing a take: record that
                for (const auto& n : v.take) { TakeNote x = n; x.on += b - v.takePeriod; notes.push_back(x); }
                recordPatternWindow(v, notes, b - v.takePeriod, b);
                v.takePlaying = false;
            } else {
                for (std::size_t i = 0; i < src.heard.size(); ++i) notes.push_back(src.heard[i]);
                recordPatternWindow(v, notes, b - period, b);
            }
            v.nextVoiceTime = v.clock.voiceTime(b + (now_ == b ? 0 : barLen_));   // starts at the next bar line
            break;
        }
        case CommandType::OrnamentCommit: {
            // Commit: the ornament (or its absence) last heard at each step is written into the pattern.
            // Free: written ornaments are removed. Either way the pattern before is kept as a snapshot.
            v.mem.capture();
            Pattern& p = v.mem.currentMutable();
            for (int i = 0; i < p.pitch.length; ++i) {
                if (p.pitch.isLocked(i)) continue;
                WrittenOrn& w = p.pitch.at(i).orn;
                if (c.a) { if (v.ornHeard[static_cast<std::size_t>(i)].state != 0) w = v.ornHeard[static_cast<std::size_t>(i)]; }
                else w = WrittenOrn{};
            }
            break;
        }
        case CommandType::Capture: v.mem.capture(); break;
        case CommandType::Vary: case CommandType::VaryMemory: {
            const bool mem = c.type == CommandType::VaryMemory;
            const auto op = static_cast<VaryMemOp>(c.a);
            if (mem && (op == VaryMemOp::Store || op == VaryMemOp::Promote || op == VaryMemOp::Freeze || op == VaryMemOp::Cancel)) {
                varyMemory(v, op, c.b);                         // store, promote, freeze, cancel: at once
                break;
            }
            if (!voiceVaries(v)) break;
            const VaryWhen w = mem ? static_cast<VaryWhen>(clampv(c.c, 0, 4)) : unpackVaryWhen(c.a);
            VarState& s = v.var;                                // a newer request replaces one still waiting
            s.pending = true; s.pendingMem = mem;
            s.pendingA = c.a; s.pendingB = c.b;
            s.pendingCycle = w == VaryWhen::Cycle;
            s.pendingAt = 0;
            switch (w) {
                case VaryWhen::Step: s.pendingAt = quantizeTime(static_cast<int32_t>(HarmonyQuantize::Now)); break;
                case VaryWhen::Beat: s.pendingAt = quantizeTime(static_cast<int32_t>(HarmonyQuantize::Beat)); break;
                case VaryWhen::Bar: s.pendingAt = quantizeTime(static_cast<int32_t>(HarmonyQuantize::Bar)); break;
                case VaryWhen::Phrase: s.pendingAt = quantizeTime(static_cast<int32_t>(HarmonyQuantize::Phrase)); break;
                case VaryWhen::Cycle: s.pendingAt = kNever; break;
            }
            break;
        }
        case CommandType::PhaseControl:
            phaseControl(v, static_cast<PhaseOp>(clampv(c.a, 0, static_cast<int32_t>(PhaseOp::Target))), c.b, now_);
            break;
        case CommandType::Take: {
            if (c.a == 0) { v.takePlaying = false; break; }
            const MusicalTime bar = barLen_;
            const MusicalTime b = floorDiv(now_, bar) * bar;               // the bar line at or before now
            const MusicalTime begin = b + (now_ == b ? 0 : bar);           // the take plays from the next bar line
            if (c.a > 0) {
                const MusicalTime period = bar * std::min(c.a, 64), w0 = b - period, tol = kQuarter / 8;
                v.take.clear();
                for (std::size_t i = 0; i < v.heard.size() && !v.take.full(); ++i) {
                    TakeNote n = v.heard[i];
                    if (n.on < w0 - tol || n.on >= b - tol) continue;          // humanised notes a little early still belong
                    if (n.len < 0) n.len = std::max<MusicalTime>(kTick, b - n.on);   // still held: up to the end of the take
                    n.on -= w0; n.token = 0;
                    v.take.push_back(n);
                }
                for (std::size_t i = 1; i < v.take.size(); ++i)            // in onset order (stable, no allocation)
                    for (std::size_t j = i; j > 0 && v.take[j - 1].on > v.take[j].on; --j) std::swap(v.take[j - 1], v.take[j]);
                v.takePeriod = period;
            }
            if (v.takePeriod <= 0) break;
            v.takeStart = begin; v.takeCycle = 0; v.takeNext = 0; v.takePlaying = true;
            break;
        }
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
        case CommandType::SetVoicePerf:                // the base the modulation works on, and the value now
            switch (static_cast<VoicePerf>(c.a)) {
                case VoicePerf::Density: v.cfg.densityPermille = v.mb.density = clampv(c.b, 0, 2000); break;
                case VoicePerf::Octave: v.cfg.octave = v.mb.octave = clampv(c.b, -3, 3); break;
                case VoicePerf::Velocity: v.cfg.velOffset = v.mb.velOffset = clampv(c.b, -64, 64); break;
                case VoicePerf::Length: v.cfg.gateScale = v.mb.gateScale = clampv(c.b, 100, 2000); break;
                case VoicePerf::Gate: v.cfg.noteGate = c.b <= 0 ? 0 : clampv(c.b, 50, 1500); break;
                case VoicePerf::Swing: v.cfg.swingPermille = v.mb.swing = clampv(c.b, 500, 750); break;
                case VoicePerf::Channel: {
                    const auto ch = static_cast<uint8_t>(clampv(c.b, 0, 15));
                    if (ch == v.cfg.channel) break;
                    flushVoice(v, out);                  // what sounds ends on the channel it began on
                    v.cfg.channel = ch;
                    if (static_cast<std::size_t>(v.index) < scene_.voices.size()) scene_.voices[static_cast<std::size_t>(v.index)].channel = ch;
                    for (auto& l : cc_) if (l.voice == v.index) l.channel = ch;   // its controller lanes follow it
                    for (auto& l : scene_.cc) if (l.voice == v.index) l.channel = ch;
                    break;
                }
            }
            break;
        case CommandType::SetTuringKnob: v.cfg.turing.knob = v.mb.knob = clampv(c.a, -1000, 1000); break;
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
