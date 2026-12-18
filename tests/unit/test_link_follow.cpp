// Numerus, Ableton Link: the engine led by a shared beat on its own clock (gs_host_process_follow). A simulated
// session timeline stands in for Link: the music's notes must fall on its beats through steady time, tempo changes,
// small and large phase moves, start and stop, a count-in, and when the beat stops leading. (From Soniforma, aa75777.)
#include "test.hpp"
#include "genseq/host_c.h"

#include <cmath>
#include <vector>

namespace {
// a quarter note on every beat
const char* kScene = R"({ "seed": 3, "tempo": 120, "voices": [
    { "id": "a", "engine": "euclidean", "channel": 1, "step": "1/4", "register": "C4", "euclid": { "steps": 4, "pulses": 4 } } ] })";

struct Midi { uint64_t ns; bool on; };
std::vector<Midi> got;
void sink(void*, const gs_midi* ev, int n) {
    for (int i = 0; i < n; ++i) {
        const int st = ev[i].bytes[0] & 0xF0;
        if (st == 0x90 && ev[i].bytes[2] > 0) got.push_back({ev[i].host_ns, true});
        else if (st == 0x80 || (st == 0x90 && ev[i].bytes[2] == 0)) got.push_back({ev[i].host_ns, false});
    }
}

// The session's timeline: beat = b0 + (ns − t0)·bpm/60e9, changed at given times as Link changes it. Earlier pieces are
// kept, so a note is measured against the timeline as it was when the note sounded.
struct Timeline {
    uint64_t t0 = 0; double b0 = 0, bpm = 120;
    struct Piece { uint64_t t0; double b0, bpm; };
    std::vector<Piece> before;
    double beat(uint64_t ns) const {
        if (ns >= t0 || before.empty()) return b0 + static_cast<double>(static_cast<int64_t>(ns - t0)) * bpm / 60e9;
        for (auto p = before.rbegin(); p != before.rend(); ++p)
            if (ns >= p->t0 || p + 1 == before.rend()) return p->b0 + static_cast<double>(static_cast<int64_t>(ns - p->t0)) * p->bpm / 60e9;
        return b0;
    }
    double bpmAt(uint64_t ns) const {
        if (ns >= t0) return bpm;
        for (auto p = before.rbegin(); p != before.rend(); ++p) if (ns >= p->t0) return p->bpm;
        return before.empty() ? bpm : before.front().bpm;
    }
    void tempo(uint64_t at, double to) { const double b = beat(at); before.push_back({t0, b0, bpm}); b0 = b; t0 = at; bpm = to; }   // continuous, as Link's setTempo
    void shift(uint64_t at, double by) { const double b = beat(at); before.push_back({t0, b0, bpm}); b0 = b + by; t0 = at; }   // the phase moved (joining)
};

constexpr uint64_t kMs = 1'000'000;
constexpr uint64_t kStart = 1'000 * kMs;       // the clock starts at 1 s (never 0)

gs_host* fresh() {
    char err[256];
    gs_host* h = gs_host_create();
    if (gs_host_load_json(h, kScene, err, 256) != 1) { gs_host_destroy(h); return nullptr; }
    return h;
}

// every 2 ms from `from` to `to`, led by `tl` (playing as given), or free when `lead` is false
void run(gs_host* h, const Timeline& tl, uint64_t from, uint64_t to, bool playing = true, bool lead = true) {
    for (uint64_t ns = from; ns < to; ns += 2 * kMs) {
        gs_follow f{ns, tl.beat(ns), tl.bpm, static_cast<uint8_t>(playing)};
        gs_host_process_follow(h, ns, lead ? &f : nullptr, sink, nullptr);
    }
}

std::vector<uint64_t> ons(uint64_t from = 0, uint64_t to = UINT64_MAX) {
    std::vector<uint64_t> r;
    for (const Midi& m : got) if (m.on && m.ns >= from && m.ns < to) r.push_back(m.ns);
    return r;
}
// how far a note is from the nearest beat of the timeline, in ms
double offBeat(const Timeline& tl, uint64_t ns) {
    const double b = tl.beat(ns);
    return std::abs(b - std::round(b)) * 60e3 / tl.bpmAt(ns);
}
// whether a note is left on (one key throughout). A jump's catch-up may send the off of a note whose on it rendered in
// silence: harmless, and not a note left sounding.
int sounding() { bool on = false; for (const Midi& m : got) on = m.on; return on ? 1 : 0; }
}  // namespace

