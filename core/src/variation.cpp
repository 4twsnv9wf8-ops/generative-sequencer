// Variation (docs/VARIATION.md): operations over a voice's pattern, or over a Turing Machine's register.
#include "genseq/variation.hpp"
#include <algorithm>
#include "genseq/voice.hpp"

namespace genseq {

const char* toString(VaryOp op) {
    switch (op) {
        case VaryOp::Vary: return "vary";
        case VaryOp::Regenerate: return "regenerate";
        case VaryOp::Rotate: return "rotate";
        case VaryOp::Reverse: return "reverse";
        case VaryOp::Invert: return "invert";
        case VaryOp::Transpose: return "transpose";
        case VaryOp::Simplify: return "simplify";
        case VaryOp::Elaborate: return "elaborate";
        case VaryOp::Accents: return "accents";
        case VaryOp::Count: break;
    }
    return "";
}

int varyCount(VaryExtent e, int n) {
    if (n <= 0) return 0;
    switch (e) {
        case VaryExtent::One: return 1;
        case VaryExtent::Few: return std::clamp((n + 3) / 5, 1, n);
        case VaryExtent::Half: return std::max(1, n / 2);
        case VaryExtent::Most: return std::max(1, (n * 3 + 3) / 4);
        case VaryExtent::All: return n;
    }
    return 1;
}

namespace {

bool turingRegister(const Voice& v) { return v.cfg.engine == EngineType::Turing && !v.cfg.turing.extended; }
int turingLen(const Voice& v) { return clampv(v.cfg.turing.length, 2, 64); }
uint64_t turingMask(int len) { return len >= 64 ? ~0ull : ((1ull << len) - 1); }

// --- histories ------------------------------------------------------------
void take(const Voice& v, VarSnap& s) { s.p = v.mem.current(); s.reg = v.reg; s.step = v.stepIndex; }
// Put a kept state back. Protection stays as it is now: a lock set since is not undone with the notes.
void put(Voice& v, const VarSnap& s) {
    Pattern& p = v.mem.currentMutable();
    LockMask lp = p.pitch.locks, lr = p.rhythm.locks, lv = p.velocity.locks, la = p.artic.locks, lb = p.prob.locks;
    const bool kp = p.pitch.locked, kr = p.rhythm.locked, kv = p.velocity.locked, ka = p.artic.locked, kb = p.prob.locked;
    p = s.p;
    p.pitch.locks = lp; p.rhythm.locks = lr; p.velocity.locks = lv; p.artic.locks = la; p.prob.locks = lb;
    p.pitch.locked = kp; p.rhythm.locked = kr; p.velocity.locked = kv; p.artic.locked = ka; p.prob.locked = kb;
    if (turingRegister(v)) {                                    // as if it had gone on looping since it was kept
        const int len = turingLen(v);
        const uint64_t mask = turingMask(len);
        const int k = static_cast<int>(floorMod(v.stepIndex - s.step, static_cast<int64_t>(len)));
        const uint64_t r = s.reg & mask;
        v.reg = k ? ((r << k) | (r >> (len - k))) & mask : r;
    }
}
void push(std::array<VarSnap, kVarHistory>& ring, int& head, int& n, const VarSnap& s) {
    ring[static_cast<std::size_t>(head)] = s;
    head = (head + 1) % kVarHistory;
    n = std::min(n + 1, kVarHistory);
}
const VarSnap& pop(std::array<VarSnap, kVarHistory>& ring, int& head, int& n) {
    head = (head + kVarHistory - 1) % kVarHistory;
    --n;
    return ring[static_cast<std::size_t>(head)];
}

// --- choosing steps ---------------------------------------------------------
using Idx = FixedVector<int, kMaxSteps>;

// The first k of `ix` become a random choice of k (a partial shuffle).
void choose(Idx& ix, int k, Rng& r) {
    const int n = static_cast<int>(ix.size());
    for (int i = 0; i < k && i < n - 1; ++i) {
        const int j = i + static_cast<int>(r.below(static_cast<uint64_t>(n - i)));
        std::swap(ix[static_cast<std::size_t>(i)], ix[static_cast<std::size_t>(j)]);
    }
    while (static_cast<int>(ix.size()) > k) ix.pop_back();
}

// Metric weight of a step: 3 the bar line, 2 a beat, 1 an eighth, 0 weaker.
int strength(const Voice& v, int i, MusicalTime barLen) {
    const MusicalTime at = v.cfg.stepLen * i;
    if (barLen > 0 && at % barLen == 0) return 3;
    if (at % kQuarter == 0) return 2;
    if (at % (kQuarter / 2) == 0) return 1;
    return 0;
}

bool skipAnchor(const Voice& v) { return v.cfg.engine == EngineType::Steps && v.cfg.steps.anchorFirst; }

template <class L> void eligible(const L& layer, Idx& ix, int from = 0) {
    ix.clear();
    if (layer.locked) return;
    for (int i = from; i < layer.length; ++i) if (!layer.locks.get(i)) ix.push_back(i);
}
void eligibleNotes(const Pattern& p, Idx& ix) {
    ix.clear();
    if (p.pitch.locked) return;
    for (int i = 0; i < p.pitch.length; ++i)
        if (!p.pitch.locks.get(i) && !p.pitch.at(i).notes.empty() && p.pitch.at(i).notes[0].kind == PitchRef::Kind::ScaleDegree) ix.push_back(i);
}

// In place over the positions in ix: reverse, rotate (later positions take earlier values for k > 0).
template <class L> void reverseAt(L& layer, const Idx& ix, int a, int b) {
    for (; a < b; ++a, --b) std::swap(layer.at(ix[static_cast<std::size_t>(a)]), layer.at(ix[static_cast<std::size_t>(b)]));
}
template <class L> bool rotateAt(L& layer, const Idx& ix, int k) {
    const int n = static_cast<int>(ix.size());
    if (n < 2) return false;
    k = floorMod(k, n);
    if (!k) return false;
    reverseAt(layer, ix, 0, n - 1); reverseAt(layer, ix, 0, k - 1); reverseAt(layer, ix, k, n - 1);
    return true;
}

// --- pitch -----------------------------------------------------------------
int pcOf(int midi) { return floorMod(midi, 12); }
bool chordTone(const HarmonicContext& h, int pc) {
    if (h.chordPcs) return (h.chordPcs >> pc) & 1u;
    for (int k = 0; k < h.chordSize && k < 7; ++k)
        if (floorMod(h.tonic + h.scale.offset(h.chordRootDegree + h.chordDegs[static_cast<std::size_t>(k)]), 12) == pc) return true;
    return false;
}

// A new degree for one note: neighbours within `mag` (or any degree within an octave of the register with
// `fresh`), weighted by the voice's degree weights, by closeness (less so with intensity), by chord tones on
// strong positions, by Resolution and by Harmonic Gravity. −1000 if nothing fits.
int newDegree(Voice& v, const Pattern& p, const PitchRef& ref, int strong, int mag, int intensity, bool fresh) {
    const int n = std::max<int>(1, v.ctx.scale.n);
    const int d = ref.degree;
    FixedVector<int, 64> cand; FixedVector<uint32_t, 64> w;
    auto midiOf = [&](int deg, const HarmonicContext& h) { PitchRef x = ref; x.degree = static_cast<int16_t>(deg); return realizeIn(x, h, v.cfg.registerBase); };
    const int lo = fresh ? -n : d - mag, hi = fresh ? n : d + mag;
    for (int k = lo; k <= hi && !cand.full(); ++k) {
        if (k == d) continue;
        const int m = midiOf(k, p.authored);
        if (m < v.cfg.constraints.low || m > v.cfg.constraints.high) continue;
        uint32_t base = v.cfg.weights[static_cast<std::size_t>(floorMod(k, n))];
        if (!base) continue;
        const int dist = k > d ? k - d : d - k;
        uint64_t x = static_cast<uint64_t>(base) * 1000u;
        if (!fresh) x = x * 1000u / static_cast<uint64_t>(1000 + (dist - 1) * (1100 - intensity));   // closeness
        if (strong >= 2 && chordTone(v.ctx, pcOf(midiOf(k, v.ctx)))) x = x * (strong == 3 ? 4u : 2u);
        cand.push_back(k);
        w.push_back(static_cast<uint32_t>(std::min<uint64_t>(x, 0xFFFFFFF)));
    }
    if (cand.empty()) { v.var.rVary.next(); return -1000; }
    const auto& mc = v.cfg.constraints;
    if (mc.resolutionPermille > 0)
        for (std::size_t k = 0; k < w.size(); ++k) {
            const int rank = stabilityRankOfInterval(v.ctx.scale.offset(cand[k]));
            if (rank <= 2) w[k] = static_cast<uint32_t>(static_cast<uint64_t>(w[k]) * static_cast<uint64_t>(1000 + mc.resolutionPermille * (3 - rank) / 2) / 1000u);
        }
    if (mc.gravityPermille > 0) {
        FixedVector<int, 64> lv;
        int64_t mean = 0;
        for (int deg : cand) { lv.push_back(gravityLevel(midiOf(deg, p.authored), p.authored, mc)); mean += lv.back(); }
        mean = mean * 1000 / static_cast<int64_t>(cand.size());
        for (std::size_t k = 0; k < w.size(); ++k) w[k] = expWeight(w[k], gravityLogit(mc.gravityPermille, 0, lv[k], mean, 0));
    }
    const int c = v.var.rVary.weighted(w.span());
    return c < 0 ? -1000 : cand[static_cast<std::size_t>(c)];
}

// Move every note of a step (a chord keeps its shape) by `delta` degrees.
void shiftStep(PitchStep& s, int delta) {
    for (auto& r : s.notes) if (r.kind == PitchRef::Kind::ScaleDegree) r.degree = static_cast<int16_t>(r.degree + delta);
}
bool inRange(const Voice& v, const Pattern& p, const PitchStep& s) {
    for (const auto& r : s.notes) {
        const int m = realizeIn(r, p.authored, v.cfg.registerBase);
        if (m < v.cfg.constraints.low || m > v.cfg.constraints.high) return false;
    }
    return true;
}
// The pitch step of a rhythm step's position (pitch layers that advance per trigger have no fixed position;
// the step's own index, wrapped, is used as a stand-in for its metric weight).
int pitchStrength(const Voice& v, const Pattern& p, int i, MusicalTime barLen) {
    return p.pitch.advance == AdvanceMode::PerStep ? strength(v, i, barLen) : (i == 0 ? 3 : (i % 2 == 0 ? 1 : 0));
}

// --- the operations, lane by lane ---------------------------------------------
struct Ctx {
    Voice& v;
    Pattern& p;
    const VarySpec& s;
    MusicalTime barLen;
    Rng& r;
};

int triggers(const Pattern& p) {
    int k = 0;
    for (int i = 0; i < p.rhythm.length; ++i) k += p.rhythm.at(i).type == RhythmStep::Type::Trigger;
    return k;
}

bool pitchLane(Ctx& x) {
    Idx ix; eligibleNotes(x.p, ix);
    const int n = std::max<int>(1, x.v.ctx.scale.n);
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: case VaryOp::Transpose: {
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            const int mag = 1 + x.s.intensity * 5 / 1000;
            const int tr = x.s.amount ? x.s.amount : (1 + x.s.intensity * 4 / 1000) * (x.r.below(2) ? 1 : -1);
            for (int i : ix) {
                PitchStep st = x.p.pitch.at(i);
                int delta = 0;
                if (x.s.op == VaryOp::Transpose) delta = tr;
                else {
                    const int nd = newDegree(x.v, x.p, st.notes[0], pitchStrength(x.v, x.p, i, x.barLen), mag, x.s.intensity, x.s.op == VaryOp::Regenerate);
                    if (nd == -1000) continue;
                    delta = nd - st.notes[0].degree;
                }
                shiftStep(st, delta);
                if (!inRange(x.v, x.p, st)) {                         // fold by an octave toward the range
                    shiftStep(st, delta > 0 ? -n : n);
                    if (!inRange(x.v, x.p, st)) continue;
                }
                if (!(st == x.p.pitch.at(i))) { x.p.pitch.at(i) = st; ch = true; }
            }
            return ch;
        }
        case VaryOp::Rotate: return rotateAt(x.p.pitch, ix, x.s.amount ? x.s.amount : 1);
        case VaryOp::Reverse: if (ix.size() < 2) return false; reverseAt(x.p.pitch, ix, 0, static_cast<int>(ix.size()) - 1); return true;
        case VaryOp::Invert: {
            int lo = 1 << 14, hi = -(1 << 14);
            for (int i : ix) for (const auto& r : x.p.pitch.at(i).notes) if (r.kind == PitchRef::Kind::ScaleDegree) { lo = std::min<int>(lo, r.degree); hi = std::max<int>(hi, r.degree); }
            if (hi <= lo) return false;
            for (int i : ix) {
                PitchStep st = x.p.pitch.at(i);
                for (auto& r : st.notes) if (r.kind == PitchRef::Kind::ScaleDegree) r.degree = static_cast<int16_t>(lo + hi - r.degree);
                if (!inRange(x.v, x.p, st)) continue;
                if (!(st == x.p.pitch.at(i))) { x.p.pitch.at(i) = st; ch = true; }
            }
            return ch;
        }
        case VaryOp::Simplify: {                                 // chords to their lowest note
            for (int i : ix) {
                PitchStep& st = x.p.pitch.at(i);
                if (st.notes.size() > 1) { while (st.notes.size() > 1) st.notes.pop_back(); ch = true; }
                if (st.orn.state == 2) { st.orn = WrittenOrn{}; ch = true; }
            }
            return ch;
        }
        default: return false;
    }
}

bool octaveLane(Ctx& x) {
    if (x.s.op != VaryOp::Vary && x.s.op != VaryOp::Regenerate) return false;
    Idx ix; eligibleNotes(x.p, ix);
    choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
    const int n = std::max<int>(1, x.v.ctx.scale.n);
    bool ch = false;
    for (int i : ix) {
        PitchStep up = x.p.pitch.at(i), dn = up;
        shiftStep(up, n); shiftStep(dn, -n);
        const bool u = inRange(x.v, x.p, up), d = inRange(x.v, x.p, dn);
        const bool goUp = u && d ? x.r.below(2) == 0 : u;
        if (!u && !d) continue;
        x.p.pitch.at(i) = goUp ? up : dn;
        ch = true;
    }
    return ch;
}

bool rhythmLane(Ctx& x) {
    using T = RhythmStep::Type;
    auto& L = x.p.rhythm;
    Idx ix; eligible(L, ix, skipAnchor(x.v) ? 1 : 0);
    for (std::size_t k = ix.size(); k-- > 0;)                    // ties belong to the note before: left alone
        if (L.at(ix[k]).type == T::Tie) { ix[k] = ix.back(); ix.pop_back(); }
    if (ix.empty()) return false;
    const int before = triggers(x.p);
    bool ch = false;
    auto flipTo = [&](int i, T t) { if (L.at(i).type != t) { L.at(i).type = t; L.at(i).ratchet = 1; ch = true; } };
    switch (x.s.op) {
        case VaryOp::Vary: {
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) {
                const int st = strength(x.v, i, x.barLen);
                const bool on = L.at(i).type == T::Trigger;
                // a note on a strong position is kept more often; a rest on a weak one is filled less often
                const int keep = on ? (st >= 2 ? 650 : 250) : (st == 0 ? 450 : 250);
                const int chance = std::clamp(1000 - keep + (x.s.intensity - 500) / 2, 50, 1000);
                if (x.r.below(1000) < static_cast<uint64_t>(chance)) flipTo(i, on ? T::Rest : T::Trigger);
            }
            break;
        }
        case VaryOp::Regenerate: {
            const int dens = std::clamp(before * 1000 / std::max<int>(1, L.length), 150, 900);
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) flipTo(i, x.r.below(1000) < static_cast<uint64_t>(dens + strength(x.v, i, x.barLen) * 60) ? T::Trigger : T::Rest);
            break;
        }
        case VaryOp::Rotate: ch = rotateAt(L, ix, x.s.amount ? x.s.amount : 1); break;
        case VaryOp::Reverse: if (ix.size() >= 2) { reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1); ch = true; } break;
        case VaryOp::Invert: for (int i : ix) flipTo(i, L.at(i).type == T::Trigger ? T::Rest : T::Trigger); break;
        case VaryOp::Simplify: case VaryOp::Elaborate: {
            const bool simp = x.s.op == VaryOp::Simplify;
            Idx c;                                               // candidates, weakest (simplify) or best placed (elaborate) first
            for (int i : ix) if ((L.at(i).type == T::Trigger) == simp) c.push_back(i);
            choose(c, static_cast<int>(c.size()), x.r);          // random order, then a stable sort by metric weight
            for (std::size_t i = 1; i < c.size(); ++i)
                for (std::size_t j = i; j > 0 && strength(x.v, c[j - 1], x.barLen) > strength(x.v, c[j], x.barLen); --j) std::swap(c[j - 1], c[j]);
            const int k = varyCount(x.s.extent, static_cast<int>(c.size()));
            if (simp) {
                for (int i : ix) if (L.at(i).ratchet > 1) { L.at(i).ratchet = 1; ch = true; }
                for (int j = 0; j < k; ++j) flipTo(c[static_cast<std::size_t>(j)], T::Rest);
            } else {
                for (int j = 0; j < k; ++j) flipTo(c[static_cast<std::size_t>(j)], T::Trigger);
                if (x.s.intensity > 600)                         // and some notes become quick repeats
                    for (int i : ix)
                        if (L.at(i).type == T::Trigger && L.at(i).ratchet == 1 && x.r.below(1000) < static_cast<uint64_t>((x.s.intensity - 600) / 2)) { L.at(i).ratchet = 2; ch = true; }
            }
            break;
        }
        default: break;
    }
    if (ch && triggers(x.p) == 0 && before > 0) {               // never silence the voice entirely
        for (int i : ix) { L.at(i).type = T::Trigger; break; }
    }
    return ch;
}

