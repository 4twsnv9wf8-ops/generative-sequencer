// Phase 2 engines: isorhythm, pendulum, additive/subtractive, canon, phasing (spec §10–12, §15, §17).
#include <algorithm>
#include <map>
#include <set>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {

SceneConfig parse(const std::string& text, std::string* err = nullptr) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { if (err) *err = e; else std::printf("  parse: %s\n", e.c_str()); }
    return sc;
}
bool prepares(const std::string& text, std::string* err) {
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
struct Note { MusicalTime on = 0, off = 0; int pitch = 0, vel = 0; };
// Notes per voice in onset order; note-offs are matched by channel and pitch.
std::vector<std::vector<Note>> notes(const SceneConfig& sc, MusicalTime end) {
    Engine e; std::string err;
    std::vector<std::vector<Note>> out(sc.voices.size());
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return out; }
    auto ev = renderRange(e, end);
    static OutBuffer buf; buf.clear(); e.stop(buf);
    ev.insert(ev.end(), buf.begin(), buf.end());
    std::map<int, std::pair<int, std::size_t>> open;   // channel·128+pitch → (voice, index)
    for (const auto& x : ev) {
        const int key = (x.port * 16 + (x.status & 0x0F)) * 128 + x.d1;
        if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && x.voice >= 0) {
            auto& v = out[static_cast<std::size_t>(x.voice)];
            v.push_back({x.time, kNever, x.d1, x.d2});
            open[key] = {x.voice, v.size() - 1};
        } else if (open.count(key)) {
            auto [vi, idx] = open[key];
            out[static_cast<std::size_t>(vi)][idx].off = x.time;
            open.erase(key);
        }
    }
    return out;
}
std::vector<int> pitches(const std::vector<Note>& v, std::size_t n = 1000) {
    std::vector<int> p;
    for (std::size_t i = 0; i < v.size() && i < n; ++i) p.push_back(v[i].pitch);
    return p;
}
std::vector<int> v_(std::initializer_list<int> l) { return std::vector<int>(l); }

constexpr MusicalTime kBar = kQuarter * 4;
constexpr MusicalTime k8 = kQuarter / 2;
constexpr MusicalTime k16 = kQuarter / 4;

std::string one(const std::string& voice, const char* tonic = "C", const char* scale = "major") {
    return std::string(R"({ "tonic": ")") + tonic + R"(", "scale": ")" + scale + R"(", "tempo": 120, "voices": [ )" + voice + " ] }";
}
// C major from C4: degree → MIDI
int cMaj(int d) { static const int s[7] = {0, 2, 4, 5, 7, 9, 11}; int o = (d >= 0 ? d / 7 : (d - 6) / 7); return 60 + 12 * o + s[d - 7 * o]; }

bool resumeMatches(const SceneConfig& sc, MusicalTime mid, MusicalTime end) {
    Engine a; std::string err;
    if (!a.prepare(sc, &err)) return false;
    renderRange(a, mid);
    Json st = saveRuntimeState(a);
    Json re; if (!Json::parse(st.dump(), re, &err)) return false;
    auto tail = renderRange(a, end);
    Engine b;
    if (!b.prepare(sc, &err) || !loadRuntimeState(b, re, &err)) { std::printf("  resume: %s\n", err.c_str()); return false; }
    auto tail2 = renderRange(b, end);
    return !tail.empty() && tail == tail2;
}

} // namespace

// =========================================================================== isorhythm (§10)
TEST_CASE("isorhythm: color and talea cycle independently; rests take no color") {
    auto sc = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4", "gate": 0.5,
        "isorhythm": { "color": [0, 1, 2], "talea": [1, 2, "r1", 1] } })"));
    auto n = notes(sc, kBar * 12)[0];
    REQUIRE(n.size() >= 24);
    // talea onsets in eighths: 0, 1, (rest at 3), 4 — period 5 eighths, 3 notes per period
    const int off[3] = {0, 1, 4};
    for (std::size_t k = 0; k < 24; ++k) {
        CHECK_EQ(n[k].pitch, cMaj(static_cast<int>(k % 3)));
        CHECK_EQ(n[k].on, (static_cast<MusicalTime>(k / 3) * 5 + off[k % 3]) * k8);
    }
    // 3-note color against a 3-note talea realigns every period; with a 4-note color it takes 4 periods
    auto sc2 = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4", "gate": 0.5,
        "isorhythm": { "color": [0, 1, 2, 3], "talea": [1, 2, "r1", 1] } })"));
    auto m = notes(sc2, kBar * 12)[0];
    REQUIRE(m.size() >= 24);
    for (std::size_t k = 0; k < 24; ++k) {
        CHECK_EQ(m[k].pitch, cMaj(static_cast<int>(k % 4)));
        CHECK_EQ(m[k].on, (static_cast<MusicalTime>(k / 3) * 5 + off[k % 3]) * k8);
    }
}

