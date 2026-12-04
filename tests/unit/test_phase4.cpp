// Phase 4: performance (humanisation, ratchets).
#include <algorithm>
#include <cmath>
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
    CHECK_EQ(e.outputLatency(), 2 * lim);   // room for the Motion macro to double it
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

// =========================================================================== modulation

namespace {
std::string withMod(const std::string& voices, const std::string& extra, const char* scale = "major") {
    return std::string(R"({ "seed": 11, "tempo": 120, "scale": ")") + scale + R"(", "voices": [ )" + voices + " ]" + extra + " }";
}
const char* kMel = R"({ "id": "m", "engine": "steps", "step": "1/8", "register": "C4", "range": ["C3","C6"], "velocity": [80, 80],
                        "steps": { "pitchLength": 8, "rhythmLength": 8, "density": 0.7 }, "pattern": { "velocity": [80] } })";
}

TEST_CASE("modulation: the fixed-point sine is within 0.2% of the true sine") {
    int worst = 0;
    for (int p = 0; p < 65536; p += 7) {
        const int exact = static_cast<int>(std::lround(1000.0 * std::sin(2.0 * 3.141592653589793 * p / 65536.0)));
        worst = std::max(worst, std::abs(fixedSine(p) - exact));
    }
    std::printf("  worst sine error: %d / 1000\n", worst);
    CHECK(worst <= 2);
}

TEST_CASE("modulation: sources are functions of time, so a relocation finds them in phase") {
    ModSource s; s.period = 4 * kBar; s.shape = ModShape::Smooth; s.stream = 42;
    const int a = modSourceValue(s, 7 * kBar + 123, 1, -1);
    CHECK_EQ(modSourceValue(s, 7 * kBar + 123, 1, -1), a);
    CHECK(modSourceValue(s, 7 * kBar + 123, 2, -1) != a);      // another seed, another line
    s.shape = ModShape::Sine;
    CHECK_EQ(modSourceValue(s, 0, 1, -1), 0);
    CHECK_EQ(modSourceValue(s, kBar, 1, -1), 1000);
    CHECK_EQ(modSourceValue(s, 3 * kBar, 1, -1), -1000);
    s.shape = ModShape::Envelope; s.attack = kQuarter; s.hold = kQuarter; s.decay = 2 * kQuarter;
    CHECK_EQ(modSourceValue(s, 5 * kBar, 1, -1), 0);            // never triggered
    CHECK_EQ(modSourceValue(s, 5 * kBar + kQuarter / 2, 1, 5 * kBar), 500);
    CHECK_EQ(modSourceValue(s, 5 * kBar + kQuarter * 3 / 2, 1, 5 * kBar), 1000);
    CHECK_EQ(modSourceValue(s, 5 * kBar + kQuarter * 3, 1, 5 * kBar), 500);
    CHECK_EQ(modSourceValue(s, 6 * kBar, 1, 5 * kBar), 0);
}

TEST_CASE("modulation: an LFO on velocity rises and falls with its phase; the pitches stay as they were") {
    const auto plain = notesOf(withMod(kMel, ""), 8);
    const auto mod = notesOf(withMod(kMel, R"(, "modulation": { "sources": [ { "id": "lfo", "shape": "sine", "period": "8 bars" } ],
        "routes": [ { "from": "lfo", "to": "velocity", "depth": 0.25 } ] })"), 8);
    REQUIRE(plain.size() == mod.size());
    CHECK(pitches(plain) == pitches(mod));
    double up = 0, down = 0; int nu = 0, nd = 0;
    for (const auto& x : mod) { if (x.on < 4 * kBar) { up += x.vel; ++nu; } else { down += x.vel; ++nd; } }
    CHECK(nu > 0 && nd > 0);
    std::printf("  mean velocity: first half %.1f, second half %.1f\n", up / nu, down / nd);
    CHECK(up / nu > 90 && down / nd < 70);
}

