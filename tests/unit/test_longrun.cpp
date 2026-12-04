// Real-time safety, long-duration and golden-output tests.
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <map>
#include <new>
#include "genseq/engine.hpp"
#include "genseq/host.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

// ---- allocation counting (global operator new replacement for this test binary)
static std::atomic<bool> gCount{false};
static std::atomic<long> gAllocs{0};
void* operator new(std::size_t n) {
    if (gCount.load(std::memory_order_relaxed)) gAllocs.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    std::abort();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {   // used by std::stable_sort's buffer
    if (gCount.load(std::memory_order_relaxed)) gAllocs.fetch_add(1);
    return std::malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }

static SceneConfig preset(const char* name) {
    SceneConfig sc; std::string err;
    if (!loadSceneFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/" + name + ".json", sc, nullptr, &err)) std::printf("  %s\n", err.c_str());
    return sc;
}

static const char* kEnsemble = R"({
  "name": "ensemble", "seed": 77, "tempo": 92, "tonic": "D", "scale": "dorian",
  "voices": [
    { "id": "bass", "engine": "turing", "step": "1/16", "register": "D2", "range": ["A1","D3"], "weights": "root-fifth",
      "turing": { "length": 16, "knob": 0.97, "density": 6 }, "swing": 0.56 },
    { "id": "tb", "engine": "tintinnabuli", "channel": 2, "range": ["D3","D5"],
      "tintinnabuli": { "source": "bass", "positions": [2], "triad": "minor", "duration": "gate" }, "gate": 0.3 },
    { "id": "mel", "engine": "steps", "channel": 3, "step": "1/8", "rate": [97, 96], "register": "D4", "range": ["A3","D5"],
      "weights": "stepwise", "melodic": { "maxInterval": 4, "step": 2.0 },
      "steps": { "pitchLength": 7, "rhythmLength": 11, "density": 0.5 },
      "mutation": { "every": "bars", "bars": 4, "probability": 0.5 } },
    { "id": "pulse", "engine": "euclidean", "channel": 10, "step": "1/16", "register": "C3",
      "euclid": { "steps": 16, "pulses": 5, "accents": 2, "controlOnly": true } },
    { "id": "drone", "engine": "drone", "channel": 4, "register": "D1", "drone": { "mode": "tonic-fifth" } }
  ],
  "connections": [ { "from": "pulse", "to": "mel", "kind": "mutate" } ]
})";

TEST_CASE("realtime: render and commands do not allocate") {
    Json j; std::string err;
    REQUIRE(Json::parse(kEnsemble, j, &err));
    SceneConfig sc; REQUIRE(parseScene(j, sc, &err));
    Engine e; REQUIRE(e.prepare(sc, &err));
    static OutBuffer out;
    e.commands().push({CommandType::MutateNow, 2, 0, 0, 0});    // warm-up path
    gAllocs = 0; gCount = true;
    { void* probe = ::operator new(16); ::operator delete(probe); }   // prove the counter works
    CHECK_EQ(gAllocs.load(), 1);
    gAllocs = 0;
    for (MusicalTime t = 0; t < 32 * e.barLength();) {
        t += noteValue(1, 96);
        out.clear();
        e.drainCommands(out);
        e.render(t, out);
        if (t % e.barLength() == 0) {
            e.commands().push({CommandType::MutateNow, 0, 0, 0, 0});
            e.commands().push({CommandType::Undo, 2, 0, 0, 0});
            e.commands().push({CommandType::SetEuclidPulses, 3, 7, 0, 0});
        }
    }
    out.clear();
    e.apply({CommandType::SetMute, 4, 1, 0, 0}, out);
    e.apply({CommandType::SetHarmony, -1, 7, ScaleLibrary::builtin().indexOf("mixolydian"), 1}, out);
    e.render(40 * e.barLength(), out);
    e.panic(out);
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
}

