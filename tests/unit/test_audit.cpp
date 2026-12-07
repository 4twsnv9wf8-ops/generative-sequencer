// Regressions found in the December 2026 audit: each case is a defect that was there, with the input that showed it.
#include <algorithm>
#include <cmath>
#include "genseq/engine.hpp"
#include "genseq/host.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr MusicalTime kBar = kQuarter * 4;
SceneConfig parse(const std::string& text) {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end) {
    std::vector<OutEvent> all;
    static OutBuffer buf;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + noteValue(1, 96));
        buf.clear();
        e.render(t, buf);
        all.insert(all.end(), buf.begin(), buf.end());
    }
    return all;
}
std::vector<std::pair<MusicalTime, int>> ons(const std::vector<OutEvent>& all) {
    std::vector<std::pair<MusicalTime, int>> out;
    for (const auto& x : all) if ((x.status & 0xF0) == 0x90 && x.d2 > 0) out.push_back({x.time, (x.status & 15) * 128 + x.d1});
    return out;
}
const char* kA = R"({ "seed": 3, "tempo": 120, "voices": [
    { "id": "a", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4], "rhythm": "x" } } ] })";
const char* kB = R"({ "seed": 4, "tempo": 120, "voices": [
    { "id": "b", "engine": "steps", "channel": 2, "step": "1/4", "register": "C3", "pattern": { "pitch": [4, 0], "rhythm": "x." } } ] })";
} // namespace

TEST_CASE("audit: Stop during a transition completes it; the next Play starts the new scene from its start") {
    const SceneConfig A = parse(kA), B = parse(kB);
    std::string err;
    Engine fresh; REQUIRE(fresh.prepare(B, &err));
    fresh.start();
    const auto want = ons(renderTo(fresh, 8 * kBar));

    Engine e; REQUIRE(e.prepare(A, &err));
    e.start();
    renderTo(e, kBar + kQuarter);
    TransitionConfig tc; tc.bars = 4;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.apply(cmdBeginTransition(), out);
    renderTo(e, 4 * kBar);                        // half way through: phase 2 or 3
    CHECK(e.transitionPhase() != 0);
    out.clear();
    e.stop(out);
    CHECK(e.transitionPhase() == 0);
    CHECK(e.scene().voices.size() == 1 && e.scene().voices[0].id == "b");
    const uint32_t adopted = e.adoptions();
    e.start();
    const auto got = ons(renderTo(e, 8 * kBar));
    CHECK(e.adoptions() == adopted);              // nothing left armed from the earlier run
    CHECK(got == want);
}

TEST_CASE("audit: a transition armed after Stop (its command arriving late) is completed by Play, not at a stale bar") {
    const SceneConfig A = parse(kA), B = parse(kB);
    std::string err;
    Engine e; REQUIRE(e.prepare(A, &err));
    e.start();
    renderTo(e, 6 * kBar);
    TransitionConfig tc; tc.bars = 2;
    REQUIRE(e.prepareTransition(B, tc, &err));
    static OutBuffer out; out.clear();
    e.stop(out);
    e.apply(cmdBeginTransition(), out);           // the command drained after the stop
    CHECK(e.transitionPhase() == 1);
    e.start();
    CHECK(e.transitionPhase() == 0);
    CHECK(e.scene().voices[0].id == "b");
    const uint32_t adopted = e.adoptions();
    renderTo(e, 12 * kBar);
    CHECK(e.adoptions() == adopted);
}

TEST_CASE("audit: a saved state with any number changed loads or is refused, never out of bounds") {
    const char* scene = R"({ "seed": 5, "tempo": 110, "harmony": { "mode": "progression", "progression": ["I", "IV", "V"], "bars": 1 }, "voices": [
        { "id": "m", "engine": "steps", "channel": 1, "step": "1/8", "register": "C4", "pattern": { "pitch": [0, 2, 4, 5], "rhythm": "x.xx" },
          "mutation": { "every": "cycle", "probability": 0.5 } },
        { "id": "d", "engine": "drone", "channel": 2, "register": "C2", "drone": { "mode": "chord" } },
        { "id": "t", "engine": "turing", "channel": 3, "step": "1/16", "register": "C5" } ] })";
    const SceneConfig sc = parse(scene);
    std::string err;
    Engine e; REQUIRE(e.prepare(sc, &err));
    e.start();
    renderTo(e, 3 * kBar + kQuarter);
    const std::string text = saveRuntimeState(e).dump(0);
    // every number in the text, by position
    std::vector<std::pair<std::size_t, std::size_t>> nums;
    for (std::size_t i = 0; i < text.size();) {
        const bool start = (text[i] == '-' || (text[i] >= '0' && text[i] <= '9')) && (i == 0 || text[i - 1] == '[' || text[i - 1] == ',' || text[i - 1] == ':' || text[i - 1] == ' ');
        if (!start) { ++i; continue; }
        std::size_t j = i + 1;
        while (j < text.size() && ((text[j] >= '0' && text[j] <= '9') || text[j] == '.' || text[j] == 'e' || text[j] == 'E' || text[j] == '-' || text[j] == '+')) ++j;
        nums.push_back({i, j - i});
        i = j;
    }
    REQUIRE(nums.size() > 50);
    const char* bad[] = {"-1", "2000", "300", "128", "99999999999", "-99999999999", "1e300", "-1e300", "0", "65535"};
    Rng rng(7, 1);
    int loaded = 0, refused = 0;
    static OutBuffer out;
    for (int k = 0; k < 600; ++k) {
        std::string t = text;
        for (int m = 0; m < 3; ++m) {                // three numbers at once
            const auto [at, len] = nums[static_cast<std::size_t>(rng.below(static_cast<uint32_t>(nums.size())))];
            if (at + len > t.size()) continue;
            t.replace(at, len, std::string(bad[rng.below(10)]).append(len > 2 ? len - 2 : 0, ' '));   // keep later positions near
        }
        Json j;
        if (!Json::parse(t, j, &err)) { ++refused; continue; }
        Engine f; REQUIRE(f.prepare(sc, &err));
        if (!loadRuntimeState(f, j, &err)) { ++refused; continue; }
        CHECK(j.dump(0) == text);                     // only an unchanged state loads (a number replaced by itself)
        ++loaded;
        out.clear();
        const MusicalTime from = f.now();
        for (MusicalTime x = from; x < from + 2 * kBar;) { x += kQuarter / 4; out.clear(); f.render(x, out); }
    }
    CHECK(loaded + refused == 600);
    std::printf("  %d loaded, %d refused\n", loaded, refused);
    // the state as saved loads, and so does one saved before states carried a checksum
    Json j; REQUIRE(Json::parse(text, j, &err));
    Engine f; REQUIRE(f.prepare(sc, &err));
    CHECK(loadRuntimeState(f, j, &err));
    Json older = Json::object();
    for (const auto& [k, v] : j.members()) if (k != "check") older.set(k, v);
    Engine g; REQUIRE(g.prepare(sc, &err));
    CHECK(loadRuntimeState(g, older, &err));
}

