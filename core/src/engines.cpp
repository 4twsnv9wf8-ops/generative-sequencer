// Layer sources and the tintinnabuli rule (ARCHITECTURE §7, §8).
#include <algorithm>
#include <climits>
#include "genseq/voice.hpp"

namespace genseq {

const char* toString(EngineType t) {
    switch (t) {
        case EngineType::Steps: return "steps";
        case EngineType::Turing: return "turing";
        case EngineType::Euclidean: return "euclidean";
        case EngineType::Drone: return "drone";
        case EngineType::TintMelody: return "tintinnabuli-melody";
        case EngineType::Tintinnabuli: return "tintinnabuli";
    }
    return "steps";
}
bool parseEngineType(std::string_view s, EngineType& out) {
    for (int i = 0; i <= static_cast<int>(EngineType::Tintinnabuli); ++i) {
        auto t = static_cast<EngineType>(i);
        if (s == toString(t)) { out = t; return true; }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Bjorklund's algorithm with fixed storage. Canonical output matches Toussaint
// (2005), e.g. E(3,8) = x..x..x., E(5,8) = x.xx.xx.
void euclidPattern(int k, int n, int rotation, FixedVector<uint8_t, kMaxSteps>& out) {
    out.clear();
    n = clampv(n, 1, kMaxSteps);
    k = clampv(k, 0, n);
    using Group = FixedVector<uint8_t, kMaxSteps>;
    static thread_local std::array<Group, kMaxSteps> a, b, na;   // no heap; reused
    int na_ = 0, nb = 0;
    for (int i = 0; i < k; ++i) { a[static_cast<std::size_t>(na_)].clear(); a[static_cast<std::size_t>(na_++)].push_back(1); }
    for (int i = 0; i < n - k; ++i) { b[static_cast<std::size_t>(nb)].clear(); b[static_cast<std::size_t>(nb++)].push_back(0); }
    if (k > 0 && k < n) {
        bool firstPass = true;     // always distribute once (gives Toussaint's E(3,4) = x.xx)
        while (nb > 1 || (firstPass && nb == 1 && na_ > 1)) {
            firstPass = false;
            int m = std::min(na_, nb);
            for (int i = 0; i < m; ++i) {
                na[static_cast<std::size_t>(i)] = a[static_cast<std::size_t>(i)];
                for (auto x : b[static_cast<std::size_t>(i)]) na[static_cast<std::size_t>(i)].push_back(x);
            }
            int remCount;
            if (na_ > m) { remCount = na_ - m; for (int i = 0; i < remCount; ++i) b[static_cast<std::size_t>(i)] = a[static_cast<std::size_t>(m + i)]; }
            else { remCount = nb - m; for (int i = 0; i < remCount; ++i) b[static_cast<std::size_t>(i)] = b[static_cast<std::size_t>(m + i)]; }
            for (int i = 0; i < m; ++i) a[static_cast<std::size_t>(i)] = na[static_cast<std::size_t>(i)];
            na_ = m; nb = remCount;
        }
    }
    FixedVector<uint8_t, kMaxSteps> seq;
    for (int i = 0; i < na_; ++i) for (auto x : a[static_cast<std::size_t>(i)]) seq.push_back(x);
    for (int i = 0; i < nb; ++i) for (auto x : b[static_cast<std::size_t>(i)]) seq.push_back(x);
    int len = static_cast<int>(seq.size());
    for (int i = 0; i < len; ++i) out.push_back(seq[static_cast<std::size_t>(floorMod(i - rotation, len))]);
}

// ---------------------------------------------------------------------------
int tintinnabuliPitch(int m, PitchClassSet triad, int position, bool allowUnison) {
    if (position == 0) return m;
    int need = position > 0 ? position : -position;
    if (position > 0) {
        for (int p = allowUnison ? m : m + 1; p <= 127; ++p)
            if (triad.has(p) && --need == 0) return p;
    } else {
        for (int p = allowUnison ? m : m - 1; p >= 0; --p)
            if (triad.has(p) && --need == 0) return p;
    }
    return -1;
}

int applyRegisterPolicy(int m, PitchClassSet triad, int position, bool allowUnison, RegisterPolicy p,
                        int low, int high, bool extended) {
    int t = tintinnabuliPitch(m, triad, position, allowUnison);
    if (t < 0) return -1;
    if (t >= low && t <= high) return t;
    switch (p) {
        case RegisterPolicy::KeepPosition: return t;
        case RegisterPolicy::Rest: return -1;
        case RegisterPolicy::ReflectPosition: {
            int r = tintinnabuliPitch(m, triad, -position, allowUnison);
            return (r >= low && r <= high) ? r : -1;
        }
        case RegisterPolicy::OctaveFold: {
            if (!extended) return t;                 // not permitted in traditional mode
            while (t > high && t - 12 >= 0) t -= 12;
            while (t < low && t + 12 <= 127) t += 12;
            return t;
        }
    }
    return t;
}

// ---------------------------------------------------------------------------
void seedVoiceStreams(Voice& v, uint64_t seed) {
    VoiceUuid u = v.cfg.uuid;
    v.rGen = Rng(seed, streamId(u, "generate"));
    v.rMutWhen = Rng(seed, streamId(u, "mutation/when"));
    v.rMutWhat = Rng(seed, streamId(u, "mutation/what"));
    v.rProb = Rng(seed, streamId(u, "probability"));
    v.rTuring = Rng(seed, streamId(u, "turing/feedback"));
}

namespace {

void fillDefaults(Pattern& p, const VoiceConfig& c) {
    p.velocity.length = 1; p.velocity.at(0).value = static_cast<uint8_t>((c.velLow + c.velHigh) / 2);
    p.artic.length = 1; p.artic.at(0).gatePermille = static_cast<uint16_t>(c.gatePermille);
    p.prob.length = 1; p.prob.at(0).threshold = kProbOne;
}

void applyExplicit(Pattern& p, const ExplicitLayers& e) {
    if (e.hasPitch && !e.pitch.empty()) {
        p.pitch.length = static_cast<uint16_t>(e.pitch.size());
        for (std::size_t i = 0; i < e.pitch.size(); ++i) p.pitch.steps[i] = e.pitch[i];
    }
    if (e.hasRhythm && !e.rhythm.empty()) {
        p.rhythm.length = static_cast<uint16_t>(e.rhythm.size());
        for (std::size_t i = 0; i < e.rhythm.size(); ++i) p.rhythm.steps[i] = e.rhythm[i];
    }
    if (e.hasVelocity && !e.velocity.empty()) {
        p.velocity.length = static_cast<uint16_t>(e.velocity.size());
        for (std::size_t i = 0; i < e.velocity.size(); ++i) p.velocity.steps[i].value = e.velocity[i];
    }
    if (e.hasGate && !e.gate.empty()) {
        p.artic.length = static_cast<uint16_t>(e.gate.size());
        for (std::size_t i = 0; i < e.gate.size(); ++i) p.artic.steps[i].gatePermille = e.gate[i];
    }
}

void generateVelocityWalk(Pattern& p, const VoiceConfig& c, int len, Rng& r) {
    p.velocity.length = static_cast<uint16_t>(clampv(len, 1, kMaxSteps));
    int v = (c.velLow + c.velHigh) / 2;
    for (int i = 0; i < p.velocity.length; ++i) {
        v = clampv(v + r.range(-8, 8), c.velLow, c.velHigh);
        p.velocity.at(i).value = static_cast<uint8_t>(v);
    }
}
void generateGates(Pattern& p, const VoiceConfig& c, int len, Rng& r) {
    p.artic.length = static_cast<uint16_t>(clampv(len, 1, kMaxSteps));
    for (int i = 0; i < p.artic.length; ++i) {
        int g = c.gatePermille + (c.gateVariation > 0 ? r.range(-c.gateVariation, c.gateVariation) : 0);
        p.artic.at(i).gatePermille = static_cast<uint16_t>(clampv(g, 20, 2000));
    }
}
void generatePitchSeq(Pattern& p, const Voice& v, int len, Rng& r) {
    p.pitch.length = static_cast<uint16_t>(clampv(len, 1, kMaxSteps));
    int prev = -1, since = 0;
    for (int i = 0; i < p.pitch.length; ++i) {
        PitchRef ref = choosePitch(v.ctx, v.cfg.registerBase, v.cfg.weights, v.cfg.constraints, prev, since, r);
        p.pitch.at(i).notes.clear();
        p.pitch.at(i).notes.push_back(ref);
        prev = realizeIn(ref, v.ctx, v.cfg.registerBase);
        since = floorMod(ref.degree, v.ctx.scale.n) == 0 ? 0 : since + 1;
    }
}

// Shift-register → (pitch, gate) mapping.
struct TuringOut { int16_t degree; bool trigger; };
TuringOut turingMap(const Voice& v, uint64_t reg) {
    const auto& t = v.cfg.turing;
    int len = clampv(t.length, 2, 64);
    auto bit = [&](int i) -> uint64_t { return (reg >> (i % len)) & 1ull; };
    int pb = clampv(t.pitchBits, 1, 16);
    uint64_t value = 0;
    for (int i = 0; i < pb; ++i) value |= bit(i) << i;
    FixedVector<int16_t, 128> degs;
    FixedVector<uint32_t, 128> ws;
    for (int p = std::max(0, v.cfg.constraints.low); p <= std::min(127, v.cfg.constraints.high); ++p) {
        int d = degreeOfPitch(p, v.ctx, v.cfg.registerBase);
        if (d == INT16_MIN) continue;
        degs.push_back(static_cast<int16_t>(d));
        ws.push_back(v.cfg.weights[static_cast<std::size_t>(floorMod(d, v.ctx.scale.n))]);
    }
    TuringOut o{0, true};
    if (!degs.empty()) {
        if (t.weighted) {
            uint64_t total = 0;
            for (auto w : ws) total += w;
            if (total == 0) { o.degree = degs[0]; }
            else {
                uint64_t target = (value * total) >> pb;
                std::size_t i = 0;
                for (; i < ws.size(); ++i) { if (target < ws[i]) break; target -= ws[i]; }
                o.degree = degs[std::min(i, degs.size() - 1)];
            }
        } else {
            o.degree = degs[static_cast<std::size_t>((value * degs.size()) >> pb)];
        }
    }
    int g = static_cast<int>(bit(8) | (bit(9) << 1) | (bit(10) << 2));
    o.trigger = g < clampv(t.density, 0, 8);
    return o;
}

uint64_t turingShift(uint64_t reg, int len, bool flip) {
    uint64_t mask = len >= 64 ? ~0ull : ((1ull << len) - 1);
    uint64_t out = (reg >> (len - 1)) & 1ull;
    uint64_t fb = out ^ (flip ? 1ull : 0ull);
    return ((reg << 1) | fb) & mask;
}

Prob turingFlipProb(int knob) {
    // knob +1000 → 0 (locked); 0 → ½ (random); −1000 → 1 (locked, inverted: period 2·len)
    int permille = (1000 - clampv(knob, -1000, 1000)) / 2;
    return probFromPermille(permille);
}

void writeTuringStep(Pattern& p, int idx, const TuringOut& o) {
    p.pitch.at(idx) = PitchStep::single(o.degree);
    p.rhythm.at(idx).type = o.trigger ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest;
    p.rhythm.at(idx).duration = 1;
}

} // namespace

void generatePattern(Voice& v, MusicalTime barLen) {
    const VoiceConfig& c = v.cfg;
    Pattern p;
    p.authored = v.ctx;
    fillDefaults(p, c);
    p.pitch.advance = AdvanceMode::PerTrigger;
    p.velocity.advance = p.artic.advance = p.prob.advance = AdvanceMode::PerStep;
    switch (c.engine) {
        case EngineType::Steps: {
            generatePitchSeq(p, v, c.steps.pitchLen, v.rGen);
            p.rhythm.length = static_cast<uint16_t>(clampv(c.steps.rhythmLen, 1, kMaxSteps));
            Prob dens = probFromPermille(c.steps.densityPermille);
            for (int i = 0; i < p.rhythm.length; ++i) {
                bool trig = v.rGen.chance(dens) || (i == 0 && c.steps.anchorFirst);
                p.rhythm.at(i) = {trig ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, 1};
            }
            generateVelocityWalk(p, c, c.steps.velLen, v.rGen);
            generateGates(p, c, c.steps.articLen, v.rGen);
            break;
        }
        case EngineType::Turing: {
            int len = clampv(c.turing.length, 2, 64);
            uint64_t mask = len >= 64 ? ~0ull : ((1ull << len) - 1);
            v.reg = (c.turing.initial ? c.turing.initial : v.rGen.next()) & mask;
            v.regInitial = v.reg;
            v.flips.clear();
            p.pitch.length = p.rhythm.length = static_cast<uint16_t>(len);
            p.pitch.advance = AdvanceMode::PerStep;
            // Preview: what the register plays if left locked.
            bool invert = c.turing.knob <= -1000;
            uint64_t r = v.reg;
            for (int i = 0; i < len; ++i) {
                r = turingShift(r, len, invert);
                writeTuringStep(p, i, turingMap(v, r));
            }
            generateGates(p, c, 1, v.rGen);
            break;
        }
        case EngineType::Euclidean: {
            FixedVector<uint8_t, kMaxSteps> e, acc;
            euclidPattern(c.euclid.pulses, c.euclid.steps, c.euclid.rotation, e);
            euclidPattern(c.euclid.accentPulses, std::max(1, c.euclid.pulses), c.euclid.accentRotation, acc);
            p.rhythm.length = static_cast<uint16_t>(e.size());
            p.velocity.length = p.rhythm.length;
            int onset = 0;
            int base = (c.velLow + c.velHigh) / 2;
            for (int i = 0; i < p.rhythm.length; ++i) {
                bool on = e[static_cast<std::size_t>(i)];
                p.rhythm.at(i) = {on ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, 1};
                bool accent = on && c.euclid.accentPulses > 0 && onset < static_cast<int>(acc.size()) && acc[static_cast<std::size_t>(onset)];
                p.velocity.at(i) = {static_cast<uint8_t>(clampv(base + (accent ? c.euclid.accentBoost : 0), 1, 127)), accent};
                if (on) ++onset;
            }
            if (c.euclid.pitchLen <= 1) { p.pitch.length = 1; p.pitch.at(0) = PitchStep::single(c.euclid.degree); }
            else generatePitchSeq(p, v, c.euclid.pitchLen, v.rGen);
            break;
        }
        case EngineType::Drone: {
            PitchStep s;
            auto add = [&](int d) { PitchRef r; r.degree = static_cast<int16_t>(d); s.notes.push_back(r); };
            DegreeFunctions f = locateFunctions(v.ctx.scale);
            switch (c.drone.mode) {
                case DroneConfig::Mode::Tonic: add(0); break;
                case DroneConfig::Mode::TonicFifth: add(0); add(f.fifth >= 0 ? f.fifth : 0); break;
                case DroneConfig::Mode::Triad: add(0); add(2); add(4); break;
                case DroneConfig::Mode::Pedal: for (auto d : c.drone.pedal) add(d); if (s.notes.empty()) add(0); break;
            }
            p.pitch.length = 1; p.pitch.at(0) = s;
            p.rhythm.length = 1;
            int stepsPerBar = static_cast<int>(std::max<MusicalTime>(1, barLen / c.stepLen));
            p.rhythm.at(0) = {RhythmStep::Type::Trigger, static_cast<uint16_t>(c.drone.retriggerBars > 0 ? clampv(c.drone.retriggerBars * stepsPerBar, 1, 65535) : 0)};
            p.artic.at(0).gatePermille = 1000;
            break;
        }
        case EngineType::TintMelody: {
            const auto& m = c.melody;
            FixedVector<int16_t, kMaxSteps> seq;
            if (m.mode == TintMelodyConfig::Mode::Sequence) {
                seq = m.sequence;
            } else {
                FixedVector<uint8_t, 64> phrases = m.phraseLengths;
                if (phrases.empty()) for (int i = 1; i <= 7; ++i) phrases.push_back(static_cast<uint8_t>(i));
                int dir = m.direction >= 0 ? 1 : -1;
                for (auto len : phrases) {
                    switch (m.mode) {
                        case TintMelodyConfig::Mode::Expand:
                            for (int s = 1; s <= len; ++s) seq.push_back(static_cast<int16_t>(m.center + dir * s));
                            if (m.returnToCenter) seq.push_back(static_cast<int16_t>(m.center));
                            break;
                        case TintMelodyConfig::Mode::Ascend:
                            for (int s = 0; s < len; ++s) seq.push_back(static_cast<int16_t>(m.center + s));
                            break;
                        case TintMelodyConfig::Mode::Descend:
                            for (int s = 0; s < len; ++s) seq.push_back(static_cast<int16_t>(m.center - s));
                            break;
                        case TintMelodyConfig::Mode::Toward:
                            for (int s = len; s >= 1; --s) seq.push_back(static_cast<int16_t>(m.center + dir * s));
                            seq.push_back(static_cast<int16_t>(m.center));
                            break;
                        case TintMelodyConfig::Mode::Sequence: break;
                    }
                    if (m.alternate) dir = -dir;
                }
            }
            if (seq.empty()) seq.push_back(static_cast<int16_t>(m.center));
            p.pitch.length = static_cast<uint16_t>(seq.size());
            for (std::size_t i = 0; i < seq.size(); ++i) p.pitch.steps[i] = PitchStep::single(seq[i]);
            p.rhythm.length = 1; p.rhythm.at(0) = {RhythmStep::Type::Trigger, 1};
            break;
        }
        case EngineType::Tintinnabuli:
            break;   // a transformer: no own pattern beyond defaults
    }
    applyExplicit(p, c.explicitLayers);
    v.mem.establish(p);
}

void turingClock(Voice& v) {
    int len = clampv(v.cfg.turing.length, 2, 64);
    Prob pf = turingFlipProb(v.cfg.turing.knob);
    bool flip = v.rTuring.chance(pf);                 // one draw per clock, always
    int idx = v.rpos % len;
    // Bit lock (register level): the bit entering at this cycle position never flips,
    // except for the deterministic Möbius inversion at knob −1.
    if ((v.cfg.turing.bitLocks >> idx) & 1ull) flip = (pf == kProbOne);
    if (flip && pf != 0 && pf != kProbOne) v.flips.push({v.stepIndex, -1});   // inserted at bit 0 after this shift
    v.reg = turingShift(v.reg, len, flip);
    // Step lock (pattern level): a locked step keeps its note / gate while the register evolves.
    Pattern& p = v.mem.currentMutable();
    TuringOut o = turingMap(v, v.reg);
    if (!p.pitch.isLocked(idx)) p.pitch.at(idx) = PitchStep::single(o.degree);
    if (!p.rhythm.isLocked(idx)) { p.rhythm.at(idx).type = o.trigger ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest; p.rhythm.at(idx).duration = 1; }
}

void turingRotate(Voice& v, int k) {
    int len = clampv(v.cfg.turing.length, 2, 64);
    uint64_t mask = len >= 64 ? ~0ull : ((1ull << len) - 1);
    k = floorMod(k, len);
    if (k) v.reg = ((v.reg << k) | (v.reg >> (len - k))) & mask;
}
void turingInvert(Voice& v) {
    int len = clampv(v.cfg.turing.length, 2, 64);
    uint64_t mask = len >= 64 ? ~0ull : ((1ull << len) - 1);
    v.reg = ~v.reg & mask;
}

// ---------------------------------------------------------------------------
namespace {

int pickUnlocked(const Pattern& p, LayerKind k, bool needNotes, bool skipFirst, Rng& r) {
    FixedVector<int, kMaxSteps> idx;
    int len = layerLength(p, k);
    for (int i = skipFirst ? 1 : 0; i < len; ++i) {
        if (stepLocked(p, k, i)) continue;
        if (needNotes && p.pitch.at(i).notes.empty()) continue;
        idx.push_back(i);
    }
    if (idx.empty()) { r.next(); return -1; }
    return idx[static_cast<std::size_t>(r.below(idx.size()))];
}

bool mutatePitch(Voice& v, bool octave) {
    const Pattern& p = v.mem.current();
    int i = pickUnlocked(p, LayerKind::Pitch, true, false, v.rMutWhat);
    if (i < 0) return false;
    StepValue sv = readStep(p, LayerKind::Pitch, i);
    PitchRef& ref = sv.p.notes[0];
    if (ref.kind != PitchRef::Kind::ScaleDegree) return false;
    int n = v.ctx.scale.n, d = ref.degree;
    auto inRange = [&](int deg) {
        PitchRef x = ref; x.degree = static_cast<int16_t>(deg);
        int m = realizeIn(x, p.authored, v.cfg.registerBase);
        return m >= v.cfg.constraints.low && m <= v.cfg.constraints.high;
    };
    int nd = d;
    if (octave) {
        bool up = inRange(d + n), dn = inRange(d - n);
        bool goUp = up && dn ? v.rMutWhat.below(2) == 0 : up;
        if (!up && !dn) return false;
        nd = goUp ? d + n : d - n;
    } else {
        FixedVector<int, 64> cand; FixedVector<uint32_t, 64> w;
        int mag = clampv(v.cfg.mutation.magnitude, 1, 24);
        for (int k = -mag; k <= mag; ++k) {
            if (k == 0 || !inRange(d + k)) continue;
            cand.push_back(d + k);
            uint32_t base = v.cfg.weights[static_cast<std::size_t>(floorMod(d + k, n))];
            w.push_back(base * 1000u / static_cast<uint32_t>(k < 0 ? -k : k));
        }
        int c = v.rMutWhat.weighted(w.span());
        if (c < 0) return false;
        nd = cand[static_cast<std::size_t>(c)];
    }
    ref.degree = static_cast<int16_t>(nd);
    v.mem.change(LayerKind::Pitch, i, sv);
    return true;
}

bool mutateRhythm(Voice& v) {
    const Pattern& p = v.mem.current();
    bool skipFirst = v.cfg.engine == EngineType::Steps && v.cfg.steps.anchorFirst;
    int i = pickUnlocked(p, LayerKind::Rhythm, false, skipFirst, v.rMutWhat);
    if (i < 0) return false;
    StepValue sv = readStep(p, LayerKind::Rhythm, i);
    sv.r.type = sv.r.type == RhythmStep::Type::Trigger ? RhythmStep::Type::Rest : RhythmStep::Type::Trigger;
    v.mem.change(LayerKind::Rhythm, i, sv);
    return true;
}

bool mutateVelocity(Voice& v) {
    const Pattern& p = v.mem.current();
    int i = pickUnlocked(p, LayerKind::Velocity, false, false, v.rMutWhat);
    if (i < 0) return false;
    StepValue sv = readStep(p, LayerKind::Velocity, i);
    int delta = v.rMutWhat.range(4, 16) * (v.rMutWhat.below(2) ? 1 : -1);
    sv.v.value = static_cast<uint8_t>(clampv(static_cast<int>(sv.v.value) + delta, v.cfg.velLow, v.cfg.velHigh));
    v.mem.change(LayerKind::Velocity, i, sv);
    return true;
}

} // namespace

bool mutateVoice(Voice& v) {
    const VoiceConfig& c = v.cfg;
    if (c.engine == EngineType::Drone || c.engine == EngineType::Tintinnabuli) return false;
    if (c.engine == EngineType::Turing && !c.turing.extended) {
        int len = clampv(c.turing.length, 2, 64);
        int bit = static_cast<int>(v.rMutWhat.below(static_cast<uint64_t>(len)));
        v.reg ^= 1ull << bit;
        v.flips.push({v.stepIndex, bit});
        return true;
    }
    bool any = false;
    for (int n = 0; n < std::max(1, c.mutation.count); ++n) {
        const Pattern& p = v.mem.current();
        std::array<uint32_t, 4> w = {
            p.pitch.locked ? 0u : c.mutation.wPitch,
            p.pitch.locked ? 0u : c.mutation.wOctave,
            (p.rhythm.locked || c.engine == EngineType::Euclidean) ? 0u : c.mutation.wRhythm,
            p.velocity.locked ? 0u : c.mutation.wVelocity};
        int kind = v.rMutWhat.weighted(w);
        bool ch = false;
        switch (kind) {
            case 0: ch = mutatePitch(v, false); break;
            case 1: ch = mutatePitch(v, true); break;
            case 2: ch = mutateRhythm(v); break;
            case 3: ch = mutateVelocity(v); break;
            default: break;
        }
        any |= ch;
    }
    return v.mem.commit() && any;
}

bool undoVoice(Voice& v) {
    if (v.cfg.engine == EngineType::Turing && !v.cfg.turing.extended) {
        TuringFlip f;
        int len = clampv(v.cfg.turing.length, 2, 64);
        // A flip recorded at step s for bit b sits at bit (b + shifts since s) now.
        if (!v.flips.pop_back(f)) return false;
        int64_t shifts = v.stepIndex - f.step;
        int pos = static_cast<int>(floorMod(static_cast<int>((f.bit + shifts) % len), len));
        v.reg ^= 1ull << pos;
        return true;
    }
    return v.mem.undo();
}

void restoreVoiceOriginal(Voice& v) {
    if (v.cfg.engine == EngineType::Turing && !v.cfg.turing.extended) {
        v.reg = v.regInitial;
        v.flips.clear();
        return;
    }
    v.mem.restoreOriginal();
}

} // namespace genseq
