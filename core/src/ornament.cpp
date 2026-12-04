// genseq — contextual chromaticism. See ornament.hpp and docs/SATIE.md.
#include "genseq/ornament.hpp"
#include "genseq/util.hpp"

namespace genseq {

namespace {
constexpr const char* kModes[] = {"strict", "ornamental", "expressive", "modal", "ambiguous", "free"};
constexpr const char* kKinds[] = {"none", "passing", "neighbor", "appoggiatura", "approach", "enclosure", "suspension", "anticipation", "escape", "borrowed", "color"};

bool inScale(int m, const HarmonicContext& h) {
    const int o = floorMod(m - h.tonic, 12);
    for (int i = 0; i < h.scale.n; ++i) if (h.scale.offs[static_cast<std::size_t>(i)] == o) return true;
    return false;
}
bool chordTone(int m, const HarmonicContext& h) { return chordPitchClasses(h).has(m); }
// The nearest scale pitch strictly above (dir 1) or below (dir −1) m.
int scaleStep(int m, int dir, const HarmonicContext& h) {
    for (int k = 1; k <= 4; ++k) if (inScale(m + dir * k, h)) return m + dir * k;
    return m + dir * 2;
}
int sgn(int x) { return (x > 0) - (x < 0); }
} // namespace

const char* toString(OrnMode m) { return kModes[static_cast<int>(m)]; }
const char* toString(OrnKind k) { return kKinds[static_cast<int>(k)]; }
bool parseOrnMode(std::string_view s, OrnMode& out) {
    for (int i = 0; i < 6; ++i) if (s == kModes[i]) { out = static_cast<OrnMode>(i); return true; }
    return false;
}
OrnResolution ornResolutionOf(int p) {
    return p >= 800 ? OrnResolution::Immediate : p >= 600 ? OrnResolution::Delayed : p >= 400 ? OrnResolution::Harmony : p >= 200 ? OrnResolution::Phrase : OrnResolution::None;
}
int ornResolutionPermille(OrnResolution r) {
    switch (r) { case OrnResolution::Immediate: return 900; case OrnResolution::Delayed: return 700; case OrnResolution::Harmony: return 500;
                 case OrnResolution::Phrase: return 300; case OrnResolution::None: return 100; }
    return 900;
}
bool parseOrnResolution(std::string_view s, OrnResolution& out) {
    if (s == "immediate") out = OrnResolution::Immediate;
    else if (s == "delayed") out = OrnResolution::Delayed;
    else if (s == "phrase") out = OrnResolution::Phrase;
    else if (s == "harmony") out = OrnResolution::Harmony;
    else if (s == "none") out = OrnResolution::None;
    else return false;
    return true;
}

std::array<uint16_t, static_cast<std::size_t>(OrnKind::Count)> ornWeights(OrnMode m) {
    using K = OrnKind;
    std::array<uint16_t, static_cast<std::size_t>(K::Count)> w{};
    auto set = [&](K k, uint16_t x) { w[static_cast<std::size_t>(k)] = x; };
    switch (m) {
        case OrnMode::Strict: set(K::Passing, 4); set(K::Neighbor, 3); set(K::Anticipation, 1); break;
        case OrnMode::Ornamental: set(K::Passing, 4); set(K::Neighbor, 4); set(K::Approach, 1); break;
        case OrnMode::Expressive:
            set(K::Appoggiatura, 3); set(K::Suspension, 3); set(K::Approach, 2); set(K::Enclosure, 2);
            set(K::Passing, 1); set(K::Neighbor, 1); set(K::Escape, 1); break;
        case OrnMode::Modal: set(K::Borrowed, 4); set(K::Neighbor, 2); set(K::Passing, 2); break;
        case OrnMode::Ambiguous: set(K::Color, 4); set(K::Suspension, 2); set(K::Neighbor, 1); break;
        case OrnMode::Free:
            for (int k = 1; k < static_cast<int>(K::Count); ++k) w[static_cast<std::size_t>(k)] = 2;
            set(K::Borrowed, 1); set(K::Color, 1); break;
    }
    return w;
}

OrnPlan planOrnament(const OrnInput& in, const HarmonicContext& h, OrnMode mode, OrnResolution res, Rng& rng) {
    using K = OrnKind;
    OrnPlan plan;
    const MusicalTime u = std::max<MusicalTime>(kTick, in.unit);
    const int cur = in.cur, next = in.next, dir = next >= 0 ? sgn(next - cur) : 0, d = next >= 0 ? next - cur : 0;
    const bool chromaOK = mode != OrnMode::Strict && in.chromaticPermille > 0;
    const bool tail = next >= 0 && in.gap >= 2 * u, tail2 = next >= 0 && in.gap >= 3 * u;
    const bool head = in.dur >= 2 * u, split = in.dur >= 3 * u;
    const bool leaveOpen = res == OrnResolution::None || (res == OrnResolution::Phrase && !in.phraseEnd);
    // Borrowed: the parallel mode's third, sixth or seventh (lowered in a major key, raised in a minor one).
    int borrowed = -1;
    {
        const int iv = floorMod(cur - h.tonic, 12);
        const bool minorThird = inScale(h.tonic + 3, h) && !inScale(h.tonic + 4, h);
        if (!minorThird && (iv == 4 || iv == 9 || iv == 11) && !inScale(cur - 1, h)) borrowed = cur - 1;
        if (minorThird && (iv == 3 || iv == 8 || iv == 10) && !inScale(cur + 1, h)) borrowed = cur + 1;
    }
    auto w = ornWeights(mode);
    auto off = [&](K k) { w[static_cast<std::size_t>(k)] = 0; };
    if (!tail || (std::abs(d) < 2 || std::abs(d) > 4) || (std::abs(d) == 2 && !chromaOK)) off(K::Passing);
    if (!split) off(K::Neighbor);
    if (!head) { off(K::Appoggiatura); off(K::Color); }
    if (!tail || d == 0) { off(K::Approach); off(K::Anticipation); off(K::Escape); }
    if (!tail2) off(K::Enclosure);
    if (!head || !in.harmonyChanged || in.prev < 0 || (in.prev - cur != 1 && in.prev - cur != 2) || chordTone(in.prev, h)) off(K::Suspension);
    if (!chromaOK || borrowed < 0) off(K::Borrowed);
    if (!chordTone(cur, h)) off(K::Color);
    std::array<uint32_t, static_cast<std::size_t>(K::Count)> w32{};
    for (std::size_t i = 0; i < w.size(); ++i) w32[i] = w[i];
    const int pick = rng.weighted(std::span<const uint32_t>(w32.data(), w32.size()));
    if (pick <= 0) return plan;
    const K kind = static_cast<K>(pick);
    const bool chroma = chromaOK && (kind == K::Passing || kind == K::Neighbor || kind == K::Appoggiatura || kind == K::Approach || kind == K::Enclosure) &&
                        rng.below(1000) < static_cast<uint64_t>(in.chromaticPermille);
    const MusicalTime tl = u - u / 10;                         // a tail note, slightly detached
    auto mainUntil = [&](MusicalTime end) { plan.add(0, std::min(in.dur, end), cur); };
    switch (kind) {
        case K::Passing: {
            const int x = std::abs(d) == 2 ? cur + dir : scaleStep(cur, dir, h);
            mainUntil(in.gap - u); plan.add(in.gap - u, tl, x); plan.target = next; break;
        }
        case K::Neighbor: {
            const int nd = rng.below(2) ? 1 : -1;
            const int x = chroma ? cur + nd : scaleStep(cur, nd, h);
            const MusicalTime a = std::max(u, (in.dur - u) / 2 / u * u);
            plan.add(0, a, cur); plan.add(a, u, x); plan.add(a + u, in.dur - a - u, cur); break;
        }
        case K::Appoggiatura: {
            const int x = chroma ? cur - 1 : scaleStep(cur, 1, h);
            const MusicalTime a = res == OrnResolution::Delayed ? in.dur / 2 : std::max(u, in.dur / 3);
            plan.add(0, a, x, true); plan.add(a, in.dur - a, cur); break;
        }
        case K::Approach: {
            const int x = chroma ? next - dir : scaleStep(next, -dir, h);
            mainUntil(in.gap - u); plan.add(in.gap - u, tl, x); plan.target = next; break;
        }
        case K::Enclosure: {
            const int hi = scaleStep(next, 1, h), lo = chroma ? next - 1 : scaleStep(next, -1, h);
            const bool fromAbove = dir <= 0;
            mainUntil(in.gap - 2 * u);
            plan.add(in.gap - 2 * u, tl, fromAbove ? hi : lo); plan.add(in.gap - u, tl, fromAbove ? lo : hi); plan.target = next; break;
        }
        case K::Suspension: {
            if (leaveOpen && res == OrnResolution::None) { plan.add(0, in.dur, in.prev, true); plan.unresolved = true; break; }
            const MusicalTime a = res == OrnResolution::Delayed ? in.dur * 2 / 3 : in.dur / 2;
            plan.add(0, a, in.prev, true); plan.add(a, in.dur - a, cur); break;
        }
        case K::Anticipation: mainUntil(in.gap - u); plan.add(in.gap - u, tl, next); plan.target = next; break;
        case K::Escape: { const int x = scaleStep(cur, -dir, h); mainUntil(in.gap - u); plan.add(in.gap - u, tl, x); plan.target = next; break; }
        case K::Borrowed: plan.add(0, in.dur, borrowed); break;
        case K::Color: {
            int x = scaleStep(cur, 1, h);
            if (chordTone(x, h)) x = scaleStep(cur, -1, h);
            if (chordTone(x, h)) return OrnPlan{};
            if (leaveOpen) { plan.add(0, in.dur, x); plan.unresolved = true; }
            else { plan.add(0, in.dur / 2, x, true); plan.add(in.dur / 2, in.dur - in.dur / 2, cur); }
            break;
        }
        default: return OrnPlan{};
    }
    for (std::size_t i = 0; i < plan.n; ++i) {
        const OrnNote& x = plan.notes[i];
        if (x.pitch < in.low || x.pitch > in.high || x.pitch < 0 || x.pitch > 127 || x.len <= 0) return OrnPlan{};
        if (!chromaOK && !inScale(x.pitch, h)) return OrnPlan{};   // strict, or no chromaticism: the collection only
    }
    plan.kind = kind;
    return plan;
}

int ornTension(const OrnPlan& p, const HarmonicContext& h) {
    const PitchClassSet ch = chordPitchClasses(h);
    int64_t sum = 0;
    for (std::size_t i = 0; i < p.n; ++i) {
        const OrnNote& x = p.notes[i];
        if (ch.has(x.pitch)) continue;
        int dist = 6;
        for (int pc = 0; pc < 12; ++pc) if (ch.has(pc)) { const int dd = std::min(floorMod(x.pitch - pc, 12), floorMod(pc - x.pitch, 12)); dist = std::min(dist, dd); }
        int64_t t = x.len * 1000 / kQuarter * (dist == 1 ? 3 : dist == 2 ? 2 : 1);
        if (x.accent) t = t * 3 / 2;
        if (x.pitch < 60) t = t * 3 / 2;
        sum += t;
    }
    return static_cast<int>(std::min<int64_t>(sum, 1 << 30));
}

} // namespace genseq