TEST_CASE("modulation: the Density macro thins or fills the texture; Space shortens the notes") {
    auto count = [](const char* macros) { return notesOf(withMod(kMel, std::string(R"(, "macros": )") + macros), 32).size(); };
    const auto sparse = count(R"({ "density": 0.1 })"), as = count("{}"), full = count(R"({ "density": 0.9 })");
    std::printf("  notes in 32 bars: density 0.1 → %zu, 0.5 → %zu, 0.9 → %zu\n", sparse, as, full);
    CHECK(sparse < as * 7 / 10);
    CHECK(full > as);
    // Space: average note length
    auto meanLen = [](const char* macros) {
        SceneConfig sc = parse(withMod(kMel, std::string(R"(, "macros": )") + macros));
        Engine e; std::string err; e.prepare(sc, &err);
        std::map<int, MusicalTime> on; double sum = 0; int n = 0;
        for (const auto& x : renderRange(e, 16 * kBar)) {
            if ((x.status & 0xF0) == 0x90 && x.d2 > 0) on[x.d1] = x.time;
            else if (on.count(x.d1)) { sum += static_cast<double>(x.time - on[x.d1]); ++n; on.erase(x.d1); }
        }
        return sum / n;
    };
    CHECK(meanLen(R"({ "space": 1.0 })") < meanLen("{}") * 0.6);
}

TEST_CASE("modulation: octave changes only at the bar line") {
    const auto plain = notesOf(withMod(kMel, ""), 16);
    const auto mod = notesOf(withMod(kMel, R"(, "modulation": { "sources": [ { "id": "sq", "shape": "square", "period": "3 bars", "phase": "1/8" } ],
        "routes": [ { "from": "sq", "to": "octave", "depth": 0.17 } ] })"), 16);
    REQUIRE(plain.size() == mod.size());
    std::map<int64_t, std::set<int>> shiftByBar;
    bool octaves = true;
    for (std::size_t i = 0; i < mod.size(); ++i) {
        const int d = mod[i].pitch - plain[i].pitch;
        octaves &= d == 12 || d == -12;
        shiftByBar[mod[i].on / kBar].insert(d);
    }
    CHECK(octaves);
    bool steady = true; for (auto& [b, s] : shiftByBar) steady &= s.size() == 1;
    CHECK(steady);              // the square wave flips a 1/8 before some bar lines, but the octave waits for the bar
}

TEST_CASE("modulation: the strictness guard refuses rule parameters, says so, and the music is unchanged") {
    const std::string voices = std::string(kMel) + R"(,
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "range": ["C3","C6"], "tintinnabuli": { "source": "m", "positions": [1], "triad": "major" } },
        { "id": "cp", "engine": "counterpoint", "channel": 3, "register": "C3", "range": ["C2","C4"], "counterpoint": { "sources": ["m"], "strictness": "strict" } })";
    const std::string routes = R"(, "modulation": { "sources": [ { "id": "lfo", "period": "2 bars" } ],
        "routes": [ { "from": "lfo", "to": "octave", "voice": "t", "depth": 1 }, { "from": "lfo", "to": "octave", "voice": "cp", "depth": 1 },
                    { "from": "lfo", "to": "strictness", "voice": "cp", "depth": 1 }, { "from": "lfo", "to": "pulses", "voice": "m", "depth": 1 } ] })";
    SceneConfig sc = parse(withMod(voices, routes));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    for (const auto& l : e.guardLog()) std::printf("  guard: %s\n", l.c_str());
    REQUIRE(e.guardLog().size() == 4u);
    CHECK(e.guardLog()[0].find("refused for voice 't'") != std::string::npos);
    CHECK(e.guardLog()[2].find("a strict line stays strict") != std::string::npos);
    CHECK(e.guardLog()[3].find("no effect") != std::string::npos);
    const auto a = notesOf(withMod(voices, routes), 16), b = notesOf(withMod(voices, ""), 16);
    bool same = a.size() == b.size();
    for (std::size_t i = 0; same && i < a.size(); ++i) same = a[i].on == b[i].on && a[i].pitch == b[i].pitch && a[i].vel == b[i].vel;
    CHECK(same);
}

TEST_CASE("modulation: Euclidean pulses change only when a cycle ends") {
    const std::string v = R"({ "id": "e", "engine": "euclidean", "step": "1/16", "register": "C3", "euclid": { "steps": 16, "pulses": 5 } })";
    const auto n = notesOf(withMod(v, R"(, "modulation": { "sources": [ { "id": "r", "shape": "random", "period": "1/4" } ],
        "routes": [ { "from": "r", "to": "pulses", "depth": 0.25 } ] })"), 32);
    std::map<int64_t, int> perBar;
    for (const auto& x : n) ++perBar[x.on / kBar];
    std::set<int> counts;
    for (auto& [b, k] : perBar) counts.insert(k);
    std::printf("  pulse counts seen: %zu different\n", counts.size());
    CHECK(counts.size() >= 4);
    for (int k : counts) CHECK(k >= 0 && k <= 13);
}

