// Whole-engine tests: determinism, continuation, graph, note ownership, scenes, MIDI.
#include <algorithm>
#include <map>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

static const char* kPresets[] = {"frahm_ostinato", "nocturnal_bass", "tintinnabuli_duet", "tintinnabuli_quartet"};

static SceneConfig loadPreset(const std::string& name) {
    SceneConfig sc; std::string err;
    bool ok = loadSceneFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/" + name + ".json", sc, nullptr, &err);
    if (!ok) std::printf("  preset %s: %s\n", name.c_str(), err.c_str());
    return sc;
}
static SceneConfig parseText(const char* text, std::string* err = nullptr) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { if (err) *err = e; else std::printf("  parse: %s\n", e.c_str()); }
    return sc;
}
static std::vector<OutEvent> renderRange(Engine& e, MusicalTime end, MusicalTime window) {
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
static std::vector<OutEvent> renderScene(const SceneConfig& sc, MusicalTime end, MusicalTime window = noteValue(1, 96)) {
    Engine e; std::string err;
    if (!e.prepare(sc, &err)) { std::printf("  prepare: %s\n", err.c_str()); return {}; }
    auto v = renderRange(e, end, window);
    static OutBuffer buf; buf.clear(); e.stop(buf);
    v.insert(v.end(), buf.begin(), buf.end());
    return v;
}
static std::vector<OutEvent> onlyVoice(const std::vector<OutEvent>& v, int voice) {
    std::vector<OutEvent> o;
    for (const auto& e : v) if (e.voice == voice) o.push_back(e);
    return o;
}

TEST_CASE("engine: presets load and render with no stuck notes") {
    for (auto name : kPresets) {
        SceneConfig sc = loadPreset(name);
        REQUIRE(!sc.voices.empty());
        Engine e; std::string err;
        REQUIRE(e.prepare(sc, &err));
        auto ev = renderRange(e, 64 * e.barLength(), noteValue(1, 96));
        CHECK(!ev.empty());
        OutBuffer buf; e.stop(buf);
        CHECK_EQ(e.ownership().soundingCount(), 0);
        // every note-on is matched by a note-off
        std::map<int, int> bal;
        for (const auto& x : ev) { int k = x.port * 2048 + (x.status & 15) * 128 + x.d1; if ((x.status & 0xF0) == 0x90) ++bal[k]; if ((x.status & 0xF0) == 0x80) --bal[k]; }
        for (const auto& x : buf) { int k = x.port * 2048 + (x.status & 15) * 128 + x.d1; --bal[k]; }
        for (auto& [k, b] : bal) CHECK_EQ(b, 0);
    }
}

TEST_CASE("engine: identical seeds give identical output; render window size is irrelevant") {
    for (auto name : kPresets) {
        SceneConfig sc = loadPreset(name);
        MusicalTime end = 48 * kQuarter * 4;
        auto a = renderScene(sc, end, noteValue(1, 96));
        auto b = renderScene(sc, end, noteValue(1, 96));
        auto c = renderScene(sc, end, noteValue(1, 1));          // whole-bar windows
        auto d = renderScene(sc, end, 37 * kTick + 5);           // odd window not on any grid
        CHECK(a == b);
        CHECK(a == c);
        CHECK(a == d);
    }
}

TEST_CASE("engine: a different seed gives different material") {
    SceneConfig sc = loadPreset("nocturnal_bass");
    auto a = renderScene(sc, 32 * kQuarter * 4);
    sc.seed += 1;
    auto b = renderScene(sc, 32 * kQuarter * 4);
    CHECK(!(a == b));
}

TEST_CASE("engine: adding an unrelated voice leaves other voices untouched") {
    SceneConfig sc = loadPreset("nocturnal_bass");
    auto a = renderScene(sc, 64 * kQuarter * 4);
    VoiceConfig extra = sc.voices[0];
    extra.id = "intruder"; extra.uuid = 0; extra.channel = 5;
    extra.mutation.every = MutationBoundary::Step; extra.mutation.prob = kProbOne;
    sc.voices.insert(sc.voices.begin(), extra);                    // even placed first
    auto b = renderScene(sc, 64 * kQuarter * 4);
    auto av = onlyVoice(a, 0), bv = onlyVoice(b, 1);
    REQUIRE(av.size() == bv.size());
    for (std::size_t i = 0; i < av.size(); ++i) { CHECK_EQ(av[i].time, bv[i].time); CHECK_EQ(av[i].d1, bv[i].d1); CHECK_EQ(av[i].d2, bv[i].d2); }
}

static const char* kMutatingScene = R"({
  "name": "mutating", "seed": 123, "tempo": 110, "tonic": "E", "scale": "phrygian",
  "voices": [
    { "id": "a", "engine": "steps", "step": "1/16", "register": "E2", "range": ["B1","E3"], "weights": "root-fifth",
      "swing": 0.6, "steps": { "pitchLength": 7, "rhythmLength": 16, "velocityLength": 5, "gateLength": 11, "density": 0.6 },
      "mutation": { "every": "cycle", "probability": 0.7, "magnitude": 3 } },
    { "id": "pulse", "engine": "euclidean", "channel": 10, "step": "1/8", "register": "C3",
      "euclid": { "steps": 13, "pulses": 5, "controlOnly": true } },
    { "id": "b", "engine": "turing", "channel": 2, "step": "1/8", "rate": [401, 400], "register": "E3", "range": ["E3","E4"],
      "turing": { "length": 12, "knob": 0.6, "density": 5 } },
    { "id": "t", "engine": "tintinnabuli", "channel": 3, "range": ["E2","E4"],
      "tintinnabuli": { "source": "b", "positions": [1, -1], "triad": "minor", "duration": "until-next" } },
    { "id": "d", "engine": "drone", "channel": 4, "register": "E1", "drone": { "mode": "tonic-fifth" } }
  ],
  "connections": [ { "from": "pulse", "to": "a", "kind": "mutate" } ]
})";

