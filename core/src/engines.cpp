// Layer sources and the tintinnabuli rule (ARCHITECTURE §7, §8).
#include <algorithm>
#include <climits>
#include "genseq/voice.hpp"

namespace genseq {

const char* toString(EngineType t) {
    switch (t) {
        case EngineType::Steps: return "steps";
        case EngineType::Turing: return "turing";
        case EngineType::Markov: return "markov";
        case EngineType::Cellular: return "cellular";
        case EngineType::Euclidean: return "euclidean";
        case EngineType::Drone: return "drone";
        case EngineType::TintMelody: return "tintinnabuli-melody";
        case EngineType::Tintinnabuli: return "tintinnabuli";
        case EngineType::Isorhythm: return "isorhythm";
        case EngineType::Pendulum: return "pendulum";
        case EngineType::Additive: return "additive";
        case EngineType::Canon: return "canon";
        case EngineType::Chords: return "chords";
        case EngineType::Counterpoint: return "counterpoint";
        case EngineType::Echo: return "echo";
        case EngineType::Live: return "live";
        case EngineType::Motif: return "motif";
        case EngineType::Coincide: return "coincide";
    }
    return "steps";
}
bool parseEngineType(std::string_view s, EngineType& out) {
    for (int i = 0; i <= static_cast<int>(EngineType::Coincide); ++i) {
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
    v.rChoice = Rng(seed, streamId(u, "choice/live"));
    v.rHuman = Rng(seed, streamId(u, "perform/human"));
    v.rRatchet = Rng(seed, streamId(u, "perform/ratchet"));
    v.rFill = Rng(seed, streamId(u, "perform/fill"));
    v.rOrn = Rng(seed, streamId(u, "perform/ornament"));
    v.rFit = Rng(seed, streamId(u, "generate/fit"));
    v.rMotif = Rng(seed, streamId(u, "compose/motif"));
    v.rMarkov = Rng(seed, streamId(u, "compose/markov"));
    v.rCell = Rng(seed, streamId(u, "compose/cellular"));
    v.var.seed = seed ^ streamId(u, "compose/vary");
    v.motifPhrase = 0; v.motifLastOp = -1; v.motifReturn = false; v.motifAway = 0;
    v.ornPrev = -1; v.ornEpoch = -1; v.ornTargetAt = kNever; v.ornTargetPitch = -1;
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
        if (v.cfg.constraints.gravityPermille >= 0)                  // Gravity counts time away from its anchor
            since = floorMod(prev - gravityAnchorPc(v.ctx, v.cfg.constraints), 12) == 0 ? 0 : since + 1;
        else since = floorMod(ref.degree, v.ctx.scale.n) == 0 ? 0 : since + 1;
    }
}

// Shift-register → (pitch, gate) mapping.
struct TuringOut { int16_t degree; bool trigger; };
// `frame` is the context the pattern's degrees are written in (its authored context): a voice that
// follows the chord weights degrees from that chord's root and, with chordFollow tones, favours its tones.
TuringOut turingMap(const Voice& v, const HarmonicContext& frame, uint64_t reg) {
    const auto& t = v.cfg.turing;
    int len = clampv(t.length, 2, 64);
    auto bit = [&](int i) -> uint64_t { return (reg >> (i % len)) & 1ull; };
    int pb = clampv(t.pitchBits, 1, 16);
    uint64_t value = 0;
    for (int i = 0; i < pb; ++i) value |= bit(i) << i;
    FixedVector<int16_t, 128> degs;
    FixedVector<uint32_t, 128> ws;
    for (int p = std::max(0, v.cfg.constraints.low); p <= std::min(127, v.cfg.constraints.high); ++p) {
        int d = degreeOfPitch(p, frame, v.cfg.registerBase);
        if (d == INT16_MIN) continue;
        const auto& mc = v.cfg.constraints;
        uint32_t w = v.cfg.weights[static_cast<std::size_t>(floorMod(mc.chordFollow ? d - frame.chordRootDegree : d, frame.scale.n))];
        if (mc.chordFollow >= 2 && chordPitchClasses(frame).has(p)) w = static_cast<uint32_t>(std::min<uint64_t>(0xFFFFFFFFu, uint64_t(w) * static_cast<uint64_t>(mc.chordTonePermille) / 1000));
        if (mc.gravityPermille > 0) {                               // Harmonic Gravity: toward the anchor
            const int lv = gravityLevel(p, frame, mc);
            if (!t.weighted) w = 1000;                                // the authentic machine's even spread, reweighted
            w = expWeight(w, gravityLogit(mc.gravityPermille, 0, lv, 1500, 0));
        }
        degs.push_back(static_cast<int16_t>(d));
        ws.push_back(w);
    }
    TuringOut o{0, true};
    if (!degs.empty()) {
        if (t.weighted || v.cfg.constraints.gravityPermille > 0) {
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


template <class L> void rotateLayer(L& layer, int r) {
    const int n = layer.length;
    if (n <= 1 || floorMod(r, n) == 0) return;
    auto copy = layer.steps;
    for (int i = 0; i < n; ++i) layer.steps[static_cast<std::size_t>(i)] = copy[static_cast<std::size_t>(floorMod(i + r, n))];
}

// --- Additive -------------------------------------------------------------
} // namespace
void additiveRebuildInto(Voice& v, Pattern& p);
namespace {
int presentCount(const Voice& v) { int k = 0; for (auto c : v.addCount) k += c > 0; return k; }
bool isRestElement(const PitchStep& s) { return s.notes.empty(); }

// Initial counts for the configured process.
void additiveInit(Voice& v) {
    const auto& ac = v.cfg.add;
    using M = AdditiveConfig::Mode;
    using P = AdditiveConfig::Process;
    const std::size_t n = v.addCount.size();
    const bool startFull = ac.process == P::Subtract || ac.process == P::SubtractAdd;
    for (std::size_t i = 0; i < n; ++i) {
        if (ac.mode == M::Extend) v.addCount[i] = 1;
        else if (ac.mode == M::Fill) v.addCount[i] = 0;                     // 0 = rest stays a rest
        else v.addCount[i] = startFull ? 1 : 0;
    }
    if (ac.mode == M::Extend && startFull)
        for (auto& c : v.addCount) c = static_cast<uint8_t>(std::max(1, ac.maxRepeat));
    if (ac.mode == M::Fill && startFull)
        for (std::size_t i = 0; i < n; ++i) v.addCount[i] = isRestElement(ac.phrase[i]) ? 1 : 0;
    if ((ac.mode == M::Expand || ac.mode == M::Reveal) && !startFull) {
        int need = std::max(0, std::min(ac.minimum, static_cast<int>(n)));
        for (std::size_t k = 0; k < v.addOrder.size() && need > 0; ++k, --need) v.addCount[v.addOrder[k]] = 1;
    }
    v.addStage = 0; v.addRepeat = 0; v.addPhase = 0;
}

void writeTuringStep(Pattern& p, int idx, const TuringOut& o) {
    p.pitch.at(idx) = PitchStep::single(o.degree);
    p.rhythm.at(idx).type = o.trigger ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest;
    p.rhythm.at(idx).duration = 1;
}

// Motif: the silence after a phrase (one draw), scaled by the live silence amount.
int motifSilence(Voice& v) {
    const auto& mc = v.cfg.motif;
    const int r = v.rMotif.range(std::min(mc.restMin, mc.restMax), std::max(mc.restMin, mc.restMax));
    return clampv(r * mc.silencePermille / 1000, 0, kMaxMotifDur * 4);
}

// Motif: write one phrase (its notes, then the answering chord, then silence) into the layers.
// Velocities rise toward two thirds of the phrase and fall away; the answer is quieter and held.
// `lead` is silence before the phrase (the intro); a texture scores each note as a chord.
void motifBuildInto(Voice& v, const MotifSeq& m, int silence, Pattern& p, int lead = 0) {
    const VoiceConfig& c = v.cfg;
    const auto& mc = c.motif;
    int r = 0, q = 0;
    const MotifTexture* tx = mc.textures.empty() ? nullptr : &mc.textures[v.motifPhrase % mc.textures.size()];
    const int n = motifNotes(m);
    int k = 0, last = 0;
    auto rhythm = [&](RhythmStep::Type t, int d) {
        while (d > 0 && r < kMaxSteps) { const int x = std::min(d, 65535); p.rhythm.steps[static_cast<std::size_t>(r++)] = {t, static_cast<uint16_t>(x)}; d -= x; }
    };
    rhythm(RhythmStep::Type::Rest, lead);
    // Modal reinterpretation: every degree sounds as in the chosen mode on the same tonic.
    ScaleShape mode;
    if (v.motifMode >= 0 && v.motifMode < static_cast<int>(mc.modes.size()))
        mode = ScaleShape::fromSet(ScaleLibrary::builtin().at(mc.modes[static_cast<std::size_t>(v.motifMode)]).pcs);
    const bool modal = mode.n && mode.n == v.ctx.scale.n;
    auto ref = [&](int d) {
        PitchRef pr; pr.degree = static_cast<int16_t>(d);
        if (modal) pr.alteration = static_cast<int8_t>(mode.offset(d) - v.ctx.scale.offset(d));
        return pr;
    };
    for (const auto& e : m) {
        if (e.rest) { rhythm(RhythmStep::Type::Rest, e.dur); continue; }
        if (q >= kMaxSteps || r >= kMaxSteps) break;
        rhythm(RhythmStep::Type::Trigger, e.dur);
        const int x = n > 1 ? k * 1000 / (n - 1) : 667;
        const int shape = x <= 667 ? x * 1000 / 667 : (1000 - x) * 1000 / 333;
        const int vel = tx && tx->velocity >= 0 ? tx->velocity : c.velLow + (c.velHigh - c.velLow) * (400 + 600 * shape / 1000) / 1000;
        PitchStep ps;                                  // the line first: the range fold follows it
        ps.notes.push_back(ref(e.degree));
        if (q < p.pitch.length && p.pitch.steps[static_cast<std::size_t>(q)].notes.size() >= 1 &&
            p.pitch.steps[static_cast<std::size_t>(q)].notes[0] == ps.notes[0]) ps.orn = p.pitch.steps[static_cast<std::size_t>(q)].orn;   // a restated note keeps its written ornament
        // The chord root below the note: reharmonized, or (consonant) moved off a chord holding a tritone.
        int R = tx && static_cast<std::size_t>(k) < v.motifHarm.size() ? v.motifHarm[static_cast<std::size_t>(k)] : 1;
        if (tx && mc.consonant) {
            const ScaleShape& sc = modal ? mode : v.ctx.scale;
            auto pc = [&](int d) { return floorMod(sc.offset(d), 12); };
            auto dim = [&](int r) { return floorMod(pc(e.degree + r + 4) - pc(e.degree + r), 12) == 6; };
            bool tritone = false;
            if (R != 1) tritone = dim(R);
            else {
                FixedVector<int, 9> ps; ps.push_back(pc(e.degree));
                for (auto d : tx->chord) if (d != 0 && !ps.full()) ps.push_back(pc(e.degree + d));
                for (std::size_t a = 0; a < ps.size(); ++a) for (std::size_t b = a + 1; b < ps.size(); ++b) tritone |= floorMod(ps[a] - ps[b], 12) == 6;
            }
            if (tritone) for (int r : {-4, -2, 0}) if ((mc.readings >> (r == 0 ? 0 : r == -2 ? 1 : 2) & 1u) && !dim(r)) { R = r; break; }
        }
        if (tx && R != 1) {
            // Re-read: the texture's shape, its tones below the note taken from a chord on root R
            // (the octaves of the note stay where they are).
            FixedVector<int16_t, 8> below;
            for (int x = -1; x >= -28 && !below.full(); --x)
                if (floorMod(x, 7) != 0 && (floorMod(x - R, 7) == 0 || floorMod(x - R, 7) == 2 || floorMod(x - R, 7) == 4)) below.push_back(static_cast<int16_t>(x));
            std::size_t j = 0;
            for (auto d : tx->chord) {
                if (d == 0 || ps.notes.full()) continue;
                const int dd = d < 0 && floorMod(d, 7) != 0 && j < below.size() ? below[j++] : d;
                ps.notes.push_back(ref(e.degree + dd));
            }
        } else if (tx) for (auto d : tx->chord) if (d != 0 && !ps.notes.full()) ps.notes.push_back(ref(e.degree + d));
        p.pitch.steps[static_cast<std::size_t>(q)] = ps;
        p.velocity.steps[static_cast<std::size_t>(q)].value = static_cast<uint8_t>(clampv(vel, 1, 127));
        p.artic.steps[static_cast<std::size_t>(q)].gatePermille = static_cast<uint16_t>(c.gatePermille);
        ++q; ++k; last = e.degree;
    }
    int rest = silence;
    if (!mc.response.empty() && q < kMaxSteps && r < kMaxSteps) {
        const int len = mc.responseSteps > 0 ? mc.responseSteps : std::max(1, silence);
        PitchStep ch;
        for (auto d : mc.response) { PitchRef pr; pr.degree = static_cast<int16_t>((mc.responseFromTonic ? 0 : last) + d); ch.notes.push_back(pr); }
        rhythm(RhythmStep::Type::Trigger, len);
        p.pitch.steps[static_cast<std::size_t>(q)] = ch;
        p.velocity.steps[static_cast<std::size_t>(q)].value = static_cast<uint8_t>(clampv((c.velLow + c.velHigh) / 2 * mc.responseVelocityPermille / 1000, 1, 127));
        p.artic.steps[static_cast<std::size_t>(q)].gatePermille = 1000;
        ++q;
        rest = std::max(0, silence - len);
    }
    rhythm(RhythmStep::Type::Rest, rest);
    if (r == 0) { p.rhythm.steps[0] = {RhythmStep::Type::Rest, 1}; r = 1; }
    if (q == 0) { p.pitch.steps[0] = PitchStep{}; q = 1; }
    p.rhythm.length = static_cast<uint16_t>(r);
    p.pitch.length = p.velocity.length = p.artic.length = static_cast<uint16_t>(q);
    p.pitch.advance = p.velocity.advance = p.artic.advance = AdvanceMode::PerTrigger;
    p.prob.length = 1; p.prob.advance = AdvanceMode::PerStep;
}

} // namespace

namespace {
int markovLen(const VoiceConfig& c);
void markovEventInto(Voice& v, Pattern& p, int idx, MarkovHist& h, Rng& r);
int cellWidth(const CellularConfig& c);
}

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
                writeTuringStep(p, i, turingMap(v, p.authored, r));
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
                case DroneConfig::Mode::Chord: case DroneConfig::Mode::Bass: break;   // written by the engine from the harmony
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
        case EngineType::Isorhythm: {
            const auto& ic = c.iso;
            // color
            if (!ic.color.empty()) {
                p.pitch.length = static_cast<uint16_t>(ic.color.size());
                for (std::size_t i = 0; i < ic.color.size(); ++i) p.pitch.steps[i] = ic.color[i];
            } else {
                generatePitchSeq(p, v, ic.colorGenerate > 0 ? ic.colorGenerate : 7, v.rGen);
            }
            // talea
            if (ic.euclidPulses >= 0) {
                FixedVector<uint8_t, kMaxSteps> e;
                euclidPattern(ic.euclidPulses, ic.euclidSteps, ic.euclidRotation, e);
                p.rhythm.length = static_cast<uint16_t>(e.size());
                for (std::size_t i = 0; i < e.size(); ++i) p.rhythm.steps[i] = {e[i] ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, 1};
            } else if (!ic.talea.empty()) {
                p.rhythm.length = static_cast<uint16_t>(ic.talea.size());
                for (std::size_t i = 0; i < ic.talea.size(); ++i) p.rhythm.steps[i] = ic.talea[i];
            }
            rotateLayer(p.pitch, ic.colorRotation);
            rotateLayer(p.rhythm, ic.taleaRotation);
            // independent accent cycle, advancing with the notes
            p.velocity.advance = p.artic.advance = AdvanceMode::PerTrigger;
            if (!ic.accents.empty()) {
                p.velocity.length = static_cast<uint16_t>(ic.accents.size());
                for (std::size_t i = 0; i < ic.accents.size(); ++i)
                    p.velocity.steps[i] = ic.accentsGraded
                        ? VelocityStep{ic.accents[i], ic.accents[i] >= (c.velHigh + c.velLow + 1) / 2}
                        : VelocityStep{static_cast<uint8_t>(ic.accents[i] ? c.velHigh : c.velLow), ic.accents[i] != 0};
            }
            break;
        }
        case EngineType::Pendulum:
            p.pitch.length = 1; p.pitch.at(0) = PitchStep::single(static_cast<int16_t>(c.pend.center));
            p.rhythm.length = 1; p.rhythm.at(0) = {RhythmStep::Type::Trigger, 1};
            v.pendCenter = c.pend.center;
            v.pendAmpPermille = std::max(0, c.pend.amplitude) * 1000;
            v.pendDir = c.pend.startDir >= 0 ? 1 : -1;
            if (c.pend.side == PendulumConfig::Side::Above) v.pendDir = 1;
            if (c.pend.side == PendulumConfig::Side::Below) v.pendDir = -1;
            break;
        case EngineType::Additive: {
            const auto& ac = c.add;
            const int n = static_cast<int>(ac.phrase.size());
            v.addOrder.clear();
            using O = AdditiveConfig::Order;
            switch (ac.order) {
                case O::Start: case O::Probability: for (int i = 0; i < n; ++i) v.addOrder.push_back(static_cast<uint8_t>(i)); break;
                case O::End: for (int i = n - 1; i >= 0; --i) v.addOrder.push_back(static_cast<uint8_t>(i)); break;
                case O::Center: {
                    int mid = (n - 1) / 2;
                    v.addOrder.push_back(static_cast<uint8_t>(mid));
                    for (int d = 1; d < n; ++d) {
                        if (mid - d >= 0) v.addOrder.push_back(static_cast<uint8_t>(mid - d));
                        if (mid + d < n) v.addOrder.push_back(static_cast<uint8_t>(mid + d));
                    }
                    break;
                }
                case O::List:
                    for (auto i : ac.listOrder) if (i < n) v.addOrder.push_back(i);
                    for (int i = 0; i < n; ++i)          // any element not listed comes last, in order
                        if (std::find(v.addOrder.begin(), v.addOrder.end(), static_cast<uint8_t>(i)) == v.addOrder.end()) v.addOrder.push_back(static_cast<uint8_t>(i));
                    break;
                case O::Random:
                    for (int i = 0; i < n; ++i) v.addOrder.push_back(static_cast<uint8_t>(i));
                    for (int i = n - 1; i > 0; --i) std::swap(v.addOrder[static_cast<std::size_t>(i)], v.addOrder[static_cast<std::size_t>(v.rGen.below(static_cast<uint64_t>(i + 1)))]);
                    break;
            }
            v.addCount.clear();
            for (int i = 0; i < n; ++i) v.addCount.push_back(0);
            additiveInit(v);
            additiveRebuildInto(v, p);
            break;
        }
        case EngineType::Canon:
            // Events mode has no pattern of its own; Pattern mode is derived in Engine::start.
            break;
        case EngineType::Motif: {
            const auto& mc = c.motif;
            v.motifOrig.clear();
            if (mc.motifs.empty()) {
                for (int i = 0; i < std::clamp(mc.generateCount, 1, kMaxMotifs); ++i) {
                    MotifSeq g; generateMotif(mc.generate, mc.durations, mc.finalSteps, v.rMotif, g); v.motifOrig.push_back(g);
                }
            } else v.motifOrig = mc.motifs;
            v.motifCur = v.motifOrig;
            v.motifPhrase = 0; v.motifLastOp = -1; v.motifReturn = false; v.motifAway = 0;
            v.motifSlot = mc.form.empty() ? 0 : static_cast<int8_t>(std::min<int>(mc.form[0].motif, static_cast<int>(v.motifOrig.size()) - 1));
            v.motifPhraseSeq = v.motifOrig[static_cast<std::size_t>(v.motifSlot)];
            v.motifVariant = v.motifPhraseSeq;
            motifBuildInto(v, v.motifPhraseSeq, motifSilence(v), p, mc.introSteps);   // the first phrase states the motif as it stands
            break;
        }
        case EngineType::Chords: {
            // the pitch layer holds the current voicing (written by the engine at every harmony change)
            p.pitch.length = 1; p.pitch.at(0) = PitchStep{};
            p.rhythm.length = 1;
            if (c.chords.nParts > 0) {
                p.rhythm.at(0) = {RhythmStep::Type::Trigger, 1};
            } else {
                int stepsPerBar = static_cast<int>(std::max<MusicalTime>(1, barLen / c.stepLen));
                p.rhythm.at(0) = {RhythmStep::Type::Trigger, static_cast<uint16_t>(c.chords.retriggerBars > 0 ? clampv(c.chords.retriggerBars * stepsPerBar, 1, 65535) : 0)};
                p.artic.at(0).gatePermille = 1000;
            }
            break;
        }
        case EngineType::Counterpoint: {
            // The pitches are chosen as the line is played; the pattern holds the rhythm (own rhythm)
            // and a placeholder pitch.
            p.pitch.length = 1;
            p.pitch.at(0) = PitchStep::single(0);
            if (c.cp.rhythm == CounterpointConfig::Rhythm::Own) {
                p.rhythm.length = static_cast<uint16_t>(clampv(c.steps.rhythmLen, 1, kMaxSteps));
                Prob dens = probFromPermille(c.steps.densityPermille);
                for (int i = 0; i < p.rhythm.length; ++i) {
                    bool trig = v.rGen.chance(dens) || (i == 0 && c.steps.anchorFirst);
                    p.rhythm.at(i) = {trig ? RhythmStep::Type::Trigger : RhythmStep::Type::Rest, 1};
                }
                generateVelocityWalk(p, c, c.steps.velLen, v.rGen);
                generateGates(p, c, c.steps.articLen, v.rGen);
            }
            break;
        }
        case EngineType::Markov: {
            markovTrain(v);
            const int len = markovLen(c);
            p.pitch.length = p.rhythm.length = static_cast<uint16_t>(len);
            p.pitch.advance = AdvanceMode::PerStep;
            for (int i = 0; i < len; ++i) markovEventInto(v, p, i, v.mkGen, v.rGen);
            v.mkGen.reset();
            generateVelocityWalk(p, c, len, v.rGen);
            break;
        }
        case EngineType::Cellular:
            cellularStart(v, p);
            generateVelocityWalk(p, c, cellWidth(c.cell), v.rGen);
            break;
        case EngineType::Tintinnabuli: case EngineType::Echo: case EngineType::Live: case EngineType::Coincide:
            break;   // a transformer: no own pattern beyond defaults
    }
    applyExplicit(p, c.explicitLayers);
    v.mem.establish(p);
    varyReset(v);
}

void turingClock(Voice& v) {
    int len = clampv(v.cfg.turing.length, 2, 64);
    Prob pf = turingFlipProb(v.cfg.turing.knob);
    bool flip = v.rTuring.chance(pf);                 // one draw per clock, always
    int idx = v.rpos % len;
    // Bit lock (register level): the bit entering at this cycle position never flips,
    // except for the deterministic Möbius inversion at knob −1.
    if ((v.cfg.turing.bitLocks >> idx) & 1ull) flip = (pf == kProbOne);
    if (v.var.freeze) flip = (pf == kProbOne);        // evolution frozen: the register loops as it is (the draw is made)
    if (flip && pf != 0 && pf != kProbOne) v.flips.push({v.stepIndex, -1});   // inserted at bit 0 after this shift
    v.reg = turingShift(v.reg, len, flip);
    // Step lock (pattern level): a locked step keeps its note / gate while the register evolves.
    Pattern& p = v.mem.currentMutable();
    TuringOut o = turingMap(v, p.authored, v.reg);
    // The musician's layer over the register (docs/VARIATION.md): a pitch-only or rhythm-only variation.
    if (idx < kTuringMax) {
        const auto k = static_cast<std::size_t>(idx);
        if (const int d = v.var.ov.degree[k]) {
            PitchStep s = PitchStep::single(o.degree + d);
            const int n = std::max<int>(1, v.ctx.scale.n);
            for (int t = 0; t < 3; ++t) {                  // into the voice's range by octaves
                const int m = realizeIn(s.notes[0], p.authored, v.cfg.registerBase);
                if (m > v.cfg.constraints.high) s.notes[0].degree = static_cast<int16_t>(s.notes[0].degree - n);
                else if (m < v.cfg.constraints.low) s.notes[0].degree = static_cast<int16_t>(s.notes[0].degree + n);
                else break;
            }
            o.degree = s.notes[0].degree;
        }
        if (v.var.ov.gate[k]) o.trigger = v.var.ov.gate[k] == 2;
    }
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
        const auto& mc = v.cfg.constraints;
        if (mc.resolutionPermille > 0)                           // melodic resolution: a changed note leans to the tonic, fifth and thirds
            for (std::size_t k = 0; k < w.size(); ++k) {
                const int rank = stabilityRankOfInterval(v.ctx.scale.offset(cand[k]));
                if (rank <= 2) w[k] = static_cast<uint32_t>(static_cast<uint64_t>(w[k]) * static_cast<uint64_t>(1000 + mc.resolutionPermille * (3 - rank) / 2) / 1000u);
            }
        if (mc.gravityPermille > 0 && !cand.empty()) {           // Harmonic Gravity: a changed note leans toward the anchor
            FixedVector<int, 64> lv;
            int64_t mean = 0;
            for (int deg : cand) {
                PitchRef x = ref; x.degree = static_cast<int16_t>(deg);
                lv.push_back(gravityLevel(realizeIn(x, p.authored, v.cfg.registerBase), p.authored, mc));
                mean += lv.back();
            }
            mean = mean * 1000 / static_cast<int64_t>(cand.size());
            for (std::size_t k = 0; k < w.size(); ++k) w[k] = expWeight(w[k], gravityLogit(mc.gravityPermille, 0, lv[k], mean, 0));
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
    const int size = v.rMutWhat.range(4, 16);          // sequenced: operand order is unspecified in C++
    int delta = size * (v.rMutWhat.below(2) ? 1 : -1);
    sv.v.value = static_cast<uint8_t>(clampv(static_cast<int>(sv.v.value) + delta, v.cfg.velLow, v.cfg.velHigh));
    v.mem.change(LayerKind::Velocity, i, sv);
    return true;
}

} // namespace

bool mutateVoice(Voice& v) {
    const VoiceConfig& c = v.cfg;
    if (c.engine == EngineType::Drone || c.engine == EngineType::Tintinnabuli || c.engine == EngineType::Pendulum ||
        c.engine == EngineType::Additive || c.engine == EngineType::Canon || c.engine == EngineType::Chords ||
        c.engine == EngineType::Counterpoint || c.engine == EngineType::Motif) return false;   // their layers are written by the process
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
    if (v.cfg.engine == EngineType::Motif) { v.motifReturn = true; return; }   // at the next phrase
    if (v.cfg.engine == EngineType::Turing && !v.cfg.turing.extended) {
        v.reg = v.regInitial;
        v.flips.clear();
        return;
    }
    v.mem.restoreOriginal();
}


// ---------------------------------------------------------------------------
// Pendulum: one note per step; the state is plain integers (saved with the voice).
void pendulumClock(Voice& v) {
    const PendulumConfig& pc = v.cfg.pend;
    using S = PendulumConfig::Side;
    using E = PendulumConfig::Envelope;
    const int amp = v.pendAmpPermille / 1000;
    int lo = pc.side == S::Above ? 0 : -amp;
    int hi = pc.side == S::Below ? 0 : amp;
    {   // keep the swing inside the voice's range: the turning points move in, the shape stays
        const int base = tonicMidi(v.cfg.registerBase, v.ctx.tonic);
        auto midiOf = [&](int d) { return base + v.ctx.scale.offset(d); };
        while (hi > 0 && midiOf(v.pendCenter + hi) > v.cfg.constraints.high) --hi;
        while (lo < 0 && midiOf(v.pendCenter + lo) < v.cfg.constraints.low) ++lo;
    }
    auto swingDone = [&] {                       // a return to (or crossing of) the centre
        ++v.pendSwings;
        // a full period is two returns when the pendulum swings both ways, one when it swings to one side
        const bool both = pc.side == S::Both;
        if (pc.fullPeriod && both && v.pendSwings % 2 != 0) return;
        const uint32_t periods = pc.fullPeriod && both ? v.pendSwings / 2 : v.pendSwings;
        const int initial = std::max(0, pc.amplitude) * 1000;
        const int minP = std::max(0, pc.minAmp) * 1000, maxP = std::max(pc.minAmp, pc.maxAmp) * 1000;
        int a = v.pendAmpPermille;
        switch (pc.envelope) {
            case E::Constant: break;
            case E::Expand: a += pc.growth * 1000; if (a > maxP) a = pc.restart ? initial : maxP; break;
            case E::Contract: a -= pc.growth * 1000; if (a < minP) a = pc.restart ? initial : minP; break;
            case E::Breathe:
                a += v.pendBreathe * pc.growth * 1000;
                if (a >= maxP) { a = maxP; v.pendBreathe = -1; }
                if (a <= minP) { a = minP; v.pendBreathe = 1; }
                break;
            case E::Damped:
                a = static_cast<int>(static_cast<int64_t>(a) * pc.dampPermille / 1000);
                if (a < minP) a = pc.restart ? initial : minP;
                break;
        }
        v.pendAmpPermille = a;
        if (pc.centerEvery > 0 && periods % static_cast<uint32_t>(pc.centerEvery) == 0) {
            if (!pc.centerPath.empty()) v.pendCenter = pc.centerPath[static_cast<std::size_t>(++v.pendCenterIdx) % pc.centerPath.size()];
            else v.pendCenter += pc.centerStep;
        }
    };
    if (!v.pendStarted) {
        v.pendStarted = true;
        v.pendPos = 0;
        if (!pc.centerPath.empty()) v.pendCenter = pc.centerPath[0];
        v.pendHold = pc.holdCenter;
    } else if (v.pendHold > 0) {
        --v.pendHold;
    } else if (amp == 0) {
        swingDone();                             // at rest: the envelope still evolves
    } else {
        const int prev = v.pendPos;
        int next = prev + v.pendDir * std::max(1, pc.stride);
        bool turn = false;
        if (next >= hi && v.pendDir > 0) { next = hi; turn = true; }
        if (next <= lo && v.pendDir < 0) { next = lo; turn = true; }
        v.pendPos = next;
        const bool atCentre = next == 0;
        const bool crossed = (prev < 0 && next > 0) || (prev > 0 && next < 0);
        if (turn) { v.pendDir = -v.pendDir; if (!atCentre) v.pendHold = pc.repeatExtremes; }
        if (atCentre || crossed) {
            if (atCentre) v.pendHold = pc.holdCenter;
            if (prev != 0) swingDone();
        }
    }
    Pattern& p = v.mem.currentMutable();
    p.pitch.at(0) = PitchStep::single(static_cast<int16_t>(v.pendCenter + v.pendPos));
    int dur = 1;
    const int a = v.pendAmpPermille / 1000;
    if (pc.physicalTiming && a > 0) dur = 1 + (std::max(1, pc.slowest) - 1) * v.pendPos * v.pendPos / (a * a);
    p.rhythm.at(0) = {RhythmStep::Type::Trigger, static_cast<uint16_t>(dur)};
}

// ---------------------------------------------------------------------------
// Additive: rebuild the pitch and rhythm layers from the element counts.
void additiveRebuild(Voice& v) { additiveRebuildInto(v, v.mem.currentMutable()); }

void additiveRebuildInto(Voice& v, Pattern& p) {
    const auto& ac = v.cfg.add;
    using M = AdditiveConfig::Mode;
    const std::size_t n = ac.phrase.size();
    int r = 0, q = 0;
    auto durOf = [&](std::size_t i) { return ac.durations.empty() ? uint16_t{1} : std::max<uint16_t>(1, ac.durations[i % ac.durations.size()]); };
    auto put = [&](const PitchStep& ps, uint16_t d) {
        if (r >= kMaxSteps) return;
        if (isRestElement(ps)) { p.rhythm.steps[static_cast<std::size_t>(r++)] = {RhythmStep::Type::Rest, d}; return; }
        if (q >= kMaxSteps) return;
        p.rhythm.steps[static_cast<std::size_t>(r++)] = {RhythmStep::Type::Trigger, d};
        p.pitch.steps[static_cast<std::size_t>(q++)] = ps;
    };
    const PitchStep rest{};
    for (std::size_t i = 0; i < n; ++i) {
        const PitchStep& e = ac.phrase[i];
        const uint16_t d = durOf(i);
        switch (ac.mode) {
            case M::Expand: case M::Extend:
                for (int k = 0; k < v.addCount[i]; ++k) put(e, d);
                break;
            case M::Reveal:
                put(v.addCount[i] ? e : rest, d);
                break;
            case M::Fill: {
                if (!isRestElement(e) || !v.addCount[i]) { put(e, d); break; }
                // copy the nearest sounding element at least fillOffset places earlier
                const PitchStep* src = nullptr;
                for (std::size_t k = 0; k < n && !src; ++k) {
                    const PitchStep& c2 = ac.phrase[static_cast<std::size_t>(floorMod(static_cast<int>(i) - std::max(1, ac.fillOffset) - static_cast<int>(k), static_cast<int>(n)))];
                    if (!isRestElement(c2)) src = &c2;
                }
                put(src ? *src : rest, d);
                break;
            }
        }
    }
    if (r == 0) { p.rhythm.steps[0] = {RhythmStep::Type::Rest, 1}; r = 1; }
    if (q == 0) { p.pitch.steps[0] = PitchStep{}; q = 1; }
    p.rhythm.length = static_cast<uint16_t>(r);
    p.pitch.length = static_cast<uint16_t>(q);
    v.rpos = 0; v.ppos = 0;
}

// Move to the next stage. Returns silently when the process has finished.
void additiveAdvance(Voice& v) {
    const auto& ac = v.cfg.add;
    using M = AdditiveConfig::Mode;
    using P = AdditiveConfig::Process;
    using O = AdditiveConfig::Order;
    if (v.addPhase == 3) { additiveInit(v); additiveRebuild(v); return; }   // looping: the full phrase has sounded
    if (v.addPhase >= 2) return;
    const bool firstAdds = ac.process == P::Add || ac.process == P::AddSubtract;
    const bool adding = (v.addPhase == 0) == firstAdds;
    const int n = static_cast<int>(v.addCount.size());
    if (n == 0) { v.addPhase = 2; return; }
    // the elements this mode works on, and their target counts
    auto eligible = [&](int i) { return ac.mode != M::Fill || isRestElement(ac.phrase[static_cast<std::size_t>(i)]); };
    const int full = ac.mode == M::Extend ? std::max(1, ac.maxRepeat) : 1;
    const int empty = ac.mode == M::Extend ? 1 : 0;
    const int minPresent = (ac.mode == M::Expand || ac.mode == M::Reveal) ? std::max(0, ac.minimum) : 0;
    auto canAdd = [&](int i) { return eligible(i) && v.addCount[static_cast<std::size_t>(i)] < full; };
    auto canRemove = [&](int i) {
        if (!eligible(i) || v.addCount[static_cast<std::size_t>(i)] <= empty) return false;
        if (ac.mode == M::Expand || ac.mode == M::Reveal) return presentCount(v) > minPresent;
        return true;
    };
    int changed = 0;
    const int per = std::max(1, ac.perStage);
    auto orderAt = [&](int k) -> int {
        bool rev = !adding && ac.subtractReverse;
        return v.addOrder[static_cast<std::size_t>(rev ? n - 1 - k : k)];
    };
    if (adding && ac.order == O::Probability) {
        for (int k = 0; k < n; ++k) {
            int i = orderAt(k);
            bool draw = v.rMutWhat.chance(probFromPermille(ac.probPermille));   // one draw per element, always
            if (canAdd(i) && draw) { ++v.addCount[static_cast<std::size_t>(i)]; ++changed; }
        }
    } else {
        // Extend raises counts round by round: every element once before any twice.
        for (int round = 0; round < full && changed < per; ++round)
            for (int k = 0; k < n && changed < per; ++k) {
                int i = orderAt(k);
                const int c = v.addCount[static_cast<std::size_t>(i)];
                if (adding) {
                    if (canAdd(i) && (ac.mode != M::Extend || c == empty + round)) { ++v.addCount[static_cast<std::size_t>(i)]; ++changed; }
                } else {
                    if (canRemove(i) && (ac.mode != M::Extend || c == full - round)) { --v.addCount[static_cast<std::size_t>(i)]; ++changed; }
                }
            }
    }
    ++v.addStage;
    // has this direction finished?
    bool more = false;
    for (int i = 0; i < n && !more; ++i) more = adding ? canAdd(i) : canRemove(i);
    if (!more) {
        const bool twoWay = ac.process == P::AddSubtract || ac.process == P::SubtractAdd;
        if (twoWay && v.addPhase == 0) v.addPhase = 1;
        else if (ac.loop) v.addPhase = twoWay ? 0 : 3;
        else v.addPhase = 2;
    }
    additiveRebuild(v);
}

// ---------------------------------------------------------------------------
// Silent position moves, for discrete phasing. A rhythm step's own duration is not
// replayed: positions move exactly as if the step had been played, without sound.
bool skipStepSilently(Voice& v) {
    const Pattern& p = v.mem.current();
    const RhythmStep rs = p.rhythm.at(v.rpos);
    if (rs.type == RhythmStep::Type::Trigger) {
        if (p.pitch.advance == AdvanceMode::PerTrigger) v.ppos = (v.ppos + 1) % p.pitch.length;
        if (p.velocity.advance == AdvanceMode::PerTrigger) v.vpos = (v.vpos + 1) % p.velocity.length;
        if (p.artic.advance == AdvanceMode::PerTrigger) v.apos = (v.apos + 1) % p.artic.length;
        if (p.prob.advance == AdvanceMode::PerTrigger) v.prpos = (v.prpos + 1) % p.prob.length;
    }
    if (p.pitch.advance == AdvanceMode::PerStep) v.ppos = (v.ppos + 1) % p.pitch.length;
    if (p.velocity.advance == AdvanceMode::PerStep) v.vpos = (v.vpos + 1) % p.velocity.length;
    if (p.artic.advance == AdvanceMode::PerStep) v.apos = (v.apos + 1) % p.artic.length;
    if (p.prob.advance == AdvanceMode::PerStep) v.prpos = (v.prpos + 1) % p.prob.length;
    v.rpos = (v.rpos + 1) % p.rhythm.length;
    return true;
}
bool rewindStep(Voice& v) {
    const Pattern& p = v.mem.current();
    v.rpos = floorMod(v.rpos - 1, p.rhythm.length);
    const RhythmStep rs = p.rhythm.at(v.rpos);
    auto back = [](int& pos, int len) { pos = floorMod(pos - 1, len); };
    if (rs.type == RhythmStep::Type::Trigger) {
        if (p.pitch.advance == AdvanceMode::PerTrigger) back(v.ppos, p.pitch.length);
        if (p.velocity.advance == AdvanceMode::PerTrigger) back(v.vpos, p.velocity.length);
        if (p.artic.advance == AdvanceMode::PerTrigger) back(v.apos, p.artic.length);
        if (p.prob.advance == AdvanceMode::PerTrigger) back(v.prpos, p.prob.length);
    }
    if (p.pitch.advance == AdvanceMode::PerStep) back(v.ppos, p.pitch.length);
    if (p.velocity.advance == AdvanceMode::PerStep) back(v.vpos, p.velocity.length);
    if (p.artic.advance == AdvanceMode::PerStep) back(v.apos, p.artic.length);
    if (p.prob.advance == AdvanceMode::PerStep) back(v.prpos, p.prob.length);
    return true;
}

// ---------------------------------------------------------------------------
// Canon pitch transformations.
namespace {
// Scale degree at or below midi, and the chromatic remainder above it.
void degreeWithRemainder(int midi, const HarmonicContext& ctx, int registerBase, int& degree, int& rem) {
    for (int k = 0; k < 12; ++k) {
        int d = degreeOfPitch(midi - k, ctx, registerBase);
        if (d != INT16_MIN) { degree = d; rem = k; return; }
    }
    degree = 0; rem = 0;
}
int pitchOfDegree(int degree, const HarmonicContext& ctx, int registerBase) {
    return tonicMidi(registerBase, ctx.tonic) + ctx.scale.offset(degree);    // unclamped
}
} // namespace

int diatonicShift(int midi, int steps, const HarmonicContext& ctx, int registerBase) {
    if (ctx.scale.n == 0) return midi;
    int d, rem; degreeWithRemainder(midi, ctx, registerBase, d, rem);
    return pitchOfDegree(d + steps, ctx, registerBase) + rem;
}
int diatonicMirror(int midi, int axis, const HarmonicContext& ctx, int registerBase) {
    if (ctx.scale.n == 0) return 2 * axis - midi;
    int d, rem, a, arem;
    degreeWithRemainder(midi, ctx, registerBase, d, rem);
    degreeWithRemainder(axis, ctx, registerBase, a, arem);
    return pitchOfDegree(2 * a - d, ctx, registerBase) - rem;   // a raised note mirrors to a lowered one
}
int canonPitch(int midi, const CanonConfig& c, const HarmonicContext& ctx, int registerBase) {
    int p = midi;
    switch (c.inversion) {
        case CanonConfig::Inversion::None: break;
        case CanonConfig::Inversion::Chromatic: p = 2 * c.axis - p; break;
        case CanonConfig::Inversion::Diatonic: p = diatonicMirror(p, c.axis, ctx, registerBase); break;
    }
    if (c.interval) p = diatonicShift(p, c.interval, ctx, registerBase);
    return p + c.transpose;
}

// Motif: the next phrase. Draws, in order: develop or not, the development, its form, drift, the
// silence. The same number of draws whatever is chosen, except inside the development itself.
void motifAdvance(Voice& v) {
    const auto& mc = v.cfg.motif;
    ++v.motifPhrase;
    const bool develop = v.rMotif.chance(probFromPermille(mc.developPermille));
    std::array<uint32_t, kMotifOps> w{};
    for (int i = 0; i < kMotifOps; ++i) w[static_cast<std::size_t>(i)] = mc.weights[static_cast<std::size_t>(i)];
    if (mc.phrasePermille) {                                     // Phrase length: tilt toward lengthening or shortening developments
        auto tilt = [&](MotifOp o, int dir) {
            auto& x = w[static_cast<std::size_t>(o)];
            x = static_cast<uint32_t>(std::max<int64_t>(0, static_cast<int64_t>(x) * (1000 + dir * mc.phrasePermille * 3 / 2) / 1000));
        };
        tilt(MotifOp::Extend, 1); tilt(MotifOp::Augment, 1); tilt(MotifOp::Fragment, -1); tilt(MotifOp::Diminish, -1);
    }
    const int op = v.rMotif.weighted(std::span<const uint32_t>(w.data(), w.size()));
    const bool back = v.motifReturn || (mc.returnEvery > 0 && v.motifPhrase % static_cast<uint32_t>(mc.returnEvery) == 0);
    v.motifReturn = false;
    // The form: which motif this phrase states and whether varied (A′). Without one: motif A,
    // developed by chance. A run of the same varied statement repeats one variant.
    const int nm = static_cast<int>(v.motifOrig.size());
    bool varied = develop, reuse = false;
    int slot = 0;
    if (!mc.form.empty()) {
        const std::size_t fi = v.motifPhrase % mc.form.size();
        const MotifFormItem it = mc.form[fi];
        const MotifFormItem prev = mc.form[(fi + mc.form.size() - 1) % mc.form.size()];
        slot = std::clamp<int>(it.motif, 0, nm - 1);
        varied = it.varied;
        reuse = it.varied && prev == it && mc.form.size() > 1 && v.motifSlot == slot && v.motifLastOp >= 0;
    }
    v.motifSlot = static_cast<int8_t>(slot);
    MotifSeq& cur = v.motifCur[static_cast<std::size_t>(slot)];
    const MotifSeq& orig = v.motifOrig[static_cast<std::size_t>(slot)];
    MotifSeq phrase = cur;
    const int8_t lastOp = v.motifLastOp;
    v.motifLastOp = -1;
    int8_t mode = -1;
    FixedVector<int8_t, kMaxMotif> harm;
    if (back) {
        cur = orig;
        phrase = orig;
    } else if (reuse) {
        phrase = v.motifVariant; v.motifLastOp = lastOp; mode = v.motifVariantMode; harm = v.motifVariantHarm;
    } else if (varied && !mc.locked && op >= 0) {
        MotifSeq out;
        const MelodicConstraints& gc = v.cfg.constraints;
        auto pcOf = [&](int d) { return floorMod(v.ctx.tonic + v.ctx.scale.offset(d), 12); };
        if (static_cast<MotifOp>(op) == MotifOp::Modal) {
            // the line as it stands, in another mode on the same tonic
            if (!mc.modes.empty()) { mode = static_cast<int8_t>(v.rMotif.below(mc.modes.size())); v.motifLastOp = static_cast<int8_t>(op); }
        } else if (static_cast<MotifOp>(op) == MotifOp::Reharmonize) {
            // the line as it stands; each note re-read as root, third or fifth of its chord. Gravity weights
            // the readings toward stable chord roots; the line itself is untouched.
            if (!mc.textures.empty()) {
                static constexpr int kR[3] = {0, -2, -4};
                for (const auto& x : cur) {
                    if (x.rest) continue;
                    std::array<int, 3> rs{}; std::array<uint32_t, 3> ws{};
                    int n = 0; int64_t mean = 0;
                    for (int i = 0; i < 3; ++i) if (mc.readings >> i & 1u) { rs[static_cast<std::size_t>(n++)] = kR[i]; mean += gravityLevel(pcOf(x.degree + kR[i]), v.ctx, gc); }
                    mean = mean * 1000 / n;
                    for (int i = 0; i < n; ++i)
                        ws[static_cast<std::size_t>(i)] = expWeight(1000, gravityLogit(gc.gravityPermille, gc.pullPermille, gravityLevel(pcOf(x.degree + rs[static_cast<std::size_t>(i)]), v.ctx, gc), mean, 0));
                    harm.push_back(static_cast<int8_t>(rs[static_cast<std::size_t>(std::max(0, v.rMotif.weighted(std::span<const uint32_t>(ws.data(), static_cast<std::size_t>(n)))))]));
                }
                v.motifLastOp = static_cast<int8_t>(op);
            }
        } else if (static_cast<MotifOp>(op) == MotifOp::Transpose && gc.gravityPermille > 0 && mc.transposeMax > 0 && motifNotes(cur) > 0) {
            // Harmonic Gravity: the transposition is a weighted choice that draws the phrase's last
            // note toward the anchor, more strongly the longer the phrases have ended away from it.
            int lastDeg = 0;
            for (const auto& x : cur) if (!x.rest) lastDeg = x.degree;
            std::array<int, 14> ks{}; std::array<uint32_t, 14> ws{};
            int n = 0; int64_t mean = 0;
            for (int k = -mc.transposeMax; k <= mc.transposeMax && n < 14; ++k) if (k) { ks[static_cast<std::size_t>(n++)] = k; mean += gravityLevel(pcOf(lastDeg + k), v.ctx, gc); }
            mean = mean * 1000 / n;
            for (int i = 0; i < n; ++i)
                ws[static_cast<std::size_t>(i)] = expWeight(1000, gravityLogit(gc.gravityPermille, gc.pullPermille, gravityLevel(pcOf(lastDeg + ks[static_cast<std::size_t>(i)]), v.ctx, gc), mean, v.motifAway));
            const int k = ks[static_cast<std::size_t>(std::max(0, v.rMotif.weighted(std::span<const uint32_t>(ws.data(), static_cast<std::size_t>(n)))))];
            out = cur;
            for (auto& x : out) if (!x.rest) x.degree = static_cast<int16_t>(x.degree + k);
            phrase = out; v.motifLastOp = static_cast<int8_t>(op);
        } else if (developMotif(cur, static_cast<MotifOp>(op), v.rMotif, mc.transposeMax, out)) { phrase = out; v.motifLastOp = static_cast<int8_t>(op); }
        v.motifVariant = phrase; v.motifVariantMode = mode; v.motifVariantHarm = harm;
    }
    v.motifMode = mode; v.motifHarm = harm;
    const bool drift = v.rMotif.chance(probFromPermille(mc.driftPermille));
    if (drift && v.motifLastOp >= 0 && !mc.locked && !reuse) cur = phrase;
    v.motifPhraseSeq = phrase;
    {   // phrases since one ended on the anchor (Gravity's time term)
        int lastDeg = 0;
        for (const auto& x : phrase) if (!x.rest) lastDeg = x.degree;
        const int pc = floorMod(v.ctx.tonic + v.ctx.scale.offset(lastDeg), 12);
        v.motifAway = gravityLevel(pc, v.ctx, v.cfg.constraints) >= 4 ? 0 : std::min(v.motifAway + 1, 1000);
    }
    Pattern& p = v.mem.currentMutable();
    motifBuildInto(v, phrase, motifSilence(v), p);
    v.rpos = v.ppos = v.vpos = v.apos = v.prpos = 0;
}


// ---------------------------------------------------------------------------
// Markov chains (docs/MARKOV.md)
namespace {
int markovLen(const VoiceConfig& c) { return clampv(c.markov.length, 1, kMaxSteps); }
MusicalTime masterStep(const Voice& v) {
    return std::max<MusicalTime>(1, v.cfg.stepLen * v.clock.rateDen / std::max<int64_t>(1, v.clock.rateNum));
}
int degreeOfMidi(const Voice& v, int midi) {
    const int d = degreeOfPitch(nearestScalePitch(midi, v.ctx, 0), v.ctx, v.cfg.registerBase);
    return d == INT16_MIN ? 0 : d;
}
// Octaves that bring a pitch nearest the middle of the voice's range.
int octavesToward(const Voice& v, int midi) {
    const int centre = (v.cfg.constraints.low + v.cfg.constraints.high) / 2;
    return static_cast<int>(floorDiv(centre - midi + 6, 12));
}
// A degree folded by octaves into the voice's range.
int foldDegree(const Voice& v, int deg) {
    const int n = std::max<int>(1, v.ctx.scale.n);
    auto pitchOf = [&](int d) { PitchRef r; r.degree = static_cast<int16_t>(d); return realizeIn(r, v.ctx, v.cfg.registerBase); };
    for (int k = 0; k < 8 && pitchOf(deg) > v.cfg.constraints.high; ++k) deg -= n;
    for (int k = 0; k < 8 && pitchOf(deg) < v.cfg.constraints.low; ++k) deg += n;
    return deg;
}
// One event drawn from the model (rhythm, then pitch), written at `idx`; the history follows it.
void markovEventInto(Voice& v, Pattern& p, int idx, MarkovHist& h, Rng& r) {
    const MarkovConfig& m = v.cfg.markov;
    int rs = markovDraw(v.mk.rhythm, m.rhythmOrder, h.r1, h.r2, r);
    if (rs < 0) rs = markovRhythmState(false, 1);              // nothing learned: a note a step long
    const bool rest = markovRhythmRest(rs);
    const int steps = markovRhythmSteps(rs);
    const bool novel = r.chance(probFromPermille(m.noveltyPermille));   // one draw always
    int deg = 0;
    if (!rest) {
        const int ps = markovDraw(v.mk.pitch, m.order, h.p1, h.p2, r);
        if (ps >= 0 && !novel) deg = foldDegree(v, markovDegree(ps));
        else {                                                  // the voice's own weighted choice, near the last note
            const int prev = h.p2 >= 0 ? realizeIn(PitchRef{PitchRef::Kind::ScaleDegree, static_cast<int16_t>(markovDegree(h.p2))}, v.ctx, v.cfg.registerBase) : -1;
            const PitchRef ref = choosePitch(v.ctx, v.cfg.registerBase, v.cfg.weights, v.cfg.constraints, prev, 0, r);
            deg = ref.kind == PitchRef::Kind::ScaleDegree ? ref.degree : degreeOfMidi(v, ref.degree);
        }
    }
    if (!p.rhythm.isLocked(idx)) p.rhythm.at(idx) = {rest ? RhythmStep::Type::Rest : RhythmStep::Type::Trigger, static_cast<uint16_t>(steps)};
    if (!rest && !p.pitch.isLocked(idx)) p.pitch.at(idx) = PitchStep::single(deg);
    // the history follows what the pattern now holds (a locked step included)
    const RhythmStep& rr = p.rhythm.at(idx);
    const bool restNow = rr.type != RhythmStep::Type::Trigger;
    h.r1 = h.r2; h.r2 = static_cast<int8_t>(markovRhythmState(restNow, std::max<int>(1, rr.duration)));
    if (!restNow && !p.pitch.at(idx).notes.empty()) { h.p1 = h.p2; h.p2 = static_cast<int8_t>(markovPitchState(p.pitch.at(idx).notes[0].degree)); }
}
} // namespace

void markovTrain(Voice& v) {
    v.mk.clear();
    v.mkGen.reset(); v.mkHear.reset();
    MarkovHist h;
    int shift = 0;                                              // MIDI material: moved by octaves into the voice's register
    {
        int64_t sum = 0, n = 0;
        for (const auto& e : v.cfg.markov.corpus) if (e.midi && !e.rest) { sum += e.pitch; ++n; }
        if (n) shift = 12 * octavesToward(v, static_cast<int>(sum / n));
    }
    if (v.cfg.markov.hasModel) v.mk = v.cfg.markov.model;      // a saved model: as it was
    else for (const auto& e : v.cfg.markov.corpus) {
        if (e.start) h.reset();
        v.mk.learn(h, e.rest, e.midi ? degreeOfMidi(v, e.pitch + shift) : e.pitch, e.steps);
    }
    v.mkTrained = v.mk.learned;
    v.mkShift = 0; v.mkShiftSet = false;
    v.mkSeen = -1;
    v.mkPend = TakeNote{}; v.mkPend.len = -2;
    v.mkListening = v.cfg.markov.learnFrom >= 0 && v.cfg.markov.listen;
}

bool markovSameMaterial(const VoiceConfig& a, const VoiceConfig& b) {
    return a.engine == EngineType::Markov && b.engine == EngineType::Markov && !a.markov.hasModel && !b.markov.hasModel &&
           a.markov.corpus == b.markov.corpus;
}

void markovAdopt(Voice& v, const MarkovModel& m, uint32_t trained) {
    if (m.learned == trained) return;                           // nothing heard: training again gave the same model
    v.mk = m;
    v.mkTrained = trained;
    Pattern& p = v.mem.currentMutable();
    for (int i = 0; i < p.pitch.length && i < p.rhythm.length; ++i) markovEventInto(v, p, i, v.mkGen, v.rGen);
    v.mkGen.reset();
}

void markovClock(Voice& v) {
    Pattern& p = v.mem.currentMutable();
    const int idx = v.rpos % std::max<int>(1, p.rhythm.length);
    const bool fresh = v.rMarkov.chance(probFromPermille(v.cfg.markov.changePermille));   // one draw always
    if (fresh) { markovEventInto(v, p, idx, v.mkGen, v.rMarkov); return; }
    const RhythmStep& rr = p.rhythm.at(idx);                    // kept: the history follows the loop
    const bool rest = rr.type != RhythmStep::Type::Trigger;
    v.mkGen.r1 = v.mkGen.r2; v.mkGen.r2 = static_cast<int8_t>(markovRhythmState(rest, std::max<int>(1, rr.duration)));
    if (!rest && !p.pitch.at(idx).notes.empty()) { v.mkGen.p1 = v.mkGen.p2; v.mkGen.p2 = static_cast<int8_t>(markovPitchState(p.pitch.at(idx).notes[0].degree)); }
}

void markovHear(Voice& v, const Voice& src, MusicalTime from, MusicalTime upTo, bool live) {
    const MusicalTime step = masterStep(v), chordGap = std::max<MusicalTime>(1, step / 4);
    const MusicalTime breakGap = step * 4 * kMarkovMaxSteps;    // a silence this long ends a phrase
    MarkovHist local;
    MarkovHist& h = live ? v.mkHear : local;
    TakeNote pend = live ? v.mkPend : TakeNote{0, -2, 0, 0, 0};
    MusicalTime seen = live ? v.mkSeen : from - 1;
    auto steps = [&](MusicalTime x) { return static_cast<int>((x + step / 2) / step); };
    // The first note heard sets the octaves the source is moved by (so a melody played high is answered in this voice's register).
    int8_t shiftLocal = 0; bool setLocal = false;
    int8_t& shift = live ? v.mkShift : shiftLocal;
    bool& shiftSet = live ? v.mkShiftSet : setLocal;
    auto degreeHeard = [&](int pitch) {
        if (!shiftSet) { shift = static_cast<int8_t>(octavesToward(v, pitch)); shiftSet = true; }
        return degreeOfMidi(v, pitch + 12 * shift);
    };
    auto finish = [&](const TakeNote& a, MusicalTime nextOn) {   // a's note and the rest after it
        const MusicalTime ioi = nextOn - a.on;
        if (ioi >= breakGap) {
            v.mk.learn(h, false, degreeHeard(a.pitch), std::max(1, steps(a.len < 0 ? step : a.len)));
            h.reset();
            return;
        }
        const int total = std::max(1, steps(ioi));
        const int note = a.len < 0 ? total : clampv(steps(std::min(a.len, ioi)), 1, total);
        v.mk.learn(h, false, degreeHeard(a.pitch), note);
        if (total - note >= 1) v.mk.learn(h, true, 0, total - note);
    };
    for (std::size_t i = 0; i < src.heard.size(); ++i) {
        const TakeNote& n = src.heard[i];
        if (n.on <= seen || n.on < from || n.on >= upTo) continue;
        seen = n.on;
        if (pend.len != -2 && n.on - pend.on < chordGap) {      // the same onset: keep the top note
            if (n.pitch > pend.pitch) { pend.pitch = n.pitch; pend.len = n.len; }
            continue;
        }
        if (pend.len != -2) finish(pend, n.on);
        pend = n;
    }
    if (live) { v.mkPend = pend; v.mkSeen = seen; }
    else if (pend.len != -2) { v.mk.learn(h, false, degreeHeard(pend.pitch), std::max(1, steps(pend.len < 0 ? step : pend.len))); }
}

// ---------------------------------------------------------------------------
// Cellular automata (docs/CELLULAR.md)
namespace {
uint64_t cellMask(int w) { return w >= 64 ? ~0ull : ((1ull << w) - 1); }
bool cellAt(uint64_t row, int i, int w, bool wrap) {
    if (i < 0 || i >= w) { if (!wrap) return false; i = floorMod(i, w); }
    return (row >> i) & 1ull;
}
uint64_t elementaryNext(uint64_t row, int w, int rule, bool wrap) {
    uint64_t out = 0;
    for (int i = 0; i < w; ++i) {
        const int n = (cellAt(row, i - 1, w, wrap) ? 4 : 0) | (cellAt(row, i, w, wrap) ? 2 : 0) | (cellAt(row, i + 1, w, wrap) ? 1 : 0);
        if ((rule >> n) & 1) out |= 1ull << i;
    }
    return out;
}
int cellRows(const CellularConfig& c) { return c.kind == CellularConfig::Kind::Life ? clampv(c.rows, 1, kMaxCellRows) : 1; }
int cellWidth(const CellularConfig& c) { return clampv(c.width, 1, std::min(64, kMaxSteps)); }
uint64_t cellHash(const Voice& v) {
    uint64_t hsh = 1469598103934665603ull;
    for (int r = 0; r < cellRows(v.cfg.cell); ++r) hsh = (hsh ^ v.caRows[static_cast<std::size_t>(r)]) * 1099511628211ull;
    return hsh;
}
void cellSeed(Voice& v, bool random) {
    const CellularConfig& c = v.cfg.cell;
    const int w = cellWidth(c), rows = cellRows(c);
    v.caRows.fill(0);
    for (int r = 0; r < rows; ++r) {
        uint64_t bits = 0;
        if (random) { for (int i = 0; i < w; ++i) if (v.rCell.chance(probFromPermille(c.densityPermille))) bits |= 1ull << i; }
        else if (c.start == CellularConfig::Start::Written) bits = c.written[static_cast<std::size_t>(r)] & cellMask(w);
        else if (r == rows / 2) bits = 1ull << (w / 2);         // centre: one live cell
        v.caRows[static_cast<std::size_t>(r)] = bits;
    }
    v.caSeen.clear();
    v.caSeen.push(cellHash(v));
}
int cellDegree(const CellularConfig& c, int k) {
    if (!c.degrees.empty()) return c.degrees[static_cast<std::size_t>(k % static_cast<int>(c.degrees.size()))];
    return c.kind == CellularConfig::Kind::Life ? 2 * k : k;    // life: rows a third apart; elementary: neighbourhood = degree
}
void cellWrite(Voice& v, Pattern& p) {
    const CellularConfig& c = v.cfg.cell;
    const int w = cellWidth(c), rows = cellRows(c);
    for (int i = 0; i < w; ++i) {
        PitchStep s;
        if (c.kind == CellularConfig::Kind::Elementary) {
            const uint64_t row = v.caRows[0];
            if ((row >> i) & 1ull) {
                const int n = (cellAt(row, i - 1, w, c.wrap) ? 4 : 0) | 2 | (cellAt(row, i + 1, w, c.wrap) ? 1 : 0);
                PitchRef r; r.degree = static_cast<int16_t>(foldDegree(v, cellDegree(c, n))); s.notes.push_back(r);
            }
        } else {
            for (int r = 0; r < rows && static_cast<int>(s.notes.size()) < clampv(c.maxNotes, 1, kMaxChord); ++r)
                if ((v.caRows[static_cast<std::size_t>(r)] >> i) & 1ull) {
                    PitchRef pr; pr.degree = static_cast<int16_t>(foldDegree(v, cellDegree(c, r)));
                    bool dup = false;
                    for (const auto& q : s.notes) dup |= q.degree == pr.degree;   // two rows folded onto one pitch sound once
                    if (!dup) s.notes.push_back(pr);
                }
        }
        if (!p.pitch.isLocked(i)) p.pitch.at(i) = s;
        if (!p.rhythm.isLocked(i)) p.rhythm.at(i) = {s.notes.empty() ? RhythmStep::Type::Rest : RhythmStep::Type::Trigger, 1};
    }
}
} // namespace

void cellularStart(Voice& v, Pattern& p) {
    const CellularConfig& c = v.cfg.cell;
    v.caGen = 0; v.caReseeds = 0;
    cellSeed(v, c.start == CellularConfig::Start::Random);
    p.pitch.length = p.rhythm.length = static_cast<uint16_t>(cellWidth(c));
    p.pitch.advance = AdvanceMode::PerStep;
    cellWrite(v, p);
}

void cellularAdvance(Voice& v) {
    const CellularConfig& c = v.cfg.cell;
    const int w = cellWidth(c), rows = cellRows(c);
    if (c.kind == CellularConfig::Kind::Elementary) v.caRows[0] = elementaryNext(v.caRows[0], w, clampv(c.rule, 0, 255), c.wrap);
    else {
        std::array<uint64_t, kMaxCellRows> next{};
        for (int r = 0; r < rows; ++r)
            for (int i = 0; i < w; ++i) {
                int n = 0;
                for (int dr = -1; dr <= 1; ++dr)
                    for (int di = -1; di <= 1; ++di) {
                        if (!dr && !di) continue;
                        int rr = r + dr;
                        if (rr < 0 || rr >= rows) { if (!c.wrap) continue; rr = floorMod(rr, rows); }
                        n += cellAt(v.caRows[static_cast<std::size_t>(rr)], i + di, w, c.wrap) ? 1 : 0;
                    }
                const bool alive = (v.caRows[static_cast<std::size_t>(r)] >> i) & 1ull;
                if (alive ? ((c.survive >> n) & 1u) : ((c.birth >> n) & 1u)) next[static_cast<std::size_t>(r)] |= 1ull << i;
            }
        v.caRows = next;
    }
    ++v.caGen;
    bool dead = true;
    for (int r = 0; r < rows; ++r) if (v.caRows[static_cast<std::size_t>(r)]) dead = false;
    const uint64_t hsh = cellHash(v);
    bool repeat = false;
    for (std::size_t k = 0; k < v.caSeen.size(); ++k) if (v.caSeen[k] == hsh) repeat = true;
    if (c.reseed && (dead || repeat)) { cellSeed(v, true); ++v.caReseeds; }
    else v.caSeen.push(hsh);
    cellWrite(v, v.mem.currentMutable());
}


// ---------------------------------------------------------------------------
// Recording into pattern memory: notes become steps (onset → trigger, its length → ties, chords kept).
bool recordPatternWindow(Voice& v, const FixedVector<TakeNote, kMaxTake>& notes, MusicalTime w0, MusicalTime w1) {
    const MusicalTime step = masterStep(v);
    const int n = static_cast<int>(std::min<MusicalTime>(kMaxSteps, std::max<MusicalTime>(1, (w1 - w0 + step / 2) / step)));
    v.mem.capture();                                             // the pattern before, kept as a snapshot
    Pattern p = v.mem.current();
    p.authored = v.ctx;
    p.pitch.length = 0;
    p.pitch.advance = AdvanceMode::PerTrigger;
    p.rhythm.length = p.velocity.length = p.artic.length = static_cast<uint16_t>(n);
    p.velocity.advance = p.artic.advance = AdvanceMode::PerStep;
    p.prob.length = 1; p.prob.at(0).threshold = kProbOne;
    p.pitch.locks = LockMask{}; p.rhythm.locks = LockMask{}; p.pitch.locked = p.rhythm.locked = false;
    for (int i = 0; i < n; ++i) { p.rhythm.at(i) = {RhythmStep::Type::Rest, 1}; p.velocity.at(i) = {static_cast<uint8_t>((v.cfg.velLow + v.cfg.velHigh) / 2), false}; p.artic.at(i).gatePermille = 900; }
    std::array<int, kMaxSteps> endStep{};                        // the last step each onset's note covers
    bool any = false;
    for (const auto& x : notes) {
        if (x.on < w0 - step / 2 || x.on >= w1 - step / 2) continue;
        const int k = static_cast<int>((x.on - w0 + step / 2) / step);
        if (k < 0 || k >= n) continue;
        int deg = 0, rem = 0;
        degreeWithRemainder(x.pitch, v.ctx, v.cfg.registerBase, deg, rem);
        PitchRef r; r.degree = static_cast<int16_t>(deg); r.alteration = static_cast<int8_t>(rem);
        const MusicalTime len = x.len < 0 ? step : x.len;
        const int span = std::max(1, static_cast<int>((len + step / 2) / step));
        if (p.rhythm.at(k).type == RhythmStep::Type::Trigger) {   // a chord: another note at the same step
            if (!p.pitch.steps[static_cast<std::size_t>(p.pitch.length - 1)].notes.full()) p.pitch.steps[static_cast<std::size_t>(p.pitch.length - 1)].notes.push_back(r);
            endStep[static_cast<std::size_t>(k)] = std::max(endStep[static_cast<std::size_t>(k)], std::min(n - 1, k + span - 1));
            continue;
        }
        if (p.pitch.length >= kMaxSteps) break;
        PitchStep ps; ps.notes.push_back(r);
        p.pitch.steps[p.pitch.length++] = ps;
        p.rhythm.at(k) = {RhythmStep::Type::Trigger, 1};
        p.velocity.at(k) = {x.vel, false};
        endStep[static_cast<std::size_t>(k)] = std::min(n - 1, k + span - 1);
        const int64_t g = len * 1000 / (static_cast<int64_t>(step) * span);
        p.artic.at(k).gatePermille = static_cast<uint16_t>(clampv<int64_t>(g, 20, 1000));
        any = true;
    }
    if (!any) return false;
    // ties: a note's later steps, unless a new onset arrives first
    for (int k = 0; k < n; ++k) {
        if (p.rhythm.at(k).type != RhythmStep::Type::Trigger) continue;
        for (int j = k + 1; j <= endStep[static_cast<std::size_t>(k)] && p.rhythm.at(j).type == RhythmStep::Type::Rest; ++j) p.rhythm.at(j).type = RhythmStep::Type::Tie;
    }
    if (p.pitch.length == 0) p.pitch.length = 1;
    v.mem.currentMutable() = p;
    v.rpos = v.ppos = v.vpos = v.apos = v.prpos = 0;
    return true;
}

} // namespace genseq
