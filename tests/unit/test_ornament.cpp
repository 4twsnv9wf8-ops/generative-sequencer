// Contextual chromaticism (Satie addendum, docs/SATIE.md): ornaments chosen target first; the
// addendum's own examples; written onsets kept; planned resolutions honoured; strict modes stay in
// the scale; the ensemble tension budget; followers hear the written line; exact resumption.
#include <algorithm>
#include <map>
#include "genseq/engine.hpp"
#include "genseq/ornament.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kBar = kQuarter * 4;
SceneConfig parse(const std::string& text) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end) {
    std::vector<OutEvent> all;
    static OutBuffer buf;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + noteValue(1, 96));
        buf.clear();
        e.drainCommands(buf);
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
struct On { MusicalTime t; int p; };
std::vector<On> ons(const std::vector<OutEvent>& all, int channel) {
    std::vector<On> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == channel) out.push_back({x.time, x.d1});
    return out;
}
bool inC(int m) { const int pc = m % 12; return pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11; }
// Plans many times until one of `kind` appears.
OrnPlan find(OrnKind kind, const OrnInput& in, OrnMode mode, OrnResolution res = OrnResolution::Immediate) {
    const HarmonicContext h = makeContext(0, "major");
    for (uint64_t s = 1; s < 4000; ++s) {
        Rng r(s, 77);
        OrnPlan p = planOrnament(in, h, mode, res, r);
        if (p.kind == kind) return p;
    }
    return OrnPlan{};
}
OrnInput input(int prev, int cur, int next, int chroma = 1000) {
    OrnInput in;
    in.prev = prev; in.cur = cur; in.next = next;
    in.dur = kQuarter; in.gap = next >= 0 ? kQuarter : 0; in.unit = noteValue(1, 16);
    in.low = 48; in.high = 84; in.chromaticPermille = chroma;
    return in;
}
} // namespace

TEST_CASE("ornament: the addendum's examples, target first") {
    const MusicalTime u = noteValue(1, 16);
    // C–C♯–D: a chromatic passing note in the tail of C, resolving on D's own onset
    OrnPlan p = find(OrnKind::Passing, input(-1, 60, 62), OrnMode::Ornamental);
    REQUIRE(p.kind == OrnKind::Passing);
    CHECK(p.n == 2 && p.notes[0].pitch == 60 && p.notes[0].at == 0 && p.notes[1].pitch == 61 && p.notes[1].at == kQuarter - u && p.target == 62);
    // G–A♭–G: a chromatic upper neighbour inside G's own length (or G–F♯–G below)
    p = find(OrnKind::Neighbor, input(-1, 67, -1), OrnMode::Ornamental);
    REQUIRE(p.kind == OrnKind::Neighbor);
    CHECK(p.n == 3 && p.notes[0].pitch == 67 && p.notes[2].pitch == 67 && (p.notes[1].pitch == 68 || p.notes[1].pitch == 66));
    CHECK(p.notes[0].at == 0 && p.notes[2].at + p.notes[2].len == kQuarter);
    // E♭–E: a lower chromatic approach
    p = find(OrnKind::Approach, input(-1, 60, 64), OrnMode::Expressive);
    REQUIRE(p.kind == OrnKind::Approach);
    CHECK(p.notes[p.n - 1].pitch == 63 || p.notes[p.n - 1].pitch == 62);   // chromatic, or the diatonic step below
    // F–E♭–E: an enclosure from above
    p = find(OrnKind::Enclosure, input(-1, 67, 64), OrnMode::Expressive);
    REQUIRE(p.kind == OrnKind::Enclosure);
    CHECK(p.notes[p.n - 2].pitch == 65 && (p.notes[p.n - 1].pitch == 63 || p.notes[p.n - 1].pitch == 62) && p.target == 64);
    // a suspension: the previous note held over a change of chord, resolving down a step
    OrnInput s = input(65, 64, -1); s.harmonyChanged = true;
    HarmonicContext h = makeContext(0, "major");                      // the chord is C: F is not in it
    Rng r(3, 3);
    bool sawSuspension = false;
    for (uint64_t k = 1; k < 200 && !sawSuspension; ++k) { Rng rr(k, 9); OrnPlan q = planOrnament(s, h, OrnMode::Expressive, OrnResolution::Immediate, rr); if (q.kind == OrnKind::Suspension) { sawSuspension = true; CHECK(q.notes[0].pitch == 65 && q.notes[1].pitch == 64); } }
    CHECK(sawSuspension);
    // modal borrowing: E becomes E♭ (the parallel minor's third)
    p = find(OrnKind::Borrowed, input(-1, 64, -1), OrnMode::Modal);
    REQUIRE(p.kind == OrnKind::Borrowed);
    CHECK(p.n == 1 && p.notes[0].pitch == 63);
    (void)r;
}

