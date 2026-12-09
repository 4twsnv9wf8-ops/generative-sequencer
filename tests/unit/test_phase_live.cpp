// Phasing directed live (docs/DIRECTION.md §2.2): one step ahead by a glide or at once, held mid-way, going by
// itself, reversed, returned to alignment; a new phrase keeps the voice's place in the process.
#include <cmath>
#include <vector>
#include "genseq/host_c.h"
#include "test.hpp"

namespace {
struct Ev { uint64_t ns; int ch, note; };
void evs(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Ev>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0) v->push_back({ev[i].host_ns, ev[i].bytes[0] & 0x0F, ev[i].bytes[1]});
}
gs_phrase quarters(int degree) {
    gs_phrase p{};
    p.length = 4 * GS_PHRASE_TPQ; p.bar = 4 * GS_PHRASE_TPQ;
    for (int i = 0; i < 4; ++i) p.notes[p.count++] = {static_cast<int16_t>(degree + (i == 0 ? 2 : 0)), 0, 90, 600, GS_PHRASE_TPQ * i, GS_PHRASE_TPQ / 2};
    return p;
}
constexpr int kPhase = 7;
} // namespace

TEST_CASE("phase, directed live: a step by a glide or at once, hold, go, reverse, return; a new phrase keeps its place") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, GENSEQ_SOURCE_DIR "/presets/compose.json", err, 256) == 1);
    std::vector<Ev> got;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, evs, &got); };
    auto offset = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return s.voices[kPhase].phase_offset; };
    auto state = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return int(s.voices[kPhase].phase_state); };
    const double bar = 3.0, step = bar / 16;                          // 80 bpm, 4/4
    run(0.05);
    gs_phrase p = quarters(0);
    REQUIRE(gs_host_voice_set_phrase(h, 0, &p, 2) == 1);
    REQUIRE(gs_host_voice_set_phrase(h, kPhase, &p, 2) == 1);
    gs_host_mute(h, 1, 1); gs_host_mute(h, kPhase, 0);
    gs_host_play(h);
    run(bar);
    CHECK(std::abs(offset()) < 1e-9);
    CHECK_EQ(state(), 0);                                              // nothing moves until asked

    // in unison: every note of the first voice has its copy at the same moment
    auto lead = [&](double from) {                                     // how far the copy's onsets lead the first voice's (s)
        double sum = 0; int n = 0;
        for (const auto& a : got) {
            if (a.ch != 0 || static_cast<double>(a.ns) / 1e9 < from + 0.5) continue;   // its copy may lead it out of the window
            double best = 1e9;
            for (const auto& b : got) if (b.ch == 1 && b.note == a.note) { const double d = (static_cast<double>(a.ns) - static_cast<double>(b.ns)) / 1e9; if (std::abs(d) < std::abs(best)) best = d; }
            if (best < 1e8) { sum += best; ++n; }
        }
        return n ? sum / n : 1e9;
    };
    got.clear(); run(bar);
    CHECK(std::abs(lead(0)) < 0.002);

    // one step ahead, by a glide over a bar
    REQUIRE(gs_host_voice_phase(h, kPhase, 6, 4 * 96) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 2, 0) == 1);
    run(bar / 2);
    CHECK(state() == 1);
    CHECK(offset() > 0.1); CHECK(offset() < 0.9);
    run(bar);
    CHECK(std::abs(offset() - 1.0) < 1e-6);
    CHECK_EQ(state(), 0);
    got.clear(); run(2 * bar);
    const double t0 = static_cast<double>(ns) / 1e9 - 2 * bar;
 CHECK(std::abs(lead(t0) - step) < 0.003);                        // a sixteenth ahead

    // at once (discrete), then the new phrase on both voices keeps the place
    REQUIRE(gs_host_voice_phase(h, kPhase, 5, 1) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 2, 0) == 1);
    run(0.05);
    CHECK(std::abs(offset() - 2.0) < 1e-6);
    gs_phrase q = quarters(4);
    REQUIRE(gs_host_voice_set_phrase(h, 0, &q, 2) == 1);
    REQUIRE(gs_host_voice_set_phrase(h, kPhase, &q, 2) == 1);
    run(bar + 0.1);
    got.clear(); run(2 * bar);
    const double t1 = static_cast<double>(ns) / 1e9 - 2 * bar;
    CHECK(std::abs(lead(t1) - 2 * step) < 0.003);

    // return: the discrete step at once, the glided one glided back
    REQUIRE(gs_host_voice_phase(h, kPhase, 4, 0) == 1);
    run(0.05);
    CHECK(std::abs(offset() - 1.0) < 0.05);                            // in discrete mode the whole steps go at once…
    REQUIRE(gs_host_voice_phase(h, kPhase, 5, 0) == 1);                // …continuous: the rest glides
    REQUIRE(gs_host_voice_phase(h, kPhase, 4, 0) == 1);
    run(0.1);
    CHECK_EQ(state(), 3);
    run(2 * bar);
    CHECK(std::abs(offset()) < 1e-6);
    got.clear(); run(2 * bar);
    const double t2 = static_cast<double>(ns) / 1e9 - 2 * bar;
    CHECK(std::abs(lead(t2)) < 0.003);

    // by itself: transitions of a bar with a bar's hold; hold stops it mid-way and it stays there
    REQUIRE(gs_host_voice_phase(h, kPhase, 7, 4 * 96) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 0, 0) == 1);
    run(4.5 * bar);
    CHECK_EQ(state(), 2);
    CHECK(offset() > 1.2);
    run(0.3);
    REQUIRE(gs_host_voice_phase(h, kPhase, 1, 0) == 1);
    run(0.05);
    const double held = offset();
    run(2 * bar);
    CHECK(std::abs(offset() - held) < 1e-9);
    CHECK_EQ(state(), 0);

    // reverse: going by itself, behind
    REQUIRE(gs_host_voice_phase(h, kPhase, 8, 0) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 0, 0) == 1);
    run(4 * bar);
    CHECK(offset() < held - 0.5);
    { gs_snapshot s{}; gs_host_snapshot(h, &s); CHECK_EQ(int(s.voices[kPhase].phase_direction), -1); }

    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}

