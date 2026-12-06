// The ostinato (docs/ENSEMBLE.md §4): independent cycles, pedal, octaves, syncopation, room for a delay, development.
#include <algorithm>
#include <cstring>
#include <vector>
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

TEST_CASE("ostinato: a rhythm drawn by hand plays as drawn, and develops a note at a time, the downbeat kept") {
    OstinatoSpec s = frahm();
    s.drawn = 0b1000100100100001U;                    // sixteenths 0, 5, 8, 11, 15
    s.delaySteps = 3; s.delayRepeats = 2;             // a drawn rhythm is not thinned for the echoes
    uint8_t on[32]{};
    CHECK_EQ(ostinatoOnsets(s, on), 5);
    for (int i = 0; i < 16; ++i) CHECK_EQ(on[i], static_cast<uint8_t>((s.drawn >> i) & 1U));
    std::set<uint32_t> seen;
    bool added = false, taken = false;
    for (int st = 1; st <= 40; ++st) {
        const char* what = nullptr;
        const OstinatoSpec d = ostinatoDevelop(s, 5, st, &what);
        CHECK((d.drawn & 1U) == 1U);
        CHECK(d.drawn != 0);
        seen.insert(d.drawn);
        if (what && std::string(what) == "a note added to the rhythm") added = true;
        if (what && std::string(what) == "a note taken out of the rhythm") taken = true;
    }
    CHECK(seen.size() > 2);
    CHECK(added);
    CHECK(taken);
}

TEST_CASE("ostinato: the line moves off a second or seventh with an echo that sounds with it") {
    OstinatoSpec s = frahm();
    s.vocab.clear();
    for (int8_t d : {0, 1, 2, 4}) s.vocab.push_back(d);
    s.drawn = 0b0001001001001001U;                    // every three sixteenths: each note meets the last one's echo
    s.delaySteps = 3; s.delayRepeats = 1; s.gate = 1000;
    auto clashesOf = [&](const OstinatoSpec& x) {
        PitchRef line[kMaxSteps];
        const int L = ostinatoLine(x, line, kMaxSteps);
        uint8_t on[32]{};
        const int k = ostinatoOnsets(x, on);
        int pos[32], nk = 0;
        for (int i = 0; i < 16; ++i) if (on[i]) pos[nk++] = i;
        auto when = [&](int j) { return (j / k) * 16 + pos[j % k]; };
        int c = 0;
        for (int i = 1; i < L; ++i)
            for (int j = 0; j < i; ++j)
                if (when(j) + 3 == when(i)) {
                    const int d = (((line[i].degree - line[j].degree) % 7) + 7) % 7;
                    if (d == 1 || d == 6) ++c;
                }
        for (int i = 0; i < L; ++i) CHECK(std::find(x.vocab.begin(), x.vocab.end(), line[i].degree) != x.vocab.end());
        return c;
    };
    OstinatoSpec off = s; off.avoidEchoes = false;
    CHECK(clashesOf(off) > 0);
    CHECK_EQ(clashesOf(s), 0);
    Pattern a, b;
    ostinatoPattern(s, a); ostinatoPattern(off, b);
    CHECK(!(a == b));
}

namespace {
struct Heard { std::vector<std::pair<uint64_t, gs_midi>> on; };
void hear(void* ctx, const gs_midi* e, int n) {
    for (int i = 0; i < n; ++i) if ((e[i].bytes[0] & 0xF0) == 0x90 && e[i].bytes[2] > 0) static_cast<Heard*>(ctx)->on.push_back({e[i].host_ns, e[i]});
}
}

TEST_CASE("ostinato: it follows the chords of another voice's cycle, slot by slot, where that voice is") {
    const char* scene = R"({ "seed": 7, "tempo": 80, "tonic": "A", "scale": "aeolian", "voices": [
        { "id": "chords", "engine": "steps", "channel": 1, "step": "1/16", "register": "A3",
          "pattern": { "pitch": [0], "rhythm": "x..............." } },
        { "id": "ost", "engine": "steps", "channel": 2, "step": "1/16", "register": "A3", "range": ["A1", "A6"],
          "pattern": { "pitch": [0], "rhythm": "x..............." } } ] })";
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_json(h, scene, err, 256) == 1);
    Heard heard;
    uint64_t ns = 1'000'000;
    for (; ns < 50'000'000; ns += 2'000'000) gs_host_process(h, ns, hear, &heard);
    gs_phrase a{};                                    // two bars; its one note marks where its cycle begins
    a.length = 8 * GS_PHRASE_TPQ; a.bar = 4 * GS_PHRASE_TPQ;
    a.notes[a.count++] = {0, 0, 90, 500, 0, GS_PHRASE_TPQ / 2};
    REQUIRE(gs_host_voice_set_phrase(h, 0, &a, 0) == 1);
    gs_ostinato o{};
    o.vocab[0] = 0; o.vocab_count = 1;
    o.steps = 16; o.pulses = 4; o.vel_low = o.vel_high = 80; o.gate = 450;
    o.chord_voice = 0; o.chord_slot = 16; o.chord_count = 2;
    o.chord_roots[0] = 0; o.chord_roots[1] = 3;       // i, then iv: A, then D
    REQUIRE(gs_host_voice_set_ostinato(h, 1, &o, 0) == 1);
    gs_host_play(h);
    for (; ns < 14'000'000'000ULL; ns += 2'000'000) gs_host_process(h, ns, hear, &heard);
    std::vector<uint64_t> starts;
    for (auto& [t, e] : heard.on) if ((e.bytes[0] & 0x0F) == 0) starts.push_back(t);
    REQUIRE(starts.size() >= 2);
    const uint64_t bar = 3'000'000'000ULL;            // 80 bpm
    int a_ = 0, d_ = 0, wrong = 0;
    for (auto& [t, e] : heard.on) {
        if ((e.bytes[0] & 0x0F) != 1 || t < starts[0]) continue;
        const uint64_t rel = (t - starts[0] + 10'000'000ULL) % (2 * bar);
        const int pc = e.bytes[1] % 12;
        if (rel < bar) { if (pc == 9) ++a_; else ++wrong; }
        else { if (pc == 2) ++d_; else ++wrong; }
    }
    CHECK(a_ >= 8);
    CHECK(d_ >= 8);
    CHECK_EQ(wrong, 0);
    const int8_t other[2] = {0, 4};                   // i, then v: E, now held by the chord voice and read from it
    REQUIRE(gs_host_voice_chords(h, 0, -1, 16, other, 2, 1) == 1);
    REQUIRE(gs_host_voice_chords(h, 1, 0, 0, nullptr, 0, 0) == 1);
    const uint64_t changed = ns + 200'000'000ULL;     // past what was already rendered
    for (; ns < 26'000'000'000ULL; ns += 2'000'000) gs_host_process(h, ns, hear, &heard);
    int e_ = 0;
    wrong = 0;
    for (auto& [t, e] : heard.on) {
        if ((e.bytes[0] & 0x0F) != 1 || t < changed) continue;
        const uint64_t rel = (t - starts[0] + 10'000'000ULL) % (2 * bar);
        const int pc = e.bytes[1] % 12;
        if (rel < bar) { if (pc != 9) ++wrong; }
        else { if (pc == 4) ++e_; else ++wrong; }
    }
    CHECK(e_ >= 8);
    CHECK_EQ(wrong, 0);
    gs_host_destroy(h);
}