TEST_CASE("ornament: strict, and chromaticism 0, never leave the scale; every plan stays in its time and range") {
    const HarmonicContext h = makeContext(0, "major");
    int planned = 0;
    for (int mode = 0; mode < 6; ++mode)
        for (uint64_t s = 1; s < 600; ++s) {
            const int cur = 55 + static_cast<int>(s % 20), next = s % 3 ? 55 + static_cast<int>((s * 7) % 20) : -1;
            for (int chroma : {0, 1000}) {
                OrnInput in = input(cur + (s % 2 ? 1 : 2), cur, next, chroma);
                in.harmonyChanged = s % 4 == 0;
                Rng r(s, static_cast<uint64_t>(mode));
                const OrnPlan p = planOrnament(in, h, static_cast<OrnMode>(mode), static_cast<OrnResolution>(s % 5), r);
                if (p.kind == OrnKind::None) continue;
                ++planned;
                const MusicalTime end = std::max(in.dur, in.gap);
                for (std::size_t i = 0; i < p.n; ++i) {
                    const OrnNote& x = p.notes[i];
                    CHECK(x.at >= 0 && x.len > 0 && x.at + x.len <= end);
                    CHECK(x.pitch >= in.low && x.pitch <= in.high);
                    if (i) CHECK(x.at >= p.notes[i - 1].at);
                    if (chroma == 0 || mode == static_cast<int>(OrnMode::Strict)) CHECK(inC(x.pitch));
                }
                if (p.target >= 0) CHECK(p.target == next && p.notes[p.n - 1].at + p.notes[p.n - 1].len <= in.gap);
            }
        }
    CHECK(planned > 1000);
}

namespace {
std::string scene(const std::string& orn, const std::string& extra = "", double chroma = 1.0, int seed = 4) {
    const std::string ch = chroma < 0 ? "" : R"("chromaticism": )" + std::to_string(chroma) + ",";
    return R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 90, "tonic": "C", "scale": "major", )" + ch + extra + R"(
      "harmony": { "mode": "weighted", "rhythm": ["2 bars"] },
      "voices": [
        { "id": "m", "engine": "steps", "channel": 1, "step": "1/4", "register": "C5", "range": ["G4", "G5"], "weights": "stepwise", "chordFollow": "key",
          "steps": { "pitchLength": 7, "rhythmLength": 8, "density": 0.9 }, "mutation": { "every": "bars", "bars": 4, "probability": 0.5 } )" + orn + R"( },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "tintinnabuli": { "source": "m", "positions": [-1] } }
      ] })";
}
std::vector<OutEvent> run(const std::string& text, MusicalTime end) {
    Engine e; std::string err;
    if (!e.prepare(parse(text), &err)) { std::printf("  prepare: %s\n", err.c_str()); return {}; }
    auto all = renderTo(e, end);
    static OutBuffer b; b.clear(); e.stop(b);
    all.insert(all.end(), b.begin(), b.end());
    return all;
}
} // namespace