TEST_CASE("isorhythm: accents form a third independent cycle; rotations shift the start") {
    auto sc = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4", "velocity": [50, 110],
        "isorhythm": { "color": [0, 1, 2, 3, 4, 5, 6], "talea": [1, 1, 1], "accents": "x..x.", "colorRotation": 2, "taleaRotation": 0 } })"));
    auto n = notes(sc, kBar * 8)[0];
    REQUIRE(n.size() >= 35);
    const char* acc = "x..x.";
    for (std::size_t k = 0; k < 35; ++k) {
        CHECK_EQ(n[k].pitch, cMaj(static_cast<int>((k + 2) % 7)));
        if (acc[k % 5] == 'x') CHECK(n[k].vel >= 100); else CHECK(n[k].vel <= 60);
    }
    auto r = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4",
        "isorhythm": { "color": [0], "talea": [3, 1], "taleaRotation": 1 } })"));
    auto t = notes(r, kBar * 2)[0];
    REQUIRE(t.size() >= 4);
    CHECK_EQ(t[1].on - t[0].on, k8);       // rotated: the 1 comes first
    CHECK_EQ(t[2].on - t[1].on, 3 * k8);
}

TEST_CASE("isorhythm: graded accent cycles") {
    auto sc = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4",
        "isorhythm": { "color": [0, 1, 2], "talea": [1, "r1", 1, 1], "accents": [100, 60, 75, 60, 85] } })"));
    auto n = notes(sc, kBar * 6)[0];
    REQUIRE(n.size() >= 15);
    const int lv[5] = {100, 60, 75, 60, 85};
    for (std::size_t k = 0; k < 15; ++k) CHECK_EQ(n[k].vel, lv[k % 5]);
    std::string err;
    CHECK(!prepares(one(R"({ "id": "i", "engine": "isorhythm", "isorhythm": { "color": [0], "talea": [1], "accents": [0, 200] } })"), &err));
}

TEST_CASE("isorhythm: euclidean talea, generated color and borrowed layers") {
    auto sc = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/16", "register": "C4",
        "isorhythm": { "color": [0, 4], "talea": { "euclid": [3, 8] } } })"));
    auto n = notes(sc, kBar * 2)[0];
    REQUIRE(n.size() == 12);
    std::set<MusicalTime> on; for (auto& x : n) on.insert(x.on % (8 * k16));
    CHECK(on.size() == 3);                 // three onsets per 8 sixteenths
    // color from another voice's pitches, talea from a third voice's rhythm
    auto b = parse(one(R"(
        { "id": "p", "engine": "steps", "step": "1/8", "register": "C4", "pattern": { "pitch": [4, 3, 2], "rhythm": "xxx" }, "mute": true },
        { "id": "r", "engine": "steps", "step": "1/8", "register": "C4", "pattern": { "pitch": [0], "rhythm": "x.xx" }, "mute": true, "channel": 2 },
        { "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4", "channel": 3,
          "isorhythm": { "color": { "from": "p" }, "talea": { "from": "r" } } })"));
    auto all = notes(b, kBar * 2);
    auto& i = all[2];
    REQUIRE(i.size() >= 6);
    CHECK(pitches(i, 6) == v_({cMaj(4), cMaj(3), cMaj(2), cMaj(4), cMaj(3), cMaj(2)}));
    CHECK_EQ(i[1].on - i[0].on, 2 * k8);
    CHECK_EQ(i[2].on - i[1].on, k8);
    CHECK_EQ(i[3].on - i[2].on, k8);
    std::string err;
    CHECK(!prepares(one(R"({ "id": "i", "engine": "isorhythm", "isorhythm": { "color": { "from": "nobody" }, "talea": [1] } })"), &err));
}

TEST_CASE("isorhythm: rhythmic augmentation scales the whole voice") {
    auto sc = parse(one(R"({ "id": "i", "engine": "isorhythm", "step": "1/8", "register": "C4",
        "isorhythm": { "color": [0, 2], "talea": [1, 2], "scale": [2, 1] } })"));
    auto n = notes(sc, kBar * 4)[0];
    REQUIRE(n.size() >= 4);
    CHECK_EQ(n[1].on - n[0].on, 2 * k8);
    CHECK_EQ(n[2].on - n[1].on, 4 * k8);
}

// =========================================================================== pendulum (§11)
static std::vector<int> pend(const char* cfg, std::size_t count, const char* step = "1/8") {
    auto sc = parse(one(std::string(R"({ "id": "p", "engine": "pendulum", "register": "C4", "range": ["C1", "C8"], "gate": 0.5, "step": ")") + step +
                        R"(", "pendulum": )" + cfg + " }"));
    auto n = notes(sc, kBar * 16)[0];
    std::vector<int> d;
    for (std::size_t i = 0; i < n.size() && i < count; ++i) {
        for (int k = -30; k <= 30; ++k) if (cMaj(k) == n[i].pitch) { d.push_back(k); break; }
    }
    return d;
}

TEST_CASE("pendulum: constant swing, sides, stride, start direction") {
    CHECK(pend(R"({ "center": 0, "amplitude": 2 })", 9) == v_({0, 1, 2, 1, 0, -1, -2, -1, 0}));
    CHECK(pend(R"({ "center": 0, "amplitude": 2, "start": "down" })", 9) == v_({0, -1, -2, -1, 0, 1, 2, 1, 0}));
    CHECK(pend(R"({ "center": 0, "amplitude": 2, "side": "above" })", 9) == v_({0, 1, 2, 1, 0, 1, 2, 1, 0}));
    CHECK(pend(R"({ "center": 0, "amplitude": 2, "side": "below" })", 9) == v_({0, -1, -2, -1, 0, -1, -2, -1, 0}));
    CHECK(pend(R"({ "center": 0, "amplitude": 4, "stride": 2 })", 9) == v_({0, 2, 4, 2, 0, -2, -4, -2, 0}));
    CHECK(pend(R"({ "center": 2, "amplitude": 1 })", 5) == v_({2, 3, 2, 1, 2}));
}

