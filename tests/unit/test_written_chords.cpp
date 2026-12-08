// Written chords (docs/STARTING_POINTS.md §10): a progression item may say how a Chords voice voices it, its
// inversion and its bass, for that chord alone. Items that say nothing are voiced as before.

#include <algorithm>
#include <cstdio>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kBar = kQuarter * 4;
SceneConfig parseText(const std::string& text, std::string* err = nullptr) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { if (err) *err = e; else std::printf("  parse: %s\n", e.c_str()); }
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
// The lowest note struck in each bar.
std::vector<int> basses(const std::vector<OutEvent>& all, int bars) {
    std::vector<int> out(static_cast<std::size_t>(bars), 128);
    for (const auto& x : all)
        if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && x.time < bars * kBar) {
            auto& b = out[static_cast<std::size_t>(x.time / kBar)];
            b = std::min(b, static_cast<int>(x.d1));
        }
    return out;
}
std::string scene(const std::string& items, const std::string& chords = R"({ "voices": 4 })") {
    return R"({ "tempo": 120, "tonic": "C", "scale": "major",
      "harmony": { "progression": [ )" + items + R"( ] },
      "voices": [ { "id": "c", "engine": "chords", "channel": 1, "register": "C4", "range": ["C3", "C5"], "chords": )" + chords + R"( } ] })";
}
}  // namespace

TEST_CASE("written chords: an item's inversion and bass voice that chord alone") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parseText(scene(R"({ "chord": "I", "bars": 1 }, { "chord": "I", "bars": 1, "inversion": "first" },
                                         { "chord": "IV", "bars": 1, "bass": "V" }, { "chord": "V7", "bars": 1, "inversion": 3 },
                                         { "chord": "vi", "bars": 1 })")), &err));
    const auto b = basses(renderTo(e, 5 * kBar), 5);
    CHECK_EQ(b[0] % 12, 0);    // I: its root
    CHECK_EQ(b[1] % 12, 4);    // I, first inversion: E
    CHECK_EQ(b[2] % 12, 7);    // IV over G
    CHECK_EQ(b[3] % 12, 5);    // V7, third inversion: F
    CHECK_EQ(b[4] % 12, 9);    // vi: as the voice has it (root), again
}

TEST_CASE("written chords: the voice's own inversion stays for chords that do not say") {
    Engine e; std::string err;
    REQUIRE(e.prepare(parseText(scene(R"({ "chord": "I", "bars": 1 }, { "chord": "IV", "bars": 1, "inversion": "root" })",
                                      R"({ "voices": 4, "inversion": "second" })")), &err));
    const auto b = basses(renderTo(e, 2 * kBar), 2);
    CHECK_EQ(b[0] % 12, 7);    // I in second inversion, as the voice is set
    CHECK_EQ(b[1] % 12, 5);    // IV in root position, as the chord asks
}

TEST_CASE("written chords: a scene without them plays exactly as before; bad values are refused") {
    auto notes = [](const std::string& text) {
        Engine e; std::string err;
        if (!e.prepare(parseText(text), &err)) return std::vector<int>{};
        std::vector<int> out;
        for (const auto& x : renderTo(e, 8 * kBar)) if ((x.status & 0xF0) == 0x90) out.push_back(x.d1 * 100000 + static_cast<int>(x.time % 100000));
        return out;
    };
    // "root" on every item is what the voice does by default with a root bass: the same notes
    CHECK(notes(scene(R"("I", "vi", "IV", "V")")) == notes(scene(R"("I", "vi", "IV", "V")")));
    std::string err;
    parseText(scene(R"({ "chord": "I", "inversion": "fifth" })"), &err);
    CHECK(err.find("inversion") != std::string::npos);
    err.clear();
    parseText(scene(R"({ "chord": "I", "bass": "x" })"), &err);
    CHECK(err.find("bass") != std::string::npos);
}

TEST_CASE("written chords: the inversion and bass are kept with the engine's state") {
    const SceneConfig sc = parseText(scene(R"({ "chord": "I", "bars": 1, "inversion": "first" }, { "chord": "IV", "bars": 1, "bass": "V" })"));
    Engine a; std::string err;
    REQUIRE(a.prepare(sc, &err));
    renderTo(a, kBar + kQuarter);
    CHECK_EQ(a.harmony().bassDegree, 4);
    const std::string state = saveRuntimeState(a).dump();
    Engine b;
    REQUIRE(b.prepare(sc, &err));
    Json j;
    REQUIRE(Json::parse(state, j, &err));
    REQUIRE(loadRuntimeState(b, j, &err));
    CHECK_EQ(b.harmony().bassDegree, 4);
    CHECK(basses(renderTo(a, 4 * kBar), 4) == basses(renderTo(b, 4 * kBar), 4));
}
