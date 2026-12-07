// Direction kept apart from material and technique (docs/UNIFIED.md, "Material, technique, direction"): where the
// hand has set the macros stays where it is when the piece is edited (a scene change), when it is written again while
// stopped, and through Stop then Play; another scene loaded starts from its own. A movement written as automation
// goes on where it was in its loop when the scene is edited around it.
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
void none(void*, const gs_midi*, int) {}
std::string scene(bool second, const char* automation = "") {
    std::string s = R"({ "schemaVersion": 1, "seed": "0x1", "tempo": 120, "tonic": "A", "scale": "aeolian", "beatsPerBar": 4,
      "voices": [ { "id": "a", "engine": "steps", "port": 0, "channel": 1, "step": "1/8", "pattern": { "pitch": [0], "rhythm": "x" } } )";
    if (second) s += R"(, { "id": "b", "engine": "steps", "port": 0, "channel": 2, "step": "1/8", "pattern": { "pitch": [2], "rhythm": "x" } } )";
    s += "]";
    s += automation;
    s += " }";
    return s;
}
} // namespace

TEST_CASE("direction: the hand's macros stay through edits; a written movement keeps its place") {
    gs_host* h = gs_host_create();
    char err[256] = {};
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t e = ns + static_cast<uint64_t>(s * 1e9); ns < e; ns += 2'000'000) gs_host_process(h, ns, none, nullptr); };
    gs_snapshot snap{};
    auto macro = [&](int k) { gs_host_snapshot(h, &snap); return static_cast<int>(snap.macros[k]); };
    REQUIRE(gs_host_load_json(h, scene(false).c_str(), err, 256) == 1);
    run(0.05);
    gs_host_play(h);
    run(1.0);
    gs_host_set_macro(h, 1, 0.1);                                    // density, by hand
    run(0.5);
    CHECK(macro(1) == 100);
    REQUIRE(gs_host_change_json(h, scene(true).c_str(), -1, err, 256) == 1);   // a player added
    run(4.0);
    CHECK(macro(1) == 100);
    gs_host_stop(h); run(0.2); gs_host_play(h); run(0.5);
    CHECK(macro(1) == 100);
    gs_host_stop(h); run(0.2);
    REQUIRE(gs_host_reload_json(h, scene(false).c_str(), err, 256) == 1);      // written again, stopped
    run(0.2);
    gs_host_play(h); run(0.5);
    CHECK(macro(1) == 100);
    gs_host_stop(h); run(0.2);
    REQUIRE(gs_host_load_json(h, scene(false).c_str(), err, 256) == 1);        // another piece
    run(0.2);
    gs_host_play(h); run(0.5);
    CHECK(macro(1) == 500);
    // a written movement: space from 0.2 to 0.8 halfway through an eight-bar loop (sixteen seconds at 120)
    const char* lane = R"(, "automation": [ { "macro": "space", "bars": 8, "points": [[0, 0.2], [4, 0.8]] } ])";
    gs_host_stop(h); run(0.2);
    REQUIRE(gs_host_load_json(h, scene(false, lane).c_str(), err, 256) == 1);
    run(0.2);
    gs_host_play(h);
    run(5.0);                                                         // bar 3: still 0.2
    CHECK(macro(5) == 200);
    REQUIRE(gs_host_change_json(h, scene(true, lane).c_str(), -1, err, 256) == 1);   // edited at bar 4: the lane goes on
    run(6.0);                                                         // bar 6: past the loop's halfway point
    CHECK(macro(5) == 800);                                           // (restarted at the switch it would be 0.2)
    gs_host_destroy(h);
}

// The direction axes as Perform sets them (apple/App/Numerus/Direction.swift): Activity is density with space
// against it. At its lowest the players nearly stop; at its highest they play more than as written. A melody (steps),
// a Satie player (motif) and a Markov player, as the app writes them.
namespace {
struct Count { std::map<int, int> n; };
void counting(void* ctx, const gs_midi* ev, int k) {
    auto* c = static_cast<Count*>(ctx);
    for (int i = 0; i < k; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0) ++c->n[(ev[i].bytes[0] & 0x0F) + 1];
}
const char* kPlayers = R"({ "schemaVersion": 1, "seed": "0x5eed0100", "tempo": 120, "tonic": "A", "scale": "aeolian", "beatsPerBar": 4,
  "voices": [
    { "id": "phrase", "engine": "steps", "port": 0, "channel": 1, "step": "1/8", "register": "A4", "range": ["A2", "A6"],
      "pattern": { "pitch": [0, 2, 4, 3, 1, 2, 0, -1], "rhythm": "x" } },
    { "id": "p2", "engine": "motif", "port": 0, "channel": 2, "step": "1/16", "register": "A4", "range": ["E4", "A5"],
      "motif": { "develop": 0.5, "notes": [0, 1, null, 2, 4], "durations": [2, 2, 1, 1, 2], "form": "A A' A A'", "silence": [2, 4] } },
    { "id": "p3", "engine": "markov", "port": 0, "channel": 3, "step": "1/8", "register": "A4", "range": ["E3", "A5"],
      "markov": { "order": 2, "change": 0.25, "novelty": 0.08, "length": 16, "from": "phrase", "listen": true,
                  "learn": [ { "notes": [0, 2, 4, 2], "durations": [1, 1, 2, 1] } ] } } ] })";
Count activity(double a) {
    gs_host* h = gs_host_create();
    char err[256] = {};
    Count c;
    if (gs_host_load_json(h, kPlayers, err, 256) != 1) { gs_host_destroy(h); return c; }
    uint64_t ns = 1'000'000;
    gs_host_process(h, ns, counting, &c);
    gs_host_set_macro(h, 1, a);                                    // density
    gs_host_set_macro(h, 5, 1.0 - a);                              // space
    gs_host_play(h);
    for (uint64_t e = ns + 24'000'000'000ull; ns < e; ns += 2'000'000) gs_host_process(h, ns, counting, &c);
    gs_host_destroy(h);
    return c;
}
} // namespace

TEST_CASE("direction: Activity thins every player toward silence, or fills them") {
    const Count mid = activity(0.5), low = activity(0.0), high = activity(1.0);
    for (int ch = 1; ch <= 3; ++ch) {
        std::printf("     activity, channel %d: low %d, as written %d, high %d\n", ch, low.n.count(ch) ? low.n.at(ch) : 0,
                    mid.n.count(ch) ? mid.n.at(ch) : 0, high.n.count(ch) ? high.n.at(ch) : 0);
        CHECK(mid.n.count(ch) == 1);
        if (!mid.n.count(ch)) continue;
        CHECK(mid.n.at(ch) > 10);
        CHECK(low.n.count(ch) == 0 || low.n.at(ch) * 4 < mid.n.at(ch));
        CHECK(high.n.count(ch) && high.n.at(ch) >= mid.n.at(ch));
    }
}