TEST_CASE("phase, drawn to a place: it glides to the offset asked for, stays there, and comes back the same way") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, GENSEQ_SOURCE_DIR "/presets/compose.json", err, 256) == 1);
    std::vector<Ev> got;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, evs, &got); };
    auto snap = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return s.voices[kPhase]; };
    const double bar = 3.0;
    run(0.05);
    gs_phrase p = quarters(0);
    REQUIRE(gs_host_voice_set_phrase(h, 0, &p, 2) == 1);
    REQUIRE(gs_host_voice_set_phrase(h, kPhase, &p, 2) == 1);
    gs_host_play(h);
    run(bar);
    REQUIRE(gs_host_voice_phase(h, kPhase, 6, 2 * 96) == 1);         // a step drifts over half a bar
    REQUIRE(gs_host_voice_phase(h, kPhase, 9, 2250) == 1);           // to 2¼ steps ahead
    run(0.1);
    CHECK_EQ(int(snap().phase_state), 3);
    CHECK(std::abs(snap().phase_goal - 2.25) < 1e-9);
    const double mid = snap().phase_offset;
    CHECK(mid > 0.0); CHECK(mid < 2.25);                             // on its way, not there at once
    run(3 * bar);
    CHECK(std::abs(snap().phase_offset - 2.25) < 1e-6);
    CHECK_EQ(int(snap().phase_state), 0);
    run(4 * bar);                                                    // and stays, as long as wanted
    CHECK(std::abs(snap().phase_offset - 2.25) < 1e-6);
    REQUIRE(gs_host_voice_phase(h, kPhase, 9, -1000) == 1);          // a step behind, through unison
    run(6 * bar);
    CHECK(std::abs(snap().phase_offset + 1.0) < 1e-6);
    REQUIRE(gs_host_voice_phase(h, kPhase, 5, 1) == 1);              // by steps: whole steps, at once
    REQUIRE(gs_host_voice_phase(h, kPhase, 9, 2600) == 1);           // what gliding left, it glides back
    run(6 * bar);
    CHECK(std::abs(snap().phase_offset - 3.0) < 1e-6);
    REQUIRE(gs_host_voice_phase(h, kPhase, 4, 0) == 1);              // and back: whole steps at once
    run(0.1);
    CHECK(std::abs(snap().phase_offset) < 1e-6);
    gs_host_destroy(h);
}

TEST_CASE("phase, its pace: minutes a step or a beat a step, a new pace taken at once while it drifts") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, GENSEQ_SOURCE_DIR "/presets/compose.json", err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr); };
    auto snap = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return s.voices[kPhase]; };
    const int bar = 4 * 96;                                             // 4/4, in 1/96 of a quarter
    run(0.05);
    gs_phrase p = quarters(0);
    REQUIRE(gs_host_voice_set_phrase(h, 0, &p, 2) == 1);
    REQUIRE(gs_host_voice_set_phrase(h, kPhase, &p, 2) == 1);
    gs_host_play(h);
    run(0.5);

    // very slow: 128 bars a step (80 bpm: 6 min 24 s), no hold. After 40 s it has barely begun to part.
    REQUIRE(gs_host_voice_phase(h, kPhase, 6, 128 * bar) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 7, 0) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 0, 0) == 1);
    run(40);
    CHECK(std::abs(snap().phase_transition - 512.0) < 1e-9);           // kept, not clamped to 64 bars
    const double slow = snap().phase_offset;
    CHECK(slow > 0.0);
    CHECK(slow < 0.15);                                                 // a sixteenth's worth would be 1.0
    CHECK_EQ(int(snap().phase_state), 2);

    // faster, mid-glide: taken at once, not after the slow step ends six minutes on
    REQUIRE(gs_host_voice_phase(h, kPhase, 6, 96) == 1);               // a beat a step
    run(6);                                                             // 8 beats
    CHECK(snap().phase_offset > slow + 5.0);
    CHECK(snap().phase_offset < slow + 9.0);

    // a long hold shortened while it waits: counted from where the hold began
    REQUIRE(gs_host_voice_phase(h, kPhase, 5, 1) == 1);                // by steps
    REQUIRE(gs_host_voice_phase(h, kPhase, 7, 256 * bar) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 1, 0) == 1);
    REQUIRE(gs_host_voice_phase(h, kPhase, 0, 0) == 1);
    run(0.1);
    const double jumped = snap().phase_offset;
    run(6);
    CHECK(std::abs(snap().phase_offset - jumped) < 1e-9);               // waiting out a 256-bar hold
    REQUIRE(gs_host_voice_phase(h, kPhase, 7, bar) == 1);              // a bar: the next step at once (more than a bar has passed)
    run(0.1);
    CHECK(std::abs(snap().phase_offset - jumped - 1.0) < 1e-6);
    run(3.0);                                                           // and one a bar from then on
    CHECK(std::abs(snap().phase_offset - jumped - 2.0) < 1e-6);
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}
