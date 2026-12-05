// Variation (docs/VARIATION.md): operations over a voice's material — its pattern, or a Turing register and the
// layer over its output.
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

bool registerMode(const Voice& v) { return v.cfg.engine == EngineType::Turing && !v.cfg.turing.extended; }
int turingLen(const Voice& v) { return clampv(v.cfg.turing.length, 2, kTuringMax); }
uint64_t turingMask(int len) { return len >= 64 ? ~0ull : ((1ull << len) - 1); }
uint64_t rotl(uint64_t r, int k, int len) { const uint64_t m = turingMask(len); r &= m; return k ? ((r << k) | (r >> (len - k))) & m : r; }
// A kept register, as it would stand now had it gone on turning since it was kept.
uint64_t regNow(const Voice& v, const VarSnap& s) {
    const int len = turingLen(v);
    return rotl(s.reg, static_cast<int>(floorMod(v.stepIndex - s.step, static_cast<int64_t>(len))), len);
}

// --- the voice's material -------------------------------------------------------
void take(const Voice& v, VarSnap& s) { s.p = v.mem.current(); s.reg = v.reg; s.ov = v.var.ov; s.step = v.stepIndex; }
// Put kept material back. Protection stays as it is now: a lock set since is not undone with the notes.
void put(Voice& v, const VarSnap& s) {
    Pattern& p = v.mem.currentMutable();
    const LockMask lp = p.pitch.locks, lr = p.rhythm.locks, lv = p.velocity.locks, la = p.artic.locks, lb = p.prob.locks;
    const bool kp = p.pitch.locked, kr = p.rhythm.locked, kv = p.velocity.locked, ka = p.artic.locked, kb = p.prob.locked;
    p = s.p;
    p.pitch.locks = lp; p.rhythm.locks = lr; p.velocity.locks = lv; p.artic.locks = la; p.prob.locks = lb;
    p.pitch.locked = kp; p.rhythm.locked = kr; p.velocity.locked = kv; p.artic.locked = ka; p.prob.locked = kb;
    if (registerMode(v)) { v.reg = regNow(v, s); v.var.ov = s.ov; }
}
template <class L> bool sameSteps(const L& a, const L& b) {
    if (a.length != b.length) return false;
    for (int i = 0; i < a.length; ++i) if (!(a.at(i) == b.at(i))) return false;
    return true;
}
// The same music (locks aside).
bool same(const Voice& v, const VarSnap& s) {
    const Pattern& p = v.mem.current();
    if (registerMode(v)) {                                     // what the register writes is its own; the register and the layer decide
        if (v.reg != regNow(v, s) || !(v.var.ov == s.ov)) return false;
        return sameSteps(p.velocity, s.p.velocity) && sameSteps(p.artic, s.p.artic);
    }
    return sameSteps(p.pitch, s.p.pitch) && sameSteps(p.rhythm, s.p.rhythm) && sameSteps(p.velocity, s.p.velocity) &&
           sameSteps(p.artic, s.p.artic) && sameSteps(p.prob, s.p.prob);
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
// Record what was there, then the step taken: the musician's history.
void committed(Voice& v) {
    VarState& vs = v.var;
    push(vs.undo, vs.undoHead, vs.undoN, vs.work);
    vs.redoN = 0;
    vs.touched = true;
    vs.differs = !same(v, vs.reference);
}

// --- choosing events ----------------------------------------------------------------
using Idx = FixedVector<int, kMaxSteps>;

// The first k of `ix` become a random choice of k (a partial shuffle), the rest dropped.
void choose(Idx& ix, int k, Rng& r) {
    const int n = static_cast<int>(ix.size());
    for (int i = 0; i < k && i < n - 1; ++i) {
        const int j = i + static_cast<int>(r.below(static_cast<uint64_t>(n - i)));
        std::swap(ix[static_cast<std::size_t>(i)], ix[static_cast<std::size_t>(j)]);
    }
    while (static_cast<int>(ix.size()) > k) ix.pop_back();
}
// A contiguous stretch of k of the (ordered) positions, starting anywhere, wrapping.
void stretch(Idx& ix, int k, Rng& r) {
    const int n = static_cast<int>(ix.size());
    if (k >= n) return;
    const int start = static_cast<int>(r.below(static_cast<uint64_t>(n)));
    Idx out;
    for (int j = 0; j < k; ++j) out.push_back(ix[static_cast<std::size_t>((start + j) % n)]);
    ix = out;
}
// Rotation distance: one step at no intensity, up to half the stretch at full; either way round.
int rotation(int n, int intensity, Rng& r) {
    const int d = 1 + intensity * std::max(0, n / 2 - 1) / 1000;
    return r.below(2) ? d : -d;
}

// Metric weight of a step: 3 the bar line, 2 a beat, 1 an eighth, 0 weaker.
int strength(const Voice& v, int i, MusicalTime barLen) {
    const MusicalTime at = v.cfg.stepLen * i;
    if (barLen > 0 && at % barLen == 0) return 3;
    if (at % kQuarter == 0) return 2;
    if (at % (kQuarter / 2) == 0) return 1;
    return 0;
}
// Where a position wants a note: on the beat at low intensity, off it (syncopation) at high.
uint32_t placement(int st, int intensity) {
    return static_cast<uint32_t>((1000 - intensity) * (1 + st) + intensity * (4 - st) + 1);
}

template <class L> void eligible(const L& layer, Idx& ix, int from = 0) {
    ix.clear();
    for (int i = from; i < layer.length; ++i) if (!isProtected(layer, i, Agent::Variation)) ix.push_back(i);
}
void eligibleNotes(const Pattern& p, Idx& ix) {
    ix.clear();
    for (int i = 0; i < p.pitch.length; ++i)
        if (!isProtected(p.pitch, i, Agent::Variation) && !p.pitch.at(i).notes.empty() && p.pitch.at(i).notes[0].kind == PitchRef::Kind::ScaleDegree) ix.push_back(i);
}
template <class L> void reverseAt(L& layer, const Idx& ix, int a, int b) {
    for (; a < b; ++a, --b) std::swap(layer.at(ix[static_cast<std::size_t>(a)]), layer.at(ix[static_cast<std::size_t>(b)]));
}
template <class L> void rotateAt(L& layer, const Idx& ix, int k) {
    const int n = static_cast<int>(ix.size());
    if (n < 2) return;
    k = floorMod(k, n);
    if (!k) return;
    reverseAt(layer, ix, 0, n - 1); reverseAt(layer, ix, 0, k - 1); reverseAt(layer, ix, k, n - 1);
}
// A one-value layer that advances by step becomes one value per step, so it can be varied step by step.
template <class L> void spread(L& layer, int n) {
    if (layer.length != 1 || n <= 1 || layer.advance != AdvanceMode::PerStep) return;
    n = std::min(n, kMaxSteps);
    for (int i = 1; i < n; ++i) layer.at(i) = layer.at(0);
    if (layer.locks.get(0)) layer.locks.setRange(1, n, true);
    layer.length = static_cast<uint16_t>(n);
}
int triggers(const Pattern& p) {
    int k = 0;
    for (int i = 0; i < p.rhythm.length; ++i) k += p.rhythm.at(i).type == RhythmStep::Type::Trigger;
    return k;
}

// --- pitch -----------------------------------------------------------------------------
bool chordTone(const HarmonicContext& h, int pc) {
    if (h.chordPcs) return (h.chordPcs >> pc) & 1u;
    for (int k = 0; k < h.chordSize && k < 7; ++k)
        if (floorMod(h.tonic + h.scale.offset(h.chordRootDegree + h.chordDegs[static_cast<std::size_t>(k)]), 12) == pc) return true;
    return false;
}
int midiOf(const Voice& v, const PitchRef& ref, int deg, const HarmonicContext& h) {
    PitchRef x = ref; x.degree = static_cast<int16_t>(deg);
    return realizeIn(x, h, v.cfg.registerBase);
}
// The metric weight of a pitch step: its own step when the layer advances by step, else the step of the note
// it falls on in the rhythm's first cycle.
int pitchStrength(const Voice& v, const Pattern& p, int i, MusicalTime barLen) {
    if (p.pitch.advance == AdvanceMode::PerStep) return strength(v, i, barLen);
    const int n = triggers(p);
    if (!n) return 0;
    for (int j = 0, k = 0; j < p.rhythm.length; ++j)
        if (p.rhythm.at(j).type == RhythmStep::Type::Trigger && k++ == i % n) return strength(v, j, barLen);
    return 0;
}

// A new degree for one note. Vary: neighbours within 1 (no intensity) … 7 degrees (full), the closer the likelier,
// leaning to stable degrees as intensity falls. Regenerate: any degree around the line's centre, the range
// widening with intensity. Both: the voice's degree weights, chord tones on strong positions, Resolution,
// Harmonic Gravity, the voice's range. −1000 if nothing fits.
int newDegree(const Voice& v, const Pattern& p, const PitchRef& ref, int strong, int intensity, bool fresh, int centre, Rng& r) {
    const int n = std::max<int>(1, v.ctx.scale.n);
    const int d = ref.degree;
    const int reach = fresh ? 2 + intensity * n / 1000 : 1 + intensity * 6 / 1000;
    const int lo = (fresh ? centre : d) - reach, hi = (fresh ? centre : d) + reach;
    FixedVector<int, 64> cand; FixedVector<uint32_t, 64> w;
    for (int k = lo; k <= hi && !cand.full(); ++k) {
        if (k == d) continue;
        const int m = midiOf(v, ref, k, p.authored);
        if (m < v.cfg.constraints.low || m > v.cfg.constraints.high) continue;
        const uint32_t base = v.cfg.weights[static_cast<std::size_t>(floorMod(k, n))];
        if (!base) continue;
        uint64_t x = static_cast<uint64_t>(base) * 1000u;
        if (!fresh) {
            const int dist = k > d ? k - d : d - k;
            x = x * 1000u / static_cast<uint64_t>(1000 + (dist - 1) * (1100 - intensity));
        }
        if (stabilityRankOfInterval(v.ctx.scale.offset(k)) <= 2) x = x * static_cast<uint64_t>(2000 - intensity) / 1000u;
        if (strong >= 2 && chordTone(v.ctx, floorMod(midiOf(v, ref, k, v.ctx), 12))) x *= strong == 3 ? 4u : 2u;
        cand.push_back(k);
        w.push_back(static_cast<uint32_t>(std::min<uint64_t>(x, 0xFFFFFFF)));
    }
    if (cand.empty()) { r.next(); return -1000; }
    const auto& mc = v.cfg.constraints;
    if (mc.resolutionPermille > 0)
        for (std::size_t k = 0; k < w.size(); ++k) {
            const int rank = stabilityRankOfInterval(v.ctx.scale.offset(cand[k]));
            if (rank <= 2) w[k] = static_cast<uint32_t>(static_cast<uint64_t>(w[k]) * static_cast<uint64_t>(1000 + mc.resolutionPermille * (3 - rank) / 2) / 1000u);
        }
    if (mc.gravityPermille > 0) {
        FixedVector<int, 64> lv;
        int64_t mean = 0;
        for (int deg : cand) { lv.push_back(gravityLevel(midiOf(v, ref, deg, p.authored), p.authored, mc)); mean += lv.back(); }
        mean = mean * 1000 / static_cast<int64_t>(cand.size());
        for (std::size_t k = 0; k < w.size(); ++k) w[k] = expWeight(w[k], gravityLogit(mc.gravityPermille, 0, lv[k], mean, 0));
    }
    const int c = r.weighted(w.span());
    return c < 0 ? -1000 : cand[static_cast<std::size_t>(c)];
}

// Every note of a step (a chord keeps its shape; alterations stay) moved by `delta` degrees.
void shiftStep(PitchStep& s, int delta) {
    for (auto& x : s.notes) if (x.kind == PitchRef::Kind::ScaleDegree) x.degree = static_cast<int16_t>(x.degree + delta);
}
bool inRange(const Voice& v, const Pattern& p, const PitchStep& s) {
    for (const auto& x : s.notes) {
        const int m = realizeIn(x, p.authored, v.cfg.registerBase);
        if (m < v.cfg.constraints.low || m > v.cfg.constraints.high) return false;
    }
    return true;
}
// Into the range by octaves, if it can be.
bool fold(const Voice& v, const Pattern& p, PitchStep& s) {
    const int n = std::max<int>(1, v.ctx.scale.n);
    for (int k = 0; k < 3 && !inRange(v, p, s); ++k) {
        const int m = realizeIn(s.notes[0], p.authored, v.cfg.registerBase);
        shiftStep(s, m > v.cfg.constraints.high ? -n : n);
    }
    return inRange(v, p, s);
}

struct Ctx {
    Voice& v;
    Pattern& p;
    const VarySpec& s;
    MusicalTime barLen;
    Rng r;
};

bool pitchLane(Ctx& x) {
    Idx ix; eligibleNotes(x.p, ix);
    if (ix.empty()) return false;
    const int I = x.s.intensity;
    bool ch = false;
    auto write = [&](int i, PitchStep st) {
        if (!fold(x.v, x.p, st) || st == x.p.pitch.at(i)) return;
        x.p.pitch.at(i) = st; ch = true;
    };
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: {
            int64_t sum = 0;
            for (int i : ix) sum += x.p.pitch.at(i).notes[0].degree;
            const int centre = static_cast<int>(sum / static_cast<int64_t>(ix.size()));
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) {
                PitchStep st = x.p.pitch.at(i);
                const int nd = newDegree(x.v, x.p, st.notes[0], pitchStrength(x.v, x.p, i, x.barLen), I, x.s.op == VaryOp::Regenerate, centre, x.r);
                if (nd == -1000) continue;
                shiftStep(st, nd - st.notes[0].degree);
                write(i, st);
            }
            return ch;
        }
        case VaryOp::Rotate: case VaryOp::Reverse: {
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            if (ix.size() < 2) return false;
            if (x.s.op == VaryOp::Rotate) rotateAt(x.p.pitch, ix, rotation(static_cast<int>(ix.size()), I, x.r));
            else reverseAt(x.p.pitch, ix, 0, static_cast<int>(ix.size()) - 1);
            return true;
        }
        case VaryOp::Invert: {                                     // mirrored within the stretch's own compass
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            int lo = 1 << 14, hi = -(1 << 14);
            for (int i : ix) { lo = std::min<int>(lo, x.p.pitch.at(i).notes[0].degree); hi = std::max<int>(hi, x.p.pitch.at(i).notes[0].degree); }
            if (hi <= lo) return false;
            for (int i : ix) {
                PitchStep st = x.p.pitch.at(i);
                shiftStep(st, lo + hi - 2 * st.notes[0].degree);
                write(i, st);
            }
            return ch;
        }
        default: return false;
    }
}