bool velocityLane(Ctx& x) {
    auto& L = x.p.velocity;
    Idx ix; eligible(L, ix);
    if (ix.empty()) return false;
    const int lo = x.v.cfg.velLow, hi = x.v.cfg.velHigh;
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: {
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            const int spread = 4 + x.s.intensity * 36 / 1000;
            for (int i : ix) {
                VelocityStep st = L.at(i);
                const int val = x.s.op == VaryOp::Regenerate ? x.r.range(lo, hi)
                                                             : st.value + x.r.range(-spread, spread);
                st.value = static_cast<uint8_t>(std::clamp(val, std::max(1, lo - 10), std::min(127, hi + 10)));
                if (!(st == L.at(i))) { L.at(i) = st; ch = true; }
            }
            return ch;
        }
        case VaryOp::Rotate: case VaryOp::Accents: return rotateAt(L, ix, x.s.amount ? x.s.amount : 1);
        case VaryOp::Reverse: if (ix.size() < 2) return false; reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1); return true;
        case VaryOp::Invert: {
            int mn = 127, mx = 0;
            for (int i : ix) { mn = std::min<int>(mn, L.at(i).value); mx = std::max<int>(mx, L.at(i).value); }
            if (mx <= mn) return false;
            for (int i : ix) { L.at(i).value = static_cast<uint8_t>(mn + mx - L.at(i).value); L.at(i).accent = !L.at(i).accent && L.at(i).value > (mn + mx) / 2; }
            return true;
        }
        case VaryOp::Simplify: {                                // toward the mean, by intensity
            int sum = 0;
            for (int i : ix) sum += L.at(i).value;
            const int mean = sum / static_cast<int>(ix.size());
            for (int i : ix) {
                const int nv = L.at(i).value + (mean - L.at(i).value) * std::max(200, x.s.intensity) / 1000;
                if (nv != L.at(i).value) { L.at(i).value = static_cast<uint8_t>(nv); ch = true; }
            }
            return ch;
        }
        default: return false;
    }
}

