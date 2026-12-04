// Euclidean, Turing Machine and tintinnabuli rule tests.
#include <string>
#include "genseq/voice.hpp"
#include "test.hpp"

using namespace genseq;

static std::string euclidStr(int k, int n, int rot = 0) {
    FixedVector<uint8_t, kMaxSteps> e;
    euclidPattern(k, n, rot, e);
    std::string s;
    for (auto b : e) s += b ? 'x' : '.';
    return s;
}

TEST_CASE("euclid: matches Toussaint's published patterns") {
    CHECK(euclidStr(2, 5) == "x.x..");
    CHECK(euclidStr(3, 4) == "x.xx");
    CHECK(euclidStr(3, 5) == "x.x.x");
    CHECK(euclidStr(3, 7) == "x.x.x..");
    CHECK(euclidStr(3, 8) == "x..x..x.");
    CHECK(euclidStr(4, 7) == "x.x.x.x");
    CHECK(euclidStr(5, 8) == "x.xx.xx.");
    CHECK(euclidStr(5, 12) == "x..x.x..x.x.");
    CHECK(euclidStr(7, 16) == "x..x.x.x..x.x.x.");
    CHECK(euclidStr(0, 4) == "....");
    CHECK(euclidStr(4, 4) == "xxxx");
    CHECK(euclidStr(3, 8, 1) == ".x..x..x");
}

TEST_CASE("euclid: pulse count and maximal evenness for every k, n ≤ 64") {
    for (int n = 1; n <= 64; ++n)
        for (int k = 0; k <= n; ++k) {
            FixedVector<uint8_t, kMaxSteps> e;
            euclidPattern(k, n, 0, e);
            REQUIRE(static_cast<int>(e.size()) == n);
            int c = 0; for (auto b : e) c += b;
            CHECK_EQ(c, k);
            if (k >= 2) {   // gaps between onsets differ by at most one step
                int lo = 1 << 20, hi = 0, last = -1, first = -1;
                for (int i = 0; i < n; ++i) if (e[static_cast<std::size_t>(i)]) {
                    if (last >= 0) { lo = std::min(lo, i - last); hi = std::max(hi, i - last); } else first = i;
                    last = i;
                }
                int wrap = n - last + first;
                lo = std::min(lo, wrap); hi = std::max(hi, wrap);
                CHECK(hi - lo <= 1);
            }
        }
}

// --------------------------------------------------------------------------- Turing
static Voice turingVoice(int len, int knob, uint64_t seed = 11) {
    Voice v;
    v.cfg.engine = EngineType::Turing;
    v.cfg.uuid = 99;
    v.cfg.turing.length = len;
    v.cfg.turing.knob = knob;
    v.cfg.turing.density = 8;
    v.cfg.registerBase = 48;
    v.cfg.constraints.low = 36; v.cfg.constraints.high = 72;
    v.ctx = makeContext(0, "major");
    v.cfg.weights = presetWeights(WeightPreset::Equal, v.ctx.scale);
    seedVoiceStreams(v, seed);
    generatePattern(v, kQuarter * 4);
    return v;
}
static uint64_t run(Voice& v, int steps) {
    for (int i = 0; i < steps; ++i) { turingClock(v); v.rpos = (v.rpos + 1) % v.mem.current().rhythm.length; ++v.stepIndex; }
    return v.reg;
}

TEST_CASE("turing: fully clockwise locks with period = length") {
    for (int len : {2, 5, 8, 16, 33, 64}) {
        Voice v = turingVoice(len, 1000);
        uint64_t r0 = v.reg;
        Pattern p0 = v.mem.current();
        CHECK_EQ(run(v, len), r0);
        CHECK(v.mem.current() == p0);        // the preview equals what actually plays
        CHECK_EQ(run(v, len * 7), r0);
    }
}

TEST_CASE("turing: fully anticlockwise inverts each pass (period 2·length)") {
    for (int len : {3, 8, 16, 64}) {
        Voice v = turingVoice(len, -1000);
        uint64_t r0 = v.reg;
        uint64_t mask = len >= 64 ? ~0ull : ((1ull << len) - 1);
        CHECK_EQ(run(v, len), (~r0) & mask);
        CHECK_EQ(run(v, len), r0);
    }
}

TEST_CASE("turing: centre is fully random; near-lock changes rarely") {
    Voice v = turingVoice(16, 0);
    int flips = 0; const int N = 20000;
    for (int i = 0; i < N; ++i) { uint64_t out = (v.reg >> 15) & 1; run(v, 1); flips += (v.reg & 1) != out; }
    CHECK(std::abs(flips / double(N) - 0.5) < 0.02);
    Voice w = turingVoice(16, 980);      // p = 1 %
    flips = 0;
    for (int i = 0; i < N; ++i) { uint64_t out = (w.reg >> 15) & 1; run(w, 1); flips += (w.reg & 1) != out; }
    CHECK(std::abs(flips / double(N) - 0.01) < 0.004);
}

TEST_CASE("turing: undo reverses a manual bit flip; restore returns to the seed state") {
    Voice v = turingVoice(16, 1000);
    run(v, 5);
    uint64_t before = v.reg;
    mutateVoice(v);
    CHECK(v.reg != before);
    run(v, 9);
    Voice ref = turingVoice(16, 1000); run(ref, 14);
    CHECK(v.reg != ref.reg);
    CHECK(undoVoice(v));
    CHECK_EQ(v.reg, ref.reg);
    restoreVoiceOriginal(v);
    CHECK_EQ(v.reg, v.regInitial);
}

