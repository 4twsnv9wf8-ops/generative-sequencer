// Whole-engine tests: determinism, continuation, graph, note ownership, scenes, MIDI.
#include <algorithm>
#include <map>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

static const char* kPresets[] = {"frahm_ostinato", "nocturnal_bass", "tintinnabuli_duet", "tintinnabuli_quartet", "tintinnabuli_modes", "tintinnabuli_paired",
    "reich_phase", "additive_motion", "isorhythmic_study", "glass_canon", "modal_pendulum", "euclidean_counterpoint", "autonomous_chamber_ensemble",
    "chorale_progression", "functional_drift", "species_counterpoint", "modal_drift_chorale", "tintinnabuli_harmony",
    "delay_ostinato", "echo_cascade", "breathing_ensemble", "live_tintinnabuli"};

static PitchClassSet kAmTriad() { return PitchClassSet::of({0, 3, 7}).transposed(9); }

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
        CHECK(!tail.empty() || name.rfind("live_", 0) == 0);   // a played scene is silent without a player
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
    auto refused = [](const char* tint) {
        std::string err, text = std::string(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody" },
            { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", )") + tint + " } } ] }";
        parseText(text.c_str(), &err);
        return err.find("extended") != std::string::npos;
    };
    CHECK(refused(R"("register": "fold")"));
    CHECK(refused(R"("unison": "allow")"));
    CHECK(refused(R"("positions": [4])"));
    CHECK(refused(R"("triad": "sus4")"));
    CHECK(refused(R"("triad": [0, 4, 7, 10])"));
    std::string err;
    parseText(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody" },
        { "id": "t", "engine": "tintinnabuli", "tintinnabuli": { "source": "m", "extended": true, "unison": "allow", "positions": [4] } } ] })", &err);
    CHECK(err.empty());
}

// Note-ons per voice, in time order.
static std::vector<std::vector<int>> notesByVoice(const SceneConfig& sc, MusicalTime end, int nVoices) {
    std::vector<std::vector<int>> out(static_cast<std::size_t>(nVoices));
    for (const auto& e : renderScene(sc, end))
        if ((e.status & 0xF0) == 0x90 && e.voice >= 0 && e.voice < nVoices) out[static_cast<std::size_t>(e.voice)].push_back(e.d1);
    return out;
}
static std::string melodyScene(const char* melody, const char* tint = nullptr, const char* scale = "aeolian") {
    std::string s = std::string(R"({ "tonic": "A", "scale": ")") + scale + R"(", "tempo": 120, "voices": [
        { "id": "m", "engine": "tintinnabuli-melody", "step": "1/4", "register": "A4", "range": ["C3", "C7"],
          "gate": 0.9, "melody": )" + melody + " }";
    if (tint) s += std::string(R"(, { "id": "t", "engine": "tintinnabuli", "register": "A3", "range": ["C1", "C8"], "tintinnabuli": )") + tint + " }";
    for (std::size_t at; (at = s.find(R"({ "source": "m")")) != std::string::npos;)   // every T-voice here uses the A-minor triad
        s.replace(at, 15, R"({ "triad": "minor", "source": "m")");
    return s + " ] }";
}

