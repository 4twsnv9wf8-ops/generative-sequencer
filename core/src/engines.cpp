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
int tintinnabuliRank(int m, PitchClassSet triad, int position, bool allowUnison, bool excludeOctaves) {
    if (position == 0) return m;
    if (triad.mask == 0) return kNoTPitch;
    const int mpc = floorMod(m, 12);
    if (excludeOctaves && triad.mask == (1u << mpc)) return kNoTPitch;   // only m's own pitch class: nothing to count
    int need = position > 0 ? position : -position;
    const int step = position > 0 ? 1 : -1;
    // Each octave holds at least one countable member, so this ends within 12·need steps.
    for (int p = allowUnison ? m : m + step;; p += step) {
        if (!triad.has(p)) continue;
        if (excludeOctaves && p != m && floorMod(p, 12) == mpc) continue;
        if (--need == 0) return p;
    }
}

int tintinnabuliPitch(int m, PitchClassSet triad, int position, bool allowUnison) {
    int t = tintinnabuliRank(m, triad, position, allowUnison);
    return (t >= 0 && t <= 127) ? t : -1;
}

int tintinnabuliStep(int m, int prevT, PitchClassSet triad, int p) {
    if (triad.mask == 0) return kNoTPitch;
    if (prevT == kNoTPitch) return tintinnabuliRank(m, triad, p, false);
    // Algo Pärt, StepProcess: for p ≥ 0 prefer the triad note below the previous one if it
    // is still at least in position p above m, otherwise take the one above; mirrored for p < 0.
    if (p >= 0) {
        int down = tintinnabuliRank(prevT, triad, -1, false);
        return down >= tintinnabuliRank(m, triad, p, false) ? down : tintinnabuliRank(prevT, triad, 1, false);
    }
    int up = tintinnabuliRank(prevT, triad, 1, false);
    return up <= tintinnabuliRank(m, triad, p, false) ? up : tintinnabuliRank(prevT, triad, -1, false);
}

namespace {
int shiftAndCheck(int m, int t, const TintRule& r) {
    if (t == kNoTPitch) return kNoTPitch;
    t += 12 * r.octaveShift;
    if (r.octaves == OctavePolicy::Rest && floorMod(t, 12) == floorMod(m, 12)) return kNoTPitch;
    return t;
}
// Steps 1–3 of the emission rule for one position. kNoTPitch = rest.
int tintCandidate(int m, const TintRule& r, int position) {
    return shiftAndCheck(m, tintinnabuliRank(m, r.triad, position, r.allowUnison, r.octaves == OctavePolicy::Exclude), r);
}
bool midiValid(int t) { return t >= 0 && t <= 127; }
int registerStage(int m, int t, const TintRule& r);
} // namespace

int tintinnabuliEmit(int m, const TintRule& r) {
    return registerStage(m, tintCandidate(m, r, r.position), r);
}
int tintinnabuliEmitLogical(int m, int logicalT, const TintRule& r) {
    return registerStage(m, shiftAndCheck(m, logicalT, r), r);
}

