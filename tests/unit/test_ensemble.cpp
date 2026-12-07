// The Compose ensemble (docs/ENSEMBLE.md): players are added and removed by handing the engine an edited scene
// at a bar line. Players that did not change play straight on with everything set live.
#include <cmath>
#include <cstring>
#include <string>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
const char* kBase = R"({ "seed": 7, "tempo": 80, "tonic": "A", "scale": "aeolian", "voices": [
    { "id": "phrase", "engine": "steps", "channel": 1, "step": "1/16", "register": "A4",
      "pattern": { "pitch": [0], "rhythm": "x..............." } },
    { "id": "p1", "engine": "tintinnabuli", "channel": 2, "register": "A3",
      "tintinnabuli": { "source": "phrase", "positions": [-1] } },
    { "id": "p2", "engine": "steps", "channel": 3, "step": "1/16", "register": "A4",
      "pattern": { "pitch": [0], "rhythm": "x..............." },
      "phasing": { "mode": "continuous", "manual": true, "transition": "1 bars", "hold": "1 bars" } } ] })";
// p1 removed; a canon of the phasing copy added
const char* kEdited = R"({ "seed": 7, "tempo": 80, "tonic": "A", "scale": "aeolian", "voices": [
    { "id": "phrase", "engine": "steps", "channel": 1, "step": "1/16", "register": "A4",
      "pattern": { "pitch": [0], "rhythm": "x..............." } },
    { "id": "p2", "engine": "steps", "channel": 3, "step": "1/16", "register": "A4",
      "pattern": { "pitch": [0], "rhythm": "x..............." },
      "phasing": { "mode": "continuous", "manual": true, "transition": "1 bars", "hold": "1 bars" } },
    { "id": "p3", "engine": "canon", "channel": 4, "canon": { "source": "p2", "delay": "2 beats", "octave": -1 } },
    { "id": "p4", "engine": "steps", "channel": 5, "step": "1/16", "register": "A4",
      "pattern": { "pitch": [0], "rhythm": "x..............." },
      "phasing": { "mode": "continuous", "manual": true, "transition": "1 bars", "hold": "1 bars" } } ] })";
}

TEST_CASE("ensemble: an edited scene keeps what the unchanged players were doing") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_json(h, kBase, err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr); };
    auto snap = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return s; };
    run(0.05);
    gs_phrase a{};
    a.length = 4 * GS_PHRASE_TPQ; a.bar = 4 * GS_PHRASE_TPQ;
    for (int i = 0; i < 4; ++i) a.notes[a.count++] = {static_cast<int16_t>(i), 0, 90, 800, i * GS_PHRASE_TPQ, GS_PHRASE_TPQ};
    REQUIRE(gs_host_voice_set_phrase(h, 0, &a, 2) == 1);
    REQUIRE(gs_host_voice_set_phrase(h, 2, &a, 2) == 1);
    gs_host_play(h);
    run(0.2);
    gs_host_set_tempo(h, 96);
    gs_host_set_key(h, 2, snap().scale, 0);                       // D, at once
    gs_host_voice_set(h, 2, 5, 9);                                // the phasing copy to channel 9
    gs_host_voice_set(h, 2, 1, 1);                                // and up an octave
    gs_host_voice_phase(h, 2, 2, 0);                              // one step ahead
    gs_host_mute(h, 0, 1);                                        // the melody silenced
    run(3.5);
    gs_snapshot s = snap();
    const double offset = s.voices[2].phase_offset;
    REQUIRE(offset > 0.5);
    const uint32_t cycles = s.voices[2].cycles;
    REQUIRE(gs_host_change_json(h, kEdited, -1, err, 256) == 1);
    run(3.0);
    s = snap();
    REQUIRE(s.voice_count == 4);
    CHECK(std::abs(s.voices[3].phase_offset) < 0.01);             // a phasing copy that comes in late is in unison
    CHECK(std::abs(s.bpm - 96) < 0.01);                           // the tempo set live
    CHECK(s.tonic == 2);                                          // the key set live
    CHECK(s.voices[1].channel == 9);                              // the copy, now second, as set live
    CHECK(s.voices[1].octave == 1);
    CHECK(s.voices[0].muted == 1);
    CHECK(std::abs(s.voices[1].phase_offset - offset) < 0.01);    // still a step ahead
    CHECK(s.voices[1].cycles > cycles);                           // and counting on, not begun again
    gs_phrase b{};
    REQUIRE(gs_host_voice_get_phrase(h, 0, &b) == 1);             // the melody as it was handed over
    CHECK(b.count == 4);
    REQUIRE(gs_host_voice_get_phrase(h, 1, &b) == 1);
    CHECK(b.count == 4);
    CHECK(s.voices[2].channel == 4);                              // the new canon plays
    gs_host_destroy(h);
}