TEST_CASE("tintinnabuli melody: the four modes include the centre once (Hillier; Algo Pärt mode1–4)") {
    auto first = [](const char* mode, std::size_t n) {
        std::string m = std::string(R"({ "mode": ")") + mode + R"(", "center": 0, "phrases": [3] })";
        auto v = notesByVoice(parseText(melodyScene(m.c_str()).c_str()), kQuarter * static_cast<MusicalTime>(n), 1)[0];
        return std::vector<int>(v.begin(), v.begin() + static_cast<long>(std::min(n, v.size())));
    };
    CHECK(first("ascend-away", 4) == (std::vector<int>{69, 71, 72, 74}));      // A4 B4 C5 D5
    CHECK(first("descend-away", 4) == (std::vector<int>{69, 67, 65, 64}));     // A4 G4 F4 E4
    CHECK(first("descend-toward", 4) == (std::vector<int>{74, 72, 71, 69}));   // D5 C5 B4 A4
    CHECK(first("ascend-toward", 4) == (std::vector<int>{64, 65, 67, 69}));    // E4 F4 G4 A4
    // a mode per phrase, cycling; phrase length 0 is the centre alone
    auto v = notesByVoice(parseText(melodyScene(
        R"({ "mode": ["ascend-away", "descend-toward"], "center": 0, "phrases": [1, 2, 0] })").c_str()), kQuarter * 8, 1)[0];
    REQUIRE(v.size() >= 7);
    CHECK((std::vector<int>(v.begin(), v.begin() + 7)) == (std::vector<int>{69, 71, 72, 71, 69, 69, 69}));
}

TEST_CASE("tintinnabuli: alternation runs on continuously or restarts with each M-phrase") {
    // M: ascend-away, phrases [2, 1] → A4 B4 C5 | A4 B4 (then repeats); T alternates +1, −1.
    const char* mel = R"({ "mode": "ascend-away", "center": 0, "phrases": [2, 1] })";
    auto cont = notesByVoice(parseText(melodyScene(mel, R"({ "source": "m", "positions": [1, -1] })").c_str()), kQuarter * 5, 2);
    auto phr = notesByVoice(parseText(melodyScene(mel, R"({ "source": "m", "positions": [1, -1], "alternation": "phrase" })").c_str()), kQuarter * 5, 2);
    CHECK(cont[0] == (std::vector<int>{69, 71, 72, 69, 71}));
    CHECK(cont[1] == (std::vector<int>{72, 69, 76, 64, 72}));     // +1 −1 +1 −1 +1
    CHECK(phr[1] == (std::vector<int>{72, 69, 76, 72, 69}));      // +1 −1 +1 | +1 −1
}

TEST_CASE("tintinnabuli: rests, register rests and a second T-voice do not disturb the alternation") {
    // M rhythm with rests: alternation counts M-notes, not steps.
    const char* mel = R"({ "mode": "sequence", "sequence": [0, 1, 2, 3] }, "pattern": { "rhythm": "x.xx.x" })";
    auto a = notesByVoice(parseText(melodyScene(mel, R"({ "source": "m", "positions": [1, -1] })").c_str()), kQuarter * 6, 2);
    CHECK(a[0] == (std::vector<int>{69, 71, 72, 74}));
    CHECK(a[1] == (std::vector<int>{72, 69, 76, 72}));
    // the register policy rests a note but the position still advances with the M-note
    std::string narrow = melodyScene(mel, R"({ "source": "m", "positions": [1, -1], "register": "rest" })");
    const std::string wide = R"("range": ["C1", "C8"])";
    narrow.replace(narrow.find(wide), wide.size(), R"("range": ["C1", "C5"])");
    auto b = notesByVoice(parseText(narrow.c_str()), kQuarter * 6, 2);
    CHECK(b[1] == (std::vector<int>{72, 69, 72}));                // 76 (> C5) rests; the next note is still −1
    // a second T-voice on the same M keeps its own counter and leaves the first untouched
    std::string two = melodyScene(mel, R"({ "source": "m", "positions": [1, -1] })");
    two.insert(two.rfind(" ] }"), R"(, { "id": "u", "engine": "tintinnabuli", "range": ["C1", "C8"], "tintinnabuli": { "triad": "minor", "source": "m", "positions": [-2, 2, 2] } })");
    auto c = notesByVoice(parseText(two.c_str()), kQuarter * 6, 3);
    CHECK(c[1] == a[1]);
    CHECK(c[2] == (std::vector<int>{60, 76, 81, 69}));            // −2 +2 +2 −2
}

TEST_CASE("tintinnabuli: stepwise process in a scene, and it survives save/resume") {
    std::string text = melodyScene(R"({ "mode": "sequence", "sequence": [-7, -6, -5, -4, -3, -2, -1, 0, -1, -2, -3, -4, -5, -6] })",
                                   R"({ "source": "m", "positions": [2], "process": "step" })");
    SceneConfig sc = parseText(text.c_str());
    auto v = notesByVoice(sc, kQuarter * 40, 2);
    REQUIRE(v[0].size() == v[1].size());
    int prev = kNoTPitch;
    for (std::size_t i = 0; i < v[0].size(); ++i) {
        prev = tintinnabuliStep(v[0][i], prev, kAmTriad(), 2);
        CHECK_EQ(v[1][i], prev);
    }
    Engine a; std::string err; REQUIRE(a.prepare(sc, &err));
    renderRange(a, kQuarter * 13, noteValue(1, 96));
    Json st = saveRuntimeState(a);
    auto tail = renderRange(a, kQuarter * 40, noteValue(1, 96));
    Engine b; REQUIRE(b.prepare(sc, &err)); REQUIRE(loadRuntimeState(b, st, &err));
    CHECK(tail == renderRange(b, kQuarter * 40, noteValue(1, 96)));
}

TEST_CASE("tintinnabuli: alternation advances on notes or on every rhythmic event; the first sign is settable") {
    const char* mel = R"({ "mode": "sequence", "sequence": [0, 1, 2, 3] }, "pattern": { "rhythm": "x.xx.x" })";
    auto t = [&](const char* tint) { return notesByVoice(parseText(melodyScene(mel, tint).c_str()), kQuarter * 6, 2)[1]; };
    // M: A4 . B4 C5 . D5
    CHECK(t(R"({ "source": "m", "positions": [1, -1] })") == (std::vector<int>{72, 69, 76, 72}));                       // notes only (default)
    CHECK(t(R"({ "source": "m", "positions": [1, -1], "advance": "events" })") == (std::vector<int>{72, 72, 69, 72}));  // + . + − + −
    CHECK(t(R"({ "source": "m", "positions": [1, -1], "start": "inferior" })") == (std::vector<int>{64, 72, 69, 76}));
    CHECK(t(R"({ "source": "m", "positions": [-1, 1], "start": "inferior" })") == (std::vector<int>{64, 72, 69, 76}));
}

TEST_CASE("exceptions: a deliberate note changes what sounds, never the rules underneath") {
    // Für Alina-like pairing: B-minor triad, first inferior an octave down; one marked exception.
    auto scene = [](const char* exceptions) {
        std::string s = R"({ "tonic": "B", "scale": "aeolian", "voices": [
            { "id": "m", "engine": "tintinnabuli-melody", "step": "1/4", "register": "B4", "range": ["C3", "C7"], "gate": 0.9,
              "melody": { "mode": "ascend-away", "center": 0, "phrases": [1, 2, 3, 4] } },
            { "id": "t", "engine": "tintinnabuli", "range": ["C1", "C8"],
              "tintinnabuli": { "source": "m", "positions": [-1, 1], "octave": -1, "triad": "minor" } )";
        if (exceptions) s += std::string(R"(, "exceptions": )") + exceptions;
        return parseText((s + " } ] }").c_str());
    };
    auto plain = notesByVoice(scene(nullptr), kQuarter * 16, 2);
    auto byNote = notesByVoice(scene(R"([ { "note": 6, "pitch": "C#4" } ])"), kQuarter * 16, 2);
    auto byBar = notesByVoice(scene(R"([ { "bar": 2, "beat": 2, "pitch": "C#4" } ])"), kQuarter * 16, 2);
    REQUIRE(plain[1].size() == byNote[1].size());
    for (std::size_t i = 0; i < plain[1].size(); ++i) CHECK_EQ(byNote[1][i], i == 5 ? 61 : plain[1][i]);
    CHECK(byBar[1] == byNote[1]);                                       // bar 2, beat 2 is the 6th note
    CHECK(byNote[0] == plain[0]);                                       // the M-voice is untouched
    auto silent = notesByVoice(scene(R"([ { "note": 3, "rest": true } ])"), kQuarter * 16, 2);
    CHECK_EQ(silent[1].size() + 1, plain[1].size());
    // an exception in the M-voice: the T-voice follows what sounds, the M rules continue unchanged
    SceneConfig sc = scene(nullptr);
    NoteException e; e.note = 2; e.pitch = 74;
    sc.voices[0].exceptions.push_back(e);
    auto mx = notesByVoice(sc, kQuarter * 16, 2);
    for (std::size_t i = 0; i < plain[0].size(); ++i) CHECK_EQ(mx[0][i], i == 1 ? 74 : plain[0][i]);
    PitchClassSet bm = PitchClassSet::of({0, 3, 7}).transposed(11);
    CHECK_EQ(mx[1][1], tintinnabuliPitch(74, bm, 1, false) - 12);
}

// Melody timeline as "beat:pitch:length" (beats from the start, length in beats).
static std::vector<std::string> timeline(const SceneConfig& sc, MusicalTime end) {
    std::vector<std::string> out; std::map<int, MusicalTime> on;
    for (const auto& e : renderScene(sc, end)) {
        if ((e.status & 0xF0) == 0x90) { if (e.voice == 0) on[e.d1] = e.time; }   // offs at stop carry no voice
        else if (on.count(e.d1)) {
            out.push_back(std::to_string(on[e.d1] / kQuarter) + ":" + std::to_string(e.d1) + ":" + std::to_string((e.time - on[e.d1]) / kQuarter));
            on.erase(e.d1);
        }
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return std::stoi(a) < std::stoi(b); });
    return out;
}

TEST_CASE("phrasing: final-note length, phrase rests and every boundary treatment") {
    // descend-toward (n = 1): B4 A4 | ascend-away (n = 1): A4 B4 — the centre A4 is shared.
    auto run = [](const char* phrasing) {
        std::string s = std::string(R"({ "tonic": "A", "scale": "aeolian", "voices": [
            { "id": "m", "engine": "tintinnabuli-melody", "step": "1/4", "register": "A4", "range": ["C3", "C7"], "gate": 1.0,
              "melody": { "mode": ["descend-toward", "ascend-away"], "center": 0, "phrases": [1, 1], "phrasing": )") + phrasing + " } } ] }";
        return timeline(parseText(s.c_str()), kQuarter * 8);
    };
    using V = std::vector<std::string>;
    CHECK(run(R"({ "boundary": "retrigger", "final": 2, "rest": 1 })") == (V{"0:71:1", "1:69:2", "4:69:1", "5:71:2"}));
    CHECK(run(R"({ "boundary": "rest", "final": "1/2", "rest": 0 })") == (V{"0:71:1", "1:69:2", "4:69:1", "5:71:2", "7:71:1"}));
    CHECK(run(R"({ "boundary": "retrigger", "final": 2, "rest": 0 })") == (V{"0:71:1", "1:69:2", "3:69:1", "4:71:2", "6:71:1", "7:69:1"}));
    CHECK(run(R"({ "boundary": "tie", "final": 2, "rest": 1 })") == (V{"0:71:1", "1:69:4", "5:71:2"}));
    CHECK(run(R"({ "boundary": "merge", "final": 2, "rest": 1 })") == (V{"0:71:1", "1:69:1", "2:71:2", "5:71:1", "6:69:1", "7:71:1"}));
    CHECK(run(R"({ "boundary": "omit", "final": 2, "rest": 1 })") == (V{"0:71:1", "1:69:2", "4:71:2", "7:71:1"}));
    CHECK(run(R"({ "boundary": "extend", "final": 2, "rest": 1 })") == (V{"0:71:1", "1:69:3", "5:71:2"}));
    std::string err;
    parseText(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody", "pattern": { "rhythm": "x." },
                    "melody": { "phrasing": { "rest": 1 } } } ] })", &err);
    CHECK(err.find("rhythm") != std::string::npos);
    parseText(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody", "step": "1/4",
                    "melody": { "phrasing": { "final": "1/8" } } } ] })", &err);
    CHECK(err.find("final") != std::string::npos);
}

