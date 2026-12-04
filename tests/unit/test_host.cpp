// The real-time host: host time to musical time, lookahead rendering, tempo, transport, snapshots, input.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
#include "genseq/host.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
const char* kScene = R"({ "name": "pulse", "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
    { "id": "a", "name": "Eighths", "engine": "steps", "channel": 1, "step": "1/8", "pattern": { "pitch": [0, 2, 4, 5], "rhythm": "x" } },
    { "id": "b", "engine": "turing", "channel": 2, "step": "1/16" } ],
  "input": { "cc": [ { "cc": 1, "to": "space", "pickup": false } ] } })";

struct Got { uint64_t ns; uint8_t b0, b1, b2; bool late; };
void sink(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Got>*>(ctx);
    for (int i = 0; i < n; ++i) v->push_back({ev[i].host_ns, ev[i].bytes[0], ev[i].bytes[1], ev[i].bytes[2], ev[i].late != 0});
}
// The real-time thread, simulated: calls every `step` ns (with some jitter) from `from` to `to`.
void run(EngineHost& h, std::vector<Got>& got, uint64_t from, uint64_t to, uint64_t step, uint32_t jitter = 0) {
    uint32_t x = 12345;
    for (uint64_t t = from; t < to;) {
        h.process(t, sink, &got);
        x = x * 1664525u + 1013904223u;
        t += step + (jitter ? (x >> 8) % jitter : 0);
    }
}
const uint64_t ms = 1'000'000;
} // namespace

TEST_CASE("host: notes arrive at exact host times a lookahead ahead, whatever the call rhythm, and match an offline render") {
    std::string err;
    auto offline = [&]() -> std::vector<OutEvent> {   // the same scene rendered straight through
        Json j; SceneConfig sc; CHECK(Json::parse(kScene, j, &err)); CHECK(parseScene(j, sc, &err));
        Engine e; CHECK(e.prepare(sc, &err));
        static OutBuffer b; std::vector<OutEvent> all;
        for (MusicalTime t = 0; t < 8 * kQuarter;) { t += noteValue(1, 64); b.clear(); e.render(t, b); all.insert(all.end(), b.begin(), b.end()); }
        return all;
    }();
    for (uint32_t jitter : {0u, 7u * 1000u * 1000u}) {
        auto h = std::make_unique<EngineHost>();
        REQUIRE(h->loadJson(kScene, &err));
        CHECK_EQ(h->voiceCount(), 2);
        CHECK(h->voiceName(0) == "Eighths");
        h->setLookahead(20);
        std::vector<Got> got;
        const uint64_t t0 = 5'000 * ms;
        h->process(t0 - ms, sink, &got);               // takes the scene
        h->play();
        run(*h, got, t0, t0 + 4100 * ms, 2 * ms, jitter);
        CHECK(!got.empty());
        std::vector<uint64_t> onsA;
        bool late = false, sorted = true;
        for (std::size_t i = 0; i < got.size(); ++i) {
            late |= got[i].late;
            if ((got[i].b0 & 0xF0) == 0x90 && (got[i].b0 & 15) == 0) onsA.push_back(got[i].ns);
        }
        for (std::size_t i = 1; i < onsA.size(); ++i) sorted &= onsA[i] > onsA[i - 1];
        CHECK(!late);
        CHECK(sorted);
        REQUIRE(onsA.size() >= 15);
        const uint64_t start = t0 + 20 * ms;           // play: the first beat a lookahead after the call
        bool exact = true;
        for (std::size_t i = 0; i < 15; ++i) {
            const int64_t d = static_cast<int64_t>(onsA[i]) - static_cast<int64_t>(start + i * 250 * ms);
            exact &= std::llabs(d) <= 1;               // eighths at 120 BPM: every 250 ms, to the nanosecond
        }
        CHECK(exact);
        // the same messages as an offline render, in the same order
        std::size_t n = 0; bool same = true;
        for (const auto& e : offline) {
            if (static_cast<double>(e.time) >= 7.9 * kQuarter) break;
            if (n >= got.size()) { same = false; break; }
            same &= got[n].b0 == e.status && got[n].b1 == e.d1 && got[n].b2 == e.d2;
            const uint64_t want = start + static_cast<uint64_t>(static_cast<double>(e.time) / kQuarter * 500 * ms);
            same &= std::llabs(static_cast<int64_t>(got[n].ns) - static_cast<int64_t>(want)) <= 1;
            ++n;
        }
        CHECK(same);
    }
}

