#include "genseq/keymotion.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"

namespace genseq {

namespace {
constexpr uint16_t kMajor = 0b101010110101;                // 0 2 4 5 7 9 11
constexpr int kModeRoot[7] = {5, 0, 7, 2, 9, 4, 11};      // lydian, ionian, mixolydian, dorian, aeolian, phrygian, locrian

uint16_t rotate(uint16_t abs, int tonic) {                  // absolute pitch classes → above `tonic`
    uint16_t m = 0;
    for (int p = 0; p < 12; ++p) if (abs & (1u << p)) m |= static_cast<uint16_t>(1u << floorMod(p - tonic, 12));
    return m;
}
uint16_t modeShape(int k) { return rotate(kMajor, kModeRoot[k]); }
bool diatonic(uint16_t pcs) { for (int k = 0; k < 7; ++k) if (modeShape(k) == pcs) return true; return false; }
int brightness(uint16_t pcs) { int s = 0; for (int p = 0; p < 12; ++p) if (pcs & (1u << p)) s += p; return s; }
int changed(KeyPlace a, KeyPlace b) { return std::popcount(static_cast<uint16_t>(keyPitchClasses(a) & ~keyPitchClasses(b))); }

// The shapes a move may take: the diatonic modes (Locrian, with no fifth over its tonic, only from Locrian), and
// the key's own shape if it is not one of them.
int shapes(uint16_t now, uint16_t* out) {
    int n = 0;
    for (int k = 0; k < 7; ++k) if (k != 6 || now == modeShape(6)) out[n++] = modeShape(k);
    if (!diatonic(now)) out[n++] = now;
    return n;
}
// The keys a move can reach, with their level; the far ones only where they are idiomatic (a third, a mediant,
// the tritone, the parallel mode).
template <class F> void eachCandidate(KeyPlace now, F f) {
    uint16_t sh[8];
    const int ns = shapes(now.pcs, sh);
    for (int t = 0; t < 12; ++t)
        for (int s = 0; s < ns; ++s) {
            const KeyPlace c{t, sh[s]};
            const int level = keyLevel(now, c);
            if (level == 0) continue;
            if (level == 3) {
                const int i = floorMod(t - now.tonic, 12);
                const bool mediant = c.pcs == now.pcs && (i == 3 || i == 4 || i == 8 || i == 9 || i == 6);
                const bool parallel = t == floorMod(now.tonic, 12);
                if (!mediant && !parallel) continue;
            }
            f(c, level);
        }
}
int weight(KeyPlace now, KeyPlace c, int level, const KeyMotionSpec& spec) {
    const int target = static_cast<int>(spec.distance) + 1;
    int w = level == target ? 4 : level < target ? 1 : 0;
    if (w == 0) return 0;
    const int common = std::popcount(static_cast<uint16_t>(keyPitchClasses(now) & keyPitchClasses(c)));
    const int a = std::clamp(spec.ambiguity, 0, 100);
    return w * (100 + a * std::max(0, common - 4));         // veiled: pivots that keep most notes
}
KeyMove pick(KeyPlace now, const KeyPlace* cs, const int* ws, const int* ls, int n, KeyMoveKind kind, Rng& rng) {
    int64_t sum = 0;
    for (int i = 0; i < n; ++i) sum += ws[i];
    if (sum <= 0) return {};
    int64_t r = static_cast<int64_t>(rng.below(static_cast<uint64_t>(sum)));
    for (int i = 0; i < n; ++i) {
        if (r < ws[i]) return {kind, cs[i], ls[i], keyMoveWords(now, cs[i])};
        r -= ws[i];
    }
    return {};
}
}  // namespace

uint16_t keyPitchClasses(KeyPlace k) {
    uint16_t m = 0;
    for (int p = 0; p < 12; ++p) if (k.pcs & (1u << p)) m |= static_cast<uint16_t>(1u << floorMod(p + k.tonic, 12));
    return m;
}

int keyLevel(KeyPlace from, KeyPlace to) {
    const bool sameTonic = floorMod(from.tonic, 12) == floorMod(to.tonic, 12);
    if (sameTonic && from.pcs == to.pcs) return 0;
    const int d = changed(from, to);
    if (d == 0) return 1;                                   // the same notes, another tonic
    if (sameTonic) return d == 1 ? 1 : d == 2 ? 2 : 3;
    const int i = floorMod(to.tonic - from.tonic, 12);
    if (from.pcs == to.pcs && (i == 5 || i == 7)) return 2;
    return d <= 1 ? 2 : 3;
}

const char* keyMoveWords(KeyPlace from, KeyPlace to) {
    const bool sameTonic = floorMod(from.tonic, 12) == floorMod(to.tonic, 12);
    const int d = changed(from, to);
    if (sameTonic && from.pcs == to.pcs) return "where it is";
    if (d == 0) return "the same notes, another tonic";
    if (sameTonic) {
        const bool up = brightness(to.pcs) > brightness(from.pcs);
        if (d == 1) return up ? "a mode brighter" : "a mode darker";
        return up ? "brighter, the same tonic" : "darker, the same tonic";
    }
    if (from.pcs == to.pcs) {
        static const char* const by[12] = {"", "up a half step", "up a whole step", "up a minor third", "up a major third",
                                           "down a fifth", "to the tritone", "up a fifth", "down a major third",
                                           "down a minor third", "down a whole step", "down a half step"};
        return by[floorMod(to.tonic - from.tonic, 12)];
    }
    if (d == 1) return "a note changed, another tonic";
    return "a new key";
}

KeyMove transposeMove(KeyPlace now, const KeyMotionSpec& spec, uint64_t seed) {
    Rng rng(seed, 0x7472616e73ull);
    KeyPlace cs[96]; int ws[96], ls[96], n = 0;
    eachCandidate(now, [&](KeyPlace c, int level) {
        if (n < 96) { cs[n] = c; ls[n] = level; ws[n] = weight(now, c, level, spec); ++n; }
    });
    return pick(now, cs, ws, ls, n, KeyMoveKind::Transpose, rng);
}

KeyMove reinterpretMove(KeyPlace now, uint16_t melodyPcs, const KeyMotionSpec& spec, uint64_t seed) {
    if (melodyPcs == 0) return {};
    Rng rng(seed, 0x726568656172ull);
    for (int missing = 0; missing <= 1; ++missing) {        // all of the melody's notes, else all but one
        KeyPlace cs[96]; int ws[96], ls[96], n = 0;
        eachCandidate(now, [&](KeyPlace c, int level) {
            const int out = std::popcount(static_cast<uint16_t>(melodyPcs & ~keyPitchClasses(c)));
            if (out != missing || n >= 96) return;
            int w = weight(now, c, level, spec);
            if (floorMod(c.tonic, 12) != floorMod(now.tonic, 12)) w *= 2;   // a new tonic is the point of rehearing
            cs[n] = c; ls[n] = level; ws[n] = w; ++n;
        });
        KeyMove m = pick(now, cs, ws, ls, n, KeyMoveKind::Reinterpret, rng);
        if (m.kind != KeyMoveKind::Stay) return m;
    }
    return {};
}

KeyMove nextKeyMove(KeyPlace home, KeyPlace now, int away, uint16_t melodyPcs, const KeyMotionSpec& spec, uint64_t seed) {
    Rng rng(seed, 0x6b65796d6f7665ull);
    const bool atHome = keyLevel(now, home) == 0;
    const int pull = std::clamp(spec.homePull, 0, 100);
    if (!atHome && pull > 0) {
        const double p = std::pow(pull / 100.0, 1.0 / std::max(1, away));   // grows with time away; 100: always
        if (pull == 100 || static_cast<double>(rng.below(1u << 20)) < p * (1u << 20))
            return {KeyMoveKind::Home, home, keyLevel(now, home), "home"};
    }
    if (melodyPcs && static_cast<int>(rng.below(100)) < std::clamp(spec.rehear, 0, 100)) {
        KeyMove m = reinterpretMove(now, melodyPcs, spec, rng.next());
        if (m.kind != KeyMoveKind::Stay) return m;
    }
    return transposeMove(now, spec, rng.next());
}

uint16_t phrasePitchClasses(const Phrase& p, KeyPlace k) {
    const ScaleShape sh = ScaleShape::fromSet(PitchClassSet{k.pcs});
    if (sh.n == 0) return 0;
    uint16_t m = 0;
    for (const auto& x : p.notes) m |= static_cast<uint16_t>(1u << floorMod(k.tonic + sh.offset(x.degree) + x.alter, 12));
    return m;
}

void reinterpretPhrase(Phrase& p, int registerBase, KeyPlace from, KeyPlace to) {
    const ScaleShape a = ScaleShape::fromSet(PitchClassSet{from.pcs});
    const ScaleShape b = ScaleShape::fromSet(PitchClassSet{to.pcs});
    if (a.n == 0 || b.n == 0) return;
    const int ta = tonicMidi(registerBase, floorMod(from.tonic, 12));
    const int tb = tonicMidi(registerBase, floorMod(to.tonic, 12));
    for (auto& x : p.notes) {
        const int midi = ta + a.offset(x.degree) + x.alter;
        const int rel = midi - tb;
        const int oct = floorDivInt(rel, 12), pc = floorMod(rel, 12);
        int below = -1, above = -1;                         // degree indices within the octave (above may be n: next octave)
        for (int i = 0; i < b.n; ++i) {
            if (b.offs[i] == pc) { below = above = i; break; }
            if (b.offs[i] < pc) below = i;
            else if (above < 0) above = i;
        }
        if (above < 0) above = b.n;
        const int upBy = below >= 0 ? pc - b.offs[below] : 99;
        const int downBy = (above < b.n ? b.offs[above] : 12 + b.offs[0]) - pc;
        int deg, alt;
        if (upBy == 0) { deg = below; alt = 0; }
        else if (upBy < downBy || (upBy == downBy && x.alter >= 0)) { deg = below; alt = upBy; }
        else { deg = above; alt = -downBy; }
        x.degree = static_cast<int16_t>(deg + oct * b.n);
        x.alter = static_cast<int8_t>(alt);
    }
}

}  // namespace genseq
