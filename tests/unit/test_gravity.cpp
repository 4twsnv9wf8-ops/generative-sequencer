// Harmonic Gravity (Satie addendum, docs/SATIE.md): an independent control over the strength of
// tonal attraction. Off is exactly the engine without it; strong pulls lines and harmony toward the
// anchor; weak leaves them free; per-voice overrides, anchors, live control and resumption.
#include <algorithm>
#include "genseq/engine.hpp"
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
std::vector<int> pitches(const std::vector<OutEvent>& all, int channel, MusicalTime from = 0, MusicalTime to = kNever) {
    std::vector<int> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == channel && x.time >= from && x.time < to) out.push_back(x.d1);
    return out;
}
double share(const std::vector<int>& p, int pc) {
    if (p.empty()) return 0;
    long n = 0;
    for (int m : p) n += (m % 12) == pc;
    return static_cast<double>(n) / static_cast<double>(p.size());
}
// A generated melody, rewritten every cycle so the choices are many; flat weights so only Gravity shapes them.
std::string melody(const std::string& gravityField, int seed = 5, const std::string& voiceExtra = "") {
    return R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 120, "tonic": "C", "scale": "major", )" + gravityField + R"(
      "voices": [
        { "id": "m", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "range": ["C4", "C6"], "weights": "equal",
          "chordFollow": "key", "steps": { "pitchLength": 8, "rhythmLength": 8, "density": 1.0 },
          "mutation": { "every": "cycle", "probability": 1.0 } )" + voiceExtra + R"( }
      ] })";
}
std::vector<OutEvent> run(const std::string& text, int bars = 64) {
    Engine e; std::string err;
    if (!e.prepare(parse(text), &err)) { std::printf("  prepare: %s\n", err.c_str()); return {}; }
    return renderTo(e, bars * kBar);
}
} // namespace

TEST_CASE("gravity: off, and none, leave the engine exactly as it was") {
    const auto off = run(melody(""));
    const auto none = run(melody(R"("gravity": "none",)"));
    REQUIRE(!off.empty());
    CHECK(off.size() == none.size());
    CHECK(std::equal(off.begin(), off.end(), none.begin(), none.end(), [](const OutEvent& a, const OutEvent& b) { return a.time == b.time && a.d1 == b.d1 && a.d2 == b.d2 && a.status == b.status; }));
}

TEST_CASE("gravity: strong draws a line to its tonic and fifth; weak leaves it free; the same seed repeats") {
    double strong = 0, weak = 0, strongFifth = 0, weakFifth = 0;
    for (int seed = 1; seed <= 6; ++seed) {
        const auto s = pitches(run(melody(R"("gravity": 1.0,)", seed)), 0);
        const auto w = pitches(run(melody(R"("gravity": 0.1,)", seed)), 0);
        strong += share(s, 0); weak += share(w, 0);
        strongFifth += share(s, 7); weakFifth += share(w, 7);
    }
    std::printf("  tonic share: strong %.2f, weak %.2f; fifth: %.2f / %.2f\n", strong / 6, weak / 6, strongFifth / 6, weakFifth / 6);
    CHECK(strong / 6 > 0.30);
    CHECK(weak / 6 < 0.22);
    CHECK(strong > weak * 1.8);
    CHECK(strongFifth > weakFifth);
    const auto a = run(melody(R"("gravity": 0.7,)")), b = run(melody(R"("gravity": 0.7,)"));
    CHECK(pitches(a, 0) == pitches(b, 0));
}

TEST_CASE("gravity: anchors: a chosen pitch, and a voice that keeps its own while the scene's is weak") {
    const auto e = pitches(run(melody(R"("gravity": { "amount": 1.0, "anchor": "E" },)")), 0);
    const auto c = pitches(run(melody(R"("gravity": { "amount": 1.0, "anchor": "tonic" },)")), 0);
    CHECK(share(e, 4) > share(c, 4) + 0.1);
    CHECK(share(e, 4) > share(e, 0));
    // the scene is weak, this voice holds its own strong pull
    const auto own = pitches(run(melody(R"("gravity": 0.1,)", 5, R"(, "gravity": "strong")")), 0);
    const auto scene = pitches(run(melody(R"("gravity": 0.1,)")), 0);
    CHECK(share(own, 0) > share(scene, 0) + 0.1);
}

