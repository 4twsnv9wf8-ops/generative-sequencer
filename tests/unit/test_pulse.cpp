// Pulse (docs/PULSE.md): the drawn breath (ModShape::Drawn) and steady voices.
#include <algorithm>
#include <map>
#include <set>
#include <tuple>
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
struct Note { MusicalTime on; int ch, pitch, vel; };
std::vector<Note> notesOf(const std::string& text, int bars, Engine* keep = nullptr) {
    SceneConfig sc = parse(text);
    Engine local; Engine& e = keep ? *keep : local;
    std::string err;
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return {}; }
    std::vector<Note> out;
    for (const auto& x : renderRange(e, bars * kBar))
        if ((x.status & 0xF0) == 0x90 && x.d2 > 0) out.push_back({x.time - e.outputLatency(), x.status & 15, x.d1, x.d2});
    return out;
}
// A single-tone pulse on `step`, with whatever else is written.
std::string pulse(const char* id, const char* step, int channel, const std::string& extra) {
    return std::string(R"({ "id": ")") + id + R"(", "engine": "steps", "step": ")" + step + R"(", "channel": )" + std::to_string(channel) +
           R"(, "register": "C4", "velocity": [80, 80], "gate": 0.4, "pattern": { "pitch": [0], "rhythm": "x", "velocity": [80] })" + extra + " }";
}
std::string scene(const std::string& voices, const std::string& extra = "") {
    return std::string(R"({ "seed": 7, "tempo": 120, "voices": [ )") + voices + " ]" + extra + " }";
}

} // namespace

TEST_CASE("pulse: a drawn shape joins its points with straight lines, round from the last to the first") {
    ModSource s; s.shape = ModShape::Drawn; s.period = 4 * kBar;
    s.drawnCount = 2; s.drawnAt = {0, 32768}; s.drawnValue = {-1000, 1000};
    CHECK_EQ(modSourceValue(s, 0, 1, -1), -1000);
    CHECK_EQ(modSourceValue(s, kBar, 1, -1), 0);
    CHECK_EQ(modSourceValue(s, 2 * kBar, 1, -1), 1000);
    CHECK_EQ(modSourceValue(s, 3 * kBar, 1, -1), 0);                // back down, from the last point to the first
    CHECK_EQ(modSourceValue(s, 4 * kBar, 1, -1), -1000);             // and round again: a function of time
    CHECK_EQ(modSourceValue(s, 9 * kBar, 1, -1), modSourceValue(s, kBar, 7, -1));   // no seed in it
    // the first point not at the start: before it, the line from the last point round to it
    s.drawnAt = {16384, 49152}; s.drawnValue = {0, 1000};
    CHECK_EQ(modSourceValue(s, 0, 1, -1), 500);
    CHECK_EQ(modSourceValue(s, kBar, 1, -1), 0);
    CHECK_EQ(modSourceValue(s, 2 * kBar, 1, -1), 500);
    CHECK_EQ(modSourceValue(s, 3 * kBar, 1, -1), 1000);
    s.drawnCount = 1; s.drawnValue = {300};
    CHECK_EQ(modSourceValue(s, kBar / 3, 1, -1), 300);               // one point: a constant
}