// Octave: toward the voice's register centre at low intensity (narrowing), away from it at high (widening).
bool octaveLane(Ctx& x) {
    if (x.s.op != VaryOp::Vary && x.s.op != VaryOp::Regenerate) return false;
    Idx ix; eligibleNotes(x.p, ix);
    choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
    const int n = std::max<int>(1, x.v.ctx.scale.n);
    bool ch = false;
    for (int i : ix) {
        const int m = realizeIn(x.p.pitch.at(i).notes[0], x.p.authored, x.v.cfg.registerBase);
        const int toward = m >= x.v.cfg.registerBase ? -n : n;
        const bool in = x.r.below(1000) >= static_cast<uint64_t>(x.s.intensity);
        PitchStep a = x.p.pitch.at(i), b = a;
        shiftStep(a, in ? toward : -toward); shiftStep(b, in ? -toward : toward);
        if (inRange(x.v, x.p, a)) { x.p.pitch.at(i) = a; ch = true; }
        else if (inRange(x.v, x.p, b)) { x.p.pitch.at(i) = b; ch = true; }
    }
    return ch;
}

// Rhythm: where the notes fall. Vary moves notes to nearby rests (a step or two toward strong positions at low
// intensity; further, toward weak positions — syncopation — at high); Regenerate redistributes the notes of a
// chosen set of positions. Both keep the number of notes. Rotate and Reverse move a stretch; Invert swaps notes
// and rests. Ties stay with their note.
bool rhythmLane(Ctx& x) {
    using T = RhythmStep::Type;
    auto& L = x.p.rhythm;
    const int len = L.length;
    if (len < 2) return false;
    const bool anchor = x.v.cfg.engine == EngineType::Steps && x.v.cfg.steps.anchorFirst;
    auto tied = [&](int i) { return L.at((i + 1) % len).type == T::Tie; };
    Idx ix;
    for (int i = anchor ? 1 : 0; i < len; ++i)
        if (!isProtected(L, i, Agent::Variation) && L.at(i).type != T::Tie && !tied(i)) ix.push_back(i);
    if (ix.empty()) return false;
    const int I = x.s.intensity;
    const int before = triggers(x.p);
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: {
            Idx on;
            for (int i : ix) if (L.at(i).type == T::Trigger) on.push_back(i);
            choose(on, varyCount(x.s.extent, static_cast<int>(on.size())), x.r);
            const int perBar = static_cast<int>(std::max<MusicalTime>(2, x.barLen / std::max<MusicalTime>(1, x.v.cfg.stepLen)));
            const int reach = 1 + I * std::max(0, perBar / 2 - 1) / 1000;
            for (int t : on) {
                FixedVector<int, kMaxSteps> cand; FixedVector<uint32_t, kMaxSteps> w;
                for (int r : ix) {
                    if (L.at(r).type != T::Rest) continue;
                    const int dd = r > t ? r - t : t - r, dist = std::min(dd, len - dd);
                    if (dist == 0 || dist > reach) continue;
                    cand.push_back(r);
                    w.push_back(placement(strength(x.v, r, x.barLen), I) * 1000u / static_cast<uint32_t>(1000 + (dist - 1) * (1000 - I)));
                }
                const int c = x.r.weighted(w.span());
                if (c < 0) continue;
                std::swap(L.at(t), L.at(cand[static_cast<std::size_t>(c)]));
                ch = true;
            }
            break;
        }
        case VaryOp::Regenerate: {
            choose(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            int notes = 0;
            for (int i : ix) if (L.at(i).type == T::Trigger) ++notes;
            Idx pool = ix;
            for (int i : ix) { if (L.at(i).type == T::Trigger) { L.at(i).type = T::Rest; L.at(i).ratchet = 1; } }
            for (int k = 0; k < notes && !pool.empty(); ++k) {
                FixedVector<uint32_t, kMaxSteps> w;
                for (int i : pool) w.push_back(placement(strength(x.v, i, x.barLen), I));
                const int c = x.r.weighted(w.span());
                L.at(pool[static_cast<std::size_t>(c)]).type = T::Trigger;
                pool[static_cast<std::size_t>(c)] = pool.back(); pool.pop_back();
            }
            ch = true;
            break;
        }
        case VaryOp::Rotate: case VaryOp::Reverse: {
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            if (ix.size() < 2) return false;
            if (x.s.op == VaryOp::Rotate) rotateAt(L, ix, rotation(static_cast<int>(ix.size()), I, x.r));
            else reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1);
            ch = true;
            break;
        }
        case VaryOp::Invert:
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            for (int i : ix) { L.at(i).type = L.at(i).type == T::Trigger ? T::Rest : T::Trigger; L.at(i).ratchet = 1; }
            ch = true;
            break;
        default: break;
    }
    if (ch && before > 0 && triggers(x.p) == 0) L.at(ix[0]).type = T::Trigger;   // never silence the voice entirely
    return ch;
}