TEST_CASE("realtime: Markov listening and commands, cellular generations and recording do not allocate") {
    Json j; std::string err;
    REQUIRE(Json::parse(R"({ "seed": 8, "tempo": 120, "voices": [
        { "id": "src", "engine": "steps", "step": "1/8", "steps": { "density": 0.8 } },
        { "id": "mk", "engine": "markov", "channel": 2, "step": "1/16", "markov": { "from": "src", "learn": [ { "notes": [0, 2, 4], "durations": [1, 2, 1] } ] } },
        { "id": "life", "engine": "cellular", "channel": 3, "step": "1/16", "mono": false, "cellular": { "type": "life", "start": "random", "rows": 8 } },
        { "id": "rule", "engine": "cellular", "channel": 4, "step": "1/16", "cellular": { "rule": 30, "start": "random" } },
        { "id": "rec", "engine": "steps", "channel": 5, "step": "1/16" } ] })", j, &err));
    SceneConfig sc; REQUIRE(parseScene(j, sc, &err));
    Engine e; REQUIRE(e.prepare(sc, &err));
    static OutBuffer out;
    gAllocs = 0; gCount = true;
    for (MusicalTime t = 0; t < 24 * e.barLength();) {
        t += noteValue(1, 96);
        out.clear();
        e.drainCommands(out);
        e.render(t, out);
        if (t % (4 * e.barLength()) == 0) {
            e.commands().push(cmdMarkov(1, MarkovOp::Learn, 0, 2));
            e.commands().push(cmdMarkov(1, MarkovOp::Forget));
            e.commands().push(cmdMarkov(1, MarkovOp::Listen, t % (8 * e.barLength()) == 0 ? 0 : 1));
            e.commands().push(cmdRecordPattern(4, 0, 2));
        }
    }
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
}

TEST_CASE("realtime: the long form, automation (recording, thinning, playing, hand) and macro modulation do not allocate") {
    SceneConfig sc = preset("automation_tides");
    sc.form.sections.resize(2);                       // reserved here, before the real-time thread starts
    sc.form.sections[0].bars = 3; sc.form.sections[0].macros[4] = 800; sc.form.sections[0].muteIds = {"pad"};
    sc.form.sections[1].bars = 2; sc.form.sections[1].macros[6] = 200; sc.form.sections[1].rampBars = 1; sc.form.sections[1].unmuteIds = {"pad"};
    std::string err;
    Engine e; REQUIRE(e.prepare(sc, &err));
    static OutBuffer out;
    gAllocs = 0; gCount = true;
    int n = 0;
    for (MusicalTime t = 0; t < 40 * e.barLength();) {
        t += noteValue(1, 96);
        out.clear();
        e.drainCommands(out);
        e.render(t, out);
        ++n;
        if (n % 384 == 0) e.commands().push(cmdAutoRecord(-1, 2));
        if (n % 3 == 0) e.commands().push(cmdSetMacro(Macro::Motion, (n % 1000) / 1000.0));
        if (n % 997 == 0) e.commands().push(cmdAutoLane(n % 2 ? -1 : 1, n % 3 == 0 ? AutoOp::Clear : AutoOp::Play));
        if (n % 1500 == 0) e.commands().push(cmdFormGoto(-1));
        if (n % 701 == 0) e.commands().push(cmdMacroMod(n % 2 ? -1 : n % kMacroCount, static_cast<ModShape>(n % 7), (1 + n % 9) * kQuarter, (n % 5 - 2) / 2.0));
    }
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
    CHECK(e.automation(Macro::Motion).points > 0);
}

static void nullSink(void*, const gs_midi*, int) {}