TEST_CASE("pendulum: holds at the centre and at the extremes") {
    CHECK(pend(R"({ "center": 0, "amplitude": 2, "holdCenter": 1 })", 12) == v_({0, 0, 1, 2, 1, 0, 0, -1, -2, -1, 0, 0}));
    CHECK(pend(R"({ "center": 0, "amplitude": 2, "repeatExtremes": 1 })", 11) == v_({0, 1, 2, 2, 1, 0, -1, -2, -2, -1, 0}));
}

TEST_CASE("pendulum: amplitude envelopes") {
    // expand by one each swing, back to the start after the maximum
    CHECK(pend(R"({ "center": 0, "amplitude": 1, "envelope": "expand", "max": 3, "swing": "half" })", 19) ==
          v_({0, 1, 0, -1, -2, -1, 0, 1, 2, 3, 2, 1, 0, -1, 0, 1, 2, 1, 0}));
    // contract, holding at the minimum
    CHECK(pend(R"({ "center": 0, "amplitude": 3, "envelope": "contract", "min": 1, "restart": false, "swing": "half" })", 16) ==
          v_({0, 1, 2, 3, 2, 1, 0, -1, -2, -1, 0, 1, 0, -1, 0, 1}));
    // breathe between min and max
    auto b = pend(R"({ "center": 0, "amplitude": 1, "envelope": "breathe", "min": 1, "max": 2, "swing": "half" })", 13);
    CHECK(b == v_({0, 1, 0, -1, -2, -1, 0, 1, 0, -1, -2, -1, 0}));
    // damped: 4 → 2 → 1 → (½ < min 1) back to 4
    auto d = pend(R"({ "center": 0, "amplitude": 4, "envelope": "damped", "damping": 0.5, "min": 1, "swing": "half" })", 19);
    CHECK(d == v_({0, 1, 2, 3, 4, 3, 2, 1, 0, -1, -2, -1, 0, 1, 0, -1, -2, -3, -4}));
}

TEST_CASE("pendulum: by default the envelope and the centre move once per full period") {
    // amplitude 1 → 2 after one full period (centre, up, centre, down, centre)
    CHECK(pend(R"({ "center": 0, "amplitude": 1, "envelope": "expand", "max": 2 })", 13) == v_({0, 1, 0, -1, 0, 1, 2, 1, 0, -1, -2, -1, 0}));
    CHECK(pend(R"({ "center": 0, "amplitude": 1, "centerMotion": { "every": 1, "step": 3 } })", 9) == v_({0, 1, 0, -1, 3, 4, 3, 2, 6}));
    // one-sided: each excursion is a full period
    CHECK(pend(R"({ "center": 0, "amplitude": 1, "side": "above", "envelope": "expand", "max": 2 })", 7) == v_({0, 1, 0, 1, 2, 1, 0}));
}

TEST_CASE("pendulum: the turning points move in to stay inside the voice's range") {
    auto sc = parse(one(R"({ "id": "p", "engine": "pendulum", "register": "C4", "range": ["A3", "F4"], "step": "1/8",
        "pendulum": { "center": 0, "amplitude": 5 } })"));
    auto n = notes(sc, kBar * 4)[0];
    REQUIRE(n.size() >= 12);
    std::vector<int> d;
    for (std::size_t i = 0; i < 12; ++i) for (int k = -10; k <= 10; ++k) if (cMaj(k) == n[i].pitch) d.push_back(k);
    CHECK(d == v_({0, 1, 2, 3, 2, 1, 0, -1, -2, -1, 0, 1}));   // F4 above, A3 below
}

TEST_CASE("pendulum: the centre moves by step or along a path") {
    CHECK(pend(R"({ "center": 0, "amplitude": 1, "centerMotion": { "every": 1, "step": 2 }, "swing": "half" })", 9) == v_({0, 1, 2, 1, 4, 5, 6, 5, 8}));
    CHECK(pend(R"({ "center": 0, "amplitude": 1, "centerMotion": { "every": 2, "path": [0, 4] }, "swing": "half" })", 9) == v_({0, 1, 0, -1, 4, 5, 4, 3, 0}));
}

TEST_CASE("pendulum: physical timing lingers at the extremes") {
    auto sc = parse(one(R"({ "id": "p", "engine": "pendulum", "register": "C4", "step": "1/16",
        "pendulum": { "center": 0, "amplitude": 2, "timing": "pendulum", "slowest": 3 } })"));
    auto n = notes(sc, kBar * 2)[0];
    REQUIRE(n.size() >= 6);
    // positions 0 1 2 1 0 −1: duration 1 + 2·pos²/4 sixteenths (integer) → 1 1 3 1 1 1
    CHECK_EQ(n[1].on - n[0].on, k16);
    CHECK_EQ(n[2].on - n[1].on, k16);
    CHECK_EQ(n[3].on - n[2].on, 3 * k16);
    CHECK_EQ(n[4].on - n[3].on, k16);
}