// Velocity: small deviations at low intensity; wider contrast shaped by the metre (strong positions louder) at high.
bool velocityLane(Ctx& x) {
    auto& L = x.p.velocity;
    Idx ix; eligible(L, ix);
    if (ix.empty()) return false;
    const int I = x.s.intensity;
    const int lo = std::max(1, x.v.cfg.velLow - 15), hi = std::min(127, x.v.cfg.velHigh + 15);
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: {
            int sum = 0;
            for (int i : ix) sum += L.at(i).value;
            const int mean = sum / static_cast<int>(ix.size());
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) {
                const int shape = (strength(x.v, i, x.barLen) - 1) * I * 8 / 1000;
                const int val = x.s.op == VaryOp::Vary ? L.at(i).value + x.r.range(-(3 + I * 25 / 1000), 3 + I * 25 / 1000) + shape
                                                       : mean + 2 * shape + x.r.range(-(2 + I * 15 / 1000), 2 + I * 15 / 1000);
                const auto nv = static_cast<uint8_t>(std::clamp(val, lo, hi));
                if (nv != L.at(i).value) { L.at(i).value = nv; ch = true; }
            }
            return ch;
        }
        case VaryOp::Rotate: case VaryOp::Reverse:
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            if (ix.size() < 2) return false;
            if (x.s.op == VaryOp::Rotate) rotateAt(L, ix, rotation(static_cast<int>(ix.size()), I, x.r));
            else reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1);
            return true;
        case VaryOp::Invert: {                                     // loud ↔ soft within the stretch
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            int mn = 127, mx = 0;
            for (int i : ix) { mn = std::min<int>(mn, L.at(i).value); mx = std::max<int>(mx, L.at(i).value); }
            if (mx <= mn) return false;
            for (int i : ix) { L.at(i).value = static_cast<uint8_t>(mn + mx - L.at(i).value); L.at(i).accent = false; }
            return true;
        }
        default: return false;
    }
}