TEST_CASE("engine: saving and resuming equals an unbroken performance") {
    std::vector<std::pair<std::string, SceneConfig>> scenes;
    for (auto name : kPresets) scenes.push_back({name, loadPreset(name)});
    scenes.push_back({"mutating", parseText(kMutatingScene)});
    for (auto& [name, sc] : scenes) {
        MusicalTime mid = 23 * kQuarter * 4 + 3 * kTick * 101, end = 61 * kQuarter * 4;
        Engine whole; std::string err;
        REQUIRE(whole.prepare(sc, &err));
        renderRange(whole, mid, noteValue(1, 96));
        Json state = saveRuntimeState(whole);
        auto tail = renderRange(whole, end, noteValue(1, 96));

        // round-trip through text, then a fresh engine
        Json reparsed; REQUIRE(Json::parse(state.dump(), reparsed, &err));
        Engine resumed;
        REQUIRE(resumed.prepare(sc, &err));
        REQUIRE(loadRuntimeState(resumed, reparsed, &err));
        auto tail2 = renderRange(resumed, end, noteValue(1, 96));
        if (!(tail == tail2)) std::printf("  continuation differs for %s\n", name.c_str());
        CHECK(tail == tail2);
        CHECK(!tail.empty());
    }
}

TEST_CASE("engine: tintinnabuli voices are exact functions of the M-voice") {
    SceneConfig sc = loadPreset("tintinnabuli_duet");
    auto ev = renderScene(sc, 64 * kQuarter * 4);
    PitchClassSet am = PitchClassSet::of({0, 3, 7}).transposed(9);
    std::map<MusicalTime, int> m, t;
    for (const auto& e : ev) if ((e.status & 0xF0) == 0x90) (e.voice == 0 ? m : t)[e.time] = e.d1;
    CHECK(!m.empty());
    CHECK_EQ(m.size(), t.size());
    for (auto& [time, mp] : m) {
        REQUIRE(t.count(time));
        CHECK_EQ(t[time], tintinnabuliPitch(mp, am, -1, false));
    }
}

