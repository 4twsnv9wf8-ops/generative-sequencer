// Automation: macro lanes written in the scene or recorded from the hand, played in a loop.
#include <algorithm>
#include <cstdio>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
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
const MusicalTime bar = 4 * kQuarter;
MusicalTime bars(double b) { return static_cast<MusicalTime>(b * static_cast<double>(bar)); }
const char* kScene = R"({ "seed": 9, "tempo": 120, "tonic": "D", "scale": "dorian", "voices": [
    { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "density": 0.6 } },
    { "id": "b", "engine": "turing", "channel": 2, "step": "1/8" } ] })";
std::string withLane(const char* lane) {
    std::string s = kScene;
    s.insert(s.rfind('}'), std::string(", \"automation\": [") + lane + "]");
    return s;
}
} // namespace

TEST_CASE("automation: a written lane plays in a loop; before its first point it holds the last") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(withLane(R"({ "macro": "density", "bars": 2, "points": [[0.5, 0.2], [1, 0.8]] })")), &err));
    auto at = [&](double b) { renderTo(e, bars(b)); return e.macro(Macro::Density); };
    CHECK_EQ(at(0.25), 800);                        // before 0.5: the loop's last value
    CHECK_EQ(at(0.75), 200);
    CHECK_EQ(at(1.5), 800);
    CHECK_EQ(at(2.25), 800);
    CHECK_EQ(at(2.6), 200);                         // the second pass
    CHECK_EQ(e.automation(Macro::Density).state, Engine::AutoState::Playing);
    CHECK_EQ(e.automation(Macro::Density).length, 2 * bar);
    CHECK_EQ(e.automation(Macro::Space).state, Engine::AutoState::Empty);
}

TEST_CASE("automation: record the hand from the next bar line, loop it; a hand takes the lane until the loop starts again") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(kScene), &err));
    static OutBuffer o; o.clear();
    renderTo(e, bars(0.5));
    e.apply(cmdAutoRecord(-1, 2), o);               // every macro, two bars from bar 1
    CHECK_EQ(e.automation(Macro::Density).state, Engine::AutoState::Armed);
    renderTo(e, bars(1.25));
    CHECK_EQ(e.automation(Macro::Density).state, Engine::AutoState::Recording);
    e.apply(cmdSetMacro(Macro::Density, 0.1), o);
    renderTo(e, bars(2.5));
    e.apply(cmdSetMacro(Macro::Density, 0.9), o);
    renderTo(e, bars(2.75));
    CHECK_EQ(e.automation(Macro::Density).points, 3);   // the start, and two moves
    auto at = [&](double b) { renderTo(e, bars(b)); return e.macro(Macro::Density); };
    CHECK_EQ(at(3.1), 500);                         // the loop begins with the value the recording began with
    CHECK_EQ(at(3.3), 100);
    CHECK_EQ(at(4.6), 900);
    CHECK_EQ(at(5.1), 500);
    CHECK_EQ(e.automation(Macro::Density).state, Engine::AutoState::Playing);
    CHECK_EQ(e.automation(Macro::Space).state, Engine::AutoState::Empty);   // not moved: no lane
    CHECK_EQ(at(5.5), 100);
    e.apply(cmdSetMacro(Macro::Density, 0.4), o);  // the hand takes it …
    CHECK(e.automation(Macro::Density).held);
    CHECK_EQ(at(6.9), 400);                         // … past the lane's 0.9 at 6.5 …
    CHECK_EQ(at(7.3), 100);                         // … until the next pass
    CHECK(!e.automation(Macro::Density).held);

    e.apply(cmdAutoLane(static_cast<int>(Macro::Density), AutoOp::Stop), o);
    CHECK_EQ(at(8.6), 100);                         // stopped: stays where it was
    e.apply(cmdAutoLane(static_cast<int>(Macro::Density), AutoOp::Play), o);
    CHECK_EQ(at(8.7), 900);                         // on the same bar grid as before
    e.apply(cmdAutoRecord(static_cast<int>(Macro::Density), 1), o);
    CHECK_EQ(at(9.5), 900);                         // while it records, the lane is silent: the value stays
    CHECK_EQ(at(10.6), 900);                        // recording without a move: the lane carries on as it was
    CHECK_EQ(at(11.2), 500);
    CHECK_EQ(e.automation(Macro::Density).state, Engine::AutoState::Playing);
    e.apply(cmdAutoLane(-1, AutoOp::Clear), o);
    CHECK_EQ(e.automation(Macro::Density).state, Engine::AutoState::Empty);
    CHECK_EQ(at(12.5), 500);                        // cleared: the macro stays where the lane left it
    e.apply(cmdSetMacro(Macro::Density, 0.7), o);
    CHECK_EQ(at(13.5), 700);
}