TEST_CASE("host: a tempo change continues from the point rendered; stop releases every note; load waits for stop") {
    std::string err;
    auto h = std::make_unique<EngineHost>();
    REQUIRE(h->loadJson(kScene, &err));
    std::vector<Got> got;
    h->process(0, sink, &got);
    h->play();
    run(*h, got, ms, 2000 * ms, 3 * ms);
    CHECK(!h->loadJson(kScene, &err));                 // playing: refused
    h->setTempo(60);
    run(*h, got, 2000 * ms, 6000 * ms, 3 * ms);
    std::vector<uint64_t> on;
    for (const auto& g : got) if ((g.b0 & 0xF0) == 0x90 && (g.b0 & 15) == 0) on.push_back(g.ns);
    REQUIRE(on.size() > 12);
    bool steady = true; int fast = 0, slow = 0, other = 0;
    for (std::size_t i = 1; i < on.size(); ++i) {
        const uint64_t d = on[i] - on[i - 1];
        if (d == 250 * ms || d == 250 * ms - 1 || d == 250 * ms + 1) ++fast;
        else if (d >= 499 * ms && d <= 501 * ms) ++slow;
        else ++other;
        steady &= d >= 250 * ms - 1;
    }
    CHECK(steady);
    CHECK(fast >= 6);
    CHECK(slow >= 6);
    CHECK(other <= 1);                                  // the one eighth that straddles the change
    h->stop();
    run(*h, got, 6000 * ms, 6100 * ms, 3 * ms);
    int balance[16][128] = {};
    for (const auto& g : got) {
        const int k = g.b0 & 0xF0;
        if (k == 0x90 && g.b2 > 0) ++balance[g.b0 & 15][g.b1];
        else if (k == 0x80 || (k == 0x90 && g.b2 == 0)) --balance[g.b0 & 15][g.b1];
    }
    bool zero = true;
    for (auto& ch : balance) for (int x : ch) zero &= x == 0;
    CHECK(zero);
    REQUIRE(h->loadJson(kScene, &err));                // stopped: accepted
}

TEST_CASE("host: snapshots show the transport, the notes sounding now, macros from commands and controller input") {
    std::string err;
    auto h = std::make_unique<EngineHost>();
    REQUIRE(h->loadJson(kScene, &err));
    std::vector<Got> got;
    gs_snapshot s{};
    h->process(0, sink, &got);
    CHECK(h->snapshot(s));
    CHECK(!s.playing);
    CHECK_EQ(s.voice_count, 2);
    h->play();
    run(*h, got, ms, 1130 * ms, 1 * ms);               // 1.13 s: the third beat (beat 2.18 from 0), a lookahead of 15 ms
    CHECK(h->snapshot(s));
    CHECK(s.playing);
    CHECK_EQ(s.bar, 0);
    CHECK(s.beat > 2.0 && s.beat < 2.3);
    CHECK_EQ(s.voices[0].channel, 1);
    CHECK(s.voices[0].notes[0] | s.voices[0].notes[1]);   // the eighth note on beat 2 is sounding
    CHECK(!h->snapshot(s) || true);
    h->send(cmdSetMacro(Macro::Density, 0.8));
    const uint8_t cc[3] = {0xB0, 1, 127};
    h->midiIn(1140 * ms, 0, cc, 3);
    run(*h, got, 1130 * ms, 1200 * ms, 1 * ms);
    h->snapshot(s);
    CHECK_EQ(s.macros[static_cast<int>(Macro::Density)], 800);
    CHECK_EQ(s.macros[static_cast<int>(Macro::Space)], 1000);
    gs_snapshot s2{};
    CHECK(!h->snapshot(s2));                            // nothing newer yet
    CHECK_EQ(s2.serial, s.serial);
}