namespace {
int registerStage(int m, int t, const TintRule& r) {
    if (t == kNoTPitch) return -1;
    if (t >= r.low && t <= r.high && midiValid(t)) return t;
    switch (r.policy) {
        case RegisterPolicy::KeepPosition: return midiValid(t) ? t : -1;   // the correct pitch, if MIDI can carry it
        case RegisterPolicy::Rest: return -1;
        case RegisterPolicy::ReflectPosition: {
            int x = tintCandidate(m, r, -r.position);
            return (x != kNoTPitch && x >= r.low && x <= r.high && midiValid(x)) ? x : -1;
        }
        case RegisterPolicy::OctaveFold: {
            if (!r.extended) return midiValid(t) ? t : -1;   // not permitted in strict mode
            if (r.high - r.low >= 11) {
                while (t > r.high) t -= 12;
                while (t < r.low) t += 12;
            }
            return midiValid(t) ? t : -1;
        }
    }
    return -1;
}
} // namespace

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
            using Mode = TintMelodyConfig::Mode;
            using Boundary = TintMelodyConfig::Boundary;
            const auto& m = c.melody;
            const auto& ph = m.phrasing;
            // 1. phrases as degree lists
            struct Note { int16_t deg; uint16_t dur; uint16_t restAfter; bool start; };
            FixedVector<Note, kMaxSteps> notes;
            FixedVector<uint8_t, 64> phrases = m.phraseLengths;
            if (phrases.empty()) for (int i = 1; i <= 7; ++i) phrases.push_back(static_cast<uint8_t>(i));
            int dir = m.direction >= 0 ? 1 : -1;
            const int ctr = m.center;
            const bool seqOnly = m.mode == Mode::Sequence && m.modeCycle.empty();
            const std::size_t nPhrases = seqOnly ? 1 : phrases.size();
            for (std::size_t pi = 0; pi < nPhrases; ++pi) {
                FixedVector<int16_t, kMaxSteps> q;
                auto push = [&](int d) { if (!q.full()) q.push_back(static_cast<int16_t>(d)); };
                const int len = seqOnly ? 0 : phrases[pi];
                const Mode mode = m.modeCycle.empty() ? m.mode : m.modeCycle[pi % m.modeCycle.size()];
                switch (mode) {
                    case Mode::Expand:
                        for (int k = 1; k <= len; ++k) push(ctr + dir * k);
                        if (m.returnToCenter) push(ctr);
                        break;
                    case Mode::Toward:
                        for (int k = len; k >= 1; --k) push(ctr + dir * k);
                        push(ctr);
                        break;
                    case Mode::Ascend:  for (int k = 0; k < len; ++k) push(ctr + k); break;
                    case Mode::Descend: for (int k = 0; k < len; ++k) push(ctr - k); break;
                    case Mode::AscendAway:    for (int k = 0; k <= len; ++k) push(ctr + k); break;
                    case Mode::DescendAway:   for (int k = 0; k <= len; ++k) push(ctr - k); break;
                    case Mode::DescendToward: for (int k = len; k >= 0; --k) push(ctr + k); break;
                    case Mode::AscendToward:  for (int k = len; k >= 0; --k) push(ctr - k); break;
                    case Mode::Sequence: for (auto d : m.sequence) push(d); break;
                }
                if (m.alternate) dir = -dir;
                if (q.empty()) continue;
                std::size_t first = 0;
                // 2. a degree shared by the end of the previous phrase and the start of this one
                if (ph.enabled && !notes.empty() && notes.back().deg == q[0]) {
                    Note& prev = notes.back();
                    switch (ph.boundary) {
                        case Boundary::Retrigger: break;
                        case Boundary::Rest: prev.restAfter = static_cast<uint16_t>(std::max<int>(prev.restAfter, 1)); break;
                        case Boundary::Tie:      // one onset sounding through the rest and the second slot
                            prev.dur = static_cast<uint16_t>(prev.dur + prev.restAfter + 1); prev.restAfter = 0;
                            prev.start = true; first = 1; break;
                        case Boundary::Merge:    // a pivot: ends one phrase and begins the next
                            prev.dur = 1; prev.restAfter = 0; prev.start = true; first = 1; break;
                        case Boundary::Omit: first = 1; break;
                        case Boundary::Extend: prev.dur = static_cast<uint16_t>(prev.dur + 1); first = 1; break;
                    }
                }
                for (std::size_t k = first; k < q.size() && !notes.full(); ++k) {
                    bool last = k + 1 == q.size();
                    notes.push_back({q[k], static_cast<uint16_t>(ph.enabled && last ? std::max(1, ph.finalSteps) : 1),
                                     static_cast<uint16_t>(ph.enabled && last ? std::max(0, ph.restSteps) : 0), k == first});
                }
            }
            if (notes.empty()) notes.push_back({static_cast<int16_t>(m.center), 1, 0, true});
            // 3. layers: pitch per note; rhythm (when phrasing) with durations and rests
            v.phraseStart.reset();
            p.pitch.length = static_cast<uint16_t>(notes.size());
            for (std::size_t i = 0; i < notes.size(); ++i) {
                p.pitch.steps[i] = PitchStep::single(notes[i].deg);
                if (notes[i].start) v.phraseStart.set(i);
            }
            if (!ph.enabled) {
                p.rhythm.length = 1; p.rhythm.at(0) = {RhythmStep::Type::Trigger, 1};
            } else {
                int r = 0;
                for (const Note& n : notes) {
                    if (r < kMaxSteps) p.rhythm.steps[static_cast<std::size_t>(r++)] = {RhythmStep::Type::Trigger, n.dur};
                    if (n.restAfter && r < kMaxSteps) p.rhythm.steps[static_cast<std::size_t>(r++)] = {RhythmStep::Type::Rest, n.restAfter};
                }
                p.rhythm.length = static_cast<uint16_t>(r);
            }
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