TEST_CASE("modulation: an envelope follows another voice's notes") {
    const std::string voices = std::string(R"({ "id": "k", "engine": "steps", "step": "1/4", "register": "C2", "pattern": { "pitch": [0], "rhythm": "x..." } },
        { "id": "h", "engine": "steps", "channel": 2, "step": "1/16", "register": "C5", "velocity": [60, 60], "pattern": { "pitch": [0], "rhythm": "x", "velocity": [60] } })");
    const auto n = notesOf(withMod(voices, R"(, "modulation": { "sources": [ { "id": "env", "shape": "envelope", "trigger": "k", "attack": "0", "decay": "1/4" } ],
        "routes": [ { "from": "env", "to": "velocity", "voice": "h", "depth": 0.25 } ] })"), 4);
    // the hat right after each kick is loud, then fades over a beat
    std::map<int, int> velByPos;
    for (const auto& x : n) if (x.ch == 1 && x.on >= kBar) velByPos[static_cast<int>((x.on % kBar) / (kQuarter / 4))] = x.vel;
    CHECK(velByPos[1] > velByPos[3]);
    CHECK(velByPos[3] > velByPos[5]);
    CHECK_EQ(velByPos[0], 60);   // at the kick's own instant the envelope has not yet started
    CHECK_EQ(velByPos[8], 60);
}

TEST_CASE("modulation: Tension and Evolution reach the harmony") {
    auto stats = [](const char* macros) {
        const std::string text = std::string(R"({ "seed": 3, "harmony": { "mode": "weighted", "rhythm": "1 bars", "tension": 0.3 },
            "voices": [ { "id": "c", "engine": "chords", "register": "C4", "range": ["C3","C5"], "chords": { "voices": 4 } } ], "macros": )") + macros + " }";
        SceneConfig sc = parse(text);
        Engine e; std::string err; e.prepare(sc, &err);
        int changes = 0, sevenths = 0; int64_t lastEpoch = -1;
        for (int k = 0; k < 400; ++k) {
            renderRange(e, (k + 1) * kQuarter);
            if (e.harmony().epoch != lastEpoch) { lastEpoch = e.harmony().epoch; ++changes; sevenths += chordPitchClasses(e.harmony()).count() >= 4; }
        }
        return std::pair<int, int>{changes, sevenths};
    };
    const auto calm = stats(R"({ "tension": 0.0 })"), tense = stats(R"({ "tension": 1.0 })");
    std::printf("  sevenths: tension 0 → %d of %d chords, tension 1 → %d of %d\n", calm.second, calm.first, tense.second, tense.first);
    CHECK(tense.second > calm.second * 2 + 5);
    const auto slow = stats(R"({ "evolution": 0.0 })"), fast = stats(R"({ "evolution": 1.0 })");
    std::printf("  chord changes in 100 bars: evolution 0 → %d, 1 → %d\n", slow.first, fast.first);
    CHECK(fast.first > slow.first * 3);
}

TEST_CASE("modulation: macros move live and the whole state survives save and resume") {
    const std::string voices = std::string(kMel) + R"(,
        { "id": "b", "engine": "turing", "channel": 2, "step": "1/16", "register": "C2", "range": ["C1","C3"], "turing": { "length": 16, "knob": 0.6 },
          "humanize": { "timing": 8, "drift": 0.5 } })";
    const std::string text = withMod(voices, R"(, "modulation": {
        "sources": [ { "id": "s", "shape": "smooth", "period": "3 bars" }, { "id": "env", "shape": "envelope", "trigger": "m", "on": "notes", "decay": "1/2" } ],
        "routes": [ { "from": "s", "to": "density", "voice": "m", "depth": 0.3 }, { "from": "env", "to": "gate", "depth": 0.3 },
                    { "from": "s", "to": "octave", "voice": "b", "depth": 0.17 } ] }, "macros": { "motion": 0.8, "memory": 0.2 })");
    SceneConfig sc = parse(text);
    Engine a; std::string err; REQUIRE(a.prepare(sc, &err));
    static OutBuffer out;
    renderRange(a, 5 * kBar);
    out.clear(); a.apply(cmdSetMacro(Macro::Complexity, 0.9), out); a.apply(cmdSetMacro(Macro::Tension, 0.1), out);
    CHECK_EQ(a.macro(Macro::Complexity), 900);
    renderRange(a, 7 * kBar + kEighth);
    Json st = saveRuntimeState(a), re; REQUIRE(Json::parse(st.dump(), re, &err));
    const auto tail = renderRange(a, 24 * kBar);
    Engine b; REQUIRE(b.prepare(sc, &err)); REQUIRE(loadRuntimeState(b, re, &err));
    CHECK_EQ(b.macro(Macro::Complexity), 900);
    CHECK(!tail.empty() && tail == renderRange(b, 24 * kBar));
}