// =========================================================================== additive (§12)
// Groups of notes per phrase pass: a pass ends when the rhythm wraps (at a rest or the next phrase start).
static std::vector<std::string> stages(const char* cfg, int bars = 16, const char* step = "1/8") {
    auto sc = parse(one(std::string(R"({ "id": "a", "engine": "additive", "register": "C4", "gate": 0.5, "step": ")") + step +
                        R"(", "additive": )" + cfg + " }"));
    auto n = notes(sc, kBar * bars)[0];
    std::vector<std::string> out;
    std::string cur;
    const char* names = "CDEFGAB";
    for (std::size_t i = 0; i < n.size(); ++i) {
        int d = 0; for (int k = -14; k <= 14; ++k) if (cMaj(k) == n[i].pitch) d = k;
        cur += names[((d % 7) + 7) % 7];
    }
    out.push_back(cur);
    return out;
}

TEST_CASE("additive: expand adds one element per pass, in the chosen order") {
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1 })")[0].substr(0, 14) == "CCECEGCEGACEGA");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "order": "end" })")[0].substr(0, 14) == "AGAEGACEGACEGA");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "order": [2, 0, 3, 1] })")[0].substr(0, 10) == "GCGCGACEGA");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5, 1], "repeats": 1, "order": "center" })")[0].substr(0, 1) == "G");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 2 })")[0].substr(0, 12) == "CCCECECEGCEG");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "minimum": 2 })")[0].substr(0, 9) == "CECEGCEGA");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "perStage": 2 })")[0].substr(0, 8) == "CCEGCEGA");
}

TEST_CASE("additive: subtraction, two-way processes and looping") {
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "process": "subtract" })")[0].substr(0, 12) == "CEGACEGCECCC");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "process": "subtract", "subtractOrder": "same" })")[0].substr(0, 12) == "CEGAEGAGAAAA");
    CHECK(stages(R"({ "phrase": [0, 2, 4, 5], "repeats": 1, "process": "add-subtract" })")[0].substr(0, 18) == "CCECEGCEGACEGCECCC");
    CHECK(stages(R"({ "phrase": [0, 2, 4], "repeats": 1, "process": "subtract-add" })")[0].substr(0, 14) == "CEGCECCECEGCEG");
    CHECK(stages(R"({ "phrase": [0, 2, 4], "repeats": 1, "loop": true })")[0].substr(0, 13) == "CCECEGCCECEGC");
    CHECK(stages(R"({ "phrase": [0, 2, 4], "repeats": 1, "process": "add-subtract", "loop": true })")[0].substr(0, 16) == "CCECEGCECCECEGCE");
}

TEST_CASE("additive: reveal keeps the frame; extend repeats; fill copies into rests") {
    // reveal: the phrase keeps its length, silent elements are rests
    auto sc = parse(one(R"({ "id": "a", "engine": "additive", "step": "1/8", "register": "C4",
        "additive": { "phrase": [0, 2, 4, 5], "mode": "reveal", "repeats": 1 } })"));
    auto n = notes(sc, kBar * 4)[0];
    REQUIRE(n.size() >= 6);
    CHECK_EQ(n[0].on, 0); CHECK_EQ(n[1].on, 4 * k8); CHECK_EQ(n[2].on, 5 * k8); CHECK_EQ(n[3].on, 8 * k8);
    CHECK_EQ(n[4].on, 9 * k8); CHECK_EQ(n[5].on, 10 * k8);
    CHECK(stages(R"({ "phrase": [0, 2, 4], "mode": "extend", "maxRepeat": 2, "repeats": 1 })")[0].substr(0, 22) == "CEGCCEGCCEEGCCEEGGCCEE");
    CHECK(stages(R"({ "phrase": [0, null, 2, null], "mode": "fill", "repeats": 1 })")[0].substr(0, 9) == "CECCECCEE");
}

TEST_CASE("additive: durations, random and probabilistic orders are seeded and nested") {
    auto sc = parse(one(R"({ "id": "a", "engine": "additive", "step": "1/8", "register": "C4",
        "additive": { "phrase": [0, 2], "durations": [2, 1], "minimum": 2 } })"));
    auto n = notes(sc, kBar * 2)[0];
    REQUIRE(n.size() >= 3);
    CHECK_EQ(n[1].on - n[0].on, 2 * k8); CHECK_EQ(n[2].on - n[1].on, k8);
    const char* rnd = R"({ "phrase": [0, 1, 2, 3, 4, 5, 6], "repeats": 1, "order": "random" })";
    std::string s = stages(rnd, 24)[0];
    CHECK(s == stages(rnd, 24)[0]);
    // passes have lengths 1..7 and each contains the previous one's notes
    std::size_t at = 0; std::set<char> prev;
    for (std::size_t len = 1; len <= 7; ++len) {
        REQUIRE(at + len <= s.size());
        std::set<char> cur(s.begin() + static_cast<long>(at), s.begin() + static_cast<long>(at + len));
        CHECK(cur.size() == len);
        CHECK(std::includes(cur.begin(), cur.end(), prev.begin(), prev.end()));
        prev = cur; at += len;
    }
    std::string p = stages(R"({ "phrase": [0, 1, 2, 3, 4, 5, 6], "repeats": 1, "order": "probability", "probability": 0.3 })", 24)[0];
    CHECK(p.size() > 7);
}

