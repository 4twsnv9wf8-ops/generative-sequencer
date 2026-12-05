// Each voice on a MIDI channel of its own, changed live: what sounds ends on the old channel, what follows starts
// on the new one, Stop then Play keeps it, and Save as writes it.
#include <map>
#include <vector>
#include "genseq/host_c.h"
#include "genseq/json.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
struct Msg { uint64_t ns; uint8_t b0, b1, b2; };
void collect(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Msg>*>(ctx);
    for (int i = 0; i < n; ++i) if (ev[i].bytes[0] >= 0x80 && ev[i].bytes[0] < 0xA0) v->push_back({ev[i].host_ns, ev[i].bytes[0], ev[i].bytes[1], ev[i].bytes[2]});
}
bool on(const Msg& m) { return (m.b0 & 0xF0) == 0x90 && m.b2 > 0; }
// every note-on ended by a note-off on its own channel
bool balanced(const std::vector<Msg>& ms) {
    std::map<int, int> open;
    for (const auto& m : ms) {
        const int key = (m.b0 & 0x0F) * 128 + m.b1;
        if (on(m)) ++open[key]; else if (open[key] > 0) --open[key]; else return false;
    }
    for (const auto& [k, n] : open) if (n) return false;
    return true;
}
} // namespace

TEST_CASE("channels: a voice moved to another channel live; its notes end where they began; kept and saved") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "gate": 1.5, "pattern": { "pitch": [0, 2, 4, 5], "rhythm": "x" } },
        { "id": "b", "engine": "steps", "channel": 2, "step": "1/4", "pattern": { "pitch": [0], "rhythm": "x" } } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    std::vector<Msg> got;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, collect, &got); };
    gs_host_play(h); run(1.03);                                     // mid-note: the gate is longer than the step
    CHECK(gs_host_voice_set(h, 0, 5, 0) == 0);                       // 1 … 16 only
    CHECK(gs_host_voice_set(h, 0, 5, 17) == 0);
    REQUIRE(gs_host_voice_set(h, 0, 5, 10) == 1);
    const uint64_t changed = ns;
    run(1.5);
    gs_snapshot s{}; gs_host_snapshot(h, &s);
    CHECK_EQ(int(s.voices[0].channel), 10);
    CHECK_EQ(int(s.voices[1].channel), 2);                           // the other voice stays
    int before = 0, after = 0, stray = 0;
    for (const auto& m : got) {
        if (!on(m) || (m.b0 & 0x0F) == 1) continue;                  // voice b
        if (m.ns < changed) { before += (m.b0 & 0x0F) == 0; }
        else if (m.ns > changed + 200'000'000) { after += (m.b0 & 0x0F) == 9; stray += (m.b0 & 0x0F) == 0; }
    }
    CHECK(before > 0);
    CHECK(after > 0);
    CHECK_EQ(stray, 0);
    gs_host_stop(h); run(0.1);
    CHECK(balanced(got));                                            // the note held across the change ended on channel 1
    got.clear();
    gs_host_play(h); run(1.0);                                       // Stop then Play keeps it
    int kept = 0;
    for (const auto& m : got) if (on(m) && (m.b0 & 0x0F) != 1) kept += (m.b0 & 0x0F) == 9 ? 1 : -100;
    CHECK(kept > 0);
    gs_host_snapshot(h, &s);
    char* saved = gs_scene_with_live(json, &s, "Moved", err, 256);
    REQUIRE(saved != nullptr);
    Json j; REQUIRE(Json::parse(saved, j));
    CHECK_EQ(int((*j.get("voices"))[0].get("channel")->asInt()), 10);
    CHECK_EQ(int((*j.get("voices"))[1].get("channel")->asInt()), 2);
    gs_free(saved);
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}