TEST_CASE("realtime: the host's process, commands, input, tempo changes and snapshots do not allocate") {
    auto h = std::make_unique<EngineHost>();
    std::string err;
    REQUIRE(h->loadFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/automation_tides.json", &err));
    const uint64_t ms = 1'000'000;
    h->process(0, nullSink, nullptr);
    h->play();
    gs_snapshot snap{};
    gAllocs = 0; gCount = true;
    int n = 0;
    for (uint64_t t = ms; t < 120'000 * ms; t += 3 * ms, ++n) {
        h->process(t, nullSink, nullptr);
        if (n % 50 == 0) h->send(cmdSetMacro(Macro::Tension, (n % 997) / 997.0));
        if (n % 700 == 0) h->setTempo(80 + n % 40);
        if (n % 7 == 0) { const uint8_t cc[3] = {0xB0, 1, static_cast<uint8_t>(n % 128)}; h->midiIn(t, 0, cc, 3); }
        if (n % 5 == 0) h->snapshot(snap);
        if (n == 30000) h->stop();
        if (n == 30010) h->play();
    }
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
    CHECK(snap.playing);
    CHECK_EQ(snap.late_events, 0u);
}

TEST_CASE("realtime: play and stop do not allocate, whatever the scene holds (names, written material, Markov corpora)") {
    const uint64_t ms = 1'000'000;
    for (const char* name : {"markov_answer", "satie_gnossienne", "form_arc", "glass_canon", "chorale_progression", "cellular_life_chords"}) {
        auto h = std::make_unique<EngineHost>();
        std::string err;
        REQUIRE(h->loadFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/" + name + ".json", &err));
        h->process(0, nullSink, nullptr);
        h->play();                                       // the first start: settings take their capacity
        for (uint64_t t = ms; t < 400 * ms; t += 3 * ms) h->process(t, nullSink, nullptr);
        h->stop();
        h->process(400 * ms, nullSink, nullptr);
        gAllocs = 0; gCount = true;
        for (int k = 0; k < 3; ++k) {
            const uint64_t t0 = (1000 + 1000 * k) * ms;
            h->play();
            for (uint64_t t = t0; t < t0 + 600 * ms; t += 3 * ms) h->process(t, nullSink, nullptr);
            h->stop();
            h->process(t0 + 600 * ms, nullSink, nullptr);
        }
        gCount = false;
        if (gAllocs.load()) std::printf("  %s: %ld allocations\n", name, gAllocs.load());
        CHECK_EQ(gAllocs.load(), 0);
    }
}

TEST_CASE("long run: 60 simulated minutes stay bounded and release every note") {
    Json j; std::string err;
    REQUIRE(Json::parse(kEnsemble, j, &err));
    SceneConfig sc; REQUIRE(parseScene(j, sc, &err));
    Engine e; REQUIRE(e.prepare(sc, &err));
    TempoMap tm(sc.bpm);
    MusicalTime end = tm.musicalAt(3600.0);
    static OutBuffer out;
    long notes = 0; std::size_t maxPending = 0;
    std::map<int, int> balance;
    MusicalTime last = 0; bool ordered = true;
    for (MusicalTime t = 0; t < end;) {
        t = std::min(end, t + noteValue(1, 16));
        out.clear();
        e.render(t, out);
        for (const auto& x : out) {
            ordered &= x.time >= last; last = x.time;
            int k = (x.status & 15) * 128 + x.d1;
            if ((x.status & 0xF0) == 0x90) { ++notes; ++balance[k]; }
            if ((x.status & 0xF0) == 0x80) --balance[k];
        }
        maxPending = std::max(maxPending, e.pendingCount());
    }
    out.clear();
    e.stop(out);
    for (const auto& x : out) --balance[(x.status & 15) * 128 + x.d1];
    CHECK(ordered);
    CHECK(notes > 10000);
    CHECK(maxPending < 64);
    for (auto& [k, b] : balance) CHECK_EQ(b, 0);
    CHECK_EQ(e.ownership().soundingCount(), 0);
    std::printf("  60 min: %ld notes, max pending %zu\n", notes, maxPending);
}

TEST_CASE("golden: preset output is unchanged (set GENSEQ_UPDATE_GOLDEN=1 to accept changes)") {
    const char* names[] = {"frahm_ostinato", "nocturnal_bass", "tintinnabuli_duet", "tintinnabuli_quartet", "tintinnabuli_modes", "tintinnabuli_paired",
    "reich_phase", "additive_motion", "isorhythmic_study", "glass_canon", "modal_pendulum", "euclidean_counterpoint", "autonomous_chamber_ensemble",
    "chorale_progression", "functional_drift", "species_counterpoint", "modal_drift_chorale", "tintinnabuli_harmony",
    "delay_ostinato", "echo_cascade", "breathing_ensemble", "live_tintinnabuli", "breathing_night",
    "satie_gymnopedie", "satie_gnossienne", "satie_sarabande", "satie_ogive",
    "markov_modal_line", "markov_answer", "cellular_sierpinski", "cellular_life_chords", "form_arc", "automation_tides", "macro_currents"};
    std::string path = std::string(GENSEQ_SOURCE_DIR) + "/tests/golden/presets.txt";
    std::map<std::string, std::string> stored;
    { std::ifstream f(path); std::string n, h; while (f >> n >> h) stored[n] = h; }
    bool update = std::getenv("GENSEQ_UPDATE_GOLDEN") != nullptr;
    std::map<std::string, std::string> now;
    for (auto name : names) {
        SceneConfig sc = preset(name);
        Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
        static OutBuffer out;
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint64_t x) { for (int k = 0; k < 8; ++k) { h ^= (x >> (8 * k)) & 0xFF; h *= 1099511628211ull; } };
        for (MusicalTime t = 0; t < 64 * e.barLength();) {
            t += noteValue(1, 96); out.clear(); e.render(t, out);
            for (const auto& x : out) { mix(static_cast<uint64_t>(x.time)); mix(x.port); mix(x.status); mix(x.d1); mix(x.d2); }
        }
        char buf[20]; std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
        now[name] = buf;
        if (!update) {
            if (!stored.count(name)) std::printf("  no golden hash for %s (run with GENSEQ_UPDATE_GOLDEN=1)\n", name);
            CHECK(stored.count(name) && stored[name] == buf);
        }
    }
    if (update) { std::ofstream f(path); for (auto& [n, h] : now) f << n << " " << h << "\n"; std::printf("  golden hashes written\n"); }
}

TEST_CASE("realtime: Satie presets (motifs, ornaments, Gravity) do not allocate") {
    for (const char* name : {"satie_gymnopedie", "satie_gnossienne", "satie_sarabande", "satie_ogive"}) {
        SceneConfig sc; std::string err;
        REQUIRE(loadSceneFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/" + name + ".json", sc, nullptr, &err));
        Engine e; REQUIRE(e.prepare(sc, &err));
        static OutBuffer out;
        gAllocs = 0; gCount = true;
        for (MusicalTime t = 0; t < 48 * e.barLength();) {
            t += noteValue(1, 96);
            out.clear();
            e.drainCommands(out);
            e.render(t, out);
            if (t % (8 * e.barLength()) == 0) {
                e.commands().push(cmdSetMacro(Macro::Space, (t / e.barLength()) % 16 == 0 ? 0.2 : 0.9));
                e.commands().push(cmdMotifReturn(sc.voices.size() > 1 ? 1 : 0));
                e.commands().push(cmdGravity((t / e.barLength()) % 16 == 0 ? 0.9 : 0.2));
            }
        }
        gCount = false;
        CHECK_EQ(gAllocs.load(), 0);
    }
}

TEST_CASE("realtime: Phase 4 performance, modulation and echoes do not allocate") {
    const char* text = R"({ "name": "p4", "seed": 5, "tempo": 104, "tonic": "A", "scale": "aeolian",
      "harmony": { "mode": "weighted", "rhythm": "1 bars" },
      "voices": [
        { "id": "m", "engine": "steps", "step": "1/8", "register": "A3", "range": ["E3","A5"], "steps": { "pitchLength": 7, "density": 0.7 },
          "humanize": { "timing": 12, "drift": 0.5, "velocity": 8, "gate": 0.2 }, "ratchet": { "probability": 0.2, "max": 4, "spacing": "accelerando" },
          "delayAware": { "density": 0.6, "pitch": true } },
        { "id": "e", "engine": "echo", "channel": 2, "echo": { "source": "m", "time": "3/16", "repeats": 6, "feedback": 0.7, "transpose": 1, "probability": 0.8 } },
        { "id": "b", "engine": "euclidean", "channel": 3, "step": "1/16", "register": "A1", "euclid": { "steps": 16, "pulses": 5 } } ],
      "modulation": { "sources": [ { "id": "l", "period": "4 bars" }, { "id": "r", "shape": "smooth", "period": "1 bars" },
                                   { "id": "env", "shape": "envelope", "trigger": "b", "decay": "1/4" } ],
        "routes": [ { "from": "l", "to": "octave", "voice": "m", "depth": 0.17 }, { "from": "r", "to": "pulses", "voice": "b", "depth": 0.2 },
                    { "from": "env", "to": "velocity", "depth": 0.2 } ] },
      "macros": { "space": 0.7, "motion": 0.7 },
      "delay": { "time": "3/16", "feedback": 0.5, "voices": ["m", "e"] },
      "cc": [ { "cc": 74, "from": "l", "voice": "m", "rate": 60 }, { "type": "pitchbend", "from": "r", "channel": 4 } ] })";
    Json j; std::string err;
    REQUIRE(Json::parse(text, j, &err));
    SceneConfig sc; REQUIRE(parseScene(j, sc, &err));
    Engine e; REQUIRE(e.prepare(sc, &err));
    static OutBuffer out;
    long notes = 0;
    gAllocs = 0; gCount = true;
    for (MusicalTime t = 0; t < 64 * e.barLength();) {
        t += noteValue(1, 96);
        out.clear();
        e.drainCommands(out);
        e.render(t, out);
        for (const auto& x : out) notes += (x.status & 0xF0) == 0x90;
        if (t % (8 * e.barLength()) == 0) e.commands().push(cmdSetMacro(Macro::Density, (t / e.barLength()) % 16 == 0 ? 0.2 : 0.8));
    }
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
    CHECK(notes > 500);
}