TEST_CASE("engine: a locked pattern repeats exactly") {
    SceneConfig sc = loadPreset("nocturnal_bass");
    sc.voices[0].mutation.every = MutationBoundary::Never;
    auto ev = renderScene(sc, 80 * kQuarter * 4);
    // pitch cycle 5 over triggers, rhythm cycle 16 → the combined period is 16 steps × (5 / gcd(5, triggers))
    // simpler: compare bar 1–8 with bars 41–48 after shifting by the overall period of 80 × 1/8 = 10 bars.
    MusicalTime period = 10 * kQuarter * 4;
    std::vector<std::pair<MusicalTime, int>> first, later;
    for (const auto& e : ev) if ((e.status & 0xF0) == 0x90) {
        if (e.time < period) first.push_back({e.time, e.d1});
        else if (e.time >= 4 * period && e.time < 5 * period) later.push_back({e.time - 4 * period, e.d1});
    }
    CHECK(!first.empty());
    CHECK(first == later);
}

TEST_CASE("engine: graph rejects immediate cycles and unknown sources") {
    std::string err;
    SceneConfig sc = parseText(R"({ "voices": [
        { "id": "a", "engine": "tintinnabuli", "tintinnabuli": { "source": "b" } },
        { "id": "b", "engine": "tintinnabuli", "tintinnabuli": { "source": "a" } } ] })");
    Engine e;
    CHECK(!e.prepare(sc, &err));
    CHECK(err.find("circular") != std::string::npos);
    SceneConfig sc2 = parseText(R"({ "voices": [ { "id": "a", "engine": "tintinnabuli", "tintinnabuli": { "source": "zzz" } } ] })");
    CHECK(!e.prepare(sc2, &err));
    // a chain T-of-T is fine and ordered after its sources even if declared first
    SceneConfig sc3 = parseText(R"({ "voices": [
        { "id": "t2", "engine": "tintinnabuli", "tintinnabuli": { "source": "t1", "positions": [-1] } },
        { "id": "t1", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "positions": [1] } },
        { "id": "m", "engine": "tintinnabuli-melody", "melody": { "mode": "ascend" } } ] })");
    REQUIRE(e.prepare(sc3, &err));
    CHECK_EQ(e.topoOrder()[0], 2);
    CHECK_EQ(e.topoOrder()[1], 1);
    CHECK_EQ(e.topoOrder()[2], 0);
    auto ev = renderRange(e, 4 * kQuarter * 4, noteValue(1, 96));
    int t2 = 0; for (const auto& x : ev) t2 += x.voice == 0 && (x.status & 0xF0) == 0x90;
    CHECK(t2 > 0);
}

TEST_CASE("scene: traditional tintinnabuli refuses non-traditional settings") {
    std::string err;
    parseText(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody" },
        { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "register": "fold" } } ] })", &err);
    CHECK(err.find("extended") != std::string::npos);
    err.clear();
    parseText(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody" },
        { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "triad": "sus4" } } ] })", &err);
    CHECK(err.find("extended") != std::string::npos);
    err.clear();
    parseText(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody" },
        { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "triad": "sus4", "extended": true } } ] })", &err);
    CHECK(err.empty());
}

TEST_CASE("scene: clear errors for malformed files") {
    std::string err;
    parseText(R"({ "voices": [ { "id": "x", "engine": "nope" } ] })", &err);
    CHECK(err.find("unknown engine") != std::string::npos);
    err.clear();
    parseText(R"({ "scale": "not-a-scale", "voices": [ { "id": "x" } ] })", &err);
    CHECK(err.find("unknown scale") != std::string::npos);
    err.clear();
    parseText(R"({ "schemaVersion": 99, "voices": [ { "id": "x" } ] })", &err);
    CHECK(err.find("newer version") != std::string::npos);
    MusicalTime d;
    CHECK(parseDuration("1/8.", d) && d == noteValue(3, 16));
    CHECK(parseDuration("1/8t", d) && d == noteValue(1, 12));
    CHECK(!parseDuration("8", d));
}

