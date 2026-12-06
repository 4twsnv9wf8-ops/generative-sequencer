// Coincidence (docs/INTERFERENCE.md): a third voice that sounds where two voices' onsets meet.
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kSixteenth = kQuarter / 4;
constexpr MusicalTime kBar = kQuarter * 4;

struct Note { MusicalTime on; int ch, pitch, vel; };

bool prepare(Engine& e, const std::string& text, std::string* err) {
    Json j; SceneConfig sc;
    if (!Json::parse(text, j, err) || !parseScene(j, sc, err)) return false;
    return e.prepare(sc, err);
}
std::vector<Note> notesOf(const std::string& text, int bars) {
    Engine e; std::string err;
    if (!prepare(e, text, &err)) { std::printf("  prepare: %s\n", err.c_str()); return {}; }
    std::vector<Note> out;
    static OutBuffer buf;
    for (MusicalTime t = 0; t < bars * kBar;) {
        t = std::min<MusicalTime>(bars * kBar, t + noteValue(1, 96));
        buf.clear();
        e.render(t, buf);
        for (const auto& x : buf)
            if ((x.status & 0xF0) == 0x90 && x.d2 > 0) out.push_back({x.time - e.outputLatency(), x.status & 15, x.d1, x.d2});
    }
    return out;
}
std::vector<Note> on(const std::vector<Note>& n, int ch) { std::vector<Note> o; for (const auto& x : n) if (x.ch == ch) o.push_back(x); return o; }
std::vector<int> sixteenths(const std::vector<Note>& n) { std::vector<int> o; for (const auto& x : n) o.push_back(static_cast<int>(x.on / kSixteenth)); return o; }

// A every three sixteenths, B every four from the fourth: they meet on sixteenth 3, then every twelve.
std::string scene(const std::string& a, const std::string& b, const std::string& co, const std::string& extraB = "") {
    return R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "register": "C4", "range": ["C2", "C7"],
          "pattern": { "pitch": [0], "rhythm": ")" + a + R"(", "velocity": [70] } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/16", "register": "C5", "range": ["C2", "C7"],
          "pattern": { "pitch": [0], "rhythm": ")" + b + R"(", "velocity": [90] } )" + extraB + R"( },
        { "id": "c", "engine": "coincide", "channel": 3, "register": "C3", "range": ["C2", "C6"], "step": "1/16",
          "coincide": )" + co + R"( } ] })";
}
}

TEST_CASE("coincidence: a note only where the two cycles meet, at the chord's root") {
    const auto n = notesOf(scene("x..", "...x", R"({ "sources": ["a", "b"], "length": "1/8" })"), 4);
    const auto c = on(n, 2);
    CHECK(sixteenths(c) == (std::vector<int>{3, 15, 27, 39, 51, 63}));
    for (const auto& x : c) { CHECK_EQ(x.pitch, 48); CHECK_EQ(x.vel, 90); }   // C3, the louder of the two
    CHECK_EQ(on(n, 0).size(), 22u);                                // the sources play on as they were
    CHECK_EQ(on(n, 1).size(), 16u);
}

TEST_CASE("coincidence: the higher or the lower of the two notes that met") {
    const auto hi = on(notesOf(scene("x..", "...x", R"({ "sources": ["a", "b"], "pitch": "higher" })"), 2), 2);
    const auto lo = on(notesOf(scene("x..", "...x", R"({ "sources": ["a", "b"], "pitch": "lower", "velocity": 0.5 })"), 2), 2);
    REQUIRE(hi.size() == 3u);
    REQUIRE(lo.size() == 3u);
    CHECK_EQ(hi[0].pitch, 72);
    CHECK_EQ(lo[0].pitch, 60);
    CHECK_EQ(lo[0].vel, 45);
}

TEST_CASE("coincidence: a tolerance lets near onsets meet, once each, at the later of the two") {
    const auto exact = on(notesOf(scene("x...", ".x..", R"({ "sources": ["a", "b"] })"), 2), 2);
    CHECK(exact.empty());
    const auto near = on(notesOf(scene("x...", ".x..", R"({ "sources": ["a", "b"], "tolerance": "1/16" })"), 2), 2);
    CHECK(sixteenths(near) == (std::vector<int>{1, 5, 9, 13, 17, 21, 25, 29}));
}

TEST_CASE("coincidence: a muted source still counts; a phasing offset moves the meetings") {
    const auto muted = on(notesOf(scene("x..", "...x", R"({ "sources": ["a", "b"] })", R"(, "muted": true)"), 2), 2);
    CHECK(sixteenths(muted) == (std::vector<int>{3, 15, 27}));
    const std::string phase = R"(, "phasing": { "mode": "discrete", "manual": true, "hold": "1 bars", "offset": )";
    const auto aligned = on(notesOf(scene("x...", "x...", R"({ "sources": ["a", "b"] })", phase + "0 }"), 1), 2);
    CHECK_EQ(aligned.size(), 4u);
    const auto apart = on(notesOf(scene("x...", "x...", R"({ "sources": ["a", "b"] })", phase + "1 }"), 1), 2);
    CHECK(apart.empty());
}

TEST_CASE("coincidence: two different sources are required") {
    Engine e; std::string err;
    CHECK(!prepare(e, scene("x..", "...x", R"({ "sources": ["a", "a"] })"), &err));
    CHECK(!prepare(e, scene("x..", "...x", R"({ "sources": ["a"] })"), &err));
    CHECK(!prepare(e, scene("x..", "...x", R"({ "sources": ["a", "zz"] })"), &err));
    CHECK(!prepare(e, scene("x..", "...x", R"({ "sources": ["a", "b"], "pitch": "middle" })"), &err));
    CHECK(prepare(e, scene("x..", "...x", R"({ "sources": ["b", "a"] })"), &err));
}