TEST_CASE("realtime: live input, bindings, learning and pads do not allocate") {
    const char* text = R"({ "name": "p5b", "seed": 6, "tempo": 112, "tonic": "D", "scale": "dorian",
      "harmony": { "progression": ["i", "IV", "i", "v"], "rhythm": "1 bars" },
      "voices": [
        { "id": "kb", "engine": "live", "live": { "range": ["C4", "C7"], "quantize": "scale" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "register": "D3", "range": ["D2", "D4"],
          "tintinnabuli": { "source": "kb", "positions": [-1, 2], "triad": "minor", "duration": "source" } },
        { "id": "cp", "engine": "counterpoint", "channel": 3, "register": "D2", "range": ["D2", "D4"], "counterpoint": { "source": "kb", "rhythm": "against" } },
        { "id": "e", "engine": "echo", "channel": 4, "echo": { "source": "kb", "time": "1/8", "repeats": 4 } },
        { "id": "tm", "engine": "turing", "channel": 5, "pattern": { "rhythm": "x-xx" } } ],
      "input": { "harmony": { "range": ["C2", "B3"], "quantize": "beat" },
                 "cc": [ { "cc": 1, "to": "space" }, { "cc": 64, "to": "hold" }, { "cc": 2, "to": "turingKnob", "voice": "tm", "pickup": false } ],
                 "notes": [ { "note": 24, "do": "advance" }, { "note": 25, "do": "mutate", "voice": "tm" } ] } })";
    Json j; std::string err;
    REQUIRE(Json::parse(text, j, &err));
    SceneConfig sc; REQUIRE(parseScene(j, sc, &err));
    Engine e; REQUIRE(e.prepare(sc, &err));
    static OutBuffer out;
    long notes = 0;
    gAllocs = 0; gCount = true;
    int k = 0;
    for (MusicalTime t = 0; t < 64 * e.barLength(); ++k) {
        const MusicalTime t0 = t;
        t += noteValue(1, 96);
        if (k % 12 == 0) {                                            // a player: notes, a chord now and then, controllers, pads
            const uint8_t p = static_cast<uint8_t>(62 + (k * 7) % 24);
            e.input().push({t0, 0, 0x90, p, static_cast<uint8_t>(50 + k % 60)});
            e.input().push({t0 + noteValue(1, 6), 0, 0x80, p, 0});
            if (k % 96 == 36) for (uint8_t q : {38, 41, 45}) { e.input().push({t0, 0, 0x90, q, 70}); e.input().push({t0 + noteValue(1, 2), 0, 0x80, q, 0}); }
            if (k % 48 == 0) e.input().push({t0, 0, 0xB0, 1, static_cast<uint8_t>((k * 3) % 128)});
            if (k % 240 == 0) e.input().push({t0, 0, 0xB0, 64, static_cast<uint8_t>(k % 480 ? 0 : 127)});
            if (k % 192 == 0) e.input().push({t0, 0, 0x90, static_cast<uint8_t>(24 + (k / 192) % 2), 100});
            if (k % 300 == 0) e.commands().push(cmdLearnCc(InputTarget::Macro, static_cast<int>(Macro::Tension)));
            if (k % 300 == 12) e.input().push({t0, 0, 0xB0, 20, static_cast<uint8_t>(k % 128)});
        }
        out.clear();
        e.drainCommands(out);
        e.render(t, out);
        for (const auto& x : out) notes += (x.status & 0xF0) == 0x90;
    }
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
    CHECK(notes > 500);
}