// --------------------------------------------------------------------------- notes
TEST_CASE("notes: same-pitch overlap retriggers, merges or steals as configured") {
    auto run = [](OverlapPolicy pol) {
        NoteOwnership o; o.policy[0] = pol;
        OutBuffer out;
        auto ev = [](MusicalTime t, int kind, uint32_t tok) { PendingEvent e; e.time = t; e.kind = static_cast<uint8_t>(kind); e.token = tok; e.note = 60; e.velocity = 90; return e; };
        o.process(ev(0, 2, 1), out);     // A on
        o.process(ev(10, 2, 2), out);    // B on (same pitch)
        o.process(ev(20, 0, 1), out);    // A off
        o.process(ev(30, 0, 2), out);    // B off
        CHECK_EQ(o.soundingCount(), 0);
        std::string s;
        for (const auto& e : out) s += ((e.status & 0xF0) == 0x90 ? "on" : "off") + std::to_string(e.time) + " ";
        return s;
    };
    CHECK(run(OverlapPolicy::Retrigger) == "on0 off10 on10 off30 ");
    CHECK(run(OverlapPolicy::Merge) == "on0 off30 ");
    CHECK(run(OverlapPolicy::Steal) == "on0 off30 ");
}

TEST_CASE("notes: muting a voice releases its sounding notes immediately") {
    SceneConfig ds = parseText(kMutatingScene);
    Engine e; std::string err;
    REQUIRE(e.prepare(ds, &err));
    renderRange(e, 2 * kQuarter * 4, noteValue(1, 96));
    int drone = e.voiceIndex("d");
    CHECK(e.voice(drone).droneHeld.size() == 2);
    OutBuffer out;
    Command c{CommandType::SetMute, static_cast<int8_t>(drone), 1, 0, 0};
    e.apply(c, out);
    int offs = 0; for (const auto& x : out) offs += (x.status & 0xF0) == 0x80 && x.voice == drone;
    CHECK_EQ(offs, 2);
    auto after = renderRange(e, 6 * kQuarter * 4, noteValue(1, 96));
    for (const auto& x : after) CHECK(x.voice != drone);
}

TEST_CASE("notes: drone keeps common tones across a harmonic change") {
    SceneConfig sc = parseText(R"({ "tonic": "C", "scale": "major", "voices": [
        { "id": "d", "engine": "drone", "register": "C3", "drone": { "mode": "triad" } } ] })");
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    renderRange(e, kQuarter * 4, noteValue(1, 96));
    OutBuffer out;
    // C major triad (C3 E3 G3) → A minor at the next bar: A2 C3 E3. C3 and E3 sustain untouched.
    e.apply({CommandType::SetHarmony, -1, 9, ScaleLibrary::builtin().indexOf("natural-minor"), 1}, out);
    auto ev = renderRange(e, 3 * kQuarter * 4, noteValue(1, 96));
    std::map<int, std::string> what;
    for (const auto& x : ev) what[x.d1] += (x.status & 0xF0) == 0x90 ? "on@" : "off@", what[x.d1] += std::to_string(x.time / (kQuarter * 4));
    CHECK(what.size() == 2);
    CHECK(what[55] == "off@1");     // G3 released at the bar line
    CHECK(what[45] == "on@1");      // A2 added
    CHECK_EQ(e.voice(0).droneHeld.size(), 3u);
}

TEST_CASE("engine: graph-triggered mutations change the target pattern") {
    SceneConfig sc = parseText(kMutatingScene);
    sc.voices[0].mutation.every = MutationBoundary::Never;           // only the Euclidean voice mutates it
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    Pattern before = e.voice(0).mem.current();
    renderRange(e, 2 * kQuarter * 4, noteValue(1, 96));
    CHECK(!(e.voice(0).mem.current() == before));
    CHECK(e.voice(0).mem.historySize() > 0);
    OutBuffer out;
    while (e.voice(0).mem.historySize() > 0) e.apply({CommandType::Undo, 0, 0, 0, 0}, out);
    CHECK(e.voice(0).mem.current() == before);
}