bool gateLane(Ctx& x) {
    auto& L = x.p.artic;
    Idx ix; eligible(L, ix);
    if (ix.empty()) return false;
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: {
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) {
                const int g = L.at(i).gatePermille;
                const int ng = x.s.op == VaryOp::Regenerate ? x.r.range(150, 950)
                                                            : g * (1000 + x.r.range(-1, 1) * (100 + x.s.intensity * 6 / 10)) / 1000;
                const auto v = static_cast<uint16_t>(std::clamp(ng, 30, 1000));
                if (v != L.at(i).gatePermille) { L.at(i).gatePermille = v; ch = true; }
            }
            return ch;
        }
        case VaryOp::Rotate: return rotateAt(L, ix, x.s.amount ? x.s.amount : 1);
        case VaryOp::Reverse: if (ix.size() < 2) return false; reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1); return true;
        case VaryOp::Invert: {
            int mn = 1000, mx = 0;
            for (int i : ix) { mn = std::min<int>(mn, L.at(i).gatePermille); mx = std::max<int>(mx, L.at(i).gatePermille); }
            if (mx <= mn) return false;
            for (int i : ix) L.at(i).gatePermille = static_cast<uint16_t>(mn + mx - L.at(i).gatePermille);
            return true;
        }
        default: return false;
    }
}

