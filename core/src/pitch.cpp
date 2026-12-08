#include "genseq/pitch.hpp"
#include <algorithm>
#include <climits>

namespace genseq {

ScaleShape ScaleShape::fromSet(PitchClassSet s) {
    ScaleShape r;
    for (int pc = 0; pc < 12; ++pc)
        if (s.has(pc)) r.offs[r.n++] = static_cast<int8_t>(pc);
    if (r.n == 0) { r.n = 1; r.offs[0] = 0; }   // degenerate: tonic only
    return r;
}

// ---------------------------------------------------------------------------
// Scale library. Conventions and sources: docs/SCALES.md.
namespace {
using C = ScaleCategory;
struct Raw { const char* key; const char* name; C cat; std::vector<int> pcs; const char* alias; const char* note; };

const std::vector<Raw>& rawScales() {
    static const std::vector<Raw> raw = {
        // Traditional
        {"major", "Major", C::Traditional, {0,2,4,5,7,9,11}, "", ""},
        {"natural-minor", "Natural minor", C::Traditional, {0,2,3,5,7,8,10}, "", ""},
        {"harmonic-minor", "Harmonic minor", C::Traditional, {0,2,3,5,7,8,11}, "", ""},
        {"melodic-minor", "Melodic minor", C::Traditional, {0,2,3,5,7,9,11}, "", "Ascending form; also mode 1 of the melodic-minor family"},
        {"harmonic-major", "Harmonic major", C::Traditional, {0,2,4,5,7,8,11}, "", ""},
        {"major-pentatonic", "Major pentatonic", C::Traditional, {0,2,4,7,9}, "", ""},
        {"minor-pentatonic", "Minor pentatonic", C::Traditional, {0,3,5,7,10}, "", ""},
        // Diatonic modes
        {"ionian", "Ionian", C::Diatonic, {0,2,4,5,7,9,11}, "major", ""},
        {"dorian", "Dorian", C::Diatonic, {0,2,3,5,7,9,10}, "", ""},
        {"phrygian", "Phrygian", C::Diatonic, {0,1,3,5,7,8,10}, "", ""},
        {"lydian", "Lydian", C::Diatonic, {0,2,4,6,7,9,11}, "", ""},
        {"mixolydian", "Mixolydian", C::Diatonic, {0,2,4,5,7,9,10}, "", ""},
        {"aeolian", "Aeolian", C::Diatonic, {0,2,3,5,7,8,10}, "natural-minor", ""},
        {"locrian", "Locrian", C::Diatonic, {0,1,3,5,6,8,10}, "", ""},
        // Melodic minor modes (mode 1 = melodic-minor above)
        {"dorian-b2", "Dorian ♭2", C::MelodicMinor, {0,1,3,5,7,9,10}, "", ""},
        {"lydian-augmented", "Lydian augmented", C::MelodicMinor, {0,2,4,6,8,9,11}, "", ""},
        {"lydian-dominant", "Lydian dominant", C::MelodicMinor, {0,2,4,6,7,9,10}, "", ""},
        {"mixolydian-b6", "Mixolydian ♭6", C::MelodicMinor, {0,2,4,5,7,8,10}, "", ""},
        {"locrian-nat2", "Locrian ♮2", C::MelodicMinor, {0,2,3,5,6,8,10}, "", ""},
        {"altered", "Altered", C::MelodicMinor, {0,1,3,4,6,8,10}, "", "Super-Locrian"},
        // Harmonic minor modes
        {"locrian-nat6", "Locrian ♮6", C::HarmonicMinor, {0,1,3,5,6,9,10}, "", ""},
        {"ionian-augmented", "Ionian augmented", C::HarmonicMinor, {0,2,4,5,8,9,11}, "", ""},
        {"dorian-sharp4", "Dorian ♯4", C::HarmonicMinor, {0,2,3,6,7,9,10}, "", "Ukrainian Dorian"},
        {"phrygian-dominant", "Phrygian dominant", C::HarmonicMinor, {0,1,4,5,7,8,10}, "", ""},
        {"lydian-sharp2", "Lydian ♯2", C::HarmonicMinor, {0,3,4,6,7,9,11}, "", ""},
        {"ultralocrian", "Ultralocrian", C::HarmonicMinor, {0,1,3,4,6,8,9}, "", "Super-Locrian ♭♭7"},
        // Pentatonic and other traditional collections
        {"egyptian", "Egyptian pentatonic", C::Pentatonic, {0,2,5,7,10}, "", "Suspended pentatonic; rotation of major pentatonic"},
        {"hirajoshi", "Hirajoshi", C::Pentatonic, {0,2,3,7,8}, "", "Burrows convention; Sachs/Slonimsky variant is 0 4 6 7 11"},
        {"insen", "Insen", C::Pentatonic, {0,1,5,7,10}, "", ""},
        {"iwato", "Iwato", C::Pentatonic, {0,1,5,6,10}, "", ""},
        {"kumoi", "Kumoi", C::Pentatonic, {0,2,3,7,9}, "", "Varies by source; this is the common Western-reference form"},
        {"yo", "Yo", C::Pentatonic, {0,2,5,7,9}, "", "Rotation of major pentatonic"},
        {"chinese", "Chinese pentatonic", C::Pentatonic, {0,4,6,7,11}, "", "Lydian-type form; the gong mode is identical to major pentatonic"},
        {"blues", "Blues", C::Pentatonic, {0,3,5,6,7,10}, "", ""},
        // Symmetrical and synthetic
        {"whole-tone", "Whole tone", C::Symmetric, {0,2,4,6,8,10}, "messiaen-1", ""},
        {"half-whole-dim", "Half–whole diminished", C::Symmetric, {0,1,3,4,6,7,9,10}, "messiaen-2", ""},
        {"whole-half-dim", "Whole–half diminished", C::Symmetric, {0,2,3,5,6,8,9,11}, "", "Rotation of Messiaen mode 2"},
        {"augmented", "Augmented", C::Symmetric, {0,3,4,7,8,11}, "", ""},
        {"double-harmonic", "Double harmonic major", C::Symmetric, {0,1,4,5,7,8,11}, "", ""},
        {"hungarian-minor", "Hungarian minor", C::Symmetric, {0,2,3,6,7,8,11}, "", ""},
        {"hungarian-major", "Hungarian major", C::Symmetric, {0,3,4,6,7,9,10}, "", ""},
        {"neapolitan-major", "Neapolitan major", C::Symmetric, {0,1,3,5,7,9,11}, "", ""},
        {"neapolitan-minor", "Neapolitan minor", C::Symmetric, {0,1,3,5,7,8,11}, "", ""},
        {"enigmatic", "Enigmatic", C::Symmetric, {0,1,4,6,8,10,11}, "", ""},
        {"persian", "Persian", C::Symmetric, {0,1,4,5,6,8,11}, "", ""},
        {"prometheus", "Prometheus", C::Symmetric, {0,2,4,6,9,10}, "", ""},
        {"bebop-major", "Major bebop", C::Symmetric, {0,2,4,5,7,8,9,11}, "", ""},
        {"bebop-dominant", "Dominant bebop", C::Symmetric, {0,2,4,5,7,9,10,11}, "", ""},
        {"gnossienne", "Gnossienne collection", C::Symmetric, {0,2,3,6,7,8,10}, "", "Hungarian minor with a flat seventh: F G Ab B C Db Eb on F (Satie addendum)"},
        // Messiaen modes of limited transposition
        {"messiaen-1", "Messiaen mode 1", C::Messiaen, {0,2,4,6,8,10}, "", "2 transpositions"},
        {"messiaen-2", "Messiaen mode 2", C::Messiaen, {0,1,3,4,6,7,9,10}, "", "3 transpositions"},
        {"messiaen-3", "Messiaen mode 3", C::Messiaen, {0,2,3,4,6,7,8,10,11}, "", "4 transpositions"},
        {"messiaen-4", "Messiaen mode 4", C::Messiaen, {0,1,2,5,6,7,8,11}, "", "6 transpositions"},
        {"messiaen-5", "Messiaen mode 5", C::Messiaen, {0,1,5,6,7,11}, "", "6 transpositions"},
        {"messiaen-6", "Messiaen mode 6", C::Messiaen, {0,2,4,5,6,8,10,11}, "", "6 transpositions"},
        {"messiaen-7", "Messiaen mode 7", C::Messiaen, {0,1,2,3,5,6,7,8,9,11}, "", "6 transpositions"},
    };
    return raw;
}
} // namespace

const ScaleLibrary& ScaleLibrary::builtin() {
    static const ScaleLibrary lib = [] {
        ScaleLibrary l;
        for (const auto& r : rawScales()) {
            PitchClassSet s;
            for (int p : r.pcs) s.mask |= static_cast<uint16_t>(1u << p);
            l.defs_.push_back({r.key, r.name, r.cat, s, r.alias, r.note});
        }
        return l;
    }();
    return lib;
}

const ScaleDef* ScaleLibrary::find(std::string_view key) const {
    int i = indexOf(key);
    return i < 0 ? nullptr : &defs_[static_cast<std::size_t>(i)];
}
int ScaleLibrary::indexOf(std::string_view key) const {
    for (std::size_t i = 0; i < defs_.size(); ++i) if (defs_[i].key == key) return static_cast<int>(i);
    return -1;
}
std::vector<int> ScaleLibrary::pickerEntries() const {
    std::vector<int> out;
    for (std::size_t i = 0; i < defs_.size(); ++i) if (defs_[i].aliasOf.empty()) out.push_back(static_cast<int>(i));
    return out;
}
int ScaleLibrary::addCustom(std::string key, std::string name, PitchClassSet pcs) {
    pcs.mask |= 1;   // tonic always present
    defs_.push_back({std::move(key), std::move(name), ScaleCategory::Custom, pcs, "", ""});
    return static_cast<int>(defs_.size()) - 1;
}

// ---------------------------------------------------------------------------
int stabilityRankOfInterval(int semis) {
    static constexpr int8_t rank[12] = {0, 6, 5, 2, 2, 4, 7, 1, 3, 3, 5, 6};
    return rank[floorMod(semis, 12)];
}

DegreeFunctions locateFunctions(const ScaleShape& s) {
    DegreeFunctions f;
    auto find = [&](int semis) { for (int i = 0; i < s.n; ++i) if (s.offs[i] == semis) return i; return -1; };
    // perfect fifth, else diminished, else augmented
    for (int c : {7, 6, 8}) { f.fifth = find(c); if (f.fifth >= 0) break; }
    int maj = find(4), min = find(3);
    f.third = maj >= 0 ? maj : min;
    return f;
}

DegreeWeights presetWeights(WeightPreset p, const ScaleShape& s) {
    DegreeWeights w{};
    DegreeFunctions f = locateFunctions(s);
    uint32_t root = 20, fifth = 20, third = 20, other = 20;
    switch (p) {
        case WeightPreset::RootAnchored: root = 100; fifth = 30; third = 12; other = 5; break;
        case WeightPreset::RootAndFifth: root = 60; fifth = 50; third = 15; other = 4; break;
        case WeightPreset::Triadic:      root = 45; fifth = 35; third = 35; other = 5; break;
        case WeightPreset::Stepwise:     root = 30; fifth = 20; third = 20; other = 20; break;
        case WeightPreset::Modal:        root = 40; fifth = 25; third = 18; other = 18; break;
        case WeightPreset::Equal:        break;
        case WeightPreset::PentatonicEmphasis: {
            bool minorish = s.n > 0 && [&] { bool h3 = false, h4 = false;
                for (int i = 0; i < s.n; ++i) { h3 |= s.offs[i] == 3; h4 |= s.offs[i] == 4; } return h3 && !h4; }();
            PitchClassSet pent = minorish ? PitchClassSet::of({0,3,5,7,10}) : PitchClassSet::of({0,2,4,7,9});
            for (int i = 0; i < s.n; ++i) w[i] = pent.has(s.offs[i]) ? 30 : 4;
            return w;
        }
        case WeightPreset::ChromaticallyAdventurous:
            for (int i = 0; i < s.n; ++i) w[i] = 8 + 6 * static_cast<uint32_t>(stabilityRankOfInterval(s.offs[i]));
            return w;
    }
    for (int i = 0; i < s.n; ++i) w[i] = other;
    w[0] = root;
    // Missing functions: the weight moves to the most stable unassigned degree.
    auto assign = [&](int deg, uint32_t val, int exclude) {
        if (deg < 0) {
            int best = -1, bestRank = 99;
            for (int i = 1; i < s.n; ++i) {
                if (i == exclude) continue;
                int r = stabilityRankOfInterval(s.offs[i]);
                if (r < bestRank) { bestRank = r; best = i; }
            }
            deg = best;
        }
        if (deg > 0) w[deg] = std::max(w[deg], val);
        return deg;
    };
    int fd = assign(f.fifth, fifth, f.third);
    assign(f.third, third, fd);
    return w;
}

const char* toString(WeightPreset p) {
    switch (p) {
        case WeightPreset::RootAnchored: return "root-anchored";
        case WeightPreset::RootAndFifth: return "root-fifth";
        case WeightPreset::Triadic: return "triadic";
        case WeightPreset::Stepwise: return "stepwise";
        case WeightPreset::Modal: return "modal";
        case WeightPreset::PentatonicEmphasis: return "pentatonic";
        case WeightPreset::ChromaticallyAdventurous: return "adventurous";
        case WeightPreset::Equal: return "equal";
    }
    return "equal";
}
bool parseWeightPreset(std::string_view s, WeightPreset& out) {
    for (int i = 0; i <= static_cast<int>(WeightPreset::Equal); ++i) {
        auto p = static_cast<WeightPreset>(i);
        if (s == toString(p)) { out = p; return true; }
    }
    return false;
}

const char* toString(RemapPolicy p) {
    switch (p) {
        case RemapPolicy::Auto: return "auto";
        case RemapPolicy::DegreePreservation: return "degree";
        case RemapPolicy::NearestPitch: return "nearest";
        case RemapPolicy::Proportional: return "proportional";
        case RemapPolicy::ChordRelative: return "chord-relative";
        case RemapPolicy::AbsolutePreserve: return "absolute";
    }
    return "auto";
}
bool parseRemapPolicy(std::string_view s, RemapPolicy& out) {
    for (int i = 0; i <= static_cast<int>(RemapPolicy::AbsolutePreserve); ++i) {
        auto p = static_cast<RemapPolicy>(i);
        if (s == toString(p)) { out = p; return true; }
    }
    return false;
}

HarmonicContext makeContext(int tonic, std::string_view scaleKey) {
    const auto& lib = ScaleLibrary::builtin();
    int idx = lib.indexOf(scaleKey);
    if (idx < 0) idx = 0;
    HarmonicContext c;
    c.tonic = static_cast<int8_t>(floorMod(tonic, 12));
    c.scaleIndex = static_cast<int16_t>(idx);
    c.scale = ScaleShape::fromSet(lib.at(idx).pcs);
    return c;
}

// ---------------------------------------------------------------------------
static int clampMidi(int m) { return clampv(m, 0, 127); }

int realizeIn(const PitchRef& r, const HarmonicContext& ctx, int registerBase) {
    switch (r.kind) {
        case PitchRef::Kind::Rest: return -1;
        case PitchRef::Kind::Absolute: return clampMidi(r.degree + 12 * r.octave + r.alteration);
        case PitchRef::Kind::ScaleDegree:
            return clampMidi(tonicMidi(registerBase, ctx.tonic) + ctx.scale.offset(r.degree) + 12 * r.octave + r.alteration);
    }
    return -1;
}

namespace {
constexpr std::array<const char*, 7> kFrameModes{"ionian", "aeolian", "dorian", "lydian", "mixolydian", "phrygian", "locrian"};
uint16_t maskOf(const ScaleShape& s) {
    uint16_t m = 0;
    for (int i = 0; i < s.n; ++i) m = static_cast<uint16_t>(m | (1u << floorMod(s.offs[static_cast<std::size_t>(i)], 12)));
    return m;
}
int frameMode(uint16_t mask) {                         // the library index of the mode sharing most of the notes
    const auto& lib = ScaleLibrary::builtin();
    int best = -1, most = -1;
    for (const char* k : kFrameModes) {
        const int i = lib.indexOf(k);
        if (i < 0) continue;
        const uint16_t m = lib.at(i).pcs.mask;
        const bool third = (m & (1u << 4)) ? (mask & (1u << 4)) != 0 : (mask & (1u << 3)) != 0;   // its third is the scale's
        const int c = 2 * __builtin_popcount(static_cast<unsigned>(m & mask)) + (third ? 1 : 0);
        if (c > most) { most = c; best = i; }
    }
    return best;
}
} // namespace

ScaleShape phraseFrame(const ScaleShape& s) {
    if (s.n == 7 || s.n == 0) return s;
    const int i = frameMode(maskOf(s));
    return i < 0 ? s : ScaleShape::fromSet(ScaleLibrary::builtin().at(i).pcs);
}
int phraseFrameIndex(int scaleIndex) {
    const auto& lib = ScaleLibrary::builtin();
    if (scaleIndex < 0 || scaleIndex >= lib.size() || lib.at(scaleIndex).pcs.count() == 7) return scaleIndex;
    const int i = frameMode(lib.at(scaleIndex).pcs.mask);
    return i < 0 ? scaleIndex : i;
}
int realizePhrase(const PitchRef& r, const HarmonicContext& ctx, int registerBase) {
    if (r.kind != PitchRef::Kind::ScaleDegree || ctx.scale.n == 7 || ctx.scale.n == 0) return realizeIn(r, ctx, registerBase);
    HarmonicContext f = ctx;
    f.scale = phraseFrame(ctx.scale);
    return nearestScalePitch(realizeIn(r, f, registerBase), ctx, 0);
}
int phraseDegreeIn(int scaleIndex, int degree) {
    const auto& lib = ScaleLibrary::builtin();
    if (scaleIndex < 0 || scaleIndex >= lib.size() || lib.at(scaleIndex).pcs.count() == 7) return degree;
    HarmonicContext c;
    c.scaleIndex = static_cast<int16_t>(scaleIndex);
    c.scale = ScaleShape::fromSet(lib.at(scaleIndex).pcs);
    if (c.scale.n == 0) return degree;
    PitchRef r;
    r.kind = PitchRef::Kind::ScaleDegree;
    r.degree = static_cast<int16_t>(degree);
    const int d = degreeOfPitch(realizePhrase(r, c, 60), c, 60);
    return d == INT16_MIN ? degree : d;
}

int degreeOfPitch(int midi, const HarmonicContext& ctx, int registerBase) {
    int rel = midi - tonicMidi(registerBase, ctx.tonic);
    int oct = floorDivInt(rel, 12), pc = floorMod(rel, 12);
    for (int i = 0; i < ctx.scale.n; ++i)
        if (ctx.scale.offs[i] == pc) return i + oct * ctx.scale.n;
    return INT16_MIN;
}

static bool inScale(int midi, const HarmonicContext& ctx) {
    int pc = floorMod(midi - ctx.tonic, 12);
    for (int i = 0; i < ctx.scale.n; ++i) if (ctx.scale.offs[i] == pc) return true;
    return false;
}
PitchClassSet chordPitchClasses(const HarmonicContext& h) {
    if (h.chordPcs) return {h.chordPcs};
    PitchClassSet s;
    if (h.scale.n == 0) return s;
    for (int i = 0; i < h.chordSize && i < 7; ++i)
        s.mask |= static_cast<uint16_t>(1u << floorMod(h.tonic + h.scale.offset(h.chordRootDegree + h.chordDegs[static_cast<std::size_t>(i)]), 12));
    return s;
}
int chordRootPitchClass(const HarmonicContext& h) {
    if (h.chordPcs) return floorMod(h.chordRootPc, 12);
    return h.scale.n ? floorMod(h.tonic + h.scale.offset(h.chordRootDegree), 12) : h.tonic;
}
static bool isChordTone(int midi, const HarmonicContext& ctx) { return chordPitchClasses(ctx).has(midi); }

int nearestScalePitch(int m, const HarmonicContext& ctx, int prevDirection) {
    if (inScale(m, ctx)) return m;
    for (int k = 1; k <= 12; ++k) {
        bool lo = m - k >= 0 && inScale(m - k, ctx);
        bool hi = m + k <= 127 && inScale(m + k, ctx);
        if (lo && hi) {
            int a = m - k, b = m + k;
            bool ca = isChordTone(a, ctx), cb = isChordTone(b, ctx);
            if (ca != cb) return ca ? a : b;
            int ra = stabilityRankOfInterval(a - ctx.tonic), rb = stabilityRankOfInterval(b - ctx.tonic);
            if (ra != rb) return ra < rb ? a : b;
            if (prevDirection > 0) return b;
            if (prevDirection < 0) return a;
            return a;
        }
        if (lo) return m - k;
        if (hi) return m + k;
    }
    return m;
}

int realize(const PitchRef& r, const HarmonicContext& authored, const HarmonicContext& current, const RealizeArgs& a) {
    if (r.kind != PitchRef::Kind::ScaleDegree || authored.sameHarmony(current))
        return realizeIn(r, current, a.registerBase);
    RemapPolicy p = a.policy;
    if (p == RemapPolicy::Auto)
        p = authored.scale.n == current.scale.n ? RemapPolicy::DegreePreservation : RemapPolicy::NearestPitch;
    switch (p) {
        case RemapPolicy::Auto:
        case RemapPolicy::DegreePreservation:
            return realizeIn(r, current, a.registerBase);
        case RemapPolicy::NearestPitch:
            return nearestScalePitch(realizeIn(r, authored, a.registerBase), current, a.prevDirection);
        case RemapPolicy::Proportional: {
            int no = authored.scale.n, nn = current.scale.n;
            int i = floorMod(r.degree, no), q = floorDivInt(r.degree, no);
            int ni = static_cast<int>(ceilDiv(2 * i * nn - no, 2 * no));   // round half down
            if (ni >= nn) { ni -= nn; ++q; }
            PitchRef x = r; x.degree = static_cast<int16_t>(ni + q * nn);
            return realizeIn(x, current, a.registerBase);
        }
        case RemapPolicy::ChordRelative: {
            // move with the chord root by the smaller way round (V from I is down a fourth, not up a fifth)
            const int n = std::max<int>(1, current.scale.n);
            if (authored.scale.n != current.scale.n) {   // a scale of another size: move by the roots' interval, then to the nearest scale note
                int semis = floorMod(chordRootPitchClass(current) - chordRootPitchClass(authored) - (current.tonic - authored.tonic), 12);
                if (semis > 6) semis -= 12;
                if (current.chordRootDegree == 0 && authored.chordRootDegree == 0) semis = 0;
                return nearestScalePitch(realizeIn(r, authored, a.registerBase) + semis, current, a.prevDirection);
            }
            int delta = floorMod(current.chordRootDegree - authored.chordRootDegree, n);
            if (delta > n / 2) delta -= n;
            PitchRef x = r;
            x.degree = static_cast<int16_t>(r.degree + delta);
            return realizeIn(x, current, a.registerBase);
        }
        case RemapPolicy::AbsolutePreserve: {
            int m = realizeIn(r, authored, a.registerBase);
            return inScale(m, current) ? m : nearestScalePitch(m, current, a.prevDirection);
        }
    }
    return realizeIn(r, current, a.registerBase);
}

// ---------------------------------------------------------------------------
DegreeWeights shapeWeights(const DegreeWeights& w, const ScaleShape& s, int tension, int resolution, int stepsSinceTonic) {
    DegreeWeights out = w;
    for (int i = 0; i < s.n; ++i) {
        uint64_t v = static_cast<uint64_t>(w[i]) * 1000;
        int rank = stabilityRankOfInterval(s.offs[i]);
        uint64_t mult = 1000 + static_cast<uint64_t>(tension) * static_cast<uint64_t>(rank) * 3 / 7;
        v = v * mult / 1000;
        if (resolution > 0 && rank <= 2) {             // melodic resolution: the tonic most, then the fifth and the thirds
            const uint64_t steps = static_cast<uint64_t>(std::min(std::max(stepsSinceTonic, 0), 8));
            const uint64_t share = static_cast<uint64_t>(3 - rank);          // tonic 3, fifth 2, thirds 1 (of 3)
            v = v * (1000 + static_cast<uint64_t>(resolution) * steps * share / 6) / 1000;
        }
        out[i] = static_cast<uint32_t>(std::min<uint64_t>(v, 0xFFFFFFFFull));
    }
    return out;
}

int gravityAnchorPc(const HarmonicContext& h, const MelodicConstraints& c) {
    if (c.anchor == 1) return chordRootPitchClass(h);
    if (c.anchor == 2 && c.anchorPc >= 0) return c.anchorPc;
    return h.tonic;
}

int gravityLevel(int pc, const HarmonicContext& h, const MelodicConstraints& c) {
    const int a = gravityAnchorPc(h, c);
    const int iv = floorMod(pc - a, 12);
    if (iv == 0) return 4;
    if (iv == 7) return 3;
    if ((c.stableMask >> iv) & 1u) return 2;          // an extension heard as stable (Satie's added sevenths and ninths)
    const auto inScale = [&](int q) {
        const int o = floorMod(q - h.tonic, 12);
        for (int i = 0; i < h.scale.n; ++i) if (h.scale.offs[static_cast<std::size_t>(i)] == o) return i;
        return -1;
    };
    if (c.anchor == 1) { if (chordPitchClasses(h).has(pc)) return 2; }
    else {
        const int d = inScale(a);
        if (d >= 0) {
            for (int k : {2, 4}) if (floorMod(h.tonic + h.scale.offset(d + k), 12) == floorMod(pc, 12)) return 2;
        } else if (iv == 4) return 2;
    }
    return inScale(pc) >= 0 ? 1 : 0;
}

uint32_t expWeight(uint32_t w, int64_t logit) {
    if (w == 0) return 0;
    static constexpr uint16_t kT[17] = {1024, 1069, 1116, 1166, 1217, 1271, 1327, 1386, 1448, 1512, 1579, 1649, 1722, 1798, 1878, 1961, 2048};
    logit = clampv<int64_t>(logit, -6000, 6000);
    const int64_t y = logit * 1443 / 1000;                     // log2, ×1000
    const int64_t q = floorDiv(y, int64_t{1000}), f = y - q * 1000;
    const int64_t idx = f * 16 / 1000, rem = f * 16 - idx * 1000;
    const uint64_t m = kT[idx] + static_cast<uint64_t>((kT[idx + 1] - kT[idx]) * rem / 1000);
    uint64_t x = static_cast<uint64_t>(w) * m;
    x = q >= 0 ? (x << q) >> 10 : (x >> (-q)) >> 10;
    return static_cast<uint32_t>(clampv<uint64_t>(x, 1, 0xFFFFFFFFull));
}

int64_t gravityLogit(int g, int pull, int level, int64_t meanMilli, int since) {
    const int64_t tf = 1000 + int64_t{2} * pull * g / 1000 * std::min(std::max(since, 0), 12) / 12;
    return (int64_t{level} * 1000 - meanMilli) * 693 / 1000 * g / 1000 * tf / 1000;
}

static uint64_t scaleBy(uint64_t w, int permille) { return w * static_cast<uint64_t>(std::max(permille, 0)) / 1000; }

PitchRef choosePitch(const HarmonicContext& ctx, int registerBase, const DegreeWeights& weights,
                     const MelodicConstraints& c, int prevPitch, int stepsSinceTonic, Rng& rng) {
    DegreeWeights w = shapeWeights(weights, ctx.scale, c.tensionPermille, c.resolutionPermille, stepsSinceTonic);
    FixedVector<int, 128> degs, pitches;
    FixedVector<uint32_t, 128> ws;
    int prevDeg = prevPitch >= 0 ? degreeOfPitch(prevPitch, ctx, registerBase) : INT16_MIN;
    for (int p = std::max(c.low, 0); p <= std::min(c.high, 127); ++p) {
        int d = degreeOfPitch(p, ctx, registerBase);
        if (d == INT16_MIN) continue;
        const int wi = c.chordFollow ? d - ctx.chordRootDegree : d;            // weights by function in the chord
        uint64_t x = static_cast<uint64_t>(w[static_cast<std::size_t>(floorMod(wi, ctx.scale.n))]);
        if (c.chordFollow >= 2 && isChordTone(p, ctx)) x = scaleBy(x, c.chordTonePermille);
        if (prevPitch >= 0) {
            int iv = p - prevPitch, a = iv < 0 ? -iv : iv;
            if (a > c.maxInterval) continue;
            bool step = prevDeg != INT16_MIN ? (d - prevDeg == 1 || d - prevDeg == -1) : (a <= 2);
            if (a == 0) x = scaleBy(x, c.repeatPermille);
            else if (step) x = scaleBy(x, c.stepPermille);
            else if (a == 12) x = scaleBy(x, c.octavePermille);
            else x = scaleBy(x, c.leapPermille);
            if (iv > 0) x = scaleBy(x, c.upPermille);
            if (iv < 0) x = scaleBy(x, c.downPermille);
        }
        degs.push_back(d);
        pitches.push_back(p);
        ws.push_back(static_cast<uint32_t>(std::min<uint64_t>(x, 0xFFFFFFFFull)));
    }
    if (c.gravityPermille > 0 && !ws.empty()) {                // Harmonic Gravity: toward the anchor
        int64_t mean = 0;
        for (int p : pitches) mean += gravityLevel(p, ctx, c);
        mean = mean * 1000 / static_cast<int64_t>(pitches.size());
        for (std::size_t i = 0; i < ws.size(); ++i)
            ws[i] = expWeight(ws[i], gravityLogit(c.gravityPermille, c.pullPermille, gravityLevel(pitches[i], ctx, c), mean, stepsSinceTonic));
    }
    int k = rng.weighted(ws.span());
    PitchRef r;
    if (k >= 0) { r.degree = static_cast<int16_t>(degs[static_cast<std::size_t>(k)]); return r; }
    // Deterministic fallback: nearest in-range scale pitch to the previous note (or tonic).
    int target = prevPitch >= 0 ? prevPitch : tonicMidi(registerBase, ctx.tonic);
    int best = INT16_MIN, bestDist = 1 << 20;
    for (int p = std::max(c.low, 0); p <= std::min(c.high, 127); ++p) {
        int d = degreeOfPitch(p, ctx, registerBase);
        if (d == INT16_MIN) continue;
        int dist = p > target ? p - target : target - p;
        if (dist < bestDist) { bestDist = dist; best = d; }
    }
    r.degree = static_cast<int16_t>(best == INT16_MIN ? 0 : best);
    return r;
}

// ---------------------------------------------------------------------------
bool parsePitchClass(std::string_view s, int& pc) {
    if (s.empty()) return false;
    static constexpr int base[7] = {9, 11, 0, 2, 4, 5, 7};   // A..G
    char c = s[0];
    if (c >= 'a' && c <= 'g') c = static_cast<char>(c - 'a' + 'A');
    if (c < 'A' || c > 'G') return false;
    int v = base[c - 'A'];
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (s[i] == '#') ++v; else if (s[i] == 'b') --v; else return false;
    }
    pc = floorMod(v, 12);
    return true;
}
bool parseNoteName(std::string_view s, int& midi) {
    std::size_t i = 1;
    while (i < s.size() && (s[i] == '#' || s[i] == 'b')) ++i;
    int pc;
    if (!parsePitchClass(s.substr(0, i), pc)) return false;
    std::string_view o = s.substr(i);
    if (o.empty()) return false;
    bool neg = o[0] == '-';
    if (neg) o.remove_prefix(1);
    if (o.empty()) return false;
    int oct = 0;
    for (char ch : o) { if (ch < '0' || ch > '9') return false; oct = oct * 10 + (ch - '0'); }
    if (neg) oct = -oct;
    midi = (oct + 1) * 12 + pc;
    return midi >= 0 && midi <= 127;
}

} // namespace genseq