TEST_CASE("pulse: a drawn breath on velocity swells and fades in time with its points; the pulse never moves") {
    const std::string breath = R"(, "modulation": { "sources": [ { "id": "breath", "shape": "drawn", "period": "2 bars",
        "points": [[0, -1], [0.25, 1], [0.5, -1]] } ], "routes": [ { "from": "breath", "to": "velocity", "voice": "p", "depth": 0.3 } ] })";
    const auto plain = notesOf(scene(pulse("p", "1/8", 1, R"(, "steady": true)")), 4);
    const auto breathed = notesOf(scene(pulse("p", "1/8", 1, R"(, "steady": true)"), breath), 4);
    REQUIRE(plain.size() == breathed.size());
    REQUIRE(plain.size() == 32u);
    bool sameTimes = true;
    for (std::size_t i = 0; i < plain.size(); ++i) sameTimes &= plain[i].on == breathed[i].on && plain[i].on == static_cast<MusicalTime>(i) * kQuarter / 2;
    CHECK(sameTimes);
    // per bar pair: quiet at the start, loudest a quarter of the way in (half a bar), quiet again from halfway
    std::printf("  velocities over one breath:");
    for (int i = 0; i < 16; ++i) std::printf(" %d", breathed[static_cast<std::size_t>(i)].vel);
    std::printf("\n");
    CHECK(breathed[4].vel > breathed[0].vel + 30);                   // the swell
    CHECK(breathed[4].vel > breathed[8].vel + 30);                   // and the fade
    CHECK_EQ(breathed[8].vel, breathed[15].vel);                     // the second half held quiet: the last two points are both −1
    CHECK_EQ(breathed[0].vel, breathed[16].vel);                     // the next breath the same
}

TEST_CASE("pulse: a steady voice keeps its pulse whatever humanising, ratchets, swing and mutation are written") {
    const auto plain = notesOf(scene(pulse("p", "1/16", 1, "")), 8);
    const std::string loose = R"(, "humanize": { "timing": 20, "velocity": 10 }, "ratchet": { "probability": 0.5 }, "swing": 0.66,
        "mutation": { "every": "cycle", "probability": 1 })";
    const auto moved = notesOf(scene(pulse("p", "1/16", 1, loose)), 8);
    const auto kept = notesOf(scene(pulse("p", "1/16", 1, loose + R"(, "steady": true)")), 8);
    CHECK(moved.size() != plain.size() || moved[1].on != plain[1].on || moved[3].vel != plain[3].vel);   // the writing does something
    REQUIRE(kept.size() == plain.size());
    bool same = true;
    for (std::size_t i = 0; i < kept.size(); ++i) same &= kept[i].on == plain[i].on && kept[i].pitch == plain[i].pitch && kept[i].vel == plain[i].vel;
    CHECK(same);
}

TEST_CASE("pulse: the guard keeps density, swing and humanising off a steady voice, and lets the breath reach it") {
    const std::string voices = pulse("p", "1/8", 1, R"(, "steady": true)") + "," + pulse("q", "1/8", 2, "");
    const std::string routes = R"(, "modulation": { "sources": [ { "id": "r", "shape": "random", "period": "1/8" } ],
        "routes": [ { "from": "r", "to": "density", "depth": 0.6 }, { "from": "r", "to": "swing", "voice": "p", "depth": 1 },
                    { "from": "r", "to": "velocity", "voice": "p", "depth": 0.2 } ] }, "macros": { "density": 0.05, "motion": 1 })";
    SceneConfig sc = parse(scene(voices, routes));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    int keeps = 0;
    for (const auto& l : e.guardLog()) { std::printf("  guard: %s\n", l.c_str()); keeps += l.find("a steady voice keeps its pulse") != std::string::npos; }
    CHECK_EQ(keeps, 2);                                              // the written routes; the macros' own are refused silently
    const auto n = notesOf(scene(voices, routes), 8);
    std::map<int, int> count; std::set<int> velP; bool onGrid = true;
    for (const auto& x : n) {
        ++count[x.ch];
        if (x.ch == 0) { velP.insert(x.vel); onGrid &= x.on % (kQuarter / 2) == 0; }
    }
    std::printf("  notes in 8 bars: steady %d, other %d\n", count[0], count[1]);
    CHECK_EQ(count[0], 64);                                          // every pulse, though density is all but off
    CHECK(count[1] < 32);                                            // the other voice thinned
    CHECK(onGrid);
    CHECK(velP.size() > 3);                                          // velocity still moves it
}