TEST_CASE("audit: JSON numbers and escapes are read strictly; a large object parses in linear time") {
    Json j; std::string err;
    for (const char* bad : {"-", "+1", ".5", "1.", "1e", "1-2", "1e999", "\"\\uZZZZ\"", "\"\\ud800\"", "\"\\q\"", "\"\\u0000\""})
        CHECK(!Json::parse(bad, j, &err));
    REQUIRE(Json::parse("[99999999999999999999, -0.5e2, 1E3]", j, &err));
    CHECK(j[0].isNumber() && !j[0].isInt());          // too large for an integer: a number
    CHECK(j[1].asDouble() == -50.0 && j[2].asDouble() == 1000.0);
    CHECK(j[7].isNull());                             // past the end: null
    REQUIRE(Json::parse("\"\\ud83d\\ude00\"", j, &err));
    CHECK(j.asString() == "\xF0\x9F\x98\x80");         // a surrogate pair is one code point
    CHECK(Json::number(1e300 * 1e300).dump() == "null");
    CHECK(Json::number(1e300).asInt() == INT64_MAX);
    std::string big = "{";
    for (int i = 0; i < 60000; ++i) big += (i ? ",\"k" : "\"k") + std::to_string(i) + "\":" + std::to_string(i);
    big += ",\"k5\":-1}";
    REQUIRE(Json::parse(big, j, &err));
    CHECK(j.size() == 60000 && j.get("k5")->asInt() == -1);   // a repeated key: the last one wins
}

TEST_CASE("audit: a host jump far into the song catches up a bounded stretch per block, then plays what the song has there") {
    struct Note { double beat; uint8_t ch, note; };
    static std::vector<Note> got;
    static double blockBeat = 0, beatsPerSample = 0;
    auto sink = [](void*, const gs_midi* ev, int n) {
        for (int i = 0; i < n; ++i)
            if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0)
                got.push_back({blockBeat + static_cast<double>(ev[i].host_ns) * beatsPerSample, static_cast<uint8_t>(ev[i].bytes[0] & 15), ev[i].bytes[1]});
    };
    const char* scene = R"({ "seed": 9, "tempo": 120, "voices": [
        { "id": "a", "engine": "turing", "channel": 1, "step": "1/16", "register": "C4" },
        { "id": "b", "engine": "euclidean", "channel": 2, "step": "1/16", "register": "C3", "euclid": { "steps": 13, "pulses": 5 } } ] })";
    auto session = [&](double fromBeat, double toBeat, int* silentBlocks) {
        got.clear();
        char err[256];
        gs_host* h = gs_host_create();
        CHECK(gs_host_load_json(h, scene, err, 256) == 1);
        gs_block b{}; b.sample_rate = 48000; b.frames = 128; b.has_beat = 1; b.bpm = 120; b.playing = 1;
        beatsPerSample = 120.0 / 60 / 48000;
        double beat = fromBeat;
        int silent = 0;
        for (int64_t sample = 0; beat < toBeat; sample += b.frames) {
            b.sample_time = sample; b.beat = beat; blockBeat = beat;
            const std::size_t before = got.size();
            gs_host_process_block(h, &b, sink, nullptr);
            if (got.empty() && got.size() == before) ++silent;
            beat += b.frames * beatsPerSample;
        }
        gs_host_destroy(h);
        if (silentBlocks) *silentBlocks = silent;
        return got;
    };
    int silent = 0;
    const std::vector<Note> whole = session(0, 1300, nullptr), later = session(1200.3, 1300, &silent);
    CHECK(silent >= 1200 / 64);                       // the catch-up is spread over blocks…
    CHECK(silent <= 1200 / 64 + 48);                  // …and is heard by the next sixteenth after it arrives (47 blocks)
    REQUIRE(later.size() > 100);
    std::size_t i0 = 0;
    while (i0 < whole.size() && whole[i0].beat < later[0].beat - 1e-6) ++i0;
    std::size_t same = 0, compared = 0;
    for (std::size_t j = 0; j < later.size() && i0 + j < whole.size() && later[j].beat < 1299; ++j) {
        ++compared;
        const Note& a = whole[i0 + j];
        if (std::abs(a.beat - later[j].beat) < 1e-3 && a.ch == later[j].ch && a.note == later[j].note) ++same;
    }
    CHECK(compared > 100);
    CHECK_EQ(same, compared);
}
