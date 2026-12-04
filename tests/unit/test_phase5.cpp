// Phase 5: controller output (CC, 14-bit CC, pitch bend, channel pressure) with rate limits.
#include <algorithm>
#include <cmath>
#include <map>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kBar = kQuarter * 4;
SceneConfig parse(const std::string& text, std::string* err = nullptr) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { if (err) *err = e; else std::printf("  parse: %s\n", e.c_str()); }
    return sc;
}
bool loads(const std::string& text, std::string* err) {
    Json j; SceneConfig sc;
    if (!Json::parse(text, j, err) || !parseScene(j, sc, err)) return false;
    Engine e; return e.prepare(sc, err);
}
std::vector<OutEvent> renderRange(Engine& e, MusicalTime end, MusicalTime window = noteValue(1, 96)) {
    std::vector<OutEvent> all;
    static OutBuffer buf;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + window);
        buf.clear();
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
std::string scene(const std::string& lanes, const std::string& extra = "") {
    return R"({ "seed": 3, "tempo": 120, "voices": [ { "id": "m", "engine": "steps", "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } } ],
      "modulation": { "sources": [ { "id": "lfo", "shape": "sine", "period": "1 bars" }, { "id": "env", "shape": "envelope", "trigger": "m", "decay": "1/8" } ] },
      "cc": [ )" + lanes + " ]" + extra + " }";
}
std::vector<OutEvent> ccOf(const std::vector<OutEvent>& all, int kind = 0xB0) {
    std::vector<OutEvent> out;
    for (const auto& x : all) if ((x.status & 0xF0) == kind) out.push_back(x);
    return out;
}
} // namespace