TEST_CASE("Link: the music waits for beat 0 and plays on the session's beats") {
    got.clear();
    gs_host* h = fresh();
    REQUIRE(h);
    Timeline tl; tl.t0 = kStart; tl.b0 = -1.3;       // Play pressed: beat 0 a little over a beat away (a quantized launch)
    run(h, tl, kStart, kStart + 5'000 * kMs);
    const std::vector<uint64_t> n = ons();
    REQUIRE(n.size() >= 9);
    CHECK(std::abs(tl.beat(n[0])) < 1e-4);           // the first note on beat 0, none before it
    for (uint64_t ns : n) CHECK(offBeat(tl, ns) < 0.05);
    for (std::size_t i = 1; i < n.size(); ++i) CHECK(std::abs(tl.beat(n[i]) - tl.beat(n[i - 1]) - 1) < 1e-3);
    CHECK(std::abs(gs_host_beat_at(h, kStart + 5'000 * kMs) - tl.beat(kStart + 5'000 * kMs)) < 1e-3);
    gs_host_destroy(h);
}

TEST_CASE("Link: a tempo change anywhere in the session is followed, without lost or doubled notes") {
    got.clear();
    gs_host* h = fresh();
    REQUIRE(h);
    Timeline tl; tl.t0 = kStart; tl.b0 = 0;
    uint64_t ns = kStart;
    run(h, tl, ns, ns + 4'000 * kMs); ns += 4'000 * kMs;
    const uint64_t change = ns + 37 * kMs;           // between ticks, between beats
    run(h, tl, ns, change); ns = change;
    tl.tempo(change, 90);
    run(h, tl, ns, ns + 6'000 * kMs); ns += 6'000 * kMs;
    const uint64_t up = ns + 11 * kMs;
    run(h, tl, ns, up); ns = up;
    tl.tempo(up, 171);
    run(h, tl, ns, ns + 4'000 * kMs); ns += 4'000 * kMs;
    const std::vector<uint64_t> n = ons();
    // the session's beats from 0 up to now, each once
    const double last = tl.beat(ns);
    CHECK(static_cast<double>(n.size()) >= std::floor(last) - 1);
    CHECK(static_cast<double>(n.size()) <= std::floor(last) + 1);
    for (std::size_t i = 1; i < n.size(); ++i) CHECK(std::abs(tl.beat(n[i]) - tl.beat(n[i - 1]) - 1) < 0.02);
    // on the beat, but for notes already rendered (a lookahead ahead) when the change came
    for (uint64_t x : n) {
        const bool near = (x > change && x < change + 20 * kMs) || (x > up && x < up + 20 * kMs);
        CHECK(offBeat(tl, x) < (near ? 5.0 : 0.05));
    }
    gs_host_destroy(h);
}

TEST_CASE("Link: a small phase move is followed in place; a large one starts the music again from where the beat is") {
    for (double by : {0.06, -0.06, 0.5, -0.4, 3.0}) {
        got.clear();
        gs_host* h = fresh();
        REQUIRE(h);
        Timeline tl; tl.t0 = kStart; tl.b0 = 0;
        uint64_t ns = kStart;
        run(h, tl, ns, ns + 3'010 * kMs); ns += 3'010 * kMs;
        const uint64_t at = ns + 1 * kMs;
        run(h, tl, ns, at); ns = at;
        tl.shift(at, by);
        run(h, tl, ns, ns + 4'000 * kMs); ns += 4'000 * kMs;
        const std::vector<uint64_t> after = ons(at + 30 * kMs);
        REQUIRE(after.size() >= 6);
        for (uint64_t x : after) CHECK(offBeat(tl, x) < 0.05);
        for (std::size_t i = 1; i < after.size(); ++i) CHECK(std::abs(tl.beat(after[i]) - tl.beat(after[i - 1]) - 1) < 1e-3);
        CHECK(std::abs(gs_host_beat_at(h, ns) - tl.beat(ns)) < 1e-3);
        // stop: nothing left sounding
        run(h, tl, ns, ns + 100 * kMs, false);
        CHECK(sounding() == 0);
        CHECK(std::isnan(gs_host_beat_at(h, ns + 100 * kMs)));
        gs_host_destroy(h);
    }
}

TEST_CASE("Link: the session stops and starts the music; a start from a later beat is what the music has there") {
    got.clear();
    gs_host* h = fresh();
    REQUIRE(h);
    Timeline tl; tl.t0 = kStart; tl.b0 = 0;
    uint64_t ns = kStart;
    run(h, tl, ns, ns + 2'000 * kMs); ns += 2'000 * kMs;
    run(h, tl, ns, ns + 1'000 * kMs, false); ns += 1'000 * kMs;
    CHECK(sounding() == 0);
    CHECK(ons(ns - 990 * kMs).empty());              // stopped: silent
    // started again, the new start's beat 0 a bar away
    tl.t0 = ns; tl.b0 = -4;
    const std::size_t before = ons().size();
    run(h, tl, ns, ns + 3'000 * kMs); ns += 3'000 * kMs;
    std::vector<uint64_t> n = ons();
    n.erase(n.begin(), n.begin() + static_cast<long>(before));
    REQUIRE(n.size() >= 3);
    CHECK(std::abs(tl.beat(n[0])) < 1e-4);
    // and started where the session already is, at beat 6.5: the next note on beat 7
    run(h, tl, ns, ns + 100 * kMs, false); ns += 100 * kMs;
    tl.t0 = ns; tl.b0 = 6.5;
    const std::size_t mid = ons().size();
    run(h, tl, ns, ns + 2'000 * kMs); ns += 2'000 * kMs;
    n = ons();
    n.erase(n.begin(), n.begin() + static_cast<long>(mid));
    REQUIRE(n.size() >= 3);
    CHECK(std::abs(tl.beat(n[0]) - 7) < 1e-3);
    for (uint64_t x : n) CHECK(offBeat(tl, x) < 0.05);
    gs_host_destroy(h);
}

TEST_CASE("Link: when the beat stops leading, the music goes on at the tempo it had, without a jump") {
    got.clear();
    gs_host* h = fresh();
    REQUIRE(h);
    Timeline tl; tl.t0 = kStart; tl.b0 = 0; tl.bpm = 100;
    uint64_t ns = kStart;
    run(h, tl, ns, ns + 3'000 * kMs); ns += 3'000 * kMs;
    run(h, tl, ns, ns + 4'000 * kMs, true, false); ns += 4'000 * kMs;   // Link disabled while playing
    const std::vector<uint64_t> n = ons();
    REQUIRE(n.size() >= 10);
    for (std::size_t i = 1; i < n.size(); ++i) CHECK(std::abs(static_cast<double>(n[i] - n[i - 1]) - 600e6) < 0.05e6);
    gs_snapshot s{};
    gs_host_snapshot(h, &s);
    CHECK(std::abs(s.bpm - 100) < 1e-9);
    // and the interface has the transport again
    gs_host_set_tempo(h, 120);
    gs_host_stop(h);
    run(h, tl, ns, ns + 100 * kMs, true, false);
    CHECK(sounding() == 0);
    gs_host_destroy(h);
}

TEST_CASE("Link: following begins while playing, the beat given as the music's own: nothing moves") {
    got.clear();
    gs_host* h = fresh();
    REQUIRE(h);
    gs_host_set_tempo(h, 120);
    gs_host_play(h);
    uint64_t ns = kStart;
    Timeline none;
    run(h, none, ns, ns + 2'003 * kMs, true, false); ns += 2'003 * kMs;
    // the app, alone in its session, maps the session's beat to the music's (Link's requestBeatAtTime)
    Timeline tl; tl.t0 = ns; tl.b0 = gs_host_beat_at(h, ns); tl.bpm = 120;
    REQUIRE(std::isfinite(tl.b0));
    run(h, tl, ns, ns + 3'000 * kMs); ns += 3'000 * kMs;
    const std::vector<uint64_t> n = ons();
    REQUIRE(n.size() >= 9);
    for (std::size_t i = 1; i < n.size(); ++i) CHECK(std::abs(static_cast<double>(n[i] - n[i - 1]) - 500e6) < 0.05e6);
    gs_host_destroy(h);
}

TEST_CASE("Link: while the beat leads, the interface's Play, Stop and tempo do nothing") {
    got.clear();
    gs_host* h = fresh();
    REQUIRE(h);
    Timeline tl; tl.t0 = kStart; tl.b0 = 0; tl.bpm = 120;
    uint64_t ns = kStart;
    run(h, tl, ns, ns + 1'000 * kMs); ns += 1'000 * kMs;
    gs_host_stop(h);
    gs_host_set_tempo(h, 60);
    run(h, tl, ns, ns + 2'000 * kMs); ns += 2'000 * kMs;
    const std::vector<uint64_t> n = ons();
    REQUIRE(n.size() >= 5);
    for (uint64_t x : n) CHECK(offBeat(tl, x) < 0.05);
    for (std::size_t i = 1; i < n.size(); ++i) CHECK(std::abs(static_cast<double>(n[i] - n[i - 1]) - 500e6) < 0.05e6);
    gs_host_destroy(h);
}