TEST_CASE("realtime: a scene transition does not allocate once prepared") {
    auto parse = [](const char* text) { Json j; SceneConfig sc; std::string err; Json::parse(text, j, &err); parseScene(j, sc, &err); return sc; };
    const SceneConfig A = parse(R"({ "seed": 4, "tempo": 110, "voices": [
        { "id": "a", "engine": "turing", "step": "1/8", "pattern": { "rhythm": "x" } },
        { "id": "t", "engine": "tintinnabuli", "channel": 2, "register": "C3", "range": ["C3", "C5"], "tintinnabuli": { "source": "a", "positions": [-1], "triad": "major" } },
        { "id": "g", "engine": "chords", "channel": 3, "register": "C4", "range": ["E3", "E5"] } ] })");
    const SceneConfig B = parse(R"({ "seed": 5, "tempo": 110, "tonic": "D", "scale": "dorian", "harmony": { "mode": "weighted", "rhythm": "1 bars" },
      "macros": { "density": 0.8 }, "voices": [
        { "id": "n", "engine": "euclidean", "channel": 4, "step": "1/16", "euclid": { "steps": 16, "pulses": 7 } },
        { "id": "a", "engine": "steps", "step": "1/8", "pattern": { "pitch": [0, 2, 4, 6], "rhythm": "xx-x" }, "humanize": { "timing": 5 } },
        { "id": "e", "engine": "echo", "channel": 5, "echo": { "source": "a", "time": "3/16", "repeats": 3 } } ] })");
    Engine e; std::string err; REQUIRE(e.prepare(A, &err));
    TransitionConfig tc; tc.bars = 4;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out;
    long notes = 0;
    gAllocs = 0; gCount = true;
    e.commands().push(cmdBeginTransition());
    for (MusicalTime t = 0; t < 16 * e.barLength();) {
        t += noteValue(1, 96);
        out.clear();
        e.drainCommands(out);
        e.render(t, out);
        for (const auto& x : out) notes += (x.status & 0xF0) == 0x90;
    }
    gCount = false;
    CHECK_EQ(gAllocs.load(), 0);
    CHECK_EQ(e.transitionPhase(), 0);
    CHECK(notes > 200);
}