TEST_CASE("pulse: divisions of the beat stay exact and meet where their grids coincide") {
    // eighths against triplet eighths, sixteenths against quintuplets, septuplets: 6,720 ticks divide by all of them
    for (auto [a, b, per, meets] : {std::tuple<const char*, const char*, int, int>{"1/8", "1/12", 3, 1}, {"1/16", "1/20", 5, 1}, {"1/16", "1/28", 7, 1}, {"1/8", "1/16t", 6, 2}}) {
        const auto n = notesOf(scene(pulse("x", a, 1, R"(, "steady": true)") + "," + pulse("y", b, 2, R"(, "steady": true)")), 16);
        std::vector<MusicalTime> onY;
        for (const auto& x : n) if (x.ch == 1) onY.push_back(x.on);
        REQUIRE(onY.size() == static_cast<std::size_t>(per * 4 * 16));
        bool exact = true;
        for (std::size_t i = 0; i < onY.size(); ++i) exact &= onY[i] * per == static_cast<MusicalTime>(i) * kQuarter;
        CHECK(exact);                                                // the 64th beat's pulses as exact as the first's
        std::set<MusicalTime> onX;
        for (const auto& x : n) if (x.ch == 0) onX.insert(x.on);
        int meet = 0;
        for (MusicalTime t : onY) meet += onX.count(t) > 0;
        CHECK_EQ(meet, meets * 4 * 16);                              // where their grids coincide, never between
    }
}

TEST_CASE("pulse: a drawn breath and a steady voice survive save and resume") {
    const std::string text = scene(pulse("p", "1/12", 1, R"(, "steady": true)"), R"(, "modulation": { "sources": [ { "id": "b", "shape": "drawn",
        "period": "24/12", "points": [[0, -0.5], [0.3, 1], [0.7, 0]] } ], "routes": [ { "from": "b", "to": "velocity", "depth": 0.3 }, { "from": "b", "to": "gate", "depth": 0.2 } ] })");
    SceneConfig sc = parse(text);
    Engine a; std::string err; REQUIRE(a.prepare(sc, &err));
    renderRange(a, 5 * kBar + kQuarter / 3);
    Json st = saveRuntimeState(a), re; REQUIRE(Json::parse(st.dump(), re, &err));
    const auto tail = renderRange(a, 20 * kBar);
    Engine b; REQUIRE(b.prepare(sc, &err)); REQUIRE(loadRuntimeState(b, re, &err));
    CHECK(!tail.empty() && tail == renderRange(b, 20 * kBar));
}

TEST_CASE("pulse: drawn shapes that cannot be read are reported") {
    std::string err;
    const std::string v = pulse("p", "1/8", 1, "");
    auto with = [&](const char* src) { return scene(v, std::string(R"(, "modulation": { "sources": [ )") + src + " ] }"); };
    CHECK(!loads(with(R"({ "id": "b", "shape": "drawn" })"), &err));
    CHECK(err.find("needs points") != std::string::npos);
    CHECK(!loads(with(R"({ "id": "b", "shape": "drawn", "points": [[0.5, 0], [0.2, 1]] })"), &err));
    CHECK(err.find("in order") != std::string::npos);
    CHECK(!loads(with(R"({ "id": "b", "shape": "drawn", "points": [[0, 2]] })"), &err));
    CHECK(!loads(with(R"({ "id": "b", "shape": "drawn", "points": [[1, 0]] })"), &err));
    CHECK(loads(with(R"({ "id": "b", "shape": "drawn", "points": [[0, 0], [0.5, 1]] })"), &err));
}