TEST_CASE("ensemble: where a pattern began is reported as heard, so a playhead moves on smoothly") {
    // Rendering runs ahead of now. The snapshot gives the start of the cycle heard now (not the one already being
    // rendered), and the cycle's length in beats: read every 8 ms, the place in the cycle only goes forward, and
    // comes round once a cycle.
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_json(h, kBase, err, 256) == 1);
    gs_host_set_lookahead_ms(h, 40);
    uint64_t ns = 1'000'000;
    for (; ns < 50'000'000; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr);
    gs_phrase a{};
    a.length = 4 * GS_PHRASE_TPQ; a.bar = 4 * GS_PHRASE_TPQ;
    for (int i = 0; i < 4; ++i) a.notes[a.count++] = {static_cast<int16_t>(i), 0, 90, 800, i * GS_PHRASE_TPQ, GS_PHRASE_TPQ / 2};
    REQUIRE(gs_host_voice_set_phrase(h, 0, &a, 2) == 1);
    gs_host_play(h);
    double last = -1;
    int wraps = 0, back = 0, reads = 0;
    double beats = 0;
    for (int k = 0; k < 2000; ++k) {                              // 16 s at 80 bpm: about five cycles of a bar
        for (int j = 0; j < 4; ++j) { gs_host_process(h, ns, nullptr, nullptr); ns += 2'000'000; }
        gs_snapshot s{};
        gs_host_snapshot(h, &s);
        const auto& v = s.voices[0];
        if (!s.playing || v.cycle_start < 0 || v.cycle_beats <= 0) continue;
        beats = v.cycle_beats;
        const double at = std::fmod(s.position_beats - v.cycle_start, v.cycle_beats) / v.cycle_beats;
        CHECK(s.position_beats >= v.cycle_start);
        ++reads;
        if (last >= 0) {
            if (at < last - 0.5) ++wraps;
            else if (at < last - 1e-9) ++back;
        }
        last = at;
    }
    CHECK(reads > 1500);
    CHECK(std::abs(beats - 4.0) < 1e-9);
    CHECK_EQ(back, 0);
    CHECK(wraps >= 4);
    CHECK(wraps <= 6);
    gs_host_destroy(h);
}

TEST_CASE("ensemble: a change over bars is a transition: busy until it ends, then the new scene plays on") {
    // Form's way into the next section: from the next bar line, over two bars (the structure halfway).
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_json(h, kBase, err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr); };
    auto snap = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return s; };
    gs_host_play(h);
    run(0.5);
    const uint32_t gen = snap().scene_generation;
    REQUIRE(gs_host_change_json_over(h, kEdited, -1, 2, err, 256) == 1);
    run(4.0);                                                     // past the bar line: the transition under way
    CHECK(gs_host_change_json_over(h, kBase, -1, 0, err, 256) == 0);
    CHECK(std::string(err).find("still arriving") != std::string::npos);
    run(8.0);                                                     // two bars at 80 bpm, and more
    gs_snapshot s = snap();
    CHECK(s.scene_generation != gen);
    CHECK(s.voice_count == 4);
    CHECK(s.playing == 1);
    CHECK(gs_host_change_json_over(h, kBase, -1, 0, err, 256) == 1);   // ended: another change is taken
    gs_host_destroy(h);
}