// =========================================================================== canon (§15)
static std::string canonScene(const std::string& canon, const char* src = R"([0, 1, 2, 4])") {
    return one(std::string(R"(
        { "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "range": ["C2", "C7"], "gate": 0.5, "pattern": { "pitch": )") + src + R"(, "rhythm": "xxxx" } },
        { "id": "c", "engine": "canon", "register": "C4", "range": ["C2", "C7"], "channel": 2, "canon": )" + canon + " }");
}

TEST_CASE("canon: exact, transposed, octave and diatonic-interval imitation at a delay") {
    auto check = [](const char* cfg, std::vector<int> expect, MusicalTime delay) {
        auto all = notes(parse(canonScene(cfg)), kBar * 3);
        auto& s = all[0]; auto& c = all[1];
        REQUIRE(c.size() >= 4);
        for (std::size_t i = 0; i < 4; ++i) {
            CHECK_EQ(c[i].pitch, expect[i]);
            CHECK_EQ(c[i].on, s[i].on + delay);
            CHECK_EQ(c[i].off - c[i].on, s[i].off - s[i].on);
        }
    };
    check(R"({ "source": "s", "delay": "1 bars" })", {60, 62, 64, 67}, kBar);
    check(R"({ "source": "s", "delay": "1 beats", "transpose": 7 })", {67, 69, 71, 74}, kQuarter);
    check(R"({ "source": "s", "delay": "1/8", "octave": -1 })", {48, 50, 52, 55}, k8);
    check(R"({ "source": "s", "delay": "2 beats", "interval": 2 })", {64, 65, 67, 71}, 2 * kQuarter);
    check(R"({ "source": "s", "delay": "0" })", {60, 62, 64, 67}, 0);
}

TEST_CASE("canon: follows the leader's played timing by default (swing included); logical timing on request") {
    auto run = [](const char* timing) {
        std::string t = std::string(R"(
            { "id": "s", "engine": "steps", "step": "1/8", "register": "C4", "swing": 0.67, "gate": 0.4, "pattern": { "pitch": [0, 1, 2, 3], "rhythm": "xxxx" } },
            { "id": "c", "engine": "canon", "channel": 2, "canon": { "source": "s", "delay": "1 bars")") + timing + " } }";
        return notes(parse(one(t)), kBar * 3);
    };
    auto perf = run("");
    REQUIRE(perf[1].size() >= 4);
    CHECK(perf[0][1].on != k8);                                    // the leader swings
    for (std::size_t i = 0; i < 4; ++i) CHECK_EQ(perf[1][i].on, perf[0][i].on + kBar);
    auto logi = run(R"(, "timing": "logical")");
    REQUIRE(logi[1].size() >= 4);
    for (std::size_t i = 0; i < 4; ++i) CHECK_EQ(logi[1][i].on, static_cast<MusicalTime>(i) * k8 + kBar);
}

TEST_CASE("canon: chromatic and diatonic inversion about an axis") {
    auto c1 = notes(parse(canonScene(R"({ "source": "s", "delay": "1 bars", "inversion": "chromatic", "axis": "C4" })")), kBar * 3)[1];
    CHECK(pitches(c1, 4) == v_({60, 58, 56, 53}));
    auto c2 = notes(parse(canonScene(R"({ "source": "s", "delay": "1 bars", "inversion": "diatonic", "axis": "C4" })")), kBar * 3)[1];
    CHECK(pitches(c2, 4) == v_({60, 59, 57, 53}));
    auto c3 = notes(parse(canonScene(R"({ "source": "s", "delay": "1 bars", "inversion": "diatonic", "axis": "E4" })")), kBar * 3)[1];
    CHECK(pitches(c3, 4) == v_({67, 65, 64, 60}));
    // spot checks of the pitch functions
    HarmonicContext ctx = makeContext(0, "major");
    CHECK_EQ(diatonicShift(61, 1, ctx, 60), 63);     // C# up a step → D#: the chromatic remainder rides along
    CHECK_EQ(diatonicMirror(61, 60, ctx, 60), 59);   // C# mirrors to B (raised ↔ lowered)
}

TEST_CASE("canon: event offset, partial imitation and probability") {
    auto o = notes(parse(canonScene(R"({ "source": "s", "delay": "1 bars", "eventOffset": 1 })")), kBar * 3);
    // the canon note at source event k (k ≥ 1) has the pitch of source event k−1
    REQUIRE(o[1].size() >= 3);
    CHECK_EQ(o[1][0].on, o[0][1].on + kBar);
    CHECK(pitches(o[1], 3) == v_({60, 62, 64}));
    auto p = notes(parse(canonScene(R"({ "source": "s", "delay": "1 bars", "partial": "x.x" })")), kBar * 4);
    REQUIRE(p[1].size() >= 4);
    for (std::size_t i = 0; i < 4; ++i) CHECK_EQ(p[1][i].on, p[0][(i / 2) * 3 + (i % 2) * 2].on + kBar);
    auto z = notes(parse(canonScene(R"({ "source": "s", "delay": "1 bars", "probability": 0 })")), kBar * 4);
    CHECK(z[1].empty());
    auto h = parse(canonScene(R"({ "source": "s", "delay": "1 bars", "probability": 0.5 })"));
    auto h1 = notes(h, kBar * 40)[1], h2 = notes(h, kBar * 40)[1];
    CHECK(h1.size() > 40 && h1.size() < 120);   // of 156 candidates
    CHECK(pitches(h1) == pitches(h2));
}

TEST_CASE("canon: register handling for imitation out of range") {
    auto keep = notes(parse(one(R"(
        { "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "pattern": { "pitch": [0, 4], "rhythm": "xx" } },
        { "id": "c", "engine": "canon", "range": ["C4", "C5"], "channel": 2, "canon": { "source": "s", "delay": "1 beats", "transpose": 12 } })")), kBar)[1];
    CHECK(pitches(keep, 2) == v_({72, 79}));
    auto fold = notes(parse(one(R"(
        { "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "pattern": { "pitch": [0, 4], "rhythm": "xx" } },
        { "id": "c", "engine": "canon", "range": ["C4", "C5"], "channel": 2, "canon": { "source": "s", "delay": "1 beats", "transpose": 12, "register": "fold" } })")), kBar)[1];
    CHECK(pitches(fold, 2) == v_({72, 67}));
    auto rest = notes(parse(one(R"(
        { "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "pattern": { "pitch": [0, 4], "rhythm": "xx" } },
        { "id": "c", "engine": "canon", "range": ["C4", "C5"], "channel": 2, "canon": { "source": "s", "delay": "1 beats", "transpose": 12, "register": "rest" } })")), kBar)[1];
    CHECK(pitches(rest, 2) == v_({72, 72}));
}

TEST_CASE("canon: several followers, chains, and the lineage limit") {
    std::string s = R"({ "tempo": 120, "voices": [
        { "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "pattern": { "pitch": [0], "rhythm": "x..." } })";
    for (int i = 1; i <= 10; ++i)
        s += ", { \"id\": \"c" + std::to_string(i) + "\", \"engine\": \"canon\", \"channel\": " + std::to_string(i % 16 + 1) +
             ", \"canon\": { \"source\": \"" + (i == 1 ? std::string("s") : "c" + std::to_string(i - 1)) + "\", \"delay\": \"1/16\", \"transpose\": 1 } }";
    s += R"(, { "id": "x", "engine": "canon", "channel": 13, "canon": { "source": "s", "delay": "1/8", "transpose": -12 } } ] })";
    auto all = notes(parse(s), kBar * 2);
    for (int i = 1; i <= 8; ++i) {
        REQUIRE(!all[static_cast<std::size_t>(i)].empty());
        CHECK_EQ(all[static_cast<std::size_t>(i)][0].pitch, 60 + i);
        CHECK_EQ(all[static_cast<std::size_t>(i)][0].on, i * k16);
    }
    CHECK(all[9].empty());     // lineage 9 exceeds the limit of 8
    CHECK(all[10].empty());
    CHECK(pitches(all[11], 1) == v_({48}));
}

TEST_CASE("canon: delayed canons may form cycles; the lineage limit bounds them") {
    auto all = notes(parse(R"({ "voices": [
        { "id": "s", "engine": "steps", "step": "1/4", "register": "C4", "pattern": { "pitch": [0], "rhythm": "x" }, "length": 1 },
        { "id": "a", "engine": "canon", "channel": 2, "canon": { "source": "b", "delay": "1/4", "transpose": 1 } },
        { "id": "b", "engine": "canon", "channel": 3, "canon": { "source": "s", "delay": "1/4" } } ] })"), kBar * 2);
    CHECK(!all[1].empty());
    CHECK(!all[2].empty());
    std::string err;
    CHECK(!prepares(R"({ "voices": [
        { "id": "a", "engine": "canon", "canon": { "source": "b", "delay": "0" } },
        { "id": "b", "engine": "canon", "canon": { "source": "a", "delay": "0" } } ] })", &err));
}

TEST_CASE("canon: pattern mode — retrograde, inversion and augmentation of the whole phrase") {
    auto r = notes(parse(canonScene(R"({ "source": "s", "mode": "pattern", "retrograde": true })")), kBar * 2);
    CHECK(pitches(r[1], 8) == v_({67, 64, 62, 60, 67, 64, 62, 60}));
    CHECK_EQ(r[1][1].on, kQuarter);
    auto ri = notes(parse(canonScene(R"({ "source": "s", "mode": "pattern", "retrograde": true, "inversion": "chromatic", "axis": "C4" })")), kBar)[1];
    CHECK(pitches(ri, 4) == v_({53, 56, 58, 60}));
    auto aug = notes(parse(canonScene(R"({ "source": "s", "mode": "pattern", "scale": [2, 1], "delay": "1 bars" })")), kBar * 4);
    REQUIRE(aug[1].size() >= 4);
    CHECK_EQ(aug[1][0].on, kBar);
    CHECK_EQ(aug[1][1].on - aug[1][0].on, 2 * kQuarter);
    CHECK(pitches(aug[1], 4) == v_({60, 62, 64, 67}));
    auto dim = notes(parse(canonScene(R"({ "source": "s", "mode": "pattern", "scale": [1, 2] })")), kBar)[1];
    REQUIRE(dim.size() >= 8);
    CHECK_EQ(dim[1].on - dim[0].on, k8);
    std::string err;
    CHECK(!prepares(canonScene(R"({ "source": "s", "retrograde": true })"), &err));   // events mode cannot look ahead
    CHECK(err.find("pattern") != std::string::npos);
}

TEST_CASE("canon: save/resume with imitations still pending") {
    auto sc = parse(canonScene(R"({ "source": "s", "delay": "3 beats", "probability": 0.7, "interval": -2 })"));
    CHECK(resumeMatches(sc, kBar * 5 + kQuarter / 3, kBar * 20));
    auto pc = parse(canonScene(R"({ "source": "s", "mode": "pattern", "retrograde": true, "scale": [3, 2] })"));
    CHECK(resumeMatches(pc, kBar * 5 + 7 * kTick, kBar * 20));
}

// =========================================================================== phasing (§17)
static std::string phaseScene(const char* phasing) {
    return one(std::string(R"(
        { "id": "a", "engine": "steps", "step": "1/16", "register": "C4", "range": ["C2", "C7"], "gate": 0.5,
          "pattern": { "pitch": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11], "rhythm": "xxxxxxxxxxxx" } },
        { "id": "b", "copyOf": "a", "channel": 2, "phasing": )") + phasing + " }");
}
// Index of each note within the 12-note pattern.
static std::vector<int> idx(const std::vector<Note>& v) {
    std::vector<int> o;
    for (auto& n : v) for (int k = 0; k < 12; ++k) if (cMaj(k) == n.pitch) { o.push_back(k); break; }
    return o;
}
// b's lead over a (in pattern steps, mod 12) at each of a's onsets where b also sounds.
static std::vector<int> leads(const std::vector<std::vector<Note>>& all, MusicalTime from, MusicalTime to) {
    std::vector<int> o;
    auto ia = idx(all[0]), ib = idx(all[1]);
    for (std::size_t i = 0; i < all[0].size(); ++i) {
        if (all[0][i].on < from || all[0][i].on >= to) continue;
        for (std::size_t j = 0; j < all[1].size(); ++j)
            if (all[1][j].on == all[0][i].on) { o.push_back(((ib[j] - ia[i]) % 12 + 12) % 12); break; }
    }
    return o;
}
static bool allEq(const std::vector<int>& v, int x) { return !v.empty() && std::all_of(v.begin(), v.end(), [&](int y) { return y == x; }); }

TEST_CASE("phasing: discrete shifts, holds, and the four endings") {
    auto all = notes(parse(phaseScene(R"({ "mode": "discrete", "start": "1 bars", "hold": "1 bars", "transitions": 3 })")), kBar * 7);
    CHECK(allEq(leads(all, 0, kBar), 0));
    CHECK(allEq(leads(all, kBar, 2 * kBar), 1));
    CHECK(allEq(leads(all, 2 * kBar, 3 * kBar), 2));
    CHECK(allEq(leads(all, 3 * kBar, 7 * kBar), 3));       // stabilize
    auto ret = notes(parse(phaseScene(R"({ "mode": "discrete", "start": "1 bars", "hold": "1 bars", "transitions": 2, "after": "return" })")), kBar * 8);
    CHECK(allEq(leads(ret, kBar, 2 * kBar), 1));
    CHECK(allEq(leads(ret, 2 * kBar, 3 * kBar), 2));
    CHECK(allEq(leads(ret, 3 * kBar, 4 * kBar), 1));
    CHECK(allEq(leads(ret, 4 * kBar, 8 * kBar), 0));
    auto cyc = notes(parse(phaseScene(R"({ "mode": "discrete", "start": "1 bars", "hold": "1 bars", "transitions": 1, "after": "cycle" })")), kBar * 6);
    CHECK(allEq(leads(cyc, kBar, 2 * kBar), 1));
    CHECK(allEq(leads(cyc, 2 * kBar, 3 * kBar), 0));
    CHECK(allEq(leads(cyc, 3 * kBar, 4 * kBar), 1));
    auto con = notes(parse(phaseScene(R"({ "mode": "discrete", "start": "0", "hold": "1 bars", "after": "continue" })")), kBar * 14);
    for (int b = 0; b < 14; ++b) CHECK(allEq(leads(con, b * kBar, (b + 1) * kBar), (b + 1) % 12));
    auto beh = notes(parse(phaseScene(R"({ "mode": "discrete", "start": "1 bars", "hold": "1 bars", "direction": "behind", "shift": 2, "transitions": 1 })")), kBar * 3);
    CHECK(allEq(leads(beh, kBar, 3 * kBar), 10));
    auto off = notes(parse(phaseScene(R"({ "mode": "discrete", "offset": 5, "start": "100 bars", "hold": "1 bars" })")), kBar);
    CHECK(allEq(leads(off, 0, kBar), 5));
}

TEST_CASE("phasing: continuous drift is exact and lands on the grid") {
    auto all = notes(parse(phaseScene(R"({ "mode": "continuous", "start": "1 bars", "transition": "2 bars", "transitions": 2, "hold": "1 bars" })")), kBar * 8);
    CHECK(allEq(leads(all, 0, kBar), 0));
    CHECK(allEq(leads(all, 3 * kBar, 4 * kBar), 1));          // first drift over bars 2–3, then a hold
    CHECK(allEq(leads(all, 6 * kBar, 8 * kBar), 2));
    // during the drift the onsets differ from A's grid, and B plays exactly one extra note
    std::size_t na = 0, nb = 0;
    for (auto& n : all[0]) na += n.on >= kBar && n.on < 3 * kBar;
    for (auto& n : all[1]) nb += n.on >= kBar && n.on < 3 * kBar;
    CHECK_EQ(nb, na + 1);
    CHECK(leads(all, kBar + k16, 3 * kBar - k16).size() < 4);
    auto back = notes(parse(phaseScene(R"({ "mode": "continuous", "start": "0", "transition": "1 bars", "transitions": 1, "after": "return", "hold": "1 bars" })")), kBar * 5);
    CHECK(allEq(leads(back, kBar, 2 * kBar), 1));
    CHECK(allEq(leads(back, 3 * kBar, 5 * kBar), 0));
}

TEST_CASE("phasing: smooth drift eases in and out and still lands exactly") {
    for (const char* dir : {"ahead", "behind"}) {
        std::string ph = std::string(R"({ "mode": "continuous", "curve": "smooth", "start": "1 bars", "transition": "4 bars", "hold": "2 bars", "transitions": 2, "direction": ")") + dir + R"(" })";
        auto all = notes(parse(phaseScene(ph.c_str())), kBar * 13);
        const int one = std::string(dir) == "ahead" ? 1 : 11, two = std::string(dir) == "ahead" ? 2 : 10;
        CHECK(allEq(leads(all, 0, kBar), 0));
        CHECK(allEq(leads(all, 5 * kBar, 7 * kBar), one));
        CHECK(allEq(leads(all, 11 * kBar, 13 * kBar), two));
        // the inter-onset gap changes gradually: small near the ends of the transition, largest in the middle
        auto& b = all[1];
        MusicalTime first = 0, mid = 0;
        for (std::size_t i = 1; i < b.size(); ++i) {
            if (!first && b[i - 1].on >= kBar) first = b[i].on - b[i - 1].on;
            if (!mid && b[i - 1].on >= 3 * kBar) mid = b[i].on - b[i - 1].on;
        }
        const MusicalTime dev1 = first > k16 ? first - k16 : k16 - first, dev2 = mid > k16 ? mid - k16 : k16 - mid;
        CHECK(dev1 * 10 < dev2);
    }
    auto sc = parse(phaseScene(R"({ "mode": "continuous", "curve": "smooth", "start": "1 bars", "transition": "4 bars", "transitions": 3, "hold": "1 bars" })"));
    CHECK(resumeMatches(sc, kBar * 2 + kQuarter + 3 * kTick, kBar * 20));
    std::string err;
    CHECK(!prepares(phaseScene(R"({ "mode": "continuous", "curve": "smooth", "direction": "behind", "transition": "1/8" })"), &err));
}

TEST_CASE("phasing: copies share the source's material but never its phasing; save/resume mid-drift") {
    auto sc = parse(phaseScene(R"({ "mode": "continuous", "start": "0", "transition": "3 bars", "transitions": 1 })"));
    REQUIRE(sc.voices.size() == 2);
    CHECK(sc.voices[0].phasing.mode == PhasingConfig::Mode::None);
    CHECK(sc.voices[1].phasing.mode == PhasingConfig::Mode::Continuous);
    auto sc3 = parse(one(R"(
        { "id": "a", "engine": "steps", "step": "1/16", "pattern": { "pitch": [0, 1], "rhythm": "xx" }, "phasing": { "mode": "discrete", "hold": "1 bars" } },
        { "id": "b", "copyOf": "a", "channel": 2 })"));
    REQUIRE(sc3.voices.size() == 2);
    CHECK(sc3.voices[1].phasing.mode == PhasingConfig::Mode::None);
    CHECK(resumeMatches(sc, kBar + kQuarter + 5 * kTick, kBar * 8));
    auto d = parse(phaseScene(R"({ "mode": "discrete", "start": "1 bars", "hold": "3 beats", "after": "cycle", "transitions": 4 })"));
    CHECK(resumeMatches(d, kBar * 3 + kTick, kBar * 16));
    std::string err;
    CHECK(!prepares(phaseScene(R"({ "mode": "discrete" })"), &err));                         // needs a hold
    CHECK(!prepares(phaseScene(R"({ "mode": "continuous", "transition": "0" })"), &err));   // needs a transition
}

// =========================================================================== save/resume, the rest
TEST_CASE("phase 2: pendulum, additive and isorhythm survive save/resume") {
    CHECK(resumeMatches(parse(one(R"({ "id": "p", "engine": "pendulum", "register": "C4", "step": "1/8",
        "pendulum": { "center": 0, "amplitude": 3, "envelope": "breathe", "min": 1, "max": 5, "holdCenter": 1, "timing": "pendulum",
                      "centerMotion": { "every": 3, "path": [0, 2, -1] } } })")), kBar * 3 + 11 * kTick, kBar * 20));
    CHECK(resumeMatches(parse(one(R"({ "id": "a", "engine": "additive", "register": "C4", "step": "1/8",
        "additive": { "phrase": [0, 2, null, 4, 5, 1], "order": "probability", "probability": 0.4, "process": "add-subtract", "loop": true, "repeats": [1, 2] } })")),
        kBar * 4 + 3 * kTick, kBar * 24));
    CHECK(resumeMatches(parse(one(R"({ "id": "i", "engine": "isorhythm", "register": "C4", "step": "1/16",
        "isorhythm": { "color": { "generate": 7 }, "talea": { "euclid": [5, 13] }, "accents": "x.." } })")), kBar * 2 + kTick, kBar * 12));
}