TEST_CASE("pulse: two layers as the app writes them: eighths and triplets, accents, a figure begun later, each breathing") {
    // EnsembleScene's Pulse player (apple/App/Numerus/Ensemble.swift): isorhythm voices, steady, a drawn breath each
    const std::string text = R"({ "seed": 7, "tempo": 80, "tonic": "A", "scale": "aeolian", "beatsPerBar": 4,
      "harmony": { "mode": "progression", "progression": ["i", "VI"], "rhythm": "1 bars" },
      "voices": [
        { "id": "p1", "engine": "isorhythm", "step": "1/8", "steady": true, "mono": true, "gate": 0.45, "channel": 2,
          "register": "A3", "range": ["A0", "C8"], "velocity": [70, 100], "chordFollow": "key",
          "isorhythm": { "color": [0], "talea": [1], "accents": [100, 70, 70, 70] } },
        { "id": "p1l1", "engine": "isorhythm", "step": "1/12", "steady": true, "mono": false, "gate": 0.45, "channel": 3,
          "register": "A4", "range": ["A0", "C8"], "velocity": [70, 100], "chordFollow": "root",
          "isorhythm": { "color": [[0, 2, 4]], "talea": [1, 1, "r1"], "taleaRotation": 2, "accents": [100, 70, 70] } } ],
      "modulation": {
        "sources": [ { "id": "b1l0", "shape": "drawn", "period": "32/8", "points": [[0, -1], [0.5, 1]] },
                     { "id": "b1l1", "shape": "drawn", "period": "24/12", "points": [[0, -1], [0.2, 1]] } ],
        "routes": [ { "from": "b1l0", "to": "velocity", "voice": "p1", "depth": 0.22 },
                    { "from": "b1l1", "to": "gate", "voice": "p1l1", "depth": 0.1 } ] },
      "macros": { "density": 0.1, "motion": 1 } })";
    const auto n = notesOf(text, 8);
    std::vector<Note> eighths;
    std::map<MusicalTime, int> chordAt;
    for (const auto& x : n) { if (x.ch == 1) eighths.push_back(x); else ++chordAt[x.on]; }   // (the app writes both on the player's channel)
    // the eighths: every one of them though Density is all but off and Motion full; on the grid; accented every 4
    REQUIRE(eighths.size() == 64u);
    bool grid = true, accents = true;
    for (std::size_t i = 0; i < eighths.size(); ++i) {
        grid &= eighths[i].on == static_cast<MusicalTime>(i) * kQuarter / 2;
        if (i % 4 == 0 && i + 1 < eighths.size()) accents &= eighths[i].vel > eighths[i + 1].vel + 15;
    }
    CHECK(grid);
    CHECK(accents);
    // the triplet layer: chords of three, two in every three triplet pulses, the figure begun a pulse later
    int threes = 0; bool tripletGrid = true;
    for (auto [t, k] : chordAt) { threes += k >= 3; tripletGrid &= (t * 3) % kQuarter == 0; }
    std::printf("  triplet chords in 8 bars: %d\n", threes);
    CHECK(tripletGrid);
    CHECK_EQ(threes, 8 * 4 * 2);
    CHECK(chordAt.count(0) == 0);                                    // rotated: its first pulse is the figure's rest
}