TEST_CASE("engine: locked steps are never mutated") {
    SceneConfig sc = parseText(kMutatingScene);
    sc.voices[0].mutation.every = MutationBoundary::Step;
    sc.voices[0].mutation.prob = kProbOne;
    sc.voices[0].mutation.maxPerCycle = 1000;
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    OutBuffer out;
    for (int i = 0; i < 7; i += 2) e.apply({CommandType::SetStepLock, 0, static_cast<int>(LayerKind::Pitch), i, 1}, out);
    e.apply({CommandType::SetLayerLock, 0, static_cast<int>(LayerKind::Rhythm), 1, 0}, out);
    Pattern before = e.voice(0).mem.current();
    renderRange(e, 16 * kQuarter * 4, noteValue(1, 96));
    const Pattern& after = e.voice(0).mem.current();
    for (int i = 0; i < 7; i += 2) CHECK(after.pitch.at(i) == before.pitch.at(i));
    CHECK(after.rhythm == before.rhythm);
    CHECK(!(after.pitch == before.pitch));       // unlocked steps did change
}

TEST_CASE("engine: continuous phasing drifts by exactly one step per period") {
    // Two identical 12-step patterns; B runs at 49/48. After 48 of A's steps, B is one step ahead.
    SceneConfig sc = parseText(R"({ "tempo": 120, "voices": [
        { "id": "a", "engine": "steps", "step": "1/16", "steps": { "density": 1.0, "rhythmLength": 12, "pitchLength": 12 } },
        { "id": "b", "engine": "steps", "step": "1/16", "rate": [49, 48], "channel": 2,
          "steps": { "density": 1.0, "rhythmLength": 12, "pitchLength": 12 } } ] })");
    auto ev = renderScene(sc, 12 * kQuarter * 4);
    std::vector<MusicalTime> a, b;
    for (const auto& x : ev) if ((x.status & 0xF0) == 0x90) (x.voice == 0 ? a : b).push_back(x.time);
    MusicalTime L = noteValue(1, 16);
    for (std::size_t k = 0; k < std::min<std::size_t>(b.size(), 190); ++k) {
        i128 exact = static_cast<i128>(k) * L * 48;
        CHECK_EQ(b[k], ceilDiv(exact, 49));
    }
    CHECK_EQ(b[49], a[48]);   // after 48 steps of A, B has played 49
}

// --------------------------------------------------------------------------- MIDI out
TEST_CASE("midi: SMF header and track structure") {
    std::vector<OutEvent> ev = {{0, 0, 0x90, 60, 100, 0}, {kQuarter, 0, 0x80, 60, 0, 0}};
    auto b = writeSmfByVoice(ev, {"v"}, TempoMap(120), static_cast<int>(kPPQ));
    REQUIRE(b.size() > 22);
    CHECK(b[0] == 'M' && b[1] == 'T' && b[2] == 'h' && b[3] == 'd');
    CHECK_EQ(b[9], 1);                 // type 1
    CHECK_EQ(b[11], 2);                // tempo track + 1 voice track
    CHECK_EQ((b[12] << 8) | b[13], kPPQ);
    // the note-off delta is exactly 6720 ticks: VLQ 0xB4 0x40
    bool found = false;
    for (std::size_t i = 0; i + 2 < b.size(); ++i) if (b[i] == 0xB4 && b[i + 1] == 0x40 && b[i + 2] == 0x80) found = true;
    CHECK(found);
}

TEST_CASE("midi: CC throttle suppresses repeats and respects the byte budget") {
    CcThrottle th;
    CHECK(th.allow(0, 0, 74, 10, 0.000));
    CHECK(!th.allow(0, 0, 74, 10, 1.000));     // unchanged value
    CHECK(th.allow(0, 0, 74, 11, 1.000));
    CHECK(!th.allow(0, 0, 74, 12, 1.005));     // < 10 ms after the last send of this CC
    CHECK(th.allow(0, 0, 74, 12, 1.020));
    int sent = 0;
    for (int i = 0; i < 2000; ++i) sent += th.allow(0, 1, i % 120, (i * 7) % 128, 2.0 + i * 0.0001);
    // 0.2 s at 1562.5 B/s ≈ 312 B plus the initial bucket of 156 B → ~150 messages
    CHECK(sent < 170);
    CHECK(sent > 100);
}