TEST_CASE("automation: a dense recording is thinned to fit, keeping its last value") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(kScene), &err));
    static OutBuffer o; o.clear();
    e.apply(cmdAutoRecord(static_cast<int>(Macro::Tension), 1), o);
    int last = 0;
    for (int i = 0; i < 1500; ++i) {                // a controller at about 375 messages a bar
        renderTo(e, bar * i / 1500 + 1);
        last = (i * 37) % 1001;
        e.apply(cmdSetMacro(Macro::Tension, last / 1000.0), o);
    }
    renderTo(e, bar);
    const auto info = e.automation(Macro::Tension);
    CHECK(info.points <= kAutoPoints);
    CHECK(info.points > 100);
    CHECK_EQ(e.macro(Macro::Tension), last);        // the lane's final value is the hand's
}

TEST_CASE("automation: save and resume while armed, recording and playing continue exactly; errors are explained") {
    std::string err;
    for (double cut : {0.7, 1.6, 3.4, 5.2}) {
        Engine a; REQUIRE(a.prepare(parse(kScene), &err));
        static OutBuffer o; o.clear();
        auto hand = [&](Engine& e, double from, double to) {   // the same moves on both engines
            for (double b : {0.5, 1.3, 1.8, 2.4}) if (b >= from && b < to) {
                renderTo(e, bars(b));
                if (b == 0.5) e.apply(cmdAutoRecord(-1, 2), o);
                else e.apply(cmdSetMacro(b < 2 ? Macro::Density : Macro::Space, b / 3), o);
            }
        };
        hand(a, 0, cut);
        renderTo(a, bars(cut));
        const std::string st = saveRuntimeState(a).dump();
        Engine b; REQUIRE(b.prepare(parse(kScene), &err));
        Json j; REQUIRE(Json::parse(st, j, &err));
        REQUIRE(loadRuntimeState(b, j, &err));
        hand(a, cut, 99); hand(b, cut, 99);
        const auto ra = renderTo(a, 12 * bar), rb = renderTo(b, 12 * bar);
        REQUIRE(ra.size() == rb.size());
        bool same = true;
        for (std::size_t i = 0; i < ra.size(); ++i) same &= ra[i].time == rb[i].time && ra[i].d1 == rb[i].d1 && ra[i].d2 == rb[i].d2 && ra[i].status == rb[i].status;
        CHECK(same);
        CHECK_EQ(a.macro(Macro::Space), b.macro(Macro::Space));
        CHECK_EQ(a.automation(Macro::Density).points, 3);
        CHECK_EQ(b.automation(Macro::Density).points, 3);
    }
    SceneConfig sc; Json j;
    for (const char* bad : {
             R"({ "voices": [], "automation": { "macro": "density" } })",
             R"({ "voices": [], "automation": [ { "macro": "loudness", "points": [[0, 0.5]] } ] })",
             R"({ "voices": [], "automation": [ { "macro": "density", "bars": 2, "points": [[2, 0.5]] } ] })",
             R"({ "voices": [], "automation": [ { "macro": "density", "points": [] } ] })",
             R"({ "voices": [], "automation": [ { "macro": "density", "points": [[0, 0.5]] }, { "macro": "density", "points": [[0, 0.1]] } ] })"}) {
        REQUIRE(Json::parse(bad, j, &err));
        CHECK(!parseScene(j, sc, &err));
    }
}

TEST_CASE("the density macro does not silence a held drone for good (one draw used to decide it)") {
    std::string err;
    for (double d : {0.0, 0.3, 0.45}) {
        for (uint64_t seed = 1; seed <= 12; ++seed) {
            const std::string text = R"({ "seed": )" + std::to_string(seed) + R"(, "tonic": "A", "scale": "aeolian",
              "harmony": { "progression": ["i", "VI"], "rhythm": "1 bar" }, "macros": { "density": )" + std::to_string(d) + R"( },
              "voices": [ { "id": "bass", "engine": "drone", "channel": 1, "register": "A1", "range": ["E1", "E2"], "drone": { "mode": "bass" } } ] })";
            Engine e; REQUIRE(e.prepare(parse(text), &err));
            int on = 0;
            for (const auto& x : renderTo(e, 4 * bar)) on += (x.status & 0xF0) == 0x90 && x.d2 > 0;
            CHECK(on >= 3);
        }
    }
}
