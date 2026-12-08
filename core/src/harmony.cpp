// genseq — chords, harmonic progressions and voice leading.
#include "genseq/harmony.hpp"
#include <algorithm>

namespace genseq {

// ---------------------------------------------------------------------------
const char* toString(ChordShape s) {
    switch (s) {
        case ChordShape::Triad: return "triad";
        case ChordShape::Seventh: return "seventh";
        case ChordShape::Ninth: return "ninth";
        case ChordShape::Sus2: return "sus2";
        case ChordShape::Sus4: return "sus4";
        case ChordShape::Add9: return "add9";
        case ChordShape::Six: return "six";
        case ChordShape::Power: return "power";
        case ChordShape::Quartal: return "quartal";
        case ChordShape::Quartal4: return "quartal4";
    }
    return "triad";
}
bool parseChordShape(std::string_view s, ChordShape& out) {
    static const std::pair<const char*, ChordShape> names[] = {
        {"triad", ChordShape::Triad}, {"seventh", ChordShape::Seventh}, {"7", ChordShape::Seventh}, {"ninth", ChordShape::Ninth},
        {"9", ChordShape::Ninth}, {"sus2", ChordShape::Sus2}, {"sus4", ChordShape::Sus4}, {"add9", ChordShape::Add9},
        {"six", ChordShape::Six}, {"6", ChordShape::Six}, {"power", ChordShape::Power}, {"5", ChordShape::Power},
        {"quartal", ChordShape::Quartal}, {"quartal4", ChordShape::Quartal4}};
    for (auto& [n, v] : names) if (s == n) { out = v; return true; }
    return false;
}
int chordShapeDegrees(ChordShape s, std::array<int8_t, 7>& d) {
    auto set = [&](std::initializer_list<int> l) { int i = 0; for (int x : l) d[static_cast<std::size_t>(i++)] = static_cast<int8_t>(x); return i; };
    switch (s) {
        case ChordShape::Triad: return set({0, 2, 4});
        case ChordShape::Seventh: return set({0, 2, 4, 6});
        case ChordShape::Ninth: return set({0, 2, 4, 6, 8});
        case ChordShape::Sus2: return set({0, 1, 4});
        case ChordShape::Sus4: return set({0, 3, 4});
        case ChordShape::Add9: return set({0, 2, 4, 8});
        case ChordShape::Six: return set({0, 2, 4, 5});
        case ChordShape::Power: return set({0, 4});
        case ChordShape::Quartal: return set({0, 3, 6});
        case ChordShape::Quartal4: return set({0, 3, 6, 9});
    }
    return set({0, 2, 4});
}
void setDiatonicChord(HarmonicContext& h, int rootDegree, ChordShape shape) {
    h.chordRootDegree = static_cast<int8_t>(h.scale.n ? floorMod(rootDegree, h.scale.n) : 0);
    h.chordDegs = {};
    h.chordSize = static_cast<uint8_t>(chordShapeDegrees(shape, h.chordDegs));
    h.chordPcs = 0;
    h.chordRootPc = -1;
}
void setChromaticChord(HarmonicContext& h, int rootPc, PitchClassSet intervals) {
    h.chordPcs = intervals.transposed(rootPc).mask;
    h.chordRootPc = static_cast<int8_t>(floorMod(rootPc, 12));
    h.chordSize = static_cast<uint8_t>(intervals.count());
    h.chordDegs = {};
}

// ---------------------------------------------------------------------------
namespace {
bool eat(std::string_view& s, std::string_view p) {
    if (s.substr(0, p.size()) != p) return false;
    s.remove_prefix(p.size());
    return true;
}
} // namespace

bool parseChordSymbol(std::string_view s, ChordSymbol& out) {
    ChordSymbol c;
    if (s.empty()) return false;
    if (std::all_of(s.begin(), s.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) {   // a bare 1-based degree
        int n = 0; for (char ch : s) n = n * 10 + (ch - '0');
        if (n < 1 || n > 12) return false;
        c.degree = static_cast<int8_t>(n - 1);
        out = c;
        return true;
    }
    while (!s.empty() && (s[0] == 'b' || s[0] == '#')) { c.accidental = static_cast<int8_t>(c.accidental + (s[0] == '#' ? 1 : -1)); s.remove_prefix(1); }
    if (c.accidental < -2 || c.accidental > 2) return false;   // at most a double flat or sharp
    std::size_t k = 0;
    while (k < s.size() && (s[k] == 'I' || s[k] == 'V' || s[k] == 'i' || s[k] == 'v')) ++k;
    if (k == 0) return false;
    std::string up;
    bool allUpper = true, allLower = true;
    for (std::size_t i = 0; i < k; ++i) {
        const char ch = s[i];
        allUpper &= ch == 'I' || ch == 'V';
        allLower &= ch == 'i' || ch == 'v';
        up.push_back(ch == 'i' ? 'I' : ch == 'v' ? 'V' : ch);
    }
    if (!allUpper && !allLower) return false;
    static const char* romans[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    int deg = -1;
    for (int i = 0; i < 7; ++i) if (up == romans[i]) deg = i;
    if (deg < 0) return false;
    c.degree = static_cast<int8_t>(deg);
    c.caseGiven = true;
    c.upper = allUpper;
    s.remove_prefix(k);
    if (eat(s, "\xC2\xB0") || eat(s, "dim") || eat(s, "o")) c.mark = 1;
    else if (eat(s, "\xC3\xB8") || eat(s, "m7b5")) { c.mark = 3; c.shape = ChordShape::Seventh; }
    else if (eat(s, "+") || eat(s, "aug")) c.mark = 2;
    if (s.empty()) { out = c; return true; }
    if (eat(s, "maj7")) { c.shape = ChordShape::Seventh; c.maj7 = true; }
    else if (eat(s, "sus2")) c.shape = ChordShape::Sus2;
    else if (eat(s, "sus4") || eat(s, "sus")) c.shape = ChordShape::Sus4;
    else if (eat(s, "add9")) c.shape = ChordShape::Add9;
    else if (eat(s, "quartal") || eat(s, "q")) c.shape = ChordShape::Quartal;
    else if (eat(s, "7")) c.shape = ChordShape::Seventh;
    else if (eat(s, "9")) c.shape = ChordShape::Ninth;
    else if (eat(s, "6")) c.shape = ChordShape::Six;
    else if (eat(s, "5")) c.shape = ChordShape::Power;
    if (!s.empty()) return false;
    out = c;
    return true;
}

void applyChordSymbol(HarmonicContext& h, const ChordSymbol& c) {
    const int n = h.scale.n;
    if (n == 0) return;
    const int d = floorMod(c.degree, n);
    auto iv = [&](int k) { return floorMod(h.scale.offset(d + k) - h.scale.offset(d), 12); };
    // An accidental is measured from the major scale, as is usual: bVI and bVII are the same chords
    // in C major and C minor (A♭, B♭). If that lands on the scale's own degree, the accidental is moot.
    static constexpr int kMajor[7] = {0, 2, 4, 5, 7, 9, 11};
    int rootOffset = h.scale.offset(d) + c.accidental;
    if (c.accidental != 0 && n == 7) rootOffset = kMajor[d] + c.accidental;
    bool diatonic = floorMod(rootOffset - h.scale.offset(d), 12) == 0;
    if (diatonic && c.caseGiven) {   // the scale's own chord only if it is the one written (in any scale: stacked steps are not thirds in all)
        const int wantThird = c.mark == 1 || c.mark == 3 ? 3 : c.mark == 2 ? 4 : (c.upper ? 4 : 3);
        const int wantFifth = c.mark == 1 || c.mark == 3 ? 6 : c.mark == 2 ? 8 : 7;
        const bool noThird = c.shape == ChordShape::Sus2 || c.shape == ChordShape::Sus4 || c.shape == ChordShape::Power || c.shape == ChordShape::Quartal || c.shape == ChordShape::Quartal4;
        const bool noFifth = c.shape == ChordShape::Quartal || c.shape == ChordShape::Quartal4;
        if ((!noThird && iv(2) != wantThird) || (!noFifth && iv(4) != wantFifth)) diatonic = false;
        if (diatonic && (c.shape == ChordShape::Seventh || (c.exact7 && c.shape == ChordShape::Ninth)) && (c.maj7 || c.mark == 1 || c.exact7)) {   // the written seventh must match too
            const int want7 = c.maj7 ? 11 : c.mark == 1 ? 9 : 10;
            if (iv(6) != want7) diatonic = false;
        }
    }
    if (diatonic) { setDiatonicChord(h, d, c.shape); return; }
    const int third = c.mark == 1 || c.mark == 3 ? 3 : c.mark == 2 ? 4 : (c.upper ? 4 : 3);
    const int fifth = c.mark == 1 || c.mark == 3 ? 6 : c.mark == 2 ? 8 : 7;
    const int seventh = c.maj7 ? 11 : c.mark == 1 ? 9 : 10;
    PitchClassSet s;
    switch (c.shape) {
        case ChordShape::Triad: s = PitchClassSet::of({0, third, fifth}); break;
        case ChordShape::Seventh: s = PitchClassSet::of({0, third, fifth, seventh}); break;
        case ChordShape::Ninth: s = PitchClassSet::of({0, third, fifth, seventh, 2}); break;
        case ChordShape::Sus2: s = PitchClassSet::of({0, 2, fifth}); break;
        case ChordShape::Sus4: s = PitchClassSet::of({0, 5, fifth}); break;
        case ChordShape::Add9: s = PitchClassSet::of({0, third, fifth, 2}); break;
        case ChordShape::Six: s = PitchClassSet::of({0, third, fifth, 9}); break;
        case ChordShape::Power: s = PitchClassSet::of({0, fifth}); break;
        case ChordShape::Quartal: s = PitchClassSet::of({0, 5, 10}); break;
        case ChordShape::Quartal4: s = PitchClassSet::of({0, 5, 10, 3}); break;
    }
    setChromaticChord(h, h.tonic + rootOffset, s);
    h.chordRootDegree = static_cast<int8_t>(d);
}

namespace {
struct ChordTemplate { uint16_t mask; int8_t third; uint8_t mark; ChordShape shape; bool maj7; };
constexpr uint16_t pcsMask(std::initializer_list<int> l) { uint16_t m = 0; for (int x : l) m = static_cast<uint16_t>(m | (1u << x)); return m; }
// In order of preference when two fit equally well.
constexpr ChordTemplate kTemplates[] = {
    {pcsMask({0, 4, 7}), 4, 0, ChordShape::Triad, false},
    {pcsMask({0, 3, 7}), 3, 0, ChordShape::Triad, false},
    {pcsMask({0, 4, 7, 10}), 4, 0, ChordShape::Seventh, false},
    {pcsMask({0, 3, 7, 10}), 3, 0, ChordShape::Seventh, false},
    {pcsMask({0, 4, 7, 11}), 4, 0, ChordShape::Seventh, true},
    {pcsMask({0, 3, 6}), 3, 1, ChordShape::Triad, false},
    {pcsMask({0, 3, 6, 10}), 3, 3, ChordShape::Seventh, false},
    {pcsMask({0, 3, 6, 9}), 3, 1, ChordShape::Seventh, false},
    {pcsMask({0, 4, 8}), 4, 2, ChordShape::Triad, false},
    {pcsMask({0, 5, 7}), 0, 0, ChordShape::Sus4, false},
    {pcsMask({0, 2, 7}), 0, 0, ChordShape::Sus2, false},
    {pcsMask({0, 7}), 0, 0, ChordShape::Power, false},
    {pcsMask({0, 4, 7, 9}), 4, 0, ChordShape::Six, false},
    {pcsMask({0, 3, 7, 9}), 3, 0, ChordShape::Six, false},
    {pcsMask({0, 2, 4, 7}), 4, 0, ChordShape::Add9, false},
    {pcsMask({0, 2, 3, 7}), 3, 0, ChordShape::Add9, false},
    {pcsMask({0, 2, 4, 7, 10}), 4, 0, ChordShape::Ninth, false},
    {pcsMask({0, 2, 3, 7, 10}), 3, 0, ChordShape::Ninth, false},
    {pcsMask({0, 2, 4, 7, 11}), 4, 0, ChordShape::Ninth, true},
    {pcsMask({0, 3, 7, 11}), 3, 0, ChordShape::Seventh, true},
};
} // namespace

DetectedChord detectChord(PitchClassSet played, int bassPc, const HarmonicContext& key) {
    DetectedChord d;
    if (!played.mask || key.scale.n == 0) return d;
    const int n = key.scale.n;
    auto inScale = [&](int pc) {
        for (int k = 0; k < n; ++k) if (floorMod(key.tonic + key.scale.offset(k) - pc, 12) == 0) return k;
        return -1;
    };
    // the root and the template
    const ChordTemplate* best = nullptr;
    int bestScore = INT32_MIN;
    if (played.count() == 1) {
        for (int pc = 0; pc < 12; ++pc) if (played.has(pc)) d.root = pc;
    } else {
        for (int r = 0; r < 12; ++r) {
            if (!played.has(r)) continue;
            const uint16_t rel = played.transposed(-r).mask;
            for (const ChordTemplate& t : kTemplates) {
                const int matched = __builtin_popcount(rel & t.mask);
                const uint16_t missing = static_cast<uint16_t>(t.mask & ~rel);
                const int extra = __builtin_popcount(rel & ~t.mask & 0xFFF);
                int score = matched * 10 - extra * 8 - __builtin_popcount(missing & ~(1u << 7)) * 12 - ((missing >> 7) & 1) * 2;
                if (r == floorMod(bassPc, 12) && bassPc >= 0) score += 3;
                if (score > bestScore) { bestScore = score; best = &t; d.root = r; }
            }
        }
    }
    // its name in the key
    const int offset = floorMod(d.root - key.tonic, 12);
    ChordSymbol& c = d.symbol;
    const int deg = inScale(d.root);
    if (deg >= 0) { c.degree = static_cast<int8_t>(deg); c.accidental = 0; }
    else if (n == 7) {                                       // accidentals are measured from the major scale
        static constexpr int kMajor[7] = {0, 2, 4, 5, 7, 9, 11};
        bool found = false;
        for (int acc : {-1, 1, -2, 2}) {
            for (int k = 0; k < 7 && !found; ++k)
                if (floorMod(kMajor[k] + acc, 12) == offset) { c.degree = static_cast<int8_t>(k); c.accidental = static_cast<int8_t>(acc); found = true; }
            if (found) break;
        }
    } else {                                                 // the degree below, raised
        int k = 0;
        for (int j = 0; j < n; ++j) if (floorMod(key.scale.offset(j), 12) <= offset) k = j;
        c.degree = static_cast<int8_t>(k);
        c.accidental = static_cast<int8_t>(offset - floorMod(key.scale.offset(k), 12));
    }
    if (!best) {                                             // one note: the scale's own chord on it, or a major triad
        c.caseGiven = deg < 0;
        c.upper = true;
        c.shape = ChordShape::Triad;
        HarmonicContext h = key;
        applyChordSymbol(h, c);
        const PitchClassSet pcs = chordPitchClasses(h);
        d.third = pcs.has(d.root + 4) ? 4 : pcs.has(d.root + 3) ? 3 : 0;
        return d;
    }
    c.caseGiven = true;
    c.upper = best->third != 3;
    c.mark = best->mark;
    c.shape = best->shape;
    c.maj7 = best->maj7;
    c.exact7 = c.shape == ChordShape::Seventh || c.shape == ChordShape::Ninth;   // as played, not the scale's
    d.third = best->third;
    return d;
}

int commonTones(const HarmonicContext& h, int a, int b, ChordShape shape) {
    HarmonicContext x = h, y = h;
    setDiatonicChord(x, a, shape);
    setDiatonicChord(y, b, shape);
    return PitchClassSet{static_cast<uint16_t>(chordPitchClasses(x).mask & chordPitchClasses(y).mask)}.count();
}

std::array<std::array<uint16_t, 7>, 7> functionalWeights() {
    //            I   ii  iii  IV   V   vi  vii
    return {{{{  0, 10,  5, 25, 25, 15,  5}},    // from I
             {{  5,  0,  2,  5, 40,  3, 15}},    // from ii
             {{  5,  5,  0, 15,  5, 30,  2}},    // from iii
             {{ 20, 15,  3,  0, 30,  5, 10}},    // from IV
             {{ 45,  3,  3,  5,  0, 20,  3}},    // from V (V→vi: deceptive)
             {{  5, 25,  5, 25, 15,  0,  3}},    // from vi
             {{ 45,  2, 10,  2,  5,  5,  0}}}};  // from vii°
}

// ---------------------------------------------------------------------------
namespace {
HarmonicContext keyContext(int tonic, int scaleIndex) {
    const auto& lib = ScaleLibrary::builtin();
    HarmonicContext c;
    c.tonic = static_cast<int8_t>(floorMod(tonic, 12));
    c.scaleIndex = static_cast<int16_t>(scaleIndex >= 0 && scaleIndex < lib.size() ? scaleIndex : 0);
    c.scale = ScaleShape::fromSet(lib.at(c.scaleIndex).pcs);
    return c;
}
// The scale degree nearest a pitch class above the tonic (the lower one on a tie): what a fifth or a chord's
// root is in a scale that has no exact one, or more or fewer than seven notes.
int degreeNear(const HarmonicContext& k, int offset) {
    int best = 0, bestDist = 99;
    for (int d = 0; d < k.scale.n; ++d) {
        const int up = floorMod(offset - k.scale.offset(d), 12), dist = std::min(up, 12 - up);
        if (dist < bestDist || (dist == bestDist && up <= 6)) { best = d; bestDist = dist; }
    }
    return best;
}
// The relative key: the same collection from its sixth degree (major-third scales) or third.
HarmonicContext relativeOf(const HarmonicContext& k) {
    if (k.scale.n != 7) return k;
    const int r = k.scale.offset(2) == 4 ? 5 : 2;
    const int shift = k.scale.offset(r);
    const auto& lib = ScaleLibrary::builtin();
    const PitchClassSet want = lib.at(k.scaleIndex).pcs.transposed(-shift);
    for (int i = 0; i < lib.size(); ++i)
        if (lib.at(i).pcs == want && lib.at(i).aliasOf.empty()) return keyContext(k.tonic + shift, i);
    for (int i = 0; i < lib.size(); ++i)
        if (lib.at(i).pcs == want) return keyContext(k.tonic + shift, i);
    return k;
}
ChordShape generatedShape(const HarmonyConfig& cfg, const HarmonyState& st) {
    if (!st.seventh) return cfg.shape;
    if (cfg.shape == ChordShape::Triad) return ChordShape::Seventh;
    if (cfg.shape == ChordShape::Seventh) return ChordShape::Ninth;
    return cfg.shape;
}
void enterItem(const HarmonyConfig& cfg, HarmonyState& st) {
    if (cfg.items.empty()) return;
    const HarmonyItem& it = cfg.items[static_cast<std::size_t>(st.index)];
    if (it.tonic >= 0) st.tonic = it.tonic;
    if (it.scaleIndex >= 0) st.scaleIndex = it.scaleIndex;
}
} // namespace

// Bit 30 marks the layout with room for scales of up to sixteen notes (degree 0 … 15, accidental −8 … 7); an
// integer without it is in the first layout (degree 0 … 6, accidental −2 … 5), as states saved before were written.
int32_t packChordSymbol(const ChordSymbol& c) {
    return static_cast<int32_t>(clampv<int>(c.degree, 0, 15) | (clampv<int>(c.accidental, -8, 7) + 8) << 4 | (c.caseGiven ? 1 : 0) << 8 |
                                (c.upper ? 1 : 0) << 9 | (c.mark & 3) << 10 | (c.maj7 ? 1 : 0) << 12 | (static_cast<int>(c.shape) & 15) << 13 |
                                (c.exact7 ? 1 : 0) << 17 | 1 << 30);
}
ChordSymbol unpackChordSymbol(int32_t v) {
    ChordSymbol c;
    if ((v >> 30) & 1) {
        c.degree = static_cast<int8_t>(v & 15);
        c.accidental = static_cast<int8_t>(((v >> 4) & 15) - 8);
        c.caseGiven = (v >> 8) & 1;
        c.upper = (v >> 9) & 1;
        c.mark = static_cast<uint8_t>((v >> 10) & 3);
        c.maj7 = (v >> 12) & 1;
        c.exact7 = (v >> 17) & 1;
        c.shape = static_cast<ChordShape>(clampv((v >> 13) & 15, 0, static_cast<int>(ChordShape::Quartal4)));
        return c;
    }
    c.degree = static_cast<int8_t>(clampv(v & 7, 0, 6));
    c.accidental = static_cast<int8_t>(((v >> 3) & 7) - 2);
    c.caseGiven = (v >> 6) & 1;
    c.upper = (v >> 7) & 1;
    c.mark = static_cast<uint8_t>((v >> 8) & 3);
    c.maj7 = (v >> 10) & 1;
    c.exact7 = (v >> 15) & 1;
    c.shape = static_cast<ChordShape>(clampv((v >> 11) & 15, 0, static_cast<int>(ChordShape::Quartal4)));
    return c;
}

int harmonyTension(const HarmonyConfig& cfg, const HarmonyState& st) {
    return st.tensionPermille >= 0 ? st.tensionPermille : cfg.tensionPermille;
}

bool progressionStep(const HarmonyConfig& cfg, HarmonyState& st) {
    if (cfg.items.empty()) return false;
    int next = st.index + 1;
    if (next >= static_cast<int>(cfg.items.size())) {
        if (!cfg.loop) return false;
        next = 0;
        st.tonic = st.baseTonic; st.scaleIndex = st.baseScaleIndex;
    }
    st.index = next;
    enterItem(cfg, st);
    return true;
}

void harmonySelect(const HarmonyConfig& cfg, HarmonyState& st, const ChordSymbol& c, bool substitute) {
    if (substitute && cfg.mode == HarmonyConfig::Mode::Progression) progressionStep(cfg, st);   // it takes the next chord's place
    st.manual = true;
    st.manualChord = packChordSymbol(c);
    st.resolveNext = false;
    if (cfg.mode == HarmonyConfig::Mode::Weighted || cfg.mode == HarmonyConfig::Mode::CommonTone ||
        (cfg.mode == HarmonyConfig::Mode::Fifths && !cfg.fifthsKeys)) {   // generation continues from here
        // From the scale degree nearest the chord's sounding root (the lower on a tie): a symbol's degree is
        // not always that, since accidentals count from the major scale (A in C minor is written bbVII).
        HarmonicContext h = keyContext(st.tonic, st.scaleIndex);
        applyChordSymbol(h, c);
        st.root = h.scale.n ? degreeNear(h, chordRootPitchClass(h) - h.tonic) : 0;
    }
}

HarmonicContext harmonyContext(const HarmonyConfig& cfg, const HarmonyState& st) {
    using M = HarmonyConfig::Mode;
    HarmonicContext h = keyContext(st.tonic, st.scaleIndex);
    int8_t pedal = cfg.pedal;
    if (st.manual) {                                    // chosen by hand, in the current key or mode
        if (cfg.mode == HarmonyConfig::Mode::Relative && st.relative) h = relativeOf(h);
        if (cfg.mode == HarmonyConfig::Mode::ModalDrift && !cfg.modes.empty()) h = keyContext(st.tonic, cfg.modes[static_cast<std::size_t>(st.drift)]);
        applyChordSymbol(h, unpackChordSymbol(st.manualChord));
        h.pedalDegree = pedal;
        return h;
    }
    switch (cfg.mode) {
        case M::Static:
            setDiatonicChord(h, 0, cfg.shape);
            break;
        case M::Progression: {
            if (cfg.items.empty()) { setDiatonicChord(h, 0, ChordShape::Triad); break; }
            const HarmonyItem& it = cfg.items[static_cast<std::size_t>(st.index)];
            if (it.hasChord) {
                ChordSymbol c = it.chord;
                if (it.shapeGiven) c.shape = it.shape;
                applyChordSymbol(h, c);
            } else setDiatonicChord(h, 0, it.shapeGiven ? it.shape : ChordShape::Triad);
            if (it.pedal != kNoPedal) pedal = it.pedal;
            h.inversion = it.inversion;
            h.bassDegree = it.bass;
            break;
        }
        case M::Weighted: case M::CommonTone:
            setDiatonicChord(h, st.root, generatedShape(cfg, st));
            break;
        case M::Fifths:
            setDiatonicChord(h, cfg.fifthsKeys ? 0 : st.root, generatedShape(cfg, st));
            break;
        case M::Relative:
            if (st.relative) h = relativeOf(h);
            setDiatonicChord(h, 0, generatedShape(cfg, st));
            break;
        case M::ModalDrift:
            if (!cfg.modes.empty()) h = keyContext(st.tonic, cfg.modes[static_cast<std::size_t>(st.drift)]);
            setDiatonicChord(h, 0, generatedShape(cfg, st));
            break;
    }
    h.pedalDegree = pedal;
    return h;
}

namespace {
MusicalTime writtenDuration(const HarmonyConfig& cfg, HarmonyState& st, MusicalTime barLen) {
    if (cfg.mode == HarmonyConfig::Mode::Progression && !cfg.items.empty()) {
        const MusicalTime d = cfg.items[static_cast<std::size_t>(st.index)].dur;
        if (d > 0) return d;
    }
    if (cfg.rhythm.empty()) return 2 * barLen;
    const MusicalTime d = cfg.rhythm[static_cast<std::size_t>(st.rhythmIndex) % cfg.rhythm.size()];
    st.rhythmIndex = static_cast<int>((static_cast<std::size_t>(st.rhythmIndex) + 1) % cfg.rhythm.size());
    return std::max<MusicalTime>(kTick, d);
}
} // namespace

MusicalTime harmonyTakeDuration(const HarmonyConfig& cfg, HarmonyState& st, MusicalTime barLen) {
    const MusicalTime d = writtenDuration(cfg, st, barLen);
    if (st.ratePermille == 1000 || st.ratePermille <= 0) return d;
    const MusicalTime scaled = d * 1000 / st.ratePermille;
    const MusicalTime beats = (scaled + kQuarter / 2) / kQuarter;     // rounded to whole beats
    return std::max<MusicalTime>(kQuarter, beats * kQuarter);
}

void harmonyStart(const HarmonyConfig& cfg, HarmonyState& st, int tonic, int scaleIndex, Rng& rng) {
    st = HarmonyState{};
    st.tonic = st.baseTonic = floorMod(tonic, 12);
    st.scaleIndex = st.baseScaleIndex = scaleIndex;
    st.root = cfg.startDegree;
    st.ratePermille = cfg.ratePermille;
    if (cfg.mode == HarmonyConfig::Mode::ModalDrift && !cfg.modes.empty()) {
        st.drift = 0;
        for (std::size_t i = 0; i < cfg.modes.size(); ++i) if (cfg.modes[i] == scaleIndex) st.drift = static_cast<int>(i);
    }
    if (cfg.mode == HarmonyConfig::Mode::Progression) enterItem(cfg, st);
    st.seventh = rng.chance(probFromPermille(cfg.tensionPermille));   // one draw for the first chord
    st.sinceTonic = 0;
}

bool harmonyAdvance(const HarmonyConfig& cfg, HarmonyState& st, Rng& rng) {
    using M = HarmonyConfig::Mode;
    const HarmonicContext key = keyContext(st.tonic, st.scaleIndex);
    const int n = std::max<int>(1, key.scale.n);
    int tension = harmonyTension(cfg, st);
    if (st.resolveNext) {                                // the end of a cadence: the tonic
        ChordSymbol tonic;                               // a bare degree: the diatonic triad on I
        harmonySelect(cfg, st, tonic, false);
        if (cfg.mode == M::Progression && !cfg.items.empty()) { st.index = 0; st.tonic = st.baseTonic; st.scaleIndex = st.baseScaleIndex; }   // the progression starts again after the cadence
        st.seventh = rng.chance(probFromPermille(tension));   // the same one draw per change
        st.sinceTonic = 0;
        return true;
    }
    st.manual = false;                                   // a hand-chosen chord lasts one change
    switch (cfg.mode) {
        case M::Static: break;
        case M::Progression:
            if (!progressionStep(cfg, st)) return false;
            break;
        case M::Weighted: case M::CommonTone: {
            std::array<uint32_t, 12> w{};
            const int cur = floorMod(st.root, n);
            uint32_t total = 0;
            for (int r = 0; r < n && r < 12; ++r) {
                if (r == cur) continue;
                const int ct = commonTones(key, cur, r, cfg.shape);
                uint64_t x;
                if (cfg.mode == M::Weighted) {
                    x = n == 7 ? cfg.weights[static_cast<std::size_t>(cur)][static_cast<std::size_t>(r)] : 10u;
                    x = x * (1000u + static_cast<uint64_t>(cfg.commonTonePermille) * static_cast<uint64_t>(ct)) / 1000u;
                } else x = static_cast<uint64_t>(ct * ct) * 100u;
                if (st.tensionPermille >= 0) {            // live tension: toward I, IV and V, or away from them
                    const bool stable = r == 0 || r == degreeNear(key, 5) || r == degreeNear(key, 7);   // I, IV, V by interval
                    x = x * static_cast<uint64_t>(stable ? 1500 - st.tensionPermille : 500 + st.tensionPermille) / 1000u;
                }
                w[static_cast<std::size_t>(r)] = static_cast<uint32_t>(x);
                total += static_cast<uint32_t>(x);
            }
            if (total == 0) for (int r = 0; r < n && r < 12; ++r) w[static_cast<std::size_t>(r)] = r == cur ? 0u : 1u;
            if (st.resolutionPermille > 0 && n == 7) {        // harmonic resolution: down a fifth, or to a more stable chord
                static constexpr int kStable[7] = {4, 1, 1, 2, 3, 2, 0};
                for (int r = 0; r < 7; ++r) {
                    if (r == cur) continue;
                    const bool resolves = r == (cur + 3) % 7 || kStable[r] > kStable[cur];
                    if (resolves) w[static_cast<std::size_t>(r)] = static_cast<uint32_t>(std::min<uint64_t>(0xFFFFFFFFull,
                        static_cast<uint64_t>(w[static_cast<std::size_t>(r)]) * static_cast<uint64_t>(1000 + 3 * st.resolutionPermille) / 1000u));
                }
            }
            if (st.gravityPermille > 0 && n == 7) {           // Harmonic Gravity: toward the tonic chord, more so the longer away
                static constexpr int kLevel[7] = {4, 1, 1, 2, 3, 2, 0};   // I ii iii IV V vi vii: an interpretable ranking, not a theory
                int64_t mean = 0; int cnt = 0;
                for (int r = 0; r < 7; ++r) if (r != cur) { mean += kLevel[r]; ++cnt; }
                mean = mean * 1000 / std::max(cnt, 1);
                for (int r = 0; r < 7; ++r)
                    if (r != cur) w[static_cast<std::size_t>(r)] = expWeight(w[static_cast<std::size_t>(r)], gravityLogit(st.gravityPermille, 500, kLevel[r], mean, st.sinceTonic * 2));
            }
            const int k = rng.weighted(std::span<const uint32_t>(w.data(), static_cast<std::size_t>(std::min(n, 12))));
            st.root = k >= 0 ? k : cur;
            break;
        }
        case M::Fifths:
            if (cfg.fifthsKeys) st.tonic = floorMod(st.tonic + (cfg.fifthsUp ? 7 : 5), 12);
            else if (n == 7) st.root = floorMod(st.root + (cfg.fifthsUp ? 4 : 3), n);   // diatonic fifths (B–F included)
            else {                                                                        // the nearest to a fifth, and never the same chord
                const int cur = floorMod(st.root, n), to = degreeNear(key, key.scale.offset(cur) + (cfg.fifthsUp ? 7 : 5));
                st.root = to == cur ? (cur + 1) % n : to;
            }
            break;
        case M::Relative:
            st.relative = !st.relative;
            break;
        case M::ModalDrift: {
            int stayP = cfg.stayPermille;
            if (st.gravityPermille > 0) {                     // Gravity: linger at home, and lean back toward it
                int home = 0;
                for (std::size_t i = 0; i < cfg.modes.size(); ++i) if (cfg.modes[i] == st.baseScaleIndex) home = static_cast<int>(i);
                if (st.drift == home) stayP += (1000 - stayP) * st.gravityPermille / 1000;
            }
            const bool stay = rng.chance(probFromPermille(stayP));
            bool up = rng.below(2) == 1;
            if (st.gravityPermille > 0 && !stay) {
                int home = 0;
                for (std::size_t i = 0; i < cfg.modes.size(); ++i) if (cfg.modes[i] == st.baseScaleIndex) home = static_cast<int>(i);
                if (st.drift != home && (rng.below(1000) < static_cast<uint64_t>(st.gravityPermille))) up = home > st.drift;
            }
            const int m = static_cast<int>(cfg.modes.size());
            if (!stay && m > 1) {
                int d = st.drift + (up ? 1 : -1);
                if (d < 0) d = 1;
                if (d >= m) d = m - 2;
                st.drift = d;
            }
            break;
        }
    }
    if (st.seventh && st.resolutionPermille > 0) tension = tension * (1000 - st.resolutionPermille) / 1000;   // a seventh is let go
    st.seventh = rng.chance(probFromPermille(tension));   // one draw per change, always
    st.sinceTonic = floorMod(st.root, n) == 0 && st.tonic == st.baseTonic && !st.relative ? 0 : st.sinceTonic + 1;
    return true;
}

// ---------------------------------------------------------------------------
namespace {
struct Search {
    const VoicingSpec* spec;
    int n = 0, first = 0;                 // first = index of the first upper voice (1 with a separate bass)
    std::array<int, kMaxVoicing> prev{};
    bool hasPrev = false;
    std::array<FixedVector<int, 8>, kMaxVoicing> cand;
    std::array<int, kMaxVoicing> cur{}, best{};
    int bestCost = 1 << 30;
    PitchClassSet chord;
    std::array<int, 12> role{};           // 0 root, 1 third, 2 fifth, 3 seventh, 4 other (by pitch class)
    int chordSize = 0;
    int requiredBassPc = -1;
    long nodes = 0, budget = 0;          // nodes visited; the search stops at the budget with its best so far

    int moveCost(int i, int p) const { return hasPrev ? 10 * (p > prev[static_cast<std::size_t>(i)] ? p - prev[static_cast<std::size_t>(i)] : prev[static_cast<std::size_t>(i)] - p) : 0; }

    int leafCost() const {
        const VoicingSpec& s = *spec;
        int cost = 0;
        std::array<int, 12> count{};
        for (int i = 0; i < n; ++i) { cost += moveCost(i, cur[static_cast<std::size_t>(i)]); ++count[static_cast<std::size_t>(floorMod(cur[static_cast<std::size_t>(i)], 12))]; }
        // completeness, and which tones are doubled
        for (int pc = 0; pc < 12; ++pc) {
            if (!chord.has(pc)) continue;
            const int r = role[static_cast<std::size_t>(pc)];
            if (count[static_cast<std::size_t>(pc)] == 0) cost += r == 0 ? 90 : r == 1 ? 70 : r == 3 ? 50 : r == 2 ? 15 : 35;
            if (count[static_cast<std::size_t>(pc)] > 1) cost += (count[static_cast<std::size_t>(pc)] - 1) * (r == 0 ? 0 : r == 2 ? 6 : r == 1 ? 25 : 40);
        }
        // spacing of the upper voices
        const int m = n - first;
        if (m >= 2) {
            int lo = 1 << 20, hi = -(1 << 20);
            FixedVector<int, kMaxVoicing> u;
            for (int i = first; i < n; ++i) { u.push_back(cur[static_cast<std::size_t>(i)]); lo = std::min(lo, cur[static_cast<std::size_t>(i)]); hi = std::max(hi, cur[static_cast<std::size_t>(i)]); }
            for (std::size_t k = 1; k < u.size(); ++k)                          // insertion sort: at most 8 values
                for (std::size_t j = k; j > 0 && u[j] < u[j - 1]; --j) std::swap(u[j], u[j - 1]);
            const int span = hi - lo;
            for (std::size_t k = 1; k < u.size(); ++k) {
                const int g = u[k] - u[k - 1];
                if (g == 0) cost += 60;                                         // unison between upper voices
                if (s.spacing == VoicingSpec::Spacing::Close && g > 7) cost += 30;
                if (s.spacing == VoicingSpec::Spacing::Open && g < 3) cost += 30;
                if (s.spacing == VoicingSpec::Spacing::Spread && g > 12) cost += 30;
            }
            if (s.spacing == VoicingSpec::Spacing::Close && span > 12 * ((m + 3) / 4)) cost += 60;
            if (s.spacing == VoicingSpec::Spacing::Open && span <= 12) cost += 40;
        }
        if (first == 1 && n >= 2) {
            int lowUpper = 1 << 20;
            for (int i = 1; i < n; ++i) lowUpper = std::min(lowUpper, cur[static_cast<std::size_t>(i)]);
            const int g = lowUpper - cur[0];
            if (g < 3) cost += 30;
            if (g > 24) cost += 15;
        }
        if (requiredBassPc >= 0) {
            int lowest = 1 << 20;
            for (int i = 0; i < n; ++i) lowest = std::min(lowest, cur[static_cast<std::size_t>(i)]);
            if (floorMod(lowest, 12) != requiredBassPc) cost += 200;
        }
        if (hasPrev) {
            for (int i = 0; i < n; ++i) {                                   // common tones stay
                const int p0 = prev[static_cast<std::size_t>(i)];
                if (chord.has(p0) && cur[static_cast<std::size_t>(i)] != p0) cost += s.commonTonePermille * 50 / 1000;
            }
            for (int i = 0; i < n; ++i)                                     // parallel fifths and octaves
                for (int j = i + 1; j < n; ++j) {
                    const int a0 = prev[static_cast<std::size_t>(i)], b0 = prev[static_cast<std::size_t>(j)];
                    const int a1 = cur[static_cast<std::size_t>(i)], b1 = cur[static_cast<std::size_t>(j)];
                    if (a0 == a1 || b0 == b1) continue;
                    const int i0 = floorMod(b0 - a0, 12), i1 = floorMod(b1 - a1, 12);
                    if (i0 == i1 && (i0 == 0 || i0 == 7) && (a1 - a0) * (b1 - b0) > 0) cost += s.parallelPermille * 80 / 1000;
                }
            if (s.allowCrossing)
                for (int i = first; i + 1 < n; ++i)
                    if ((cur[static_cast<std::size_t>(i)] > cur[static_cast<std::size_t>(i + 1)]) != (prev[static_cast<std::size_t>(i)] > prev[static_cast<std::size_t>(i + 1)])) cost += 20;
        }
        return cost;
    }

    void dfs(int i, int partial) {
        if (partial >= bestCost) return;
        if (++nodes > budget && bestCost < (1 << 30)) return;
        if (i == n) {
            const int c = leafCost();
            if (c < bestCost) { bestCost = c; best = cur; }
            return;
        }
        for (int p : cand[static_cast<std::size_t>(i)]) {
            if (i >= 1) {
                const int below = cur[static_cast<std::size_t>(i - 1)];
                if (i > first && !spec->allowCrossing && p <= below) continue;
                if (i == first && p <= below) continue;          // above the separate bass
            }
            cur[static_cast<std::size_t>(i)] = p;
            dfs(i + 1, partial + moveCost(i, p));
        }
    }
};

void candidates(PitchClassSet chord, int lo, int hi, int target, int maxMove, bool limit, int k, FixedVector<int, 8>& out) {
    out.clear();
    FixedVector<int, 128> all;
    for (int p = std::max(0, lo); p <= std::min(127, hi); ++p) if (chord.has(p)) all.push_back(p);
    std::sort(all.begin(), all.end(), [&](int a, int b) {
        const int da = a > target ? a - target : target - a, db = b > target ? b - target : target - b;
        return da != db ? da < db : a < b;
    });
    for (int p : all) {
        const int d = p > target ? p - target : target - p;
        if (limit && d > maxMove && out.size() >= 2) break;
        if (out.size() >= static_cast<std::size_t>(k)) break;
        out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [&](int a, int b) {
        const int da = a > target ? a - target : target - a, db = b > target ? b - target : target - b;
        return da != db ? da < db : a < b;
    });
}
} // namespace

int voiceLead(PitchClassSet chord, int rootPc, int pedalPc, const int* prev, int nPrev, const VoicingSpec& spec, int* out, long nodeBudget) {
    if (chord.mask == 0) return 0;
    Search s;
    s.budget = nodeBudget;
    s.spec = &spec;
    s.chord = chord;
    s.n = clampv(spec.voices, 1, kMaxVoicing);
    const bool sepBass = spec.bass != VoicingSpec::Bass::None && spec.bass != VoicingSpec::Bass::Free && s.n >= 2;
    const bool freeBass = spec.bass == VoicingSpec::Bass::Free && s.n >= 2;
    s.first = (sepBass || freeBass) ? 1 : 0;
    s.hasPrev = prev && nPrev == s.n;
    // chord tones from the root, and their roles
    FixedVector<int, 12> tones;
    for (int k = 0; k < 12; ++k) if (chord.has(rootPc + k)) tones.push_back(floorMod(rootPc + k, 12));
    s.chordSize = static_cast<int>(tones.size());
    for (int pc = 0; pc < 12; ++pc) {
        const int i = floorMod(pc - rootPc, 12);
        s.role[static_cast<std::size_t>(pc)] = i == 0 ? 0 : (i == 3 || i == 4) ? 1 : (i == 6 || i == 7 || i == 8) ? 2 : (i == 10 || i == 11 || i == 9) ? 3 : 4;
    }
    if (spec.inversion >= 0 && !tones.empty()) {   // by stacked thirds: 1 = third, 2 = fifth, 3 = seventh
        int want = -1;
        for (int pc : tones) {
            const int i = floorMod(pc - rootPc, 12);
            const int role = i == 0 ? 0 : (i == 3 || i == 4) ? 1 : (i == 6 || i == 7 || i == 8) ? 2 : (i == 9 || i == 10 || i == 11) ? 3 : -1;
            if (role == spec.inversion) want = pc;
        }
        s.requiredBassPc = want >= 0 ? want : tones[0];
    }
    if (s.hasPrev) for (int i = 0; i < s.n; ++i) s.prev[static_cast<std::size_t>(i)] = prev[i];
    // targets: the previous chord, or a virtual chord in the middle of the range
    std::array<int, kMaxVoicing> target{};
    const int m = s.n - s.first;
    const int gap = spec.spacing == VoicingSpec::Spacing::Close ? 4 : spec.spacing == VoicingSpec::Spacing::Open ? 7 : 9;
    const int centre = (spec.low + spec.high) / 2;
    for (int i = s.first; i < s.n; ++i) target[static_cast<std::size_t>(i)] = s.hasPrev ? prev[i] : centre + gap * (2 * (i - s.first) - (m - 1)) / 2;
    if (s.first == 1) target[0] = s.hasPrev ? prev[0] : spec.bassLow + (spec.bassHigh - spec.bassLow) / 3;
    const int K = s.hasPrev ? 5 : 6;
    for (int i = s.first; i < s.n; ++i) candidates(chord, spec.low, spec.high, target[static_cast<std::size_t>(i)], spec.maxMove, s.hasPrev, K, s.cand[static_cast<std::size_t>(i)]);
    if (sepBass) {
        int pc = rootPc;
        if (spec.bass == VoicingSpec::Bass::Pedal && pedalPc >= 0) pc = pedalPc;
        else if (s.requiredBassPc >= 0) pc = s.requiredBassPc;
        candidates(PitchClassSet::of({pc}), spec.bassLow, spec.bassHigh, target[0], 12, false, 1, s.cand[0]);
        if (s.cand[0].empty())                         // a bass range under an octave: the nearest octave of the bass note
            candidates(PitchClassSet::of({pc}), std::max(0, spec.bassLow - 6), std::min(127, spec.bassHigh + 6), target[0], 12, false, 1, s.cand[0]);
        if (spec.bass == VoicingSpec::Bass::Pedal && pedalPc >= 0) s.requiredBassPc = -1;   // the pedal, not the chord, is in the bass
    } else if (freeBass) {
        candidates(chord, spec.bassLow, spec.bassHigh, target[0], 12, s.hasPrev, 4, s.cand[0]);
        if (s.cand[0].empty()) candidates(chord, std::max(0, spec.bassLow - 6), std::min(127, spec.bassHigh + 6), target[0], 12, s.hasPrev, 4, s.cand[0]);
    }
    for (int i = 0; i < s.n; ++i) if (s.cand[static_cast<std::size_t>(i)].empty()) return 0;   // range holds no chord tone
    s.dfs(0, 0);
    if (s.bestCost >= (1 << 30)) return 0;
    for (int i = 0; i < s.n; ++i) out[i] = s.best[static_cast<std::size_t>(i)];
    return s.n;
}

} // namespace genseq