TEST_CASE("modulation: configuration errors are reported") {
    std::string err;
    CHECK(!loads(withMod(kMel, R"(, "modulation": { "routes": [ { "from": "nowhere", "to": "gate" } ] })"), &err));
    CHECK(err.find("nowhere") != std::string::npos);
    CHECK(!loads(withMod(kMel, R"(, "modulation": { "sources": [ { "id": "l" } ], "routes": [ { "from": "l", "to": "pitch" } ] })"), &err));
    CHECK(err.find("unknown parameter") != std::string::npos);
    CHECK(!loads(withMod(kMel, R"(, "modulation": { "sources": [ { "id": "e", "shape": "envelope", "trigger": "ghost" } ] })"), &err));
    CHECK(err.find("ghost") != std::string::npos);
    CHECK(!loads(withMod(kMel, R"(, "macros": { "chaos": 1 })"), &err));
    CHECK(!loads(withMod(kMel, R"(, "macros": { "space": 2 })"), &err));
    CHECK(loads(withMod(kMel, R"(, "modulation": { "routes": [ { "from": "space", "to": "velocity", "depth": -0.2 } ] })"), &err));
}

// =========================================================================== echoes and the delay model
namespace {
const char* kSrc = R"({ "id": "a", "engine": "steps", "step": "1/4", "register": "C4", "velocity": [100, 100],
                        "pattern": { "pitch": [0], "rhythm": "x...", "velocity": [100] } })";
}

TEST_CASE("echo: repeats at the echo time, each quieter by the feedback, on the echo voice's own channel") {
    const std::string text = withMod(std::string(kSrc) + R"(,
        { "id": "e", "engine": "echo", "channel": 5, "echo": { "source": "a", "time": "3/16", "repeats": 4, "feedback": 0.5 } })", "");
    const auto n = notesOf(text, 1);
    std::vector<Note> echoes; for (const auto& x : n) if (x.ch == 4) echoes.push_back(x);
    REQUIRE(echoes.size() == 4u);
    for (int k = 0; k < 4; ++k) {
        CHECK_EQ(echoes[static_cast<std::size_t>(k)].on, noteValue(3, 16) * (k + 1));
        CHECK_EQ(echoes[static_cast<std::size_t>(k)].pitch, 60);
    }
    CHECK_EQ(echoes[0].vel, 50); CHECK_EQ(echoes[1].vel, 25); CHECK_EQ(echoes[2].vel, 12); CHECK_EQ(echoes[3].vel, 6);
}

TEST_CASE("echo: milliseconds follow the tempo; transposition stays in the scale; probability thins the repeats") {
    // 250 ms at 120 bpm is an eighth note
    const auto ms = notesOf(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "a", "time": 250, "repeats": 1 } })", ""), 1);
    REQUIRE(ms.size() == 2u);
    CHECK(std::llabs(ms[1].on - kEighth) <= kTick);
    const auto tr = notesOf(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "a", "time": "1/8", "repeats": 4, "feedback": 0.9, "transpose": 1 } })", ""), 1);
    std::vector<int> ps; for (const auto& x : tr) if (x.ch == 1) ps.push_back(x.pitch);
    CHECK(ps == (std::vector<int>{62, 64, 65, 67}));          // D E F G: up the C major scale
    const auto pr = notesOf(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "a", "time": "1/16", "repeats": 8, "feedback": 0.95, "probability": 0.5 } })", ""), 64);
    int echoes = 0; for (const auto& x : pr) echoes += x.ch == 1;
    std::printf("  echoes played: %d of %d\n", echoes, 64 * 8);
    CHECK(echoes > 64 * 8 * 4 / 10 && echoes < 64 * 8 * 6 / 10);
}