bool probLane(Ctx& x) {
    auto& L = x.p.prob;
    Idx ix; eligible(L, ix);
    if (ix.empty()) return false;
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: {
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) {
                const int pm = static_cast<int>(static_cast<uint64_t>(L.at(i).threshold) * 1000 / kProbOne);
                const int np = x.s.op == VaryOp::Regenerate ? x.r.range(400, 1000)
                                                            : std::clamp(pm + x.r.range(-1, 1) * (100 + x.s.intensity * 4 / 10), 100, 1000);
                const Prob t = np >= 1000 ? kProbOne : probFromPermille(np);
                if (t != L.at(i).threshold) { L.at(i).threshold = t; ch = true; }
            }
            return ch;
        }
        case VaryOp::Rotate: return rotateAt(L, ix, x.s.amount ? x.s.amount : 1);
        case VaryOp::Reverse: if (ix.size() < 2) return false; reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1); return true;
        default: return false;
    }
}

// The Turing Machine's register: its bits are the melody and the rhythm.
bool registerOp(Voice& v, const VarySpec& s, Rng& r) {
    const int len = turingLen(v);
    const uint64_t mask = turingMask(len), free = ~v.cfg.turing.bitLocks & mask;
    const uint64_t was = v.reg;
    switch (s.op) {
        case VaryOp::Vary: {
            Idx ix;
            for (int b = 0; b < len; ++b) if ((free >> b) & 1ull) ix.push_back(b);
            // intensity: one flip per chosen bit at full strength; fewer below
            int k = varyCount(s.extent, static_cast<int>(ix.size()));
            k = std::max(1, k * std::max(300, s.intensity) / 1000);
            choose(ix, k, r);
            for (int b : ix) v.reg ^= 1ull << b;
            break;
        }
        case VaryOp::Regenerate: v.reg = (v.reg & ~free) | (r.next() & free); break;
        case VaryOp::Rotate: turingRotate(v, s.amount ? s.amount : 1); break;
        case VaryOp::Invert: v.reg = (v.reg & ~free) | (~v.reg & free); break;
        case VaryOp::Reverse: {
            uint64_t o = 0;
            for (int b = 0; b < len; ++b) if ((v.reg >> b) & 1ull) o |= 1ull << (len - 1 - b);
            v.reg = o & mask;
            break;
        }
        default: break;
    }
    v.reg &= mask;
    return v.reg != was;
}

} // namespace