// Gate: small changes at low intensity; staccato against legato at high.
bool gateLane(Ctx& x) {
    auto& L = x.p.artic;
    Idx ix; eligible(L, ix);
    if (ix.empty()) return false;
    const int I = x.s.intensity;
    bool ch = false;
    switch (x.s.op) {
        case VaryOp::Vary: case VaryOp::Regenerate: {
            int sum = 0;
            for (int i : ix) sum += L.at(i).gatePermille;
            const int mean = sum / static_cast<int>(ix.size());
            choose(ix, varyCount(x.s.extent, static_cast<int>(ix.size())), x.r);
            for (int i : ix) {
                const int g = L.at(i).gatePermille;
                int ng;
                if (x.s.op == VaryOp::Vary) ng = g * (1000 + x.r.range(-(100 + I / 2), 100 + I * 7 / 10)) / 1000;
                else if (x.r.below(1000) < static_cast<uint64_t>(I)) ng = x.r.below(2) ? x.r.range(120, 300) : x.r.range(750, 1000);
                else ng = mean + x.r.range(-100, 100);
                const auto v = static_cast<uint16_t>(std::clamp(ng, 30, 1000));
                if (v != g) { L.at(i).gatePermille = v; ch = true; }
            }
            return ch;
        }
        case VaryOp::Rotate: case VaryOp::Reverse:
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            if (ix.size() < 2) return false;
            if (x.s.op == VaryOp::Rotate) rotateAt(L, ix, rotation(static_cast<int>(ix.size()), I, x.r));
            else reverseAt(L, ix, 0, static_cast<int>(ix.size()) - 1);
            return true;
        case VaryOp::Invert: {
            stretch(ix, std::max(2, varyCount(x.s.extent, static_cast<int>(ix.size()))), x.r);
            int mn = 1000, mx = 0;
            for (int i : ix) { mn = std::min<int>(mn, L.at(i).gatePermille); mx = std::max<int>(mx, L.at(i).gatePermille); }
            if (mx <= mn) return false;
            for (int i : ix) L.at(i).gatePermille = static_cast<uint16_t>(mn + mx - L.at(i).gatePermille);
            return true;
        }
        default: return false;
    }
}

