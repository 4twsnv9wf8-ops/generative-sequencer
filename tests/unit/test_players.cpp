// The Satie and Markov players as the app writes them (apple/App/Numerus/Ensemble.swift): a motif voice whose
// motif is its source's line (rests as null, lengths in sixteenths), in each of the three manners, and a Markov
// voice learning from the melody as it plays. Each loads, and each sounds.
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
struct On { int ch; int key; };
void collect(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<On>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0) v->push_back({(ev[i].bytes[0] & 0x0F) + 1, ev[i].bytes[1]});
}
const char* kScene = R"({ "schemaVersion": 1, "seed": "0x5eed0100", "tempo": 120, "tonic": "A", "scale": "aeolian", "beatsPerBar": 4,
  "voices": [
    { "id": "phrase", "engine": "steps", "port": 0, "channel": 1, "step": "1/16", "register": "A4", "range": ["A2", "A6"],
      "pattern": { "pitch": [0], "rhythm": "x..............." } },
    { "id": "keys", "engine": "live", "port": 7, "channel": 1, "live": { "range": ["C0", "C8"] } },
    { "id": "p2", "name": "Satie", "engine": "motif", "port": 0, "channel": 2, "step": "1/16", "gate": 0.97, "chordFollow": "key",
      "register": "A4", "range": ["E4", "A5"], "velocity": [50, 66],
      "ornament": { "mode": "ornamental", "rate": 0.12, "length": "1/16" },
      "humanize": { "timing": 10, "drift": 0.6, "velocity": 5 },
      "motif": { "develop": 0.5, "drift": 0.0, "transpose": 2, "notes": [0, 1, null, 2, 4], "durations": [8, 8, 4, 4, 8],
                 "form": "A A' A A'", "weights": { "transposition": 3, "extension": 1, "ornamentation": 2, "fragmentation": 1 },
                 "silence": [12, 24] } },
    { "id": "p3", "name": "Satie 2", "engine": "motif", "port": 0, "channel": 3, "step": "1/16", "gate": 0.97, "chordFollow": "key",
      "register": "A4", "range": ["E4", "A5"], "velocity": [48, 64],
      "ornament": { "mode": "modal", "rate": 0.3, "length": "1/16", "resolution": "phrase" },
      "motif": { "develop": 0.9, "drift": 0.0, "transpose": 2, "notes": [0, 1, null, 2, 4], "durations": [4, 4, 2, 2, 4],
                 "form": "A A A' A'", "weights": { "transposition": 2, "extension": 2, "fragmentation": 1, "ornamentation": 3, "diminution": 1, "augmentation": 1 },
                 "silence": [2, 8] } },
    { "id": "p4", "name": "Satie 3", "engine": "motif", "port": 0, "channel": 4, "step": "1/16", "gate": 0.97, "chordFollow": "key",
      "register": "A4", "range": ["A3", "A5"], "velocity": [60, 72],
      "motif": { "develop": 0.0, "drift": 0.0, "transpose": 2, "notes": [0, 1, null, 2, 4], "durations": [8, 8, 4, 4, 8],
                 "form": "A", "weights": { "transposition": 1, "augmentation": 1, "reharmonization": 2 }, "silence": [4, 8],
                 "textures": [ { "chord": [0, -7], "velocity": 42 }, { "chord": [0, -2, -4, -7, -9, -14], "velocity": 94 },
                               { "chord": [0, -4, -7], "velocity": 30 }, { "chord": [0, -2, -4, -7, -9, -14], "velocity": 94 } ] } },
    { "id": "p5", "name": "Satie 4", "engine": "motif", "port": 0, "channel": 5, "step": "1/16", "register": "A4", "range": ["E4", "A5"],
      "motif": { "develop": 0.5, "generate": 6, "finalHold": 8, "form": "A A' A A'", "silence": [12, 24] } },
    { "id": "p6", "name": "Markov", "engine": "markov", "port": 0, "channel": 6, "step": "1/8", "register": "A4", "range": ["E3", "A5"],
      "velocity": [56, 72],
      "markov": { "order": 2, "rhythmOrder": 1, "change": 0.25, "novelty": 0.08, "length": 16, "from": "phrase", "listen": true } },
    { "id": "p7", "name": "Markov 2", "engine": "markov", "port": 0, "channel": 7, "step": "1/8", "register": "A4", "range": ["E3", "A5"],
      "markov": { "order": 2, "rhythmOrder": 1, "change": 1.0, "novelty": 0.0, "length": 16, "from": "keys", "listen": true,
                  "learn": [ { "notes": [0, 2, 4, null, 2, 0, 4, 2], "durations": [1, 1, 2, 1, 1, 2, 1, 3] } ] } } ] })";
} // namespace

