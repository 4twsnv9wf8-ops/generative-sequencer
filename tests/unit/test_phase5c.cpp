// Phase 5c: scene transitions — fades, interpolation, switching at the voice's own cycle, voices
// that stay, exact resumption in the middle of a transition, and no allocation while it runs.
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
std::vector<OutEvent> ons(const std::vector<OutEvent>& all, int channel, MusicalTime from = 0, MusicalTime to = kNever) {
    std::vector<OutEvent> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == channel && x.time >= from && x.time < to) out.push_back(x);
    return out;
}
// Scene A and scene B share "a" (rewritten), "b" (written identically) and differ in "gone" / "new".
const char* kB = R"({ "id": "b", "engine": "euclidean", "channel": 2, "step": "1/16", "register": "C3", "euclid": { "steps": 16, "pulses": 5 },
                      "pattern": { "pitch": [0, 4, 2] }, "mutation": { "every": "cycle", "probability": 0.5 } })";
std::string sceneA() {
    return std::string(R"({ "seed": 11, "tempo": 120, "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "velocity": [100, 100], "pattern": { "pitch": [0, 1, 2, 3, 4], "rhythm": "x" } },
        )") + kB + R"(,
        { "id": "gone", "engine": "steps", "channel": 3, "step": "1/4", "register": "C5", "velocity": [100, 100], "pattern": { "pitch": [0], "rhythm": "x" } } ] })";
}
std::string sceneB(const char* macros = "") {
    return std::string(R"({ "seed": 12, "tempo": 120, )") + macros + R"( "voices": [
        { "id": "new", "engine": "steps", "channel": 4, "step": "1/4", "register": "C3", "velocity": [100, 100], "pattern": { "pitch": [4], "rhythm": "x" } },
        )" + kB + R"(,
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "velocity": [100, 100], "density": 0.5, "pattern": { "pitch": [7, 8, 9], "rhythm": "x" } } ] })";
}
} // namespace

TEST_CASE("transition: voices leave and arrive by fading, a rewritten voice switches at its cycle, an unchanged one plays on") {
    const SceneConfig A = parse(sceneA()), B = parse(sceneB());
    Engine solo; std::string err; REQUIRE(solo.prepare(A, &err));          // A alone, for comparison
    const auto alone = renderTo(solo, 10 * kBar);

    Engine e; REQUIRE(e.prepare(A, &err));
    renderTo(e, kQuarter);
    TransitionConfig tc; tc.bars = 4; tc.curve = TransitionConfig::Curve::Linear;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);
    CHECK_EQ(e.transitionPhase(), 1);
    CHECK(e.transitionStart() == kBar && e.transitionSwitch() == 3 * kBar && e.transitionEnd() == 5 * kBar);
    std::string err2;
    CHECK(!e.prepareTransition(B, tc, &err2));                               // one at a time
    auto all = renderTo(e, 10 * kBar);
    CHECK_EQ(e.transitionPhase(), 0);

    // "gone" fades out over bars 2–3 and stops at the switch
    const auto g = ons(all, 2, kQuarter);
    REQUIRE(!g.empty());
    CHECK(g.front().d2 >= 95);
    for (std::size_t k = 1; k < g.size(); ++k) CHECK(g[k].d2 <= g[k - 1].d2);
    CHECK(g.back().time < 3 * kBar);
    CHECK(ons(all, 2, 2 * kBar + kQuarter, 3 * kBar).size() > 0 && ons(all, 2, 2 * kBar + kQuarter, 3 * kBar)[0].d2 < 60);
    // "new" arrives at the switch and fades in until the end
    const auto n = ons(all, 3);
    REQUIRE(!n.empty());
    CHECK(n.front().time >= 3 * kBar && n.front().d2 < 20);
    CHECK(ons(all, 3, 5 * kBar)[0].d2 == 100);
    for (std::size_t k = 1; k < n.size(); ++k) CHECK(n[k].d2 >= n[k - 1].d2);
    // "b" is written identically: it plays exactly as it would have without the transition
    CHECK(ons(all, 1) == ons(alone, 1, kQuarter));
    // "a" plays its old pattern until the end of its cycle after the switch, then the new one
    const auto a = ons(all, 0, 3 * kBar);
    REQUIRE(!a.empty());
    CHECK(a.front().d1 <= 67);                                               // C4–G4: still scene A …
    // the switch comes at a cycle start after Ts, within the transition; before it only old notes, after it only new ones
    std::size_t first = a.size();
    for (std::size_t k = 0; k < a.size(); ++k) if (a[k].d1 >= 72) { first = k; break; }
    REQUIRE(first < a.size());
    CHECK(a[first].time >= 3 * kBar && a[first].time < 5 * kBar);
    for (std::size_t k = 0; k < a.size(); ++k) {
        if (k < first) CHECK(a[k].d1 <= 67);                                   // C4–G4: scene A
        else CHECK(a[k].d1 >= 72);                                             // C5 and up: scene B
    }
    const int ai = e.voiceIndex("a");
    CHECK(e.voice(ai).mem.snapshotCount() >= 1u);                            // the old pattern is kept
    CHECK_EQ(e.voice(ai).cfg.densityPermille, 500);                          // and its density arrived
    CHECK_EQ(e.voiceCount(), 3);
    CHECK(e.voice(0).cfg.id == "new");
}