TEST_CASE("pulse: held through the piece: the same Pulse in the next section plays on through the change untouched") {
    // The app writes a held Pulse into every section under one id (Pulse.reservedId), with the same breath source,
    // so a section change leaves its voice and its breath exactly as they were.
    const std::string held = R"({ "id": "p60", "engine": "isorhythm", "step": "1/8", "steady": true, "mono": true, "gate": 0.45,
        "channel": 15, "register": "A3", "range": ["A0", "C8"], "velocity": [70, 100], "chordFollow": "key",
        "isorhythm": { "color": [0], "talea": [1], "accents": [100, 70, 70, 70] } })";
    const std::string breath = R"(, "modulation": { "sources": [ { "id": "b60l0", "shape": "drawn", "period": "32/8", "points": [[0, -1], [0.5, 1]] } ],
        "routes": [ { "from": "b60l0", "to": "velocity", "voice": "p60", "depth": 0.22 } ] })";
    const std::string other = R"({ "id": "x", "engine": "steps", "step": "1/4", "channel": 1, "register": "C4", "velocity": [80, 80],
        "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } })";
    const std::string next = R"({ "id": "y", "engine": "steps", "step": "1/8", "channel": 2, "register": "C5", "velocity": [60, 60],
        "pattern": { "pitch": [4, 3, 2, 1], "rhythm": "x x ." } })";
    const SceneConfig A = parse(scene(held + ", " + other, breath)), B = parse(scene(held + ", " + next, breath));
    auto pulseOf = [](const std::vector<OutEvent>& ev, MusicalTime lat) {
        std::vector<std::pair<MusicalTime, int>> v;
        for (const auto& x : ev) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == 14) v.push_back({x.time - lat, x.d2});
        return v;
    };
    std::string err;
    Engine ref; REQUIRE(ref.prepare(A, &err)); ref.start();
    const auto want = pulseOf(renderRange(ref, 12 * kBar), ref.outputLatency());
    REQUIRE(want.size() == 96u);
    for (int bars : {0, 2}) {
        Engine e; REQUIRE(e.prepare(A, &err)); e.start();
        auto got = pulseOf(renderRange(e, 3 * kBar + kQuarter), e.outputLatency());
        TransitionConfig tc; tc.bars = bars;
        REQUIRE(e.prepareTransition(B, tc, &err));
        static OutBuffer out; out.clear();
        e.apply(cmdBeginTransition(), out);
        const auto rest = pulseOf(renderRange(e, 12 * kBar), e.outputLatency());
        got.insert(got.end(), rest.begin(), rest.end());
        bool hasY = false;
        for (const auto& v : e.scene().voices) hasY |= v.id == "y";
        CHECK(hasY);                                                   // the section did change
        CHECK(got == want);                                            // and the Pulse, breath and all, never noticed
    }
}

TEST_CASE("pulse: a breath on a controller: CC 11 on the layer's channel, swelling and fading, thinned, while the notes stay as written") {
    // EnsembleScene's Pulse with "It moves: Expression (CC 11)": the drawn source, no route, a cc lane on the voice
    const std::string text = scene(R"({ "id": "p60", "engine": "isorhythm", "step": "1/8", "steady": true, "mono": true, "gate": 0.45,
        "channel": 15, "register": "A3", "range": ["A0", "C8"], "velocity": [84, 84], "chordFollow": "key",
        "isorhythm": { "color": [0], "talea": [1] } })",
        R"(, "modulation": { "sources": [ { "id": "b60l0", "shape": "drawn", "period": "32/8", "points": [[0, -1], [0.5, 1]] } ] },
        "cc": [ { "from": "b60l0", "voice": "p60", "cc": 11, "range": [55, 124], "rate": 30 } ])");
    SceneConfig sc = parse(text);
    Engine e; std::string err;
    REQUIRE(e.prepare(sc, &err));
    e.start();
    const auto ev = renderRange(e, 8 * kBar);
    std::vector<std::pair<MusicalTime, int>> cc;
    std::set<int> vels;
    int notes = 0;
    for (const auto& x : ev) {
        if ((x.status & 0xF0) == 0xB0 && x.d1 == 11) { CHECK_EQ(x.status & 15, 14); cc.push_back({x.time, x.d2}); }
        if ((x.status & 0xF0) == 0x90 && x.d2 > 0) { ++notes; vels.insert(x.d2); }
    }
    CHECK_EQ(notes, 64);                                              // every eighth, as written
    CHECK(vels.size() == 1);                                         // the breath is not on the attacks
    REQUIRE(cc.size() > 20u);
    int lo = 127, hi = 0;
    for (auto [t, v] : cc) { lo = std::min(lo, v); hi = std::max(hi, v); }
    std::printf("  CC 11: %zu values over 8 bars, %d … %d\n", cc.size(), lo, hi);
    CHECK(lo <= 60);
    CHECK(hi >= 118);
    // 30 a second at most: 8 bars at 120 are 16 seconds
    CHECK(cc.size() <= 16u * 30u + 2u);
}