TEST_CASE("players: Satie in three manners and Markov learning from the melody load and sound") {
    gs_host* h = gs_host_create();
    char err[256] = {};
    REQUIRE(gs_host_load_json(h, kScene, err, 256) == 1);
    std::vector<On> got;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, collect, &got); };
    run(0.05);
    gs_phrase a{};
    a.length = 4 * GS_PHRASE_TPQ; a.bar = 4 * GS_PHRASE_TPQ;
    const int16_t degs[] = {0, 2, 4, 3, 1, 2, 0, -1};
    for (int i = 0; i < 8; ++i) a.notes[a.count++] = {degs[i], 0, 90, 800, i * GS_PHRASE_TPQ / 2, GS_PHRASE_TPQ / 2};
    REQUIRE(gs_host_voice_set_phrase(h, 0, &a, 2) == 1);
    gs_host_play(h);
    run(24.0);                                                     // twelve bars at 120
    std::map<int, int> n;
    for (const auto& o : got) ++n[o.ch];
    CHECK(n[1] > 40);                                              // the melody
    CHECK(n[2] > 4);                                               // Gymnopédie
    CHECK(n[3] > 8);                                               // Gnossienne
    CHECK(n[4] > 8);                                               // Ogive, in chords
    CHECK(n[5] > 4);                                               // a motif of its own
    CHECK(n[6] > 8);                                               // Markov, learning
    // what Markov plays is in the melody's manner: its notes are the melody's pitch classes
    std::map<int, int> mel, mk;
    for (const auto& o : got) { if (o.ch == 1) ++mel[o.key % 12]; if (o.ch == 6) ++mk[o.key % 12]; }
    int inside = 0, all = 0;
    for (const auto& [k, c] : mk) { all += c; if (mel.count(k)) inside += c; }
    CHECK(all > 0);
    CHECK(inside * 10 >= all * 7);
    // seeded with a line (as the app seeds it with its source's line as written), with nothing to listen to (the
    // keyboard silent): it plays from the start, only the line's own degrees (0, 2, 4 in A aeolian: A, C, E)
    CHECK(n[7] > 8);
    int seeded = 0, other = 0;
    for (const auto& o : got) if (o.ch == 7) { const int pc = o.key % 12; if (pc == 9 || pc == 0 || pc == 4) ++seeded; else ++other; }
    CHECK(seeded > 0);
    CHECK(other == 0);
    gs_host_destroy(h);
}

// Material, technique, direction (docs/UNIFIED.md): a change to how a player plays leaves what it has learned and
// where it is. A Markov player's settings changed, or the scene loaded again while stopped, or Stop then Play: it
// keeps what it heard. Only new material to learn from starts it again. A Satie player developed otherwise, its
// motif the same: it goes on in its form rather than starting over.
namespace {
std::string levelsScene(const char* change, const char* develop, const char* learn) {
    std::string s = R"({ "schemaVersion": 1, "seed": "0x5eed0100", "tempo": 120, "tonic": "A", "scale": "aeolian", "beatsPerBar": 4,
  "voices": [
    { "id": "phrase", "engine": "steps", "port": 0, "channel": 1, "step": "1/16", "register": "A4", "range": ["A2", "A6"],
      "pattern": { "pitch": [0], "rhythm": "x..............." } },
    { "id": "p2", "name": "Satie", "engine": "motif", "port": 0, "channel": 2, "step": "1/16", "register": "A4", "range": ["E4", "A5"],
      "motif": { "develop": DEVELOP, "drift": 0.0, "transpose": 2, "notes": [0, 1, null, 2, 4], "durations": [2, 2, 1, 1, 2],
                 "form": "A A' A A'", "silence": [1, 2] } },
    { "id": "p6", "name": "Markov", "engine": "markov", "port": 0, "channel": 6, "step": "1/8", "register": "A4", "range": ["E3", "A5"],
      "markov": { "order": 2, "rhythmOrder": 1, "change": CHANGE, "novelty": 0.08, "length": 16, "from": "phrase", "listen": true,
                  "learn": [ { "notes": LEARN, "durations": [1, 1, 2, 1] } ] } } ] })";
    auto put = [&](const char* k, const char* v) { s.replace(s.find(k), std::strlen(k), v); };
    put("DEVELOP", develop); put("CHANGE", change); put("LEARN", learn);
    return s;
}
void noSink(void*, const gs_midi*, int) {}
} // namespace

