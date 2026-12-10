// Drift (docs/DRIFT.md): elements written as the app writes them (Drift.voice in Ensemble.swift): one steady
// isorhythm voice each, on a 48th-note step, its talea silence to its place, the sound, silence to the end of its
// period. Periods are exact over a long time, and a held Drift plays on through a section change untouched.
#include <algorithm>
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {

constexpr MusicalTime kBar = kQuarter * 4;
constexpr MusicalTime kStep = kQuarter / 12;                      // a 48th note

SceneConfig parse(const std::string& text) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
std::vector<OutEvent> renderRange(Engine& e, MusicalTime end, MusicalTime window = noteValue(1, 16)) {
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
// rests of at most 4096 steps, as the app splits them
std::string rests(int n) {
    std::string s;
    while (n > 0) { const int k = std::min(4096, n); s += (s.empty() ? "" : ", ") + std::string("\"r") + std::to_string(k) + "\""; n -= k; }
    return s;
}
std::string element(const std::string& id, int ch, const std::string& color, int period, int length, int offset) {
    std::string talea;
    if (offset > 0) talea += rests(offset) + ", ";
    talea += std::to_string(length);
    if (period - offset - length > 0) talea += ", " + rests(period - offset - length);
    return R"({ "id": ")" + id + R"(", "engine": "isorhythm", "step": "1/48", "steady": true, "mono": )" + (color[0] == '[' ? "false" : "true") +
           R"(, "gate": 1.0, "channel": )" + std::to_string(ch) +
           R"(, "register": "A3", "range": ["A0", "C8"], "velocity": [76, 76], "chordFollow": "key", "isorhythm": { "color": [)" + color +
           R"(], "talea": [)" + talea + "] } }";
}
std::string scene(const std::string& voices) { return R"({ "seed": 7, "tempo": 80, "voices": [ )" + voices + " ] }"; }
} // namespace

TEST_CASE("drift: three elements return at their own periods, exactly, for half an hour; each sounds as long as written") {
    // 23.5, 29.25 and 31.75 beats; at 80 a beat, 30 minutes is 2,400 beats
    const std::string s = scene(element("p1000", 15, "0", 282, 48, 0) + ", " + element("p1000d1", 14, "2", 351, 60, 90) + ", " +
                                element("p1000d2", 13, "[-7, -3]", 381, 72, 200));
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(s), &err)); e.start();
    const MusicalTime end = 2400 * kQuarter;
    const auto ev = renderRange(e, end);
    const MusicalTime lat = e.outputLatency();
    std::vector<MusicalTime> a, b, c;                                      // each element's onsets (channels 15, 14, 13)
    std::vector<std::pair<MusicalTime, MusicalTime>> held;                // element 1's sounding spans
    MusicalTime openAt = -1;
    std::size_t cNotes = 0;
    for (const auto& x : ev) {
        const MusicalTime t = x.time - lat;
        const int kind = x.status & 0xF0, ch = x.status & 15;
        if (kind == 0x90 && x.d2 > 0) {
            if (ch == 14) { a.push_back(t); openAt = t; }
            else if (ch == 13) b.push_back(t);
            else if (ch == 12) { if (c.empty() || c.back() != t) c.push_back(t); ++cNotes; }
        } else if ((kind == 0x80 || kind == 0x90) && ch == 14 && openAt >= 0) { held.push_back({openAt, t}); openAt = -1; }
    }
    CHECK_EQ(a.size(), 103u); CHECK_EQ(b.size(), 82u); CHECK_EQ(c.size(), 76u);   // 2,400 beats of 23.5, 29.25, 31.75
    for (std::size_t i = 0; i < a.size(); ++i) CHECK_EQ(a[i], static_cast<MusicalTime>(i) * 282 * kStep);
    for (std::size_t i = 0; i < b.size(); ++i) CHECK_EQ(b[i], (90 + static_cast<MusicalTime>(i) * 351) * kStep);
    for (std::size_t i = 0; i < c.size(); ++i) CHECK_EQ(c[i], (200 + static_cast<MusicalTime>(i) * 381) * kStep);
    REQUIRE(!held.empty());
    for (const auto& h : held) CHECK_EQ(h.second - h.first, 48 * kStep);
    CHECK_EQ(cNotes, 2 * c.size());                                        // the interval: both notes each time
}