TEST_CASE("echo: echoes are marked, and other transformers ignore them unless told otherwise") {
    const std::string base = std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "a", "time": "1/8", "repeats": 2, "feedback": 0.8 } })";
    auto count = [](const std::vector<Note>& n, int ch) { int k = 0; for (const auto& x : n) k += x.ch == ch; return k; };
    const auto t = notesOf(withMod(base + R"(, { "id": "t", "engine": "tintinnabuli", "channel": 3, "range": ["C3","C6"], "tintinnabuli": { "source": "e", "positions": [1], "triad": "major" } })", ""), 4);
    CHECK_EQ(count(t, 1), 8);
    CHECK_EQ(count(t, 2), 0);
    const auto deaf = notesOf(withMod(base + R"(, { "id": "f", "engine": "echo", "channel": 4, "echo": { "source": "e", "time": "1/8", "repeats": 1 } })", ""), 4);
    CHECK_EQ(count(deaf, 3), 0);
    const auto chain = notesOf(withMod(base + R"(, { "id": "f", "engine": "echo", "channel": 4, "echo": { "source": "e", "time": "1/8", "repeats": 1, "acceptEchoes": true } })", ""), 4);
    CHECK_EQ(count(chain, 3), 8);
}

TEST_CASE("delay model: predicted echoes fill the occupancy map") {
    SceneConfig sc = parse(withMod(kSrc, R"(, "delay": { "time": "1/8", "feedback": 0.5, "level": 0.8 })"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    renderRange(e, kQuarter / 4);
    const auto first = e.occupancy(kEighth, kEighth + Engine::kOccSlot), second = e.occupancy(2 * kEighth, 2 * kEighth + Engine::kOccSlot);
    CHECK_EQ(first.energy, 80);
    CHECK_EQ(second.energy, 40);
    CHECK_EQ(first.pcs, 1);                                    // C
    CHECK_EQ(e.occupancy(kEighth + Engine::kOccSlot, 2 * kEighth).energy, 0);
    int echoes = 0;
    for (int k = 1; k < 8; ++k) echoes += e.occupancy(k * kEighth, k * kEighth + Engine::kOccSlot).energy > 0;
    CHECK_EQ(echoes, 5);                                       // 0.8, 0.4, 0.2, 0.1, 0.05 (the threshold itself is heard)
}

TEST_CASE("delay awareness: a voice leaves room where the echoes will sound") {
    const std::string voices = std::string(kSrc) + R"(,
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/16", "register": "C5", "pattern": { "pitch": [0, 2, 4], "rhythm": "x" }, "delayAware": 1.0 })";
    const auto n = notesOf(withMod(voices, R"(, "delay": { "time": "3/16", "feedback": 0.6, "level": 0.9, "voices": ["a"] })"), 16);
    std::map<int, int> byPos;                                  // b's notes by sixteenth within the bar
    for (const auto& x : n) if (x.ch == 1) ++byPos[static_cast<int>((x.on % kBar) / (kQuarter / 4))];
    std::printf("  b by sixteenth:");
    for (int k = 0; k < 16; ++k) std::printf(" %d", byPos[k]);
    std::printf("\n");
    CHECK_EQ(byPos[3], 0);                                     // the first echo (level 0.9): never
    CHECK(byPos[6] < 8);                                       // the second (0.54): mostly not
    CHECK(byPos[9] > byPos[6] && byPos[9] < 16);               // the third (0.32): thinned
    CHECK_EQ(byPos[1], 16);                                    // clear of echoes: always
    CHECK_EQ(byPos[4], 16);
    const auto plain = notesOf(withMod(voices, ""), 16);       // without a delay the voice is unchanged
    int all = 0; for (const auto& x : plain) all += x.ch == 1;
    CHECK_EQ(all, 16 * 16);
}

TEST_CASE("delay awareness: pitches move off echoes left over from the previous key") {
    const std::string voices = R"({ "id": "a", "engine": "steps", "step": "1/4", "register": "G3", "range": ["C3","C5"], "velocity": [110, 110],
            "pattern": { "pitch": [6], "rhythm": "x", "velocity": [110] } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/4", "register": "C4", "range": ["C3","C6"], "pattern": { "pitch": [3], "rhythm": "x" },
          "delayAware": { "density": 0, "pitch": true } })";
    SceneConfig sc = parse(withMod(voices, R"(, "delay": { "time": "1/4", "feedback": 0.7, "level": 0.8, "voices": ["a"] })").replace(14, 0, R"("tonic": "G", )"));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    auto all = renderRange(e, 2 * kBar);
    static OutBuffer out; out.clear();
    e.apply(cmdSetKey(0, ScaleLibrary::builtin().indexOf("major"), HarmonyQuantize::Now), out);   // to C: the F♯ echoes are stale
    auto after = renderRange(e, 8 * kBar);
    std::map<int64_t, std::set<int>> bByBar;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == 1) bByBar[x.time / kBar].insert(x.d1);
    for (const auto& x : after) if ((x.status & 0xF0) == 0x90 && x.d2 > 0 && (x.status & 15) == 1) bByBar[x.time / kBar].insert(x.d1);
    for (auto& [bar, ps] : bByBar) { std::printf("  bar %lld:", static_cast<long long>(bar + 1)); for (int p : ps) std::printf(" %d", p); std::printf("\n"); }
    CHECK(bByBar[0] == std::set<int>{60});                     // C in G major: the F♯ echoes belong to the key
    CHECK(bByBar[2].count(64));                                // after the change F moves to E while F♯ still rings
    CHECK(bByBar[7] == std::set<int>{65});                     // and returns once the echoes have died away
}

