// Section transitions (docs/FORM.md, "Transitions"). Suspend writes the section playing again with one more voice:
// a held fifth (a drone) in the next section's key, with the scene's key set to it. The players already there go
// on (the app keeps them silent), and the drone sounds the new key's tonic and fifth.
#include <set>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
struct Ev { int ch; int key; double ms; };
void keep(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Ev>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
        v->push_back({(ev[i].bytes[0] & 0x0F) + 1, ev[i].bytes[1], static_cast<double>(ev[i].host_ns) / 1e6});
}
std::string scene(const char* tonic, const char* scale, bool bridge) {
    std::string s = std::string(R"({ "schemaVersion": 1, "seed": "0x5eed0100", "tempo": 120, "tonic": ")") + tonic + R"(", "scale": ")" + scale + R"(", "beatsPerBar": 4,
  "voices": [
    { "id": "a", "engine": "steps", "port": 0, "channel": 1, "step": "1/8", "register": "A4", "range": ["A2", "A6"],
      "pattern": { "pitch": [0, 2, 4, 2], "rhythm": "x" } })";
    if (bridge) s += R"(,
    { "id": "bridge", "name": "Bridge", "engine": "drone", "port": 0, "channel": 3, "register": "A2", "range": ["E2", "E3"],
      "velocity": [52, 52], "drone": { "mode": "tonic-fifth", "retriggerBars": 2, "followHarmony": false } })";
    return s + " ] }";
}
} // namespace

TEST_CASE("transitions: Suspend's bridge sounds a fifth in the next key while the players go on") {
    gs_host* h = gs_host_create();
    char err[256] = {};
    const bool loaded = gs_host_load_json(h, scene("A", "aeolian", false).c_str(), err, 256) == 1;
    CHECK(loaded);
    if (!loaded) { gs_host_destroy(h); return; }
    std::vector<Ev> got;
    uint64_t ns = 1'000'000;
    gs_host_process(h, ns, keep, &got);
    gs_host_play(h);
    for (uint64_t end = ns + 3'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, keep, &got);
    CHECK(gs_host_change_json(h, scene("D", "dorian", true).c_str(), -1, err, 256) == 1);
    const std::size_t before = got.size();
    for (uint64_t end = ns + 12'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(h, ns, keep, &got);
    std::set<int> drone;
    int a = 0;
    double lastA = 0, gapA = 0;
    for (std::size_t i = before; i < got.size(); ++i) {
        if (got[i].ch == 3) drone.insert(got[i].key % 12);
        if (got[i].ch == 1) { if (a) gapA = std::max(gapA, got[i].ms - lastA); lastA = got[i].ms; ++a; }
    }
    CHECK(drone == (std::set<int>{2, 9}));                                // D and A: the next key's tonic and fifth
    CHECK(a > 30);                                                         // the player went on
    CHECK(gapA < 600);                                                     // without a gap (an eighth is 250 ms)
    gs_host_destroy(h);
}