TEST_CASE("drift: held through the piece: the same elements in the next section play on through the change untouched") {
    const std::string held = element("p1000", 15, "0", 282, 48, 0) + ", " + element("p1000d1", 15, "[2, 4]", 351, 60, 90);
    const std::string other = R"({ "id": "x", "engine": "steps", "step": "1/4", "channel": 1, "register": "C4", "velocity": [80, 80],
        "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } })";
    const std::string next = R"({ "id": "y", "engine": "steps", "step": "1/8", "channel": 2, "register": "C5", "velocity": [60, 60],
        "pattern": { "pitch": [4, 3, 2, 1], "rhythm": "x x ." } })";
    const SceneConfig A = parse(scene(held + ", " + other)), B = parse(scene(held + ", " + next));
    auto driftOf = [](const std::vector<OutEvent>& ev, MusicalTime lat) {
        std::vector<std::pair<MusicalTime, int>> v;
        for (const auto& x : ev) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == 14) v.push_back({x.time - lat, x.d1});
        return v;
    };
    std::string err;
    Engine ref; REQUIRE(ref.prepare(A, &err)); ref.start();
    const auto want = driftOf(renderRange(ref, 40 * kBar), ref.outputLatency());
    REQUIRE(want.size() >= 10u);
    for (int bars : {0, 2}) {
        Engine e; REQUIRE(e.prepare(A, &err)); e.start();
        auto got = driftOf(renderRange(e, 9 * kBar + kQuarter), e.outputLatency());
        TransitionConfig tc; tc.bars = bars;
        REQUIRE(e.prepareTransition(B, tc, &err));
        static OutBuffer out; out.clear();
        e.apply(cmdBeginTransition(), out);
        const auto rest = driftOf(renderRange(e, 40 * kBar), e.outputLatency());
        got.insert(got.end(), rest.begin(), rest.end());
        bool hasY = false;
        for (const auto& v : e.scene().voices) hasY |= v.id == "y";
        CHECK(hasY);
        CHECK(got == want);
    }
}

// --- phrase elements: the line from Line as a Drift element writes it (Drift.fragment, Drift.talea) -------------------
namespace {
// A two-bar line in 48ths, as the app takes it: 1 (12), 3 (12), 5 held to the next (36), 4 short (3) and a rest (9),
// 2 to the end (24): five notes in 96 steps.
const std::string kLineColor = "0, 2, 4, 3, 1";
const std::string kLineEvents = "12, 12, 36, 3, \"r9\", 24";
const std::vector<MusicalTime> kLineAt = {0, 12, 24, 60, 72};
const std::vector<MusicalTime> kLineLen = {12, 12, 36, 3, 24};
constexpr int kLineLength = 96;
std::string phraseElement(const std::string& id, int ch, int period, int offset, const std::string& color = kLineColor,
                          const std::string& events = kLineEvents, int length = kLineLength) {
    std::string talea;
    if (offset > 0) talea += rests(offset) + ", ";
    talea += events;
    if (period - offset - length > 0) talea += ", " + rests(period - offset - length);
    return R"({ "id": ")" + id + R"(", "engine": "isorhythm", "step": "1/48", "steady": true, "mono": true, "gate": 1.0, "channel": )" +
           std::to_string(ch) + R"(, "register": "A3", "range": ["A0", "C8"], "velocity": [76, 76], "chordFollow": "key", "isorhythm": { "color": [)" +
           color + R"(], "talea": [)" + talea + "] } }";
}
struct Heard { MusicalTime at; int pitch; MusicalTime len; };
std::vector<Heard> heard(const std::vector<OutEvent>& ev, MusicalTime lat, int ch) {
    std::vector<Heard> v;
    std::vector<std::pair<int, std::size_t>> open;                     // pitch, index in v
    for (const auto& x : ev) {
        if ((x.status & 15) != ch) continue;
        const int kind = x.status & 0xF0;
        const MusicalTime t = x.time - lat;
        if (kind == 0x90 && x.d2 > 0) { open.push_back({x.d1, v.size()}); v.push_back({t, x.d1, -1}); }
        else if (kind == 0x80 || kind == 0x90) {
            for (auto it = open.begin(); it != open.end(); ++it)
                if (it->first == x.d1) { v[it->second].len = t - v[it->second].at; open.erase(it); break; }
        }
    }
    return v;
}
} // namespace

TEST_CASE("drift: a phrase element: every note of the line recurs exactly on its period, with its own pitch and length") {
    // the line every 10 beats (120 steps), a third of the way in; 2,400 beats
    const std::string s = scene(phraseElement("p1000", 15, 120, 18));
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(s), &err)); e.start();
    const auto h = heard(renderRange(e, 2400 * kQuarter), e.outputLatency(), 14);
    CHECK_EQ(h.size(), 240u * 5u); REQUIRE(h.size() == 240u * 5u);
    for (std::size_t i = 0; i < h.size(); ++i) {
        const std::size_t cycle = i / 5, j = i % 5;
        CHECK_EQ(h[i].at, (18 + static_cast<MusicalTime>(cycle) * 120 + kLineAt[j]) * kStep);
        CHECK_EQ(h[i].pitch, h[j].pitch);
        if (h[i].len >= 0) CHECK_EQ(h[i].len, kLineLen[j] * kStep);
    }
    // the degrees as written: 1 3 5 4 2 rise and fall
    CHECK(h[0].pitch < h[1].pitch); CHECK(h[1].pitch < h[2].pitch); CHECK(h[3].pitch < h[2].pitch); CHECK(h[4].pitch < h[3].pitch);
}

