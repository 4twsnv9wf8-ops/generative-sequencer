// The ostinato (docs/ENSEMBLE.md §4): independent cycles, pedal, octaves, syncopation, room for a delay, development.
#include <cstring>
#include <set>
#include <string>
#include "genseq/host_c.h"
#include "genseq/ostinato.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
OstinatoSpec frahm() {
    OstinatoSpec s;
    for (int8_t d : {0, 2, 4}) s.vocab.push_back(d);
    s.steps = 16; s.pulses = 7;
    for (uint8_t a : {1, 0, 0, 0, 0}) s.accents.push_back(a);
    return s;
}
}

TEST_CASE("ostinato: the rhythm is spread evenly, from the downbeat, and turns") {
    OstinatoSpec s = frahm();
    uint8_t on[32]{};
    CHECK_EQ(ostinatoOnsets(s, on), 7);
    CHECK(on[0] == 1);
    s.rotation = 1;
    uint8_t r[32]{};
    ostinatoOnsets(s, r);
    for (int i = 0; i < 16; ++i) CHECK(r[(i + 1) % 16] == on[i]);
}

TEST_CASE("ostinato: pitch, accents and rhythm are cycles of their own; the period is where they meet") {
    OstinatoSpec s = frahm();                         // 3 notes, 5 accents, 7 notes in 16 sixteenths
    Pattern p;
    ostinatoPattern(s, p);
    CHECK_EQ(p.pitch.length, 3);
    CHECK_EQ(p.velocity.length, 5);
    CHECK_EQ(p.rhythm.length, 16);
    CHECK(p.pitch.advance == AdvanceMode::PerTrigger);
    CHECK(p.velocity.advance == AdvanceMode::PerTrigger);
    CHECK_EQ(ostinatoPeriod(s), 15 * 16);             // 15 notes for pitch and accents to meet; 15 cycles of 7 notes
    Phrase ph;
    ostinatoPhrase(s, 128, 4 * kPhraseTPQ, 7, ph);
    REQUIRE(ph.notes.size() == 56);                   // 8 cycles of 7
    for (std::size_t i = 0; i < ph.notes.size(); ++i) {
        CHECK(ph.notes[i].degree == s.vocab[i % 3]);
        CHECK((ph.notes[i].vel == s.velHigh) == (i % 5 == 0));
    }
}

TEST_CASE("ostinato: a pedal every k-th note, the line's octaves on its own notes") {
    OstinatoSpec s = frahm();
    s.pedalEvery = 2; s.pedal = 0;
    s.octaves.push_back(0); s.octaves.push_back(1);
    // the line: 0 2 4 0 2 4 … with octaves 0 1 0 1 …; the pedal between every two
    CHECK_EQ(ostinatoPitchCycle(s), 12);
    for (int n = 0; n < 24; ++n) {
        const PitchRef r = ostinatoPitch(s, n);
        if (n % 2 == 1) { CHECK(r.degree == 0); CHECK(r.octave == -1); continue; }
        const int j = n / 2;
        CHECK(r.degree == s.vocab[j % 3]);
        CHECK(r.octave == j % 2);
    }
}

TEST_CASE("ostinato: syncopation moves notes off the beat, never the first") {
    OstinatoSpec s = frahm();
    s.pulses = 4;                                     // on every beat
    s.syncopation = 1000;
    uint8_t on[32]{};
    CHECK_EQ(ostinatoOnsets(s, on), 4);
    CHECK(on[0] == 1);
    CHECK(on[4] == 0); CHECK(on[8] == 0); CHECK(on[12] == 0);
    CHECK(on[3] == 1); CHECK(on[7] == 1); CHECK(on[11] == 1);
}

TEST_CASE("ostinato: room for a delay: no note where an echo of an earlier one will sound") {
    OstinatoSpec s = frahm();
    s.pulses = 16;                                    // every sixteenth
    s.delaySteps = 3; s.delayRepeats = 2;             // a dotted eighth, two echoes heard
    uint8_t on[32]{};
    const int n = ostinatoOnsets(s, on);
    CHECK(n < 16);
    CHECK(on[0] == 1);
    std::set<int> echoes;
    for (int t = 0; t < 16; ++t) if (on[t]) for (int r = 1; r <= 2; ++r) echoes.insert(t + 3 * r);
    for (int t = 0; t < 16; ++t) if (on[t]) {
        for (int u = 0; u < t; ++u) if (on[u]) { CHECK(t - u != 3); CHECK(t - u != 6); }
    }
}

TEST_CASE("ostinato: development is one change a stage, the same for the same seed, and stage 0 is as given") {
    OstinatoSpec s = frahm();
    const char* what = nullptr;
    OstinatoSpec same = ostinatoDevelop(s, 99, 0, &what);
    CHECK(what == nullptr);
    Pattern a, b;
    ostinatoPattern(s, a); ostinatoPattern(same, b);
    CHECK(a == b);
    std::set<std::string> kinds;
    OstinatoSpec prev = s;
    for (int k = 1; k <= 24; ++k) {
        OstinatoSpec d = ostinatoDevelop(s, 99, k, &what);
        REQUIRE(what != nullptr);
        kinds.insert(what);
        Pattern pd, pp;
        ostinatoPattern(d, pd); ostinatoPattern(prev, pp);
        CHECK(!(pd == pp));                                              // each stage is heard
        OstinatoSpec again = ostinatoDevelop(s, 99, k, nullptr);
        Pattern pa; ostinatoPattern(again, pa);
        CHECK(pa == pd);
        CHECK(d.vocab.size() >= 2);
        CHECK(d.pulses >= 3);
        prev = d;
    }
    CHECK(kinds.size() >= 5);
}

TEST_CASE("ostinato: handed to a voice, it plays its cycles") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* scene = R"({ "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "o", "engine": "steps", "channel": 1, "step": "1/16", "register": "C4",
          "pattern": { "pitch": [0], "rhythm": "x..............." }, "humanize": { "timing": 0 } } ] })";
    REQUIRE(gs_host_load_json(h, scene, err, 256) == 1);
    gs_ostinato o{};
    o.vocab[0] = 0; o.vocab[1] = 2; o.vocab[2] = 4; o.vocab_count = 3;
    o.steps = 16; o.pulses = 8; o.vel_low = 70; o.vel_high = 100; o.gate = 450;
    o.accents[0] = 1; o.accents[1] = 0; o.accents[2] = 0; o.accent_count = 3;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) {
        for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr);
    };
    run(0.05);
    REQUIRE(gs_host_voice_set_ostinato(h, 0, &o, 2) == 1);
    gs_host_play(h);
    run(2.1);                                         // a bar at 120: eight notes
    gs_phrase p{};
    REQUIRE(gs_host_voice_get_phrase(h, 0, &p) == 1);
    CHECK(p.count >= 8);
    gs_snapshot sn{};
    gs_host_snapshot(h, &sn);
    const uint32_t c0 = sn.voices[0].cycles;
    CHECK(sn.voices[0].var_pending == 0);
    run(4.0);                                         // two more bars: two more cycles of the rhythm
    gs_host_snapshot(h, &sn);
    CHECK(sn.voices[0].cycles >= c0 + 2);
    CHECK_EQ(sn.voices[0].cycle_len, 16);
    CHECK(gs_ostinato_period(&o) == 3 * 16);
    char what[64];
    gs_ostinato d{};
    gs_ostinato_develop(&o, 5, 3, &d, what, 64);
    CHECK(std::strlen(what) > 0);
    gs_host_destroy(h);
}