bool voiceVaries(const Voice& v) {
    switch (v.cfg.engine) {
        case EngineType::Steps: case EngineType::Euclidean: case EngineType::Isorhythm:
        case EngineType::Turing: case EngineType::Markov: return true;
        default: return false;
    }
}

void varyReset(Voice& v) {
    VarState& s = v.var;
    s.undoN = s.undoHead = s.redoN = s.redoHead = 0;
    s.slotMask = 0;
    s.hasReference = false;
    s.pending = false;
}

bool varyVoice(Voice& v, const VarySpec& spec, MusicalTime barLen) {
    if (!voiceVaries(v)) return false;
    VarState& vs = v.var;
    take(v, vs.work);                                           // as it was: for undo
    if (vs.hasReference) put(v, vs.reference);                  // a variation of the reference, not of the last variation
    Pattern& p = v.mem.currentMutable();
    Ctx x{v, p, spec, barLen, vs.rVary};
    bool ch = false;
    const bool reg = turingRegister(v);
    if (reg && (spec.targets & (VaryPitch | VaryRhythm | VaryOctave))) ch |= registerOp(v, spec, vs.rVary);
    if (!reg && (spec.targets & VaryPitch)) ch |= pitchLane(x);
    if (!reg && (spec.targets & VaryOctave)) ch |= octaveLane(x);
    if (!reg && (spec.targets & VaryRhythm)) ch |= rhythmLane(x);
    if ((spec.targets & VaryVelocity) || spec.op == VaryOp::Accents) ch |= velocityLane(x);
    if (spec.targets & VaryGate) ch |= gateLane(x);
    if (spec.targets & VaryProb) ch |= probLane(x);
    if (!ch && !vs.hasReference) return false;
    push(vs.undo, vs.undoHead, vs.undoN, vs.work);
    vs.redoN = 0;
    ++vs.applied;
    return true;
}