TEST_CASE("drift: one line, two periods: two elements sound it each on its own clock; one with no line is silent") {
    // 10 and 13 beats; the second a quarter in. A third element sounding a line not yet written: all rest.
    const std::string s = scene(phraseElement("p1000", 15, 120, 0) + ", " + phraseElement("p1000d1", 14, 156, 30) + ", " +
        R"({ "id": "p1000d2", "engine": "isorhythm", "step": "1/48", "steady": true, "mono": true, "gate": 1.0, "channel": 13,
             "register": "A3", "range": ["A0", "C8"], "velocity": [76, 76], "chordFollow": "key",
             "isorhythm": { "color": [0], "talea": ["r282"] } })");
    std::string err;
    Engine e; REQUIRE(e.prepare(parse(s), &err)); e.start();
    const auto ev = renderRange(e, 780 * kQuarter);                      // 780 beats: 78 and 60 times round
    const MusicalTime lat = e.outputLatency();
    const auto a = heard(ev, lat, 14), b = heard(ev, lat, 13), silent = heard(ev, lat, 12);
    CHECK_EQ(a.size(), 78u * 5u); REQUIRE(a.size() == 78u * 5u);
    CHECK_EQ(b.size(), 60u * 5u); REQUIRE(b.size() == 60u * 5u);
    for (std::size_t i = 0; i < a.size(); ++i) CHECK_EQ(a[i].at, (static_cast<MusicalTime>(i / 5) * 120 + kLineAt[i % 5]) * kStep);
    for (std::size_t i = 0; i < b.size(); ++i) CHECK_EQ(b[i].at, (30 + static_cast<MusicalTime>(i / 5) * 156 + kLineAt[i % 5]) * kStep);
    for (std::size_t j = 0; j < 5; ++j) CHECK_EQ(a[j].pitch, b[j].pitch);   // the same line, the same register
    CHECK(silent.empty());
    // they overlap differently each time round: the second's start falls at a different place in the first's period
    std::vector<MusicalTime> where;
    for (std::size_t i = 0; i < 10; ++i) where.push_back((b[i * 5].at / kStep) % 120);
    std::sort(where.begin(), where.end());
    CHECK(std::adjacent_find(where.begin(), where.end()) == where.end());
}

TEST_CASE("drift: a held Drift sounding part of the line plays on untouched through a section change") {
    // bar 2 of the line (4 then 2: 12 and 24 after a rest of 12), every 9.5 beats; and the whole line every 11.5
    const std::string held = phraseElement("p1000", 15, 114, 6, "3, 1", "\"r12\", 3, \"r9\", 24", 48) + ", " +
                             phraseElement("p1000d1", 15, 138, 40);
    const std::string other = R"({ "id": "x", "engine": "steps", "step": "1/4", "channel": 1, "register": "C4", "velocity": [80, 80],
        "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } })";
    const std::string next = R"({ "id": "y", "engine": "steps", "step": "1/8", "channel": 2, "register": "C5", "velocity": [60, 60],
        "pattern": { "pitch": [4, 3, 2, 1], "rhythm": "x x ." } })";
    const SceneConfig A = parse(scene(held + ", " + other)), B = parse(scene(held + ", " + next));
    auto driftOf = [](const std::vector<OutEvent>& ev, MusicalTime lat) {
        std::vector<std::pair<MusicalTime, int>> v;
        for (const auto& x : ev) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == 14) v.push_back({x.time - lat, x.d1});
        return v;
    };
    std::string err;
    Engine ref; REQUIRE(ref.prepare(A, &err)); ref.start();
    const auto want = driftOf(renderRange(ref, 40 * kBar), ref.outputLatency());
    REQUIRE(want.size() >= 40u);
    for (int bars : {0, 2}) {
        Engine e; REQUIRE(e.prepare(A, &err)); e.start();
        auto got = driftOf(renderRange(e, 9 * kBar + kQuarter), e.outputLatency());
        TransitionConfig tc; tc.bars = bars;
        REQUIRE(e.prepareTransition(B, tc, &err));
        static OutBuffer out; out.clear();
        e.apply(cmdBeginTransition(), out);
        const auto rest = driftOf(renderRange(e, 40 * kBar), e.outputLatency());
        got.insert(got.end(), rest.begin(), rest.end());
        CHECK(got == want);
    }
}
