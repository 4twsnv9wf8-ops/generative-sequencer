// genseq — rule-weighted counterpoint (spec §20). See counterpoint.hpp for what it is and is not.
#include "genseq/counterpoint.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <span>

namespace genseq {

const char* toString(Strictness s) {
    switch (s) {
        case Strictness::Strict: return "strict";
        case Strictness::Moderate: return "moderate";
        case Strictness::Loose: return "loose";
        case Strictness::Free: return "free";
    }
    return "moderate";
}
bool parseStrictness(const char* s, Strictness& out) {
    for (int i = 0; i <= static_cast<int>(Strictness::Free); ++i)
        if (std::strcmp(s, toString(static_cast<Strictness>(i))) == 0) { out = static_cast<Strictness>(i); return true; }
    return false;
}

namespace {
int ivc(int a, int b) { return std::abs(a - b) % 12; }
bool perfectIv(int d) { return d == 0 || d == 7; }
bool imperfectIv(int d) { return d == 3 || d == 4 || d == 8 || d == 9; }
int sgn(int x) { return (x > 0) - (x < 0); }
bool inScaleOrChord(int m, const HarmonicContext& ctx, PitchClassSet chord) {
    if (chord.has(m)) return true;
    const int pc = floorMod(m - ctx.tonic, 12);
    for (int i = 0; i < ctx.scale.n; ++i) if (ctx.scale.offs[i] == pc) return true;
    return false;
}
// Per-strictness factor, in permille: {strict, moderate, loose, free}.
int by(Strictness s, int st, int mo, int lo, int fr) {
    switch (s) {
        case Strictness::Strict: return st;
        case Strictness::Moderate: return mo;
        case Strictness::Loose: return lo;
        case Strictness::Free: return fr;
    }
    return mo;
}
} // namespace

bool cpDissonant(int a, int b, bool bassIsLower) {
    const int d = ivc(a, b);
    if (perfectIv(d) || imperfectIv(d)) return false;
    if (d == 5) return bassIsLower;           // the fourth is a dissonance only against the bass
    return true;
}
bool cpParallelPerfect(int prevA, int prevB, int a, int b) {
    if (prevA < 0 || prevB < 0) return false;
    const int ma = a - prevA, mb = b - prevB;
    return ma != 0 && mb != 0 && sgn(ma) == sgn(mb) && perfectIv(ivc(prevA, prevB)) && ivc(prevA, prevB) == ivc(a, b);
}
bool cpHiddenPerfect(int prevA, int prevB, int a, int b) {
    if (prevA < 0 || prevB < 0) return false;
    const int ma = a - prevA, mb = b - prevB;
    if (ma == 0 || mb == 0 || sgn(ma) != sgn(mb) || !perfectIv(ivc(a, b)) || ivc(prevA, prevB) == ivc(a, b)) return false;
    const int upperMove = a >= b ? ma : mb;    // approached by a leap in the upper voice
    return std::abs(upperMove) > 2;
}

namespace {

struct Scored { int pitch; int64_t w; int run; };

// Scores every candidate under strictness s. Returns the number written to out.
int scoreAll(const CpRules& r, Strictness s, const CpState& st, const HarmonicContext& ctx, const int* src, int nSrc,
             CpBeat beat, bool phraseStart, bool limitLeap, std::array<Scored, 128>& out) {
    const PitchClassSet chord = chordPitchClasses(ctx);
    const int primary = nSrc > 0 ? src[0] : -1;
    int n = 0;
    for (int p = std::max(0, r.low); p <= std::min(127, r.high); ++p) {
        if (!inScaleOrChord(p, ctx, chord)) continue;
        if (limitLeap && st.prev >= 0 && std::abs(p - st.prev) > r.maxLeap) continue;
        int64_t w = 1000000;
        auto mul = [&](int permille) { w = w * permille / 1000; };
        int lowest = p;
        for (int k = 0; k < nSrc; ++k) if (src[k] >= 0) lowest = std::min(lowest, src[k]);
        // vertical: crossing, spacing, consonance
        bool dissonant = false;
        int nearest = 1000;
        for (int k = 0; k < nSrc && w > 0; ++k) {
            const int q = src[k];
            if (q < 0) continue;
            nearest = std::min(nearest, std::abs(p - q));
            if ((r.position > 0 && p < q) || (r.position < 0 && p > q)) mul(by(s, 0, 0, 150, 600));
            const int d = ivc(p, q);
            if (p == q) mul(phraseStart ? 1000 : by(s, 0, 80, 200, 800));
            else if (d == 0) mul(phraseStart ? 2500 : 350);
            else if (d == 7) mul(phraseStart ? 2000 : 500);
            else if (phraseStart) mul(0);                          // an opening: perfect consonances only
            else if (imperfectIv(d)) mul(1000);
            else if (cpDissonant(p, q, std::min(p, q) == lowest)) {
                dissonant = true;
                const bool passing = st.prev >= 0 && !st.prevDissonant && std::abs(p - st.prev) >= 1 && std::abs(p - st.prev) <= 2;
                if (passing) mul(beat == CpBeat::Inner ? by(s, 400, 500, 600, 700)
                                    : beat == CpBeat::Last ? by(s, 0, 300, 600, 700) : by(s, 0, 30, 250, 700));
                else mul(by(s, 0, 0, 200, 700));
            } else mul(700);                                   // a fourth between upper voices
        }
        if (nearest < 1000 && nearest > r.maxSpacing) mul(by(s, 100, 300, 300, 800));
        // a dissonance must be left by step, and preferably onward in the same direction
        if (st.prevDissonant && st.prev >= 0) {
            const int m = p - st.prev;
            if (std::abs(m) < 1 || std::abs(m) > 2) mul(by(s, 0, 0, 200, 800));
            else if (sgn(m) == sgn(st.lastInterval)) mul(2000);
            if (dissonant) mul(by(s, 0, 0, 300, 800));
        }
        // melodic interval
        if (st.prev >= 0) {
            const int m = std::abs(p - st.prev);
            int f;
            if (m == 0) f = by(s, 60, 200, 400, 1000);
            else if (m <= 2) f = 1000;
            else if (m <= 4) f = 700;
            else if (m == 5) f = 450;
            else if (m == 6) f = by(s, 0, 80, 250, 600);
            else if (m == 7) f = 400;
            else if (m <= 9) f = by(s, 150, 200, 250, 500);
            else if (m <= 11) f = by(s, 0, 50, 150, 500);
            else if (m == 12) f = 200;
            else f = by(s, 0, 0, 80, 300);
            mul(f);
            if (std::abs(st.lastInterval) >= 5) {             // leap recovery
                const int dir = sgn(p - st.prev);
                if (m >= 1 && m <= 2 && dir == -sgn(st.lastInterval)) mul(3000);
                else if (dir == sgn(st.lastInterval) && m >= 3) mul(by(s, 0, 200, 500, 1000));
            }
        }
        // motion against the primary source
        int run = 0;
        if (primary >= 0 && st.prevSource >= 0 && st.prev >= 0) {
            const int ma = p - st.prev, mb = primary - st.prevSource;
            if (cpParallelPerfect(st.prev, st.prevSource, p, primary)) mul(by(s, 0, 0, 150, 700));
            else if (ma != 0 && mb != 0 && perfectIv(ivc(p, primary)) && ivc(p, primary) == ivc(st.prev, st.prevSource))
                mul(by(s, 0, 300, 600, 1000));                // consecutive perfects by contrary motion
            else if (cpHiddenPerfect(st.prev, st.prevSource, p, primary)) mul(by(s, 0, 300, 600, 1000));
            if (ma != 0 && mb != 0) mul(sgn(ma) != sgn(mb) ? 1500 : 800);
            const int d = ivc(p, primary);
            if (ma != 0 && sgn(ma) == sgn(mb) && imperfectIv(d) && d == ivc(st.prev, st.prevSource)) run = st.parallelRun + 1;
            if (run >= 3) mul(by(s, 100, 300, 300, 800));
        }
        if (chord.has(p)) mul(r.chordTonePermille);
        if (w <= 0) continue;
        out[static_cast<std::size_t>(n++)] = {p, w, run};
    }
    return n;
}

} // namespace

int counterpointChoose(const CpRules& r, CpState& st, const HarmonicContext& ctx, const int* src, int nSrc,
                       CpBeat beat, bool phraseStart, Rng& rng) {
    static thread_local std::array<Scored, 128> sc;
    nSrc = std::min(nSrc, kMaxCpSources);
    int n = scoreAll(r, r.strictness, st, ctx, src, nSrc, beat, phraseStart, true, sc);
    if (n == 0 && st.prevDissonant) {
        // A passing tone is chosen before the next source note is known; if no step from it is
        // consonant with the note that arrived, leave it by leap rather than give up the other rules.
        CpState relaxed = st; relaxed.prevDissonant = false;
        n = scoreAll(r, r.strictness, relaxed, ctx, src, nSrc, beat, phraseStart, true, sc);
    }
    if (n == 0) n = scoreAll(r, Strictness::Free, st, ctx, src, nSrc, beat, phraseStart, true, sc);    // nothing satisfies the rules
    if (n == 0) n = scoreAll(r, Strictness::Free, st, ctx, src, nSrc, beat, phraseStart, false, sc);   // nor the leap limit
    if (n == 0 && phraseStart) {                     // no perfect consonance with every source within reach: an imperfect one
        n = scoreAll(r, r.strictness, st, ctx, src, nSrc, beat, false, true, sc);
        if (n == 0) n = scoreAll(r, Strictness::Free, st, ctx, src, nSrc, beat, false, false, sc);
    }
    // two draws, always
    const bool weighted = static_cast<int>(rng.below(1000)) < r.choicePermille;
    std::array<uint32_t, 128> ws{};
    int64_t mx = 1;
    for (int i = 0; i < n; ++i) mx = std::max(mx, sc[static_cast<std::size_t>(i)].w);
    const int64_t div = mx > (1 << 30) ? mx / (1 << 30) + 1 : 1;
    for (int i = 0; i < n; ++i) ws[static_cast<std::size_t>(i)] = static_cast<uint32_t>(std::max<int64_t>(1, sc[static_cast<std::size_t>(i)].w / div));
    const int pick = rng.weighted(std::span<const uint32_t>(ws.data(), static_cast<std::size_t>(n)));
    if (n == 0) return -1;
    int best = 0;
    for (int i = 1; i < n; ++i) {
        const Scored& a = sc[static_cast<std::size_t>(i)];
        const Scored& b = sc[static_cast<std::size_t>(best)];
        const int da = st.prev >= 0 ? std::abs(a.pitch - st.prev) : 0, db = st.prev >= 0 ? std::abs(b.pitch - st.prev) : 0;
        if (a.w > b.w || (a.w == b.w && da < db)) best = i;
    }
    const Scored& c = sc[static_cast<std::size_t>(weighted && pick >= 0 ? pick : best)];
    const int p = c.pitch;
    int lowest = p;
    for (int k = 0; k < nSrc; ++k) if (src[k] >= 0) lowest = std::min(lowest, src[k]);
    bool diss = false;
    for (int k = 0; k < nSrc; ++k) if (src[k] >= 0 && cpDissonant(p, src[k], std::min(p, src[k]) == lowest)) diss = true;
    st.lastInterval = st.prev >= 0 ? p - st.prev : 0;
    st.prevDissonant = diss;
    st.parallelRun = c.run;
    st.prevSource = nSrc > 0 ? src[0] : -1;
    st.prev = p;
    return p;
}

} // namespace genseq