// The Turing Machine's register, for pitch and rhythm together: its bits are both.
bool registerOp(Voice& v, const VarySpec& s, Rng& r) {
    const int len = turingLen(v);
    const uint64_t mask = turingMask(len), free = ~v.cfg.turing.bitLocks & mask;
    const uint64_t was = v.reg;
    Idx ix;
    for (int b = 0; b < len; ++b) if ((free >> b) & 1ull) ix.push_back(b);
    switch (s.op) {
        case VaryOp::Vary: {                                       // flips: as many as the extent, fewer at low intensity
            const int k = std::max(1, varyCount(s.extent, static_cast<int>(ix.size())) * std::max(300, s.intensity) / 1000);
            choose(ix, k, r);
            for (int b : ix) v.reg ^= 1ull << b;
            break;
        }
        case VaryOp::Regenerate: {
            choose(ix, varyCount(s.extent, static_cast<int>(ix.size())), r);
            for (int b : ix) v.reg = (v.reg & ~(1ull << b)) | (r.next() & (1ull << b));
            break;
        }
        case VaryOp::Rotate: { const int k = rotation(len, s.intensity, r); turingRotate(v, k); break; }
        case VaryOp::Invert: v.reg = (v.reg & ~free) | (~v.reg & free); break;
        case VaryOp::Reverse: {
            uint64_t o = 0;
            for (int b = 0; b < len; ++b) if ((v.reg >> b) & 1ull) o |= 1ull << (len - 1 - b);
            v.reg = (o & free) | (v.reg & ~free);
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
        case EngineType::Steps: case EngineType::Euclidean: case EngineType::Turing: return true;
        default: return false;
    }
}
uint8_t varyLanes(const Voice& v) {
    if (!voiceVaries(v)) return 0;
    return v.cfg.engine == EngineType::Euclidean ? static_cast<uint8_t>(VaryAll & ~VaryRhythm) : static_cast<uint8_t>(VaryAll);
}

void varyReset(Voice& v) {
    VarState& s = v.var;
    s.undoN = s.undoHead = s.redoN = s.redoHead = 0;
    s.slotMask = 0;
    s.ov = TuringOverlay{};
    take(v, s.reference);
    s.touched = s.differs = s.pending = false;
}

void varyKeep(Voice& v) { take(v, v.var.work); }

void varyCarry(Voice& v) {
    VarState& s = v.var;
    const int64_t was = s.work.step;
    v.mem.currentMutable() = s.work.p;                             // locks as they were
    if (registerMode(v)) { v.reg = regNow(v, s.work); s.ov = s.work.ov; }
    auto move = [&](VarSnap& x) { x.step -= was; };
    for (auto& x : s.undo) move(x);
    for (auto& x : s.redo) move(x);
    for (auto& x : s.slots) move(x);
    move(s.reference);
    s.pending = false;
}

bool varyVoice(Voice& v, const VarySpec& spec, MusicalTime barLen, MusicalTime at) {
    if (!voiceVaries(v)) return false;
    VarState& vs = v.var;
    VarySpec s = spec;
    s.targets = static_cast<uint8_t>(s.targets & varyLanes(v));
    const uint32_t serial = ++vs.serial;
    vs.log[static_cast<std::size_t>(vs.logN++ % kVarLog)] = {serial, at, s};
    if (!s.targets) return false;
    take(v, vs.work);                                              // as it was: for undo
    if (s.source == VarySource::Reference) put(v, vs.reference);
    Pattern& p = v.mem.currentMutable();
    Ctx x{v, p, s, barLen, Rng(vs.seed, serial)};
    const bool reg = registerMode(v);
    if (s.targets & VaryVelocity) spread(p.velocity, p.rhythm.length);
    if (s.targets & VaryGate) spread(p.artic, p.rhythm.length);
    if (!reg && (s.targets & (VaryPitch | VaryOctave)) && p.pitch.length == 1 && p.pitch.advance == AdvanceMode::PerTrigger &&
        triggers(p) > 1 && !p.pitch.isLocked(0)) {                // a single-note line gets a pitch step per note
        for (int i = 1; i < triggers(p); ++i) p.pitch.at(i) = p.pitch.at(0);
        p.pitch.length = static_cast<uint16_t>(triggers(p));
    }
    if (reg && (s.targets & VaryPitch) && (s.targets & VaryRhythm)) {
        registerOp(v, s, x.r);
        if (s.targets & VaryOctave) {                              // octave on the layer, over the new register
            std::array<int16_t, kTuringMax> was{};
            for (int i = 0; i < p.pitch.length && i < kTuringMax; ++i) was[static_cast<std::size_t>(i)] = p.pitch.at(i).notes.empty() ? 0 : p.pitch.at(i).notes[0].degree;
            octaveLane(x);
            for (int i = 0; i < p.pitch.length && i < kTuringMax; ++i)
                if (!p.pitch.at(i).notes.empty() && p.pitch.at(i).notes[0].degree != was[static_cast<std::size_t>(i)])
                    vs.ov.degree[static_cast<std::size_t>(i)] = static_cast<int8_t>(std::clamp(vs.ov.degree[static_cast<std::size_t>(i)] + p.pitch.at(i).notes[0].degree - was[static_cast<std::size_t>(i)], -60, 60));
        }
    } else if (reg) {                                              // pitch alone or rhythm alone: the layer over the register
        std::array<int16_t, kTuringMax> deg{};
        std::array<uint8_t, kTuringMax> on{};
        const int n = std::min<int>(p.pitch.length, kTuringMax), m = std::min<int>(p.rhythm.length, kTuringMax);
        for (int i = 0; i < n; ++i) deg[static_cast<std::size_t>(i)] = p.pitch.at(i).notes.empty() ? 0 : p.pitch.at(i).notes[0].degree;
        for (int i = 0; i < m; ++i) on[static_cast<std::size_t>(i)] = p.rhythm.at(i).type == RhythmStep::Type::Trigger;
        if (s.targets & VaryPitch) pitchLane(x);
        if (s.targets & VaryOctave) octaveLane(x);
        if (s.targets & VaryRhythm) rhythmLane(x);
        for (int i = 0; i < n; ++i) {
            const auto k = static_cast<std::size_t>(i);
            if (!p.pitch.at(i).notes.empty() && p.pitch.at(i).notes[0].degree != deg[k])
                vs.ov.degree[k] = static_cast<int8_t>(std::clamp(vs.ov.degree[k] + p.pitch.at(i).notes[0].degree - deg[k], -60, 60));
        }
        for (int i = 0; i < m; ++i) {
            const auto k = static_cast<std::size_t>(i);
            const bool now = p.rhythm.at(i).type == RhythmStep::Type::Trigger;
            if (now != (on[k] != 0)) vs.ov.gate[k] = now ? 2 : 1;
        }
    } else {
        if (s.targets & VaryPitch) pitchLane(x);
        if (s.targets & VaryOctave) octaveLane(x);
        if (s.targets & VaryRhythm) rhythmLane(x);
    }
    if (s.targets & VaryVelocity) velocityLane(x);
    if (s.targets & VaryGate) gateLane(x);
    if (same(v, vs.work)) return false;
    committed(v);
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
            break;
        case VaryMemOp::Redo:
            if (!vs.redoN) return false;
            take(v, vs.work);
            push(vs.undo, vs.undoHead, vs.undoN, vs.work);
            put(v, pop(vs.redo, vs.redoHead, vs.redoN));
            break;
        case VaryMemOp::Original:
        case VaryMemOp::Reference:
        case VaryMemOp::Recall: {
            if (op == VaryMemOp::Recall && (slot < 0 || slot >= kVarSlots || !(vs.slotMask & (1u << slot)))) return false;
            take(v, vs.work);
            if (op == VaryMemOp::Original) {
                if (vs.redoN == kVarHistory) --vs.redoN;               // its free place is the scratch
                VarSnap& o = vs.redo[static_cast<std::size_t>(vs.redoHead)];
                o.p = v.mem.original(); o.reg = v.regInitial; o.ov = TuringOverlay{}; o.step = 0;
                put(v, o);
            } else {
                put(v, op == VaryMemOp::Reference ? vs.reference : vs.slots[static_cast<std::size_t>(slot)]);
            }
            if (same(v, vs.work)) return false;
            committed(v);
            return true;
        }
        case VaryMemOp::Store:
            if (slot < 0 || slot >= kVarSlots) return false;
            take(v, vs.slots[static_cast<std::size_t>(slot)]);
            vs.slotMask = static_cast<uint8_t>(vs.slotMask | (1u << slot));
            vs.touched = true;
            return false;
        case VaryMemOp::Promote:
            take(v, vs.reference);
            vs.differs = false;
            vs.touched = true;
            return false;
        case VaryMemOp::Freeze:
            vs.freeze = slot != 0;
            return false;
        case VaryMemOp::Cancel:
            vs.pending = false;
            return false;
        case VaryMemOp::Phrase:
            take(v, vs.work);
            put(v, vs.incoming);
            v.rpos = v.ppos = v.vpos = v.apos = v.prpos = 0;   // the phrase plays from its beginning
            if (same(v, vs.work)) return false;
            committed(v);
            return true;
    }
    vs.touched = true;
    vs.differs = !same(v, vs.reference);
    return true;
}

} // namespace genseq