TEST_CASE("ornament: in a voice, written onsets keep their time and pitch; resolutions land; the T-voice hears the written line") {
    const auto plain = run(scene(""), 32 * kBar);
    const auto orn = run(scene(R"(, "ornament": { "mode": "ornamental", "rate": 1.0 })"), 32 * kBar);
    const auto a = ons(plain, 0), b = ons(orn, 0);
    CHECK(b.size() > a.size() + a.size() / 4);
    std::map<MusicalTime, std::vector<int>> at;
    for (const auto& x : b) at[x.t].push_back(x.p);
    int kept = 0;
    for (const auto& x : a) { auto it = at.find(x.t); if (it != at.end() && std::count(it->second.begin(), it->second.end(), x.p)) ++kept; }
    CHECK_EQ(kept, static_cast<int>(a.size()));                    // ornamental: passing, neighbour and approach notes leave every written note in place
    int outside = 0;
    for (const auto& x : b) outside += !inC(x.p);
    CHECK(outside > 5);
    CHECK(ons(plain, 1).size() == ons(orn, 1).size());              // the T-voice follows what was written
    for (std::size_t i = 0; i < ons(plain, 1).size(); ++i) CHECK(ons(plain, 1)[i].p == ons(orn, 1)[i].p);
    // no stuck notes
    std::map<int, int> bal;
    for (const auto& x : orn) { if ((x.status & 0xF0) == 0x90 && x.d2 > 0) ++bal[x.d1 * 16 + (x.status & 15)]; else if ((x.status & 0xF0) == 0x80 || ((x.status & 0xF0) == 0x90 && x.d2 == 0)) --bal[x.d1 * 16 + (x.status & 15)]; }
    for (auto& [k, v] : bal) CHECK_EQ(v, 0);
    // chromaticism 0: ornaments, but only in the scale; strict: the same at full chromaticism
    for (const auto& x : ons(run(scene(R"(, "ornament": { "mode": "expressive", "rate": 1.0 })", "", 0.0), 16 * kBar), 0)) CHECK(inC(x.p));
    for (const auto& x : ons(run(scene(R"(, "ornament": { "mode": "strict", "rate": 1.0 })"), 16 * kBar), 0)) CHECK(inC(x.p));
    // the same seed: the same ornaments
    CHECK(ons(run(scene(R"(, "ornament": "expressive")"), 16 * kBar), 0).size() == ons(run(scene(R"(, "ornament": "expressive")"), 16 * kBar), 0).size());
}

TEST_CASE("ornament: the tension budget limits the ensemble's dissonance; live chromaticism; exact resumption") {
    const std::string o = R"(, "ornament": { "mode": "free", "rate": 1.0 })";
    const auto free = ons(run(scene(o), 32 * kBar), 0).size();
    const auto tight = ons(run(scene(o, R"("chromaticism": { "amount": 1.0, "budget": 0.05 },)", -1), 32 * kBar), 0).size();
    std::printf("  ornamented melody notes: no budget %zu, budget 0.05 %zu\n", free, tight);
    CHECK(tight < free);
    Engine e; std::string err;
    REQUIRE(e.prepare(parse(scene(o, R"("chromaticism": { "amount": 1.0, "budget": 0.3 },)", -1)), &err));
    CHECK_EQ(e.tensionBudget(), 300);
    for (int b = 1; b <= 16; ++b) { renderTo(e, b * kBar); CHECK(e.tensionUsed() <= 300 * 4); }
    static OutBuffer out; out.clear();
    e.apply(cmdChromaticism(0.0), out);
    CHECK_EQ(e.chromaticism(), 0);
    e.apply(cmdTensionBudget(-2), out);
    CHECK_EQ(e.tensionBudget(), -1);
    for (const auto& x : ons(renderTo(e, 24 * kBar), 0)) CHECK(inC(x.p));
    // save at several points (some with a resolution planned and waiting) and resume exactly
    for (MusicalTime cut : {3 * kBar + kQuarter, 5 * kBar + 3 * kQuarter / 2, 9 * kBar}) {
        Engine a, b;
        const SceneConfig sc = parse(scene(o));
        REQUIRE(a.prepare(sc, &err));
        renderTo(a, cut);
        Json j; REQUIRE(Json::parse(saveRuntimeState(a).dump(), j, &err));
        REQUIRE(b.prepare(sc, &err));
        REQUIRE(loadRuntimeState(b, j, &err));
        const auto ra = ons(renderTo(a, cut + 8 * kBar), 0), rb = ons(renderTo(b, cut + 8 * kBar), 0);
        CHECK(ra.size() == rb.size());
        for (std::size_t i = 0; i < std::min(ra.size(), rb.size()); ++i) CHECK(ra[i].t == rb[i].t && ra[i].p == rb[i].p);
    }
}