bool varyMemory(Voice& v, VaryMemOp op, int slot) {
    if (!voiceVaries(v)) return false;
    VarState& vs = v.var;
    switch (op) {
        case VaryMemOp::Undo:
            if (!vs.undoN) return false;
            take(v, vs.work);
            push(vs.redo, vs.redoHead, vs.redoN, vs.work);
            put(v, pop(vs.undo, vs.undoHead, vs.undoN));
            return true;
        case VaryMemOp::Redo:
            if (!vs.redoN) return false;
            take(v, vs.work);
            push(vs.undo, vs.undoHead, vs.undoN, vs.work);
            put(v, pop(vs.redo, vs.redoHead, vs.redoN));
            return true;
        case VaryMemOp::Original:
            take(v, vs.work);
            push(vs.undo, vs.undoHead, vs.undoN, vs.work);
            vs.redoN = 0;
            vs.work.p = v.mem.original();
            vs.work.reg = v.regInitial;
            vs.work.step = 0;
            put(v, vs.work);
            return true;
        case VaryMemOp::Store:
            if (slot < 0 || slot >= kVarSlots) return false;
            take(v, vs.slots[static_cast<std::size_t>(slot)]);
            vs.slotMask = static_cast<uint8_t>(vs.slotMask | (1u << slot));
            return false;
        case VaryMemOp::Recall:
            if (slot < 0 || slot >= kVarSlots || !(vs.slotMask & (1u << slot))) return false;
            take(v, vs.work);
            push(vs.undo, vs.undoHead, vs.undoN, vs.work);
            vs.redoN = 0;
            put(v, vs.slots[static_cast<std::size_t>(slot)]);
            return true;
        case VaryMemOp::Reference:
            vs.hasReference = slot != 0;
            if (vs.hasReference) take(v, vs.reference);
            return false;
        case VaryMemOp::Freeze:
            vs.freeze = slot != 0;
            return false;
    }
    return false;
}

} // namespace genseq
