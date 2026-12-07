// A passage kept (docs/LISTENING.md): the engine's whole state taken at a bar line while playing, and a second
// host loaded with the scene and that state plays on exactly as the first went on from that bar line.
#include <cstdlib>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
struct Ev { int ch; int key; uint64_t ns; };
void keep(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Ev>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
        v->push_back({(ev[i].bytes[0] & 0x0F) + 1, ev[i].bytes[1], ev[i].host_ns});
}
std::string sceneText(const char* file) {
    char err[256] = {};
    char* p = gs_scene_resolve_file((std::string(GENSEQ_SOURCE_DIR) + "/presets/" + file).c_str(), err, 256);
    std::string s = p ? p : "";
    if (p) gs_free(p);
    return s;
}
// Where `b` (the first n notes) lies within `a`, by channel, key and the time between notes (to 1 ms): −1 if nowhere.
int within(const std::vector<Ev>& a, const std::vector<Ev>& b, std::size_t n) {
    if (b.size() < n) return -1;
    for (std::size_t k = 0; k + n <= a.size(); ++k) {
        bool same = true;
        for (std::size_t i = 0; i < n && same; ++i) {
            same = a[k + i].ch == b[i].ch && a[k + i].key == b[i].key;
            if (same && i > 0) {
                const double da = static_cast<double>(a[k + i].ns - a[k].ns), db = static_cast<double>(b[i].ns - b[0].ns);
                same = std::abs(da - db) < 1e6;
            }
        }
        if (same) return static_cast<int>(k);
    }
    return -1;
}
} // namespace

TEST_CASE("capture: a passage kept at a bar line plays on from there exactly as it went on") {
    const std::string json = sceneText("autonomous_chamber_ensemble.json");
    CHECK(!json.empty());
    if (json.empty()) return;
    char err[256] = {};
    gs_host* a = gs_host_create();
    CHECK(gs_host_capture_request(a) == 0);                           // not playing: nothing to keep
    CHECK(gs_host_load_json(a, json.c_str(), err, 256) == 1);
    std::vector<Ev> before, after;
    uint64_t ns = 1'000'000;
    gs_host_process(a, ns, keep, &before);
    gs_host_play(a);
    for (uint64_t end = ns + 20'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(a, ns, keep, &before);
    const int token = gs_host_capture_request(a);
    CHECK(token != 0);
    char* state = nullptr;
    int64_t bar = -1;
    for (int k = 0; k < 5000 && !state; ++k) { ns += 2'000'000; gs_host_process(a, ns, keep, &after); state = gs_host_capture_take(a, token, &bar); }
    CHECK(state != nullptr);
    if (!state) { gs_host_destroy(a); return; }
    CHECK(bar >= 5);                                                  // twenty seconds in
    for (uint64_t end = ns + 20'000'000'000ull; ns < end; ns += 2'000'000) gs_host_process(a, ns, keep, &after);
    gs_host_destroy(a);

    auto run = [&](bool resumed) {
        gs_host* b = gs_host_create();
        char e[256] = {};
        const int ok = resumed ? gs_host_load_resumed(b, json.c_str(), state, e, 256) : gs_host_load_json(b, json.c_str(), e, 256);
        CHECK(ok == 1);
        std::vector<Ev> got;
        uint64_t t = 1'000'000;
        gs_host_process(b, t, keep, &got);
        gs_host_play(b);
        for (uint64_t end = t + 12'000'000'000ull; t < end; t += 2'000'000) gs_host_process(b, t, keep, &got);
        gs_host_destroy(b);
        return got;
    };
    const auto resumed = run(true);
    CHECK(resumed.size() > 40);
    const int at = within(after, resumed, 40);
    CHECK(at >= 0);                                                   // the same notes, the same times, from the bar line
    const auto fresh = run(false);                                    // from the start instead: not the same music
    CHECK(within(after, fresh, 40) < 0);
    gs_free(state);
}