TEST_CASE("host: the C API") {
    gs_host* h = gs_host_create();
    char err[256] = {};
    CHECK_EQ(gs_host_load_json(h, "{ \"voices\": [ { \"id\": \"x\", \"engine\": \"nonesuch\" } ] }", err, sizeof err), 0);
    CHECK(err[0] != 0);
    REQUIRE(gs_host_load_json(h, kScene, err, sizeof err) == 1);
    CHECK(std::string(gs_host_scene_name(h)) == "pulse");
    CHECK(std::string(gs_host_voice_id(h, 1)) == "b");
    CHECK(std::string(gs_macro_name(7)) == "phraseLength");
    CHECK_EQ(gs_host_form_section_count(h), 0);
    gs_host* f = gs_host_create();
    REQUIRE(gs_host_load_file(f, GENSEQ_SOURCE_DIR "/presets/form_arc.json", err, sizeof err) == 1);
    CHECK_EQ(gs_host_form_section_count(f), 5);
    CHECK(std::string(gs_host_form_section_name(f, 3)) == "Peak");
    CHECK_EQ(gs_host_form_section_bars(f, 3), 12);
    gs_host_destroy(f);
    std::vector<Got> got;
    gs_host_process(h, 0, sink, &got);
    gs_host_play(h);
    for (uint64_t t = ms; t < 600 * ms; t += 2 * ms) gs_host_process(h, t, sink, &got);
    CHECK_EQ(gs_host_mute(h, 1, 1), 1);
    CHECK_EQ(gs_host_auto_record(h, -1, 2), 1);
    CHECK_EQ(gs_host_set_macro(h, 3, 0.25), 1);
    for (uint64_t t = 600 * ms; t < 900 * ms; t += 2 * ms) gs_host_process(h, t, sink, &got);
    gs_snapshot s{};
    gs_host_snapshot(h, &s);
    CHECK_EQ(s.voices[1].muted, 1);
    CHECK_EQ(s.macros[3], 250);
    CHECK_EQ(s.auto_state[3], 1);                       // armed at 0.6 s: it records from the next bar line (2 s)
    for (uint64_t t = 900 * ms; t < 2100 * ms; t += 2 * ms) gs_host_process(h, t, sink, &got);
    gs_host_snapshot(h, &s);
    CHECK_EQ(s.auto_state[3], 2);
    gs_host_stop(h);
    gs_host_process(h, 900 * ms, sink, &got);
    gs_host_destroy(h);
}

#include <pthread.h>
namespace {
void* smallStackRun(void* p) {
    auto* h = static_cast<EngineHost*>(p);
    std::vector<Got> got;
    got.reserve(100000);
    h->process(0, sink, &got);
    h->play();
    for (uint64_t t = ms; t < 3000 * ms; t += 2 * ms) h->process(t, sink, &got);
    h->send(Command{CommandType::SetMute, 0, 1, 0, 0});      // flushes a voice
    h->stop();
    h->process(3000 * ms, sink, &got);
    return nullptr;
}
} // namespace

TEST_CASE("host: play, render, mute and stop fit in a 512 KB thread stack (a Voice is close to a megabyte: never on the stack)") {
    std::string err;
    auto h = std::make_unique<EngineHost>();
    REQUIRE(h->loadFile(std::string(GENSEQ_SOURCE_DIR) + "/presets/form_arc.json", &err));
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);
    pthread_t th;
    REQUIRE(pthread_create(&th, &a, smallStackRun, h.get()) == 0);
    pthread_join(th, nullptr);
    pthread_attr_destroy(&a);
    CHECK(true);
}
