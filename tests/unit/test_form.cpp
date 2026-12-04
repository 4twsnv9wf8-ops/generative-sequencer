// Long-form development: sections that move the macros, bring voices in and out, and change key.
#include <algorithm>
#include <cstdio>
#include <set>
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
int notesIn(const std::vector<OutEvent>& all, int ch, MusicalTime a, MusicalTime b) {
    int n = 0;
    for (const auto& x : all) n += (x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == ch && x.time >= a && x.time < b;
    return n;
}
const char* kScene = R"({ "seed": 4, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
    { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "pattern": { "pitch": [0], "rhythm": "x" } },
    { "id": "b", "engine": "steps", "channel": 2, "step": "1/8", "steps": { "density": 0.8 } } ],
  "form": { "end": "loop", "sections": [
    { "name": "A", "bars": 4, "macros": { "density": 0.0, "space": 0.5 }, "ramp": 0, "unmute": "b" },
    { "name": "B", "bars": 4, "macros": { "density": 1.0, "space": 0.8 }, "mute": ["b"], "key": { "tonic": "F", "scale": "lydian" } } ] } })";
} // namespace

TEST_CASE("form: sections move the macros along a curve, bring voices in and out, change key, and loop") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(kScene), &err));
    std::vector<OutEvent> all;
    auto at = [&](MusicalTime t) { auto r = renderTo(e, t); all.insert(all.end(), r.begin(), r.end()); return e.macro(Macro::Density); };
    CHECK_EQ(at(bar / 2), 0);                       // A: at once
    CHECK_EQ(e.formPosition().section, 0);
    const int d0 = at(4 * bar + kQuarter / 8);      // B begins: from 0 toward 1000 over four bars
    const int d1 = at(6 * bar);                     // half way: the smooth curve is at half
    const int d2 = at(8 * bar - kQuarter / 8);
    CHECK(d0 < 20);
    CHECK(d1 >= 420 && d1 <= 520);                  // (the last step before bar 7)
    if (!(d1 >= 420 && d1 <= 520)) std::printf("  d1 %d\n", d1);
    CHECK(d2 > 980);
    CHECK_EQ(e.formPosition().section, 1);
    CHECK_EQ(e.formPosition().bar, 3);
    CHECK_EQ(at(8 * bar + kQuarter / 8), 0);        // back to A
    CHECK_EQ(e.formPosition().passes, 1);
    at(12 * bar);
    CHECK(notesIn(all, 1, 0, 4 * bar) > 0);         // b plays in A …
    CHECK_EQ(notesIn(all, 1, 4 * bar, 8 * bar), 0); // … rests in B …
    CHECK(notesIn(all, 1, 8 * bar, 12 * bar) > 0);  // … and comes back
    std::set<int> pcB;                              // the key in B: degree 0 is F
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == 0 && x.time >= 5 * bar && x.time < 8 * bar) pcB.insert(x.d1 % 12);
    CHECK((pcB == std::set<int>{5}));
}

TEST_CASE("form: a hand on a macro wins until the next section; go to a section; hold and stop at the end") {
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(kScene), &err));
    static OutBuffer o; o.clear();
    renderTo(e, 5 * bar);
    e.apply(cmdSetMacro(Macro::Density, 0.3), o);
    renderTo(e, 7 * bar);
    CHECK_EQ(e.macro(Macro::Density), 300);         // the form lets go of it
    CHECK(e.macro(Macro::Space) > 500);             // but keeps moving the others
    renderTo(e, 8 * bar + kQuarter);
    CHECK_EQ(e.macro(Macro::Density), 0);           // the next section takes it again
    e.apply(cmdFormGoto(1), o);                     // to B at the next bar line
    renderTo(e, 9 * bar + kQuarter);
    CHECK_EQ(e.formPosition().section, 1);
    CHECK_EQ(e.formPosition().bar, 0);

    std::string hold = kScene; hold.replace(hold.find("\"end\": \"loop\""), 13, "\"end\": \"hold\"");
    Engine h; REQUIRE(h.prepare(parse(hold), &err));
    renderTo(h, 12 * bar);
    CHECK(h.formPosition().ended);
    CHECK(h.macro(Macro::Density) > 990);           // B's values stay

    std::string stop = kScene; stop.replace(stop.find("\"end\": \"loop\""), 13, "\"end\": \"stop\"");
    Engine s; REQUIRE(s.prepare(parse(stop), &err));
    const auto all = renderTo(s, 12 * bar);
    CHECK(notesIn(all, 0, 7 * bar, 8 * bar) > 0);
    CHECK_EQ(notesIn(all, 0, 8 * bar, 12 * bar), 0);
    CHECK_EQ(s.ownership().soundingCount(), 0);
}

TEST_CASE("form: save and resume mid-ramp continue exactly; errors are explained") {
    std::string err;
    for (int cut : {7, 21, 30}) {
        Engine a; REQUIRE(a.prepare(parse(kScene), &err));
        renderTo(a, cut * kQuarter + 5 * kTick);
        const std::string st = saveRuntimeState(a).dump();
        Engine b; REQUIRE(b.prepare(parse(kScene), &err));
        Json j; REQUIRE(Json::parse(st, j, &err));
        REQUIRE(loadRuntimeState(b, j, &err));
        const auto ra = renderTo(a, 20 * bar), rb = renderTo(b, 20 * bar);
        REQUIRE(ra.size() == rb.size());
        bool same = true;
        for (std::size_t i = 0; i < ra.size(); ++i) same &= ra[i].time == rb[i].time && ra[i].d1 == rb[i].d1 && ra[i].d2 == rb[i].d2 && ra[i].status == rb[i].status;
        CHECK(same);
        CHECK_EQ(a.macro(Macro::Space), b.macro(Macro::Space));
    }
    SceneConfig sc; Json j;
    for (const char* bad : {
             R"({ "voices": [], "form": [] })",
             R"({ "voices": [], "form": [ { "bars": 0 } ] })",
             R"({ "voices": [], "form": [ { "macros": { "loudness": 0.5 } } ] })",
             R"({ "voices": [], "form": { "sections": [ { "bars": 4 } ], "end": "fade" } })",
             R"({ "voices": [], "form": [ { "key": { "scale": "nonesuch" } } ] })"}) {
        REQUIRE(Json::parse(bad, j, &err));
        CHECK(!parseScene(j, sc, &err));
    }
    REQUIRE(Json::parse(R"({ "voices": [ { "id": "a" } ], "form": [ { "mute": "zz" } ] })", j, &err));
    REQUIRE(parseScene(j, sc, &err));
    Engine e;
    CHECK(!e.prepare(sc, &err));
    CHECK(err.find("zz") != std::string::npos);
}
