// Relationships between players (docs/ENSEMBLE.md, "Relationships"): one player listening to another, written as
// an envelope its notes trigger, routed to the listener. "Makes room for" thins the listener while the other plays
// (density down); "swells with" raises its velocity. Nothing is written into either voice, so neither is rebuilt.
#include <cstring>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
struct Ev { int ch; int key; int vel; double ms; };
void keep(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Ev>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
        v->push_back({(ev[i].bytes[0] & 0x0F) + 1, ev[i].bytes[1], ev[i].bytes[2], static_cast<double>(ev[i].host_ns) / 1e6});
}
// A, on channel 1, plays the first two bars of every four; B, on channel 2, sixteenths throughout.
std::string scene(const char* modulation) {
    std::string s = R"({ "schemaVersion": 1, "seed": "0x5eed0100", "tempo": 120, "tonic": "A", "scale": "aeolian", "beatsPerBar": 4,
  "voices": [
    { "id": "a", "engine": "steps", "port": 0, "channel": 1, "step": "1/8", "register": "A4", "range": ["A2", "A6"],
      "pattern": { "pitch": [0, 2, 4, 2], "rhythm": "xxxxxxxxxxxxxxxx................" } },
    { "id": "b", "engine": "steps", "port": 0, "channel": 2, "step": "1/16", "register": "A3", "range": ["A1", "A5"],
      "pattern": { "pitch": [0, 4], "rhythm": "x", "velocity": [70] } } ] MOD })";
    const std::string m = modulation[0] ? std::string(", \"modulation\": ") + modulation : std::string();
    s.replace(s.find("MOD"), 3, m);
    return s;
}
// B's notes while A plays (bars 1–2 of each four) and while it rests (bars 3–4): count and mean velocity.
struct Split { int on = 0, off = 0; double velOn = 0, velOff = 0; };
Split run(const std::string& json, const std::string& later = std::string()) {
    gs_host* h = gs_host_create();
    char err[256] = {};
    const bool loaded = gs_host_load_json(h, json.c_str(), err, 256) == 1;
    CHECK(loaded);
    if (!loaded) { gs_host_destroy(h); return Split{}; }
    std::vector<Ev> got;
    uint64_t ns = 1'000'000;
    gs_host_process(h, ns, keep, &got);
    gs_host_play(h);
    const double t0 = 1.0;
    if (!later.empty()) {                                                // played a while, then the relation added
        for (uint64_t end = ns + 3'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, keep, &got);
        CHECK(gs_host_change_json(h, later.c_str(), -1, err, 256) == 1);
        for (uint64_t end = ns + 5'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, keep, &got);
        got.clear();
    }
    for (uint64_t end = ns + 32'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, keep, &got);
    gs_host_destroy(h);
    Split s;
    for (const auto& e : got) if (e.ch == 2) {
        const double bar = (e.ms - t0) / 2000.0;                       // a bar is two seconds at 120
        const int inCycle = static_cast<int>(bar) % 4;
        const double frac = bar - static_cast<int>(bar);
        if (bar < 4 || frac < 0.1) continue;                            // the first cycle, and each bar's edge
        if (inCycle < 2) { ++s.on; s.velOn += e.vel; } else { ++s.off; s.velOff += e.vel; }
    }
    if (s.on) s.velOn /= s.on;
    if (s.off) s.velOff /= s.off;
    return s;
}
const char* kEnv = R"("sources": [ { "id": "r0", "shape": "envelope", "trigger": "a", "on": "notes", "attack": "0", "hold": "1/8", "decay": "1/4" } ])";
} // namespace

TEST_CASE("relations: a player makes room for another, or swells with it") {
    const Split plain = run(scene(""));
    CHECK(plain.on > 50);
    CHECK(plain.off > 50);
    const Split room = run(scene((std::string("{ ") + kEnv + R"(, "routes": [ { "from": "r0", "to": "density", "voice": "b", "depth": -0.4 } ] })").c_str()));
    CHECK(room.off * 10 >= plain.off * 9);                                // where A rests, B as before
    CHECK(room.on * 2 < room.off);                                        // where A plays, B thinned
    const Split swell = run(scene((std::string("{ ") + kEnv + R"(, "routes": [ { "from": "r0", "to": "velocity", "voice": "b", "depth": 0.2 } ] })").c_str()));
    CHECK(swell.velOn > swell.velOff + 15);
    CHECK(swell.on * 10 >= plain.on * 9);                                 // as many notes
    // added while playing: the voices play on, and the relation takes hold
    const Split added = run(scene(""), scene((std::string("{ ") + kEnv + R"(, "routes": [ { "from": "r0", "to": "density", "voice": "b", "depth": -0.4 } ] })").c_str()));
    CHECK(added.on * 2 < added.off);
}