TEST_CASE("gravity: a Turing machine is drawn too, and strict tintinnabuli keeps its rule") {
    auto turing = [](const std::string& g) {
        return R"({ "seed": 3, "tempo": 120, "tonic": "D", "scale": "dorian", )" + g + R"(
          "voices": [ { "id": "t", "engine": "turing", "channel": 1, "step": "1/16", "register": "D3", "range": ["D3", "D5"], "chordFollow": "key",
                        "turing": { "length": 16, "knob": 0.0, "density": 8 } } ] })";
    };
    const auto strong = pitches(run(turing(R"("gravity": 1.0,)"), 32), 0), off = pitches(run(turing(""), 32), 0);
    CHECK(share(strong, 2) > share(off, 2) + 0.1);
    // a written melody with a strict T-voice: the T-voice is the same with or without gravity
    auto tint = [](const std::string& g) {
        return R"({ "seed": 3, "tempo": 120, "tonic": "A", "scale": "aeolian", )" + g + R"(
          "voices": [ { "id": "m", "engine": "steps", "channel": 1, "step": "1/4", "register": "A4", "pattern": { "pitch": [0, 1, 2, 1, 4, 3, 2, 0] } },
                      { "id": "t", "engine": "tintinnabuli", "channel": 2, "tintinnabuli": { "source": "m", "positions": [1] } } ] })";
    };
    CHECK(pitches(run(tint(R"("gravity": 1.0,)"), 16), 1) == pitches(run(tint(""), 16), 1));
    // the modulation guard names the rule
    SceneConfig sc = parse(tint(R"("gravity": 1.0, "modulation": { "sources": [ { "id": "l", "shape": "sine", "period": "4 bars" } ], "routes": [ { "from": "l", "to": "gravity", "voice": "t", "depth": 0.5 } ] },)"));
    Engine e; std::string err;
    CHECK(e.prepare(sc, &err));
}

TEST_CASE("gravity: the harmony is drawn home, more the stronger it is") {
    auto chords = [](const std::string& g, int seed) {
        return R"({ "seed": )" + std::to_string(seed) + R"(, "tempo": 120, "tonic": "C", "scale": "major", )" + g + R"(
          "harmony": { "mode": "weighted", "rhythm": ["1 bars"] },
          "voices": [ { "id": "p", "engine": "chords", "channel": 1, "step": "1/2", "register": "C4", "chords": { "voices": 3 } } ] })";
    };
    auto homeShare = [&](const std::string& g) -> double {
        long home = 0, n = 0;
        for (int seed = 1; seed <= 4; ++seed) {
            Engine e; std::string err;
            if (!e.prepare(parse(chords(g, seed)), &err)) return -1;
            for (int b = 1; b <= 96; ++b) { renderTo(e, b * kBar + kQuarter); home += e.harmony().chordRootDegree == 0; ++n; }
        }
        return static_cast<double>(home) / static_cast<double>(n);
    };
    const double strong = homeShare(R"("gravity": 1.0,)"), off = homeShare(""), weakH = homeShare(R"("gravity": { "amount": 1.0, "harmony": 0.0 },)");
    std::printf("  tonic chord share: strong %.2f, off %.2f, harmony none %.2f\n", strong, off, weakH);
    CHECK(strong > off + 0.08);
    CHECK(weakH < strong);
}

TEST_CASE("gravity: live control, a controller, and exact resumption") {
    const SceneConfig sc = parse(melody(R"("gravity": 0.2, "input": { "cc": [ { "cc": 20, "to": "gravity", "pickup": false } ] },)"));
    Engine a; std::string err;
    REQUIRE(a.prepare(sc, &err));
    CHECK_EQ(a.gravity(), 200);
    static OutBuffer out; out.clear();
    a.apply(cmdGravity(0.9), out);
    CHECK_EQ(a.gravity(), 900);
    renderTo(a, 8 * kBar);
    a.input().push({8 * kBar, 0, 0xB0, 20, 64});
    renderTo(a, 9 * kBar);
    CHECK(a.gravity() > 490 && a.gravity() < 520);
    // save here and resume: identical from now on
    const std::string state = saveRuntimeState(a).dump();
    Engine b;
    REQUIRE(b.prepare(sc, &err));
    Json j; REQUIRE(Json::parse(state, j, &err));
    REQUIRE(loadRuntimeState(b, j, &err));
    CHECK_EQ(b.gravity(), a.gravity());
    const auto ra = renderTo(a, 24 * kBar), rb = renderTo(b, 24 * kBar);
    CHECK(pitches(ra, 0) == pitches(rb, 0));
    // back to the scene's
    a.apply(cmdGravity(-1), out);
    CHECK_EQ(a.gravity(), 200);
}