TEST_CASE("phrasing: phrase-length structures") {
    auto lengths = [](const char* phrases) {
        std::string s = std::string(R"({ "voices": [ { "id": "m", "engine": "tintinnabuli-melody", "melody": { "phrases": )") + phrases + " } } ] }";
        SceneConfig sc = parseText(s.c_str());
        return std::vector<int>(sc.voices[0].melody.phraseLengths.begin(), sc.voices[0].melody.phraseLengths.end());
    };
    CHECK(lengths(R"({ "shape": "arch", "max": 4 })") == (std::vector<int>{1, 2, 3, 4, 3, 2, 1}));
    CHECK(lengths(R"({ "shape": "ascending", "max": 7 })") == (std::vector<int>{1, 2, 3, 4, 5, 6, 7}));
    CHECK(lengths(R"({ "shape": "fibonacci", "count": 6 })") == (std::vector<int>{1, 1, 2, 3, 5, 8}));
    CHECK(lengths(R"({ "shape": "descending", "max": 3 })") == (std::vector<int>{3, 2, 1}));
    CHECK(lengths("[2, 0, 5]") == (std::vector<int>{2, 0, 5}));
}

TEST_CASE("tintinnabuli: harmonic changes move M but never the strict T-triad") {
    SceneConfig sc = parseText(melodyScene(R"({ "mode": "expand", "center": 2, "phrases": [1, 2, 3, 4] })",
                                           R"({ "source": "m", "positions": [1, -1] })").c_str());
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    auto ev = renderRange(e, kQuarter * 8, noteValue(1, 96));
    OutBuffer out;
    e.apply({CommandType::SetHarmony, -1, 0, ScaleLibrary::builtin().indexOf("major"), 1}, out);   // → C major
    auto ev2 = renderRange(e, kQuarter * 4 * 8, noteValue(1, 96));
    ev.insert(ev.end(), ev2.begin(), ev2.end());
    std::vector<int> m, t;
    for (const auto& x : ev) if ((x.status & 0xF0) == 0x90) (x.voice == 0 ? m : t).push_back(x.d1);
    REQUIRE(m.size() == t.size());
    for (std::size_t i = 0; i < m.size(); ++i)
        CHECK_EQ(t[i], tintinnabuliPitch(m[i], kAmTriad(), i % 2 ? -1 : 1, false));
}

TEST_CASE("tintinnabuli: the M collection is independent of the triad (Fratres-style)") {
    // M in A phrygian-dominant (with C#), T on the A-minor triad: the T-voice never takes C#.
    SceneConfig sc = parseText(melodyScene(R"({ "mode": "expand", "center": 0, "phrases": [1, 2, 3, 4, 5, 6, 7] })",
                                           R"({ "source": "m", "positions": [-1, 1] })", "phrygian-dominant").c_str());
    auto v = notesByVoice(sc, kQuarter * 48, 2);
    bool sawCSharp = false;
    REQUIRE(v[0].size() == v[1].size());
    for (std::size_t i = 0; i < v[0].size(); ++i) {
        sawCSharp |= v[0][i] % 12 == 1;
        CHECK_EQ(v[1][i], tintinnabuliPitch(v[0][i], kAmTriad(), i % 2 ? 1 : -1, false));
        CHECK(kAmTriad().has(v[1][i]));
    }
    CHECK(sawCSharp);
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
