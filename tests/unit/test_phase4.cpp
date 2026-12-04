// Phase 4: performance (humanisation, ratchets).
#include <algorithm>
#include <cmath>
#include <map>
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
constexpr MusicalTime kBar = kQuarter * 4;
constexpr MusicalTime kEighth = kQuarter / 2;

struct Note { MusicalTime on; int ch, pitch, vel; };
// Note-ons, with the engine's output latency removed (as the platform layer does).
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
std::vector<int> pitches(const std::vector<Note>& n, int ch = -1) {
    std::vector<int> p;
    for (const auto& x : n) if (ch < 0 || x.ch == ch) p.push_back(x.pitch);
    return p;
}
std::string melody(const std::string& extra, const char* rhythm = "x", const char* step = "1/8") {
    return std::string(R"({ "seed": 5, "tempo": 120, "voices": [ { "id": "m", "engine": "steps", "step": ")") + step +
           R"(", "register": "C4", "range": ["C3", "C6"], "steps": { "pitchLength": 7 }, "pattern": { "rhythm": ")" + rhythm + R"(" })" +
           extra + " } ] }";
}
bool resumeMatches(const std::string& text, MusicalTime mid, MusicalTime end) {
    SceneConfig sc = parse(text);
    Engine a; std::string err;
    if (!a.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return false; }
    renderRange(a, mid);
    Json st = saveRuntimeState(a), re;
    if (!Json::parse(st.dump(), re, &err)) return false;
    auto tail = renderRange(a, end);
    Engine b;
    if (!b.prepare(sc, &err) || !loadRuntimeState(b, re, &err)) { std::printf("  resume: %s\n", err.c_str()); return false; }
    return !tail.empty() && tail == renderRange(b, end);
}

} // namespace

// =========================================================================== humanisation
TEST_CASE("humanise: timing stays within its range either way, around the grid, and the pitches are untouched") {
    const auto plain = notesOf(melody(""), 32);
    Engine e;
    const auto human = notesOf(melody(R"(, "humanize": { "timing": 20, "velocity": 10, "gate": 0.3 })"), 32, &e);
    REQUIRE(plain.size() == human.size());
    CHECK(pitches(plain) == pitches(human));
    // 20 ms at 120 bpm = 0.04 of a beat
    const MusicalTime lim = static_cast<MusicalTime>(0.04 * static_cast<double>(kQuarter) + 0.5);
    CHECK_EQ(e.outputLatency(), lim);
    int early = 0, late = 0, velMoved = 0;
    bool inRange = true, velInRange = true;
    for (std::size_t i = 0; i < plain.size(); ++i) {
        const MusicalTime d = human[i].on - plain[i].on;
        inRange &= std::llabs(d) <= lim;
        early += d < 0; late += d > 0;
        velInRange &= std::abs(human[i].vel - plain[i].vel) <= 10;
        velMoved += human[i].vel != plain[i].vel;
    }
    CHECK(inRange);
    CHECK(velInRange);
    CHECK(early > static_cast<int>(plain.size()) / 4);
    CHECK(late > static_cast<int>(plain.size()) / 4);
    CHECK(velMoved > static_cast<int>(plain.size()) / 2);
}

TEST_CASE("humanise: without it there is no output latency, and the output is exactly as before") {
    Engine e;
    notesOf(melody(R"(, "humanize": { "velocity": 8 })"), 1, &e);
    CHECK_EQ(e.outputLatency(), 0);     // velocity alone needs no latency
    Engine f;
    notesOf(melody(""), 1, &f);
    CHECK_EQ(f.outputLatency(), 0);
}

TEST_CASE("humanise: drift makes the timing wander slowly instead of jumping note to note") {
    auto jitter = [](double drift) {
        const auto plain = notesOf(melody(""), 64);
        const auto h = notesOf(melody(R"(, "humanize": { "timing": 30, "drift": )" + std::to_string(drift) + " }"), 64);
        double jump = 0;
        for (std::size_t i = 1; i < h.size(); ++i)
            jump += std::fabs(static_cast<double>((h[i].on - plain[i].on) - (h[i - 1].on - plain[i - 1].on)));
        return jump / static_cast<double>(h.size() - 1);
    };
    const double white = jitter(0.0), walk = jitter(1.0);
    std::printf("  mean change between neighbours: independent %.0f, drift %.0f ticks\n", white, walk);
    CHECK(walk < white * 0.5);
}

TEST_CASE("humanise: a follower by ear plays with the humanised timing of its source") {
    const std::string text = R"({ "seed": 9, "tempo": 100, "voices": [
        { "id": "m", "engine": "steps", "step": "1/8", "register": "C4", "pattern": { "rhythm": "x" }, "humanize": { "timing": 15 } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "range": ["C3","C6"], "tintinnabuli": { "source": "m", "positions": [1], "triad": "major" } } ] })";
    const auto n = notesOf(text, 8);
    std::map<MusicalTime, int> onsets;
    for (const auto& x : n) onsets[x.on] |= 1 << x.ch;
    int both = 0, offGrid = 0;
    for (auto& [t, mask] : onsets) { both += mask == 3; offGrid += t % kEighth != 0; }
    CHECK(both == static_cast<int>(onsets.size()));
    CHECK(offGrid > static_cast<int>(onsets.size()) / 2);
}