TEST_CASE("cc: a lane follows its source, sends only changes, and keeps to its rate") {
    SceneConfig sc = parse(scene(R"({ "cc": 74, "from": "lfo", "channel": 3, "rate": 50 })"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    const auto cc = ccOf(renderRange(e, 4 * kBar));          // 4 bars at 120 bpm = 8 s
    std::printf("  %zu messages in 8 s\n", cc.size());
    CHECK(cc.size() > 200 && cc.size() <= 8 * 50 + 1);
    bool shape = true, changes = true, spaced = true;
    const MusicalTime minGap = kQuarter * 2 / 50 - kTick;     // 1/50 s at 120 bpm
    for (std::size_t i = 0; i < cc.size(); ++i) {
        CHECK(cc[i].d1 == 74 && (cc[i].status & 15) == 2);
        const double ph = static_cast<double>(cc[i].time % kBar) / static_cast<double>(kBar);
        const int expect = static_cast<int>(std::lround(63.5 + 63.5 * std::sin(2 * 3.141592653589793 * ph)));
        shape &= std::abs(cc[i].d2 - expect) <= 2;
        if (i) { changes &= cc[i].d2 != cc[i - 1].d2; spaced &= cc[i].time - cc[i - 1].time >= minGap; }
    }
    CHECK(shape);
    CHECK(changes);
    CHECK(spaced);
}

TEST_CASE("cc: a macro lane sends once, then again when the macro moves") {
    SceneConfig sc = parse(scene(R"({ "cc": 1, "from": "space", "range": [0, 100] })"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    auto cc = ccOf(renderRange(e, 2 * kBar));
    REQUIRE(cc.size() == 1u);
    CHECK_EQ(cc[0].d2, 50);
    static OutBuffer out; out.clear();
    e.apply(cmdSetMacro(Macro::Space, 0.9), out);
    cc = ccOf(renderRange(e, 4 * kBar));
    REQUIRE(cc.size() == 1u);
    CHECK_EQ(cc[0].d2, 90);
}

TEST_CASE("cc: the port limit holds across lanes") {
    std::string lanes;
    for (int k = 0; k < 6; ++k) lanes += (k ? ", " : "") + std::string(R"({ "cc": )") + std::to_string(20 + k) + R"(, "from": "lfo", "rate": 200 })";
    SceneConfig sc = parse(scene(lanes, R"(, "ccRate": 100)"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    const auto cc = ccOf(renderRange(e, 4 * kBar));
    std::map<int, int> perLane;
    for (const auto& x : cc) ++perLane[x.d1];
    std::printf("  %zu messages in 8 s across 6 lanes (limit 100/s)\n", cc.size());
    CHECK(cc.size() <= 8 * 100 + 1 && cc.size() > 8 * 100 * 9 / 10);
    for (auto& [n, k] : perLane) CHECK(k > 50);              // no lane is starved
}

TEST_CASE("cc: 14-bit controllers, pitch bend and pressure are encoded correctly") {
    SceneConfig sc = parse(scene(R"({ "cc": 1, "hiRes": true, "from": "tension" }, { "type": "pitchbend", "from": "motion", "channel": 2 },
                                     { "type": "pressure", "from": "density", "channel": 3, "range": [0, 100] })"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    const auto all = renderRange(e, kBar);
    const auto cc = ccOf(all), pb = ccOf(all, 0xE0), pr = ccOf(all, 0xD0);
    REQUIRE(cc.size() == 2u);
    CHECK(cc[0].d1 == 1 && cc[1].d1 == 33);
    CHECK_EQ((cc[0].d2 << 7) | cc[1].d2, 8192);              // the middle of 0 … 16383
    REQUIRE(pb.size() == 1u);
    CHECK_EQ((pb[0].d2 << 7) | pb[0].d1, 8192);              // pitch bend centred
    CHECK((pb[0].status & 15) == 1);
    REQUIRE(pr.size() == 1u);
    CHECK_EQ(pr[0].d1, 50);
}

TEST_CASE("cc: a voice's lane uses its channel, sends before its notes, and is silent while it is muted") {
    SceneConfig sc = parse(scene(R"({ "cc": 11, "from": "env", "voice": "m", "rate": 100 })"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    const auto all = renderRange(e, kBar);
    bool ccFirst = true;
    for (std::size_t i = 1; i < all.size(); ++i)
        if ((all[i].status & 0xF0) == 0xB0 && (all[i - 1].status & 0xF0) == 0x90 && all[i].time == all[i - 1].time) ccFirst = false;
    CHECK(ccFirst);
    CHECK(!ccOf(all).empty());
    static OutBuffer out; out.clear();
    e.apply({CommandType::SetMute, 0, 1, 0, 0}, out);
    CHECK(ccOf(renderRange(e, 3 * kBar)).empty());
}

TEST_CASE("cc: save and resume continue the controller streams exactly") {
    SceneConfig sc = parse(scene(R"({ "cc": 74, "from": "lfo", "rate": 40 }, { "cc": 11, "from": "env", "voice": "m" })", R"(, "ccRate": 60)"));
    Engine a; std::string err; REQUIRE(a.prepare(sc, &err));
    renderRange(a, 3 * kBar + kQuarter / 3);
    Json st = saveRuntimeState(a), re; REQUIRE(Json::parse(st.dump(), re, &err));
    const auto tail = renderRange(a, 8 * kBar);
    Engine b; REQUIRE(b.prepare(sc, &err)); REQUIRE(loadRuntimeState(b, re, &err));
    CHECK(!ccOf(tail).empty() && tail == renderRange(b, 8 * kBar));
}

TEST_CASE("cc: configuration errors are reported") {
    std::string err;
    CHECK(!loads(scene(R"({ "cc": 121, "from": "lfo" })"), &err));
    CHECK(err.find("channel mode") != std::string::npos);
    CHECK(!loads(scene(R"({ "cc": 40, "hiRes": true, "from": "lfo" })"), &err));
    CHECK(!loads(scene(R"({ "cc": 1, "from": "nothing" })"), &err));
    CHECK(!loads(scene(R"({ "cc": 1, "from": "lfo", "voice": "ghost" })"), &err));
    CHECK(!loads(scene(R"({ "cc": 1, "from": "lfo", "range": [0, 200] })"), &err));
    CHECK(loads(scene(R"({ "type": "pitchbend", "from": "lfo", "range": [4096, 12288] })"), &err));
}