TEST_CASE("transition: performance values move along the curve; the switch can come at once") {
    const SceneConfig A = parse(sceneA()), B = parse(sceneB(R"("macros": { "memory": 0.9 },)"));
    Engine e; std::string err; REQUIRE(e.prepare(A, &err));
    TransitionConfig tc; tc.bars = 4; tc.switchPermille = 1000; tc.quantize = 0; tc.curve = TransitionConfig::Curve::Linear;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);
    CHECK(e.transitionStart() == 0 && e.transitionSwitch() == 4 * kBar);
    renderTo(e, 2 * kBar + kTick);
    const int d = e.voice(e.voiceIndex("a")).cfg.densityPermille, sp = e.macro(Macro::Memory);
    CHECK(d > 700 && d < 800);                                               // halfway from 1000 to 500
    CHECK(sp > 680 && sp < 720);                                             // halfway from 500 to 900
    renderTo(e, 6 * kBar);
    CHECK_EQ(e.transitionPhase(), 0);

    CHECK_EQ(e.macro(Macro::Memory), 900);
    Engine h; REQUIRE(h.prepare(A, &err));                                   // bars 0: a switch at the next bar
    renderTo(h, kQuarter);
    TransitionConfig now; now.bars = 0;
    REQUIRE(h.prepareTransition(B, now, &err));
    h.apply(cmdBeginTransition(), out);
    const auto all = renderTo(h, 3 * kBar);
    CHECK(ons(all, 2, kBar).empty() && !ons(all, 2).empty());
    CHECK(ons(all, 3, kBar).front().time == kBar && ons(all, 3, kBar).front().d2 == 100);
}

TEST_CASE("transition: the meter is kept, and the target must be valid") {
    Engine e; std::string err; REQUIRE(e.prepare(parse(sceneA()), &err));
    SceneConfig b = parse(sceneB());
    b.beatsPerBar = 3;
    CHECK(!e.prepareTransition(b, TransitionConfig{}, &err));
    CHECK(err.find("meter") != std::string::npos);
    SceneConfig bad = parse(sceneB());
    bad.voices[0].tint.sourceId = "nobody"; bad.voices[0].engine = EngineType::Tintinnabuli;
    CHECK(!e.prepareTransition(bad, TransitionConfig{}, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);                                      // nothing ready: nothing happens
    CHECK_EQ(e.transitionPhase(), 0);
}

TEST_CASE("transition: save and resume before, at and after the switch continue exactly") {
    const SceneConfig A = parse(sceneA()), B = parse(sceneB());
    for (MusicalTime cut : {kBar + kQuarter + 7, 3 * kBar, 3 * kBar + kQuarter * 3 + 5, 4 * kBar + 11}) {
        Engine a; std::string err; REQUIRE(a.prepare(A, &err));
        renderTo(a, kQuarter);
        TransitionConfig tc; tc.bars = 4;
        REQUIRE(a.prepareTransition(B, tc, &err));
        static OutBuffer out; out.clear();
        a.apply(cmdBeginTransition(), out);
        renderTo(a, cut);
        Json st = saveRuntimeState(a), re; REQUIRE(Json::parse(st.dump(), re, &err));
        const auto tail = renderTo(a, 9 * kBar);

        Engine b; REQUIRE(b.prepare(A, &err));
        Engine c; REQUIRE(c.prepare(A, &err));
        CHECK(!loadRuntimeState(c, re, &err));                               // the target must be prepared first
        REQUIRE(b.prepareTransition(B, tc, &err));
        REQUIRE(loadRuntimeState(b, re, &err));
        const auto tail2 = renderTo(b, 9 * kBar);
        if (!(tail == tail2)) std::printf("  differs after a cut at %lld\n", static_cast<long long>(cut));
        CHECK(!tail.empty() && tail == tail2);
    }
}

TEST_CASE("transition: harmony, controller lanes and transformers come from the target scene") {
    const SceneConfig A = parse(R"({ "seed": 3, "tempo": 100, "tonic": "C", "voices": [
        { "id": "m", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } } ] })");
    const SceneConfig B = parse(R"({ "seed": 3, "tempo": 100, "tonic": "C", "harmony": { "progression": ["vi", "IV"], "rhythm": "2 bars" },
        "modulation": { "sources": [ { "id": "l", "period": "1 bars" } ] }, "cc": [ { "cc": 74, "from": "l", "channel": 5 } ],
        "voices": [
        { "id": "m", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "register": "C3", "range": ["C3", "C5"],
          "tintinnabuli": { "source": "m", "positions": [-1], "triad": "chord", "extended": true, "duration": "source" } } ] })");
    Engine e; std::string err; REQUIRE(e.prepare(A, &err));
    TransitionConfig tc; tc.bars = 2;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);
    const auto all = renderTo(e, 6 * kBar);
    CHECK_EQ(chordRootPitchClass(e.harmony()), 9);                          // the target's timeline, from the switch: vi …
    CHECK(ons(all, 1, 0, kBar).empty() && ons(all, 1, kBar).size() > 20u);   // the T-voice answers from the switch (bar 2)
    int ccs = 0;
    for (const auto& x : all) if ((x.status & 0xF0) == 0xB0) { ++ccs; CHECK(x.time >= kBar); }
    CHECK(ccs > 50);
}