TEST_CASE("delay: Space reaches the echo feedback and the awareness") {
    auto echoVel = [](const char* space) {
        const auto n = notesOf(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "a", "time": "1/8", "repeats": 3, "feedback": 0.5 } })",
                                       std::string(R"(, "macros": { "space": )") + space + " }"), 1);
        int sum = 0; for (const auto& x : n) if (x.ch == 1) sum += x.vel;
        return sum;
    };
    const int dry = echoVel("0.0"), as = echoVel("0.5"), wet = echoVel("1.0");
    std::printf("  echo velocity sum: space 0 → %d, 0.5 → %d, 1 → %d\n", dry, as, wet);
    CHECK(dry < as && as < wet);
}

TEST_CASE("echo and delay: deterministic, and save and resume continue exactly") {
    const std::string voices = std::string(kMel) + R"(,
        { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "m", "time": 180, "repeats": 5, "feedback": 0.7, "transpose": -1, "probability": 0.7 }, "humanize": { "timing": 5 } },
        { "id": "b", "engine": "steps", "channel": 3, "step": "1/16", "register": "C3", "range": ["C2","C4"], "steps": { "pitchLength": 5 }, "pattern": { "rhythm": "x" },
          "delayAware": { "density": 0.8, "pitch": true } })";
    const std::string text = withMod(voices, R"(, "delay": { "time": "3/16", "feedback": 0.5, "voices": ["m", "e"] }, "macros": { "space": 0.7 })");
    CHECK(resumeMatches(text, 5 * kBar + kEighth + kTick * 3, 16 * kBar));
    const auto a = notesOf(text, 8), b = notesOf(text, 8);
    CHECK(a.size() == b.size() && !a.empty());
}

TEST_CASE("echo and delay: errors and the guard") {
    std::string err;
    CHECK(!loads(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "echo": { "source": "zz", "time": "1/8" } })", ""), &err));
    CHECK(err.find("zz") != std::string::npos);
    CHECK(!loads(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo", "echo": { "source": "a" } })", ""), &err));
    CHECK(err.find("echo.time") != std::string::npos);
    CHECK(!loads(withMod(std::string(kSrc) + R"(, { "id": "e", "engine": "echo" })", ""), &err));
    CHECK(!loads(withMod(kSrc, R"(, "delay": { "time": -3 })"), &err));
    CHECK(!loads(withMod(kSrc, R"(, "delay": { "time": "1/8", "voices": ["nobody"] })"), &err));
    SceneConfig sc = parse(withMod(std::string(kSrc) + R"(, { "id": "t", "engine": "tintinnabuli", "channel": 2, "delayAware": { "pitch": true },
        "tintinnabuli": { "source": "a", "positions": [1], "triad": "major" } })", R"(, "delay": { "time": "1/8" })"));
    Engine e; REQUIRE(e.prepare(sc, &err));
    REQUIRE(e.guardLog().size() == 1u);
    CHECK(e.guardLog()[0].find("delayAware.pitch: refused for voice 't'") != std::string::npos);
}