TEST_CASE("humanise: a transformer can humanise itself") {
    const std::string text = R"({ "seed": 9, "tempo": 100, "voices": [
        { "id": "m", "engine": "steps", "step": "1/8", "register": "C4", "pattern": { "rhythm": "x" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "range": ["C3","C6"], "humanize": { "timing": 10 },
          "tintinnabuli": { "source": "m", "positions": [1], "triad": "major" } } ] })";
    const auto n = notesOf(text, 8);
    int mOff = 0, tOff = 0;
    for (const auto& x : n) (x.ch == 0 ? mOff : tOff) += x.on % kEighth != 0;
    CHECK_EQ(mOff, 0);
    CHECK(tOff > 20);
}

// =========================================================================== ratchets
TEST_CASE("ratchet: a digit in a rhythm repeats the trigger evenly within its step") {
    const auto n = notesOf(melody("", "3...", "1/4"), 2);
    // a bar of four quarter steps, the first ratcheted three times: three notes per bar, a third of a beat apart
    REQUIRE(n.size() == 6u);
    CHECK_EQ(n[0].on, 0);
    CHECK_EQ(n[1].on, kQuarter / 3);
    CHECK_EQ(n[2].on, kQuarter * 2 / 3);
    CHECK_EQ(n[3].on, kBar);
    CHECK(n[0].pitch == n[1].pitch && n[1].pitch == n[2].pitch);
}

TEST_CASE("ratchet: spacing and velocity ramp") {
    const auto acc = notesOf(melody(R"(, "ratchet": { "spacing": "accelerando", "ramp": -0.5 })", "4...", "1/4"), 1);
    REQUIRE(acc.size() == 4u);
    const MusicalTime g1 = acc[1].on - acc[0].on, g2 = acc[2].on - acc[1].on, g3 = acc[3].on - acc[2].on;
    CHECK(g1 > g2 && g2 > g3);
    CHECK(acc[0].vel > acc[1].vel && acc[1].vel > acc[2].vel && acc[2].vel > acc[3].vel);
    CHECK(std::abs(acc[3].vel * 2 - acc[0].vel) <= 2);
    const auto rit = notesOf(melody(R"(, "ratchet": { "spacing": "ritardando" })", "4...", "1/4"), 1);
    REQUIRE(rit.size() == 4u);
    CHECK(rit[1].on - rit[0].on < rit[2].on - rit[1].on);
    CHECK(rit[0].vel == rit[3].vel);
}

TEST_CASE("ratchet: generated ratchets follow their probability and leave the melody unchanged") {
    const auto plain = notesOf(melody(""), 64);
    const auto rat = notesOf(melody(R"(, "ratchet": { "probability": 0.25, "min": 2, "max": 4 })"), 64);
    // first note of each step: the onsets on the grid
    std::vector<int> firsts;
    int ratcheted = 0;
    std::map<MusicalTime, int> perStep;
    for (const auto& x : rat) ++perStep[x.on / kEighth];
    for (const auto& x : rat) if (x.on % kEighth == 0) firsts.push_back(x.pitch);
    for (auto& [s, k] : perStep) { ratcheted += k > 1; CHECK(k >= 1 && k <= 4); }
    CHECK(firsts == pitches(plain));
    const double frac = static_cast<double>(ratcheted) / static_cast<double>(perStep.size());
    std::printf("  ratcheted %.1f%% of %zu steps\n", frac * 100, perStep.size());
    CHECK(frac > 0.18 && frac < 0.32);
}

TEST_CASE("ratchet: followers hear one note per trigger") {
    const std::string text = R"({ "seed": 9, "voices": [
        { "id": "m", "engine": "steps", "step": "1/4", "register": "C4", "pattern": { "rhythm": "4x" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "range": ["C3","C6"], "tintinnabuli": { "source": "m", "positions": [1], "triad": "major" } } ] })";
    const auto n = notesOf(text, 4);
    int m = 0, t = 0;
    for (const auto& x : n) (x.ch == 0 ? m : t)++;
    CHECK_EQ(m, 4 * 2 * 5);   // two cycles of "4x" per bar
    CHECK_EQ(t, 4 * 2 * 2);
}

TEST_CASE("performance: deterministic, and save and resume continue exactly") {
    const std::string text = melody(R"(, "humanize": { "timing": 12, "drift": 0.6, "velocity": 6, "gate": 0.2 },
        "ratchet": { "probability": 0.3, "max": 3, "ramp": 0.4, "spacing": "ritardando" })", "x.3x-x");
    CHECK(notesOf(text, 16).size() > 40);
    const auto a = notesOf(text, 16), b = notesOf(text, 16);
    bool same = a.size() == b.size();
    for (std::size_t i = 0; same && i < a.size(); ++i) same = a[i].on == b[i].on && a[i].pitch == b[i].pitch && a[i].vel == b[i].vel;
    CHECK(same);
    CHECK(resumeMatches(text, 7 * kBar + kEighth, 20 * kBar));
}

TEST_CASE("performance: written ratchets survive pattern save and load") {
    const std::string text = melody("", "x3..");
    CHECK(resumeMatches(text, 3 * kBar, 8 * kBar));
}

TEST_CASE("performance: configuration errors are reported") {
    std::string err;
    CHECK(!loads(melody(R"(, "humanize": { "timing": 500 })"), &err));
    CHECK(err.find("timing") != std::string::npos);
    CHECK(!loads(melody(R"(, "ratchet": { "spacing": "sideways" })"), &err));
    CHECK(err.find("spacing") != std::string::npos);
    CHECK(!loads(melody("", "x9"), &err));
}