TEST_CASE("players: a change of technique keeps what a player learned and where it is") {
    gs_host* h = gs_host_create();
    char err[256] = {};
    const std::string a = levelsScene("0.25", "0.9", "[0, 2, 4, 2]");
    REQUIRE(gs_host_load_json(h, a.c_str(), err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, noSink, nullptr); };
    gs_snapshot snap{};
    auto heard = [&] { gs_host_snapshot(h, &snap); return snap.voices[2].markov_heard; };
    auto phrases = [&] { gs_host_snapshot(h, &snap); return snap.voices[1].motif_phrases; };
    run(0.05);
    gs_phrase m{};
    m.length = 4 * GS_PHRASE_TPQ; m.bar = 4 * GS_PHRASE_TPQ;
    const int16_t degs[] = {0, 2, 4, 3, 1, 2, 0, -1};
    for (int i = 0; i < 8; ++i) m.notes[m.count++] = {degs[i], 0, 90, 800, i * GS_PHRASE_TPQ / 2, GS_PHRASE_TPQ / 2};
    REQUIRE(gs_host_voice_set_phrase(h, 0, &m, 2) == 1);
    gs_host_play(h);
    run(16.0);
    const uint32_t h1 = heard(), p1 = phrases();
    CHECK(h1 > 8);
    CHECK(p1 > 3);
    // its settings changed while playing: it goes on from what it heard; Satie, developed less, goes on in its form
    const std::string b = levelsScene("1.0", "0.5", "[0, 2, 4, 2]");
    REQUIRE(gs_host_change_json(h, b.c_str(), -1, err, 256) == 1);
    run(8.0);
    const uint32_t h2 = heard();
    CHECK(h2 >= h1);
    CHECK(phrases() > p1);
    // Stop then Play
    gs_host_stop(h);
    run(0.2);
    gs_host_play(h);
    run(0.5);
    CHECK(heard() >= h2);
    // loaded again while stopped (as the app writes a scene when nothing plays), then played
    gs_host_stop(h);
    run(0.2);
    const uint32_t h3 = heard();
    CHECK(h3 > 8);
    const std::string c = levelsScene("0.0", "0.5", "[0, 2, 4, 2]");
    REQUIRE(gs_host_reload_json(h, c.c_str(), err, 256) == 1);
    run(0.2);
    CHECK(heard() >= h3);
    gs_host_play(h);
    run(4.0);
    const uint32_t h4 = heard();
    CHECK(h4 >= h3);
    // new material: it starts again from that
    const std::string d = levelsScene("0.0", "0.5", "[0, 1, 3, 1]");
    REQUIRE(gs_host_change_json(h, d.c_str(), -1, err, 256) == 1);
    run(2.5);
    CHECK(heard() < h4 / 2);
    // another scene loaded (another piece opened): nothing carried
    run(8.0);
    gs_host_stop(h);
    run(0.2);
    CHECK(heard() > 8);
    REQUIRE(gs_host_load_json(h, d.c_str(), err, 256) == 1);
    run(0.2);
    CHECK(heard() == 0);
    gs_host_destroy(h);
}