TEST_CASE("turing: step locks hold notes; bit locks hold register bits; rotate and invert") {
    Voice v = turingVoice(16, 0);                 // fully random register
    run(v, 16);
    for (int i = 0; i < 16; i += 4) v.mem.currentMutable().pitch.locks.set(i, true);
    Pattern ref = v.mem.current();
    bool otherChanged = false;
    for (int cycle = 0; cycle < 20; ++cycle) {
        run(v, 16);
        for (int i = 0; i < 16; ++i) {
            if (i % 4 == 0) CHECK(v.mem.current().pitch.at(i) == ref.pitch.at(i));
            else otherChanged |= !(v.mem.current().pitch.at(i) == ref.pitch.at(i));
        }
    }
    CHECK(otherChanged);
    Voice b = turingVoice(16, 0);
    b.cfg.turing.bitLocks = 0xFFFF;               // every bit locked → behaves as fully locked
    uint64_t r0 = b.reg;
    CHECK_EQ(run(b, 16 * 9), r0);
    Voice w = turingVoice(12, 1000);
    uint64_t r = w.reg;
    turingRotate(w, 5); turingRotate(w, 7);
    CHECK_EQ(w.reg, r);
    turingInvert(w); CHECK_EQ(w.reg, (~r) & 0xFFFull);
}

TEST_CASE("turing: density gates trigger in proportion") {
    int trig = 0, total = 0;
    for (uint64_t s = 1; s <= 400; ++s) {
        Voice v = turingVoice(16, 0, s);
        v.cfg.turing.density = 3;
        for (int i = 0; i < 16; ++i) { run(v, 1); trig += v.mem.current().rhythm.at((v.rpos + 15) % 16).type == RhythmStep::Type::Trigger; ++total; }
    }
    CHECK(std::abs(trig / double(total) - 3.0 / 8.0) < 0.03);
}

// --------------------------------------------------------------------------- tintinnabuli
TEST_CASE("tintinnabuli: worked examples on the A-minor triad") {
    PitchClassSet am = PitchClassSet::of({0, 3, 7}).transposed(9);   // A C E
    CHECK_EQ(tintinnabuliPitch(62, am, -1, false), 60);   // D4 → C4 (first inferior)
    CHECK_EQ(tintinnabuliPitch(62, am, +1, false), 64);   // D4 → E4 (first superior)
    CHECK_EQ(tintinnabuliPitch(64, am, -1, false), 60);   // E4 is a triad tone: unison excluded → C4
    CHECK_EQ(tintinnabuliPitch(64, am, -1, true), 64);    // unison allowed → E4
    CHECK_EQ(tintinnabuliPitch(64, am, +1, false), 69);   // E4 → A4
    CHECK_EQ(tintinnabuliPitch(62, am, -2, false), 57);   // D4 → A3 (second inferior)
    CHECK_EQ(tintinnabuliPitch(62, am, +3, false), 72);   // D4 → E4, A4, C5
    CHECK_EQ(tintinnabuliPitch(1, am, -2, false), -1);    // nothing below MIDI 0
}

TEST_CASE("tintinnabuli: positional rule holds for every pitch, position and unison policy") {
    for (int tonic = 0; tonic < 12; ++tonic)
        for (auto q : {PitchClassSet::of({0, 4, 7}), PitchClassSet::of({0, 3, 7})}) {
            PitchClassSet tri = q.transposed(tonic);
            for (int m = 0; m < 128; ++m)
                for (int pos : {-3, -2, -1, 1, 2, 3})
                    for (bool uni : {false, true}) {
                        int t = tintinnabuliPitch(m, tri, pos, uni);
                        if (t < 0) continue;
                        CHECK(tri.has(t));
                        // exactly |pos|−1 triad pitches lie strictly between m and t (plus m itself when unison allowed)
                        int lo = std::min(m, t), hi = std::max(m, t), between = 0;
                        for (int p = lo + 1; p < hi; ++p) between += tri.has(p);
                        int expect = std::abs(pos) - 1 - ((uni && tri.has(m) && t != m) ? 1 : 0);
                        CHECK_EQ(between, expect);
                        if (!uni) CHECK(t != m);
                        CHECK(pos > 0 ? t >= m : t <= m);
                    }
        }
}

TEST_CASE("tintinnabuli: register policies are explicit") {
    PitchClassSet cm = PitchClassSet::of({0, 4, 7});
    // m = G4 (67), +1 → C5 (72); register limited to ≤ 70
    CHECK_EQ(applyRegisterPolicy(67, cm, 1, false, RegisterPolicy::KeepPosition, 48, 70, false), 72);
    CHECK_EQ(applyRegisterPolicy(67, cm, 1, false, RegisterPolicy::Rest, 48, 70, false), -1);
    CHECK_EQ(applyRegisterPolicy(67, cm, 1, false, RegisterPolicy::ReflectPosition, 48, 70, false), 64);
    CHECK_EQ(applyRegisterPolicy(67, cm, 1, false, RegisterPolicy::OctaveFold, 48, 70, false), 72);  // not allowed in traditional mode
    CHECK_EQ(applyRegisterPolicy(67, cm, 1, false, RegisterPolicy::OctaveFold, 48, 70, true), 60);
}
