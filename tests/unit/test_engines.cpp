// Euclidean, Turing Machine and tintinnabuli rule tests.
#include <vector>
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
static const PitchClassSet kAm = PitchClassSet::of({0, 3, 7}).transposed(9);
static const PitchClassSet kC = PitchClassSet::of({0, 4, 7});

static std::vector<int> tVoice(const std::vector<int>& melody, PitchClassSet tri, const std::vector<int>& positions) {
    std::vector<int> out;
    for (std::size_t i = 0; i < melody.size(); ++i)
        out.push_back(tintinnabuliPitch(melody[i], tri, positions[i % positions.size()], false));
    return out;
}

TEST_CASE("tintinnabuli: worked examples on the A-minor triad") {
    CHECK_EQ(tintinnabuliPitch(62, kAm, -1, false), 60);   // D4 → C4 (first inferior)
    CHECK_EQ(tintinnabuliPitch(62, kAm, +1, false), 64);   // D4 → E4 (first superior)
    CHECK_EQ(tintinnabuliPitch(64, kAm, -1, false), 60);   // E4 is a triad tone: unison excluded → C4
    CHECK_EQ(tintinnabuliPitch(64, kAm, -1, true), 64);    // unison counted (extension) → E4
    CHECK_EQ(tintinnabuliPitch(64, kAm, +1, false), 69);   // E4 → A4
    CHECK_EQ(tintinnabuliPitch(62, kAm, -2, false), 57);   // D4 → A3 (second inferior)
    CHECK_EQ(tintinnabuliPitch(62, kAm, +3, false), 72);   // D4 → E4, A4, C5
    CHECK_EQ(tintinnabuliPitch(1, kAm, -2, false), -1);    // below MIDI 0 …
    CHECK_EQ(tintinnabuliRank(1, kAm, -2, false), -3);     // … but the rank itself is well defined (A−1)
    CHECK_EQ(tintinnabuliRank(60, PitchClassSet{}, 1, false), kNoTPitch);
}

// Independent fixture: research briefing, table of A-minor test vectors (A natural minor M, A-minor triad T).
TEST_CASE("tintinnabuli: briefing test vectors (A minor)") {
    const std::vector<int> M = {69, 71, 72, 74, 76, 77, 79, 81};
    CHECK(tVoice(M, kAm, {+1}) == (std::vector<int>{72, 72, 76, 76, 81, 81, 81, 84}));
    CHECK(tVoice(M, kAm, {+2}) == (std::vector<int>{76, 76, 81, 81, 84, 84, 84, 88}));
    CHECK(tVoice(M, kAm, {-1}) == (std::vector<int>{64, 69, 69, 72, 72, 76, 76, 76}));
    CHECK(tVoice(M, kAm, {-2}) == (std::vector<int>{60, 64, 64, 69, 69, 72, 72, 72}));
    CHECK(tVoice(M, kAm, {+1, -1}) == (std::vector<int>{72, 69, 76, 72, 81, 76, 81, 76}));
    CHECK_EQ(tintinnabuliPitch(71, kAm, +3, false), 81);   // rank 3 (engine convention): B4 → A5 above …
    CHECK_EQ(tintinnabuliPitch(71, kAm, -3, false), 60);   // … C4 below
    CHECK_EQ(tintinnabuliPitch(69, kAm, +1, false), 72);   // exact triad-tone input: A4 → C5, E4
    CHECK_EQ(tintinnabuliPitch(69, kAm, -1, false), 64);
}

// Independent fixture: Algo Pärt (tintinnabulipy, MIT), doctests and unit tests of
// ConstantProcess and AlternatingProcess on C major / C-major triad, melody C4 D4 E4 F4 G4.
TEST_CASE("tintinnabuli: Algo Pärt fixtures (C major)") {
    const std::vector<int> M = {60, 62, 64, 65, 67};
    CHECK(tVoice(M, kC, {+1}) == (std::vector<int>{64, 64, 67, 67, 72}));        // E4 E4 G4 G4 C5
    CHECK(tVoice(M, kC, {+2}) == (std::vector<int>{67, 67, 72, 72, 76}));        // G4 G4 C5 C5 E5
    CHECK(tVoice(M, kC, {-3}) == (std::vector<int>{48, 52, 52, 55, 55}));        // C3 E3 E3 G3 G3
    CHECK(tVoice(M, kC, {+1, -1}) == (std::vector<int>{64, 60, 67, 64, 72}));    // E4 C4 G4 E4 C5
    CHECK(tVoice(M, kC, {+2, -2}) == (std::vector<int>{67, 55, 72, 60, 76}));    // G4 G3 C5 C4 E5
    CHECK(tVoice(M, kC, {-3, +3}) == (std::vector<int>{48, 72, 52, 76, 55}));    // C3 C5 E3 E5 G3
}

// Independent fixture: Algo Pärt StepProcess unit test (the stepwise process of Summa).
TEST_CASE("tintinnabuli: stepwise process matches Algo Pärt fixtures") {
    auto run = [](const std::vector<int>& M, int p, int t0) {
        std::vector<int> out; int prev = t0;
        for (int m : M) { prev = tintinnabuliStep(m, prev, kC, p); out.push_back(prev); }
        return out;
    };
    const std::vector<int> M = {60, 62, 64, 65, 67};
    CHECK(run(M, 1, kNoTPitch) == (std::vector<int>{64, 67, 72, 67, 72}));            // E4 G4 C5 G4 C5
    // starting from position 2 (G4), then the process in position 1
    std::vector<int> b = {67};
    for (std::size_t i = 1; i < M.size(); ++i) b.push_back(tintinnabuliStep(M[i], b.back(), kC, 1));
    CHECK(b == (std::vector<int>{67, 64, 67, 72, 76}));                               // G4 E4 G4 C5 E5
    // invariants for a stepwise melody: always at least in position p, and moving to a neighbouring triad note
    std::vector<int> walk;
    for (int i = 0; i < 40; ++i) walk.push_back(60 + std::vector<int>{0, 2, 4, 5, 7, 9, 11, 12, 11, 9, 7, 5, 4, 2}[static_cast<std::size_t>(i % 14)]);
    for (int p : {1, 2, -1, -2}) {
        auto t = run(walk, p, kNoTPitch);
        for (std::size_t i = 0; i < t.size(); ++i) {
            int bound = tintinnabuliRank(walk[i], kC, p, false);
            CHECK(p > 0 ? t[i] >= bound : t[i] <= bound);
            if (i) CHECK(t[i] == tintinnabuliRank(t[i - 1], kC, 1, false) || t[i] == tintinnabuliRank(t[i - 1], kC, -1, false));
        }
    }
}

TEST_CASE("tintinnabuli: positional rule holds for every pitch, position and transposition, including signed intermediates") {
    for (int tonic = 0; tonic < 12; ++tonic)
        for (auto q : {PitchClassSet::of({0, 4, 7}), PitchClassSet::of({0, 3, 7})}) {
            PitchClassSet tri = q.transposed(tonic);
            for (int m = 0; m < 128; ++m)
                for (int pos : {-3, -2, -1, 1, 2, 3})
                    for (bool uni : {false, true}) {
                        int t = tintinnabuliRank(m, tri, pos, uni);   // may be < 0 or > 127
                        CHECK(tri.has(t));
                        // exactly |pos|−1 triad pitches lie strictly between m and t (one fewer when m itself counted)
                        int lo = std::min(m, t), hi = std::max(m, t), between = 0;
                        for (int p = lo + 1; p < hi; ++p) between += tri.has(p);
                        int expect = std::abs(pos) - 1 - ((uni && tri.has(m) && t != m) ? 1 : 0);
                        CHECK_EQ(between, expect);
                        if (!uni) CHECK(t != m);
                        CHECK(pos > 0 ? t >= m : t <= m);
                        // octave displacement is a separate step: it never changes the rank chosen
                        const int te = tintinnabuliRank(m, tri, pos, uni, true);   // octaves of m not counted
                        CHECK(tri.has(te));
                        if (!(uni && te == m)) CHECK(floorMod(te, 12) != floorMod(m, 12));
                        if (!tri.has(m)) CHECK_EQ(te, t);                            // only triad-tone M pitches are affected
                        CHECK(pos > 0 ? te >= t : te <= t);
                        for (int sh = -2; sh <= 2; ++sh)
                            for (auto oct : {OctavePolicy::Allow, OctavePolicy::Rest, OctavePolicy::Exclude}) {
                                TintRule r; r.triad = tri; r.position = pos; r.allowUnison = uni; r.octaveShift = sh; r.octaves = oct;
                                int want = (oct == OctavePolicy::Exclude ? te : t) + 12 * sh;
                                if (oct == OctavePolicy::Rest && floorMod(t, 12) == floorMod(m, 12)) want = -1;
                                CHECK_EQ(tintinnabuliEmit(m, r), (want >= 0 && want <= 127) ? want : -1);
                            }
                    }
        }
}

// Hillier's reading of the apparent third superior position: the first inferior displaced up an octave.
// Position selection and octave displacement stay separate settings; for every M-pitch outside the triad
// the two configurations give the same note.
TEST_CASE("tintinnabuli: third superior equals first inferior an octave up, for non-triad M pitches") {
    for (int tonic = 0; tonic < 12; ++tonic)
        for (auto q : {PitchClassSet::of({0, 4, 7}), PitchClassSet::of({0, 3, 7})}) {
            PitchClassSet tri = q.transposed(tonic);
            for (int m = 12; m < 116; ++m) {
                if (tri.has(m)) continue;
                TintRule third; third.triad = tri; third.position = 3;
                TintRule inf; inf.triad = tri; inf.position = -1; inf.octaveShift = 1;
                CHECK_EQ(tintinnabuliEmit(m, third), tintinnabuliEmit(m, inf));
            }
        }
    // for a triad-tone M pitch they differ, and the octave policy decides rank 3
    TintRule third; third.triad = kAm; third.position = 3;
    TintRule inf; inf.triad = kAm; inf.position = -1; inf.octaveShift = 1;
    CHECK_EQ(tintinnabuliEmit(69, inf), 76);    // A4: E4 + 12
    CHECK_EQ(tintinnabuliEmit(69, third), 84);  // A4: C5 E5 [A5] C6 under the default octave exclusion
}

TEST_CASE("tintinnabuli: octave displacement, MIDI bounds and octave equivalence") {
    TintRule r; r.triad = kAm;
    r.position = -1; r.octaveShift = -1;
    CHECK_EQ(tintinnabuliEmit(69, r), 52);              // A4: first inferior E4, an octave down → E3
    r.position = -1; r.octaveShift = 1;
    CHECK_EQ(tintinnabuliEmit(0, r), 9);                // below MIDI 0 (A−1 = −3) brought back by the shift
    r.octaveShift = 0;
    CHECK_EQ(tintinnabuliEmit(0, r), -1);               // without it the note cannot be sent: rest
    r.position = 1;
    CHECK_EQ(tintinnabuliEmit(127, r), -1);             // A9 = 129 does not exist in MIDI
    r.octaveShift = -1;
    CHECK_EQ(tintinnabuliEmit(127, r), 117);            // validated after the shift, not before
    r.octaveShift = 0;
    // Unisons and octaves. Only a triad tone in M can meet its own octave in the triad.
    r.position = 3;
    r.octaves = OctavePolicy::Allow;
    CHECK_EQ(tintinnabuliEmit(69, r), 81);              // A4 → C5 E5 A5: the octave is counted and played
    r.octaves = OctavePolicy::Rest;
    CHECK_EQ(tintinnabuliEmit(69, r), -1);              // counted, but not played
    r.octaves = OctavePolicy::Exclude;                  // Hillier's convention (default): not counted at all
    CHECK_EQ(tintinnabuliEmit(69, r), 84);              // A4 → C5 E5 [A5] C6
    CHECK_EQ(tintinnabuliEmit(71, r), 81);              // B4 is no triad tone: unaffected
    r.position = -3;
    CHECK_EQ(tintinnabuliEmit(64, r), 48);              // E4 → C4 A3 [E3] C3
}

TEST_CASE("tintinnabuli: register policies are explicit") {
    TintRule r; r.triad = kC; r.position = 1; r.low = 48; r.high = 70;
    // m = G4 (67), +1 → C5 (72); register limited to ≤ 70
    r.policy = RegisterPolicy::KeepPosition;    CHECK_EQ(tintinnabuliEmit(67, r), 72);
    r.policy = RegisterPolicy::Rest;            CHECK_EQ(tintinnabuliEmit(67, r), -1);
    r.policy = RegisterPolicy::ReflectPosition; CHECK_EQ(tintinnabuliEmit(67, r), 64);
    r.policy = RegisterPolicy::OctaveFold;      CHECK_EQ(tintinnabuliEmit(67, r), 72);  // not allowed in strict mode
    r.extended = true;                          CHECK_EQ(tintinnabuliEmit(67, r), 60);
    // reflection uses the same octave shift
    r.extended = false; r.policy = RegisterPolicy::ReflectPosition; r.octaveShift = -1; r.low = 40; r.high = 58;
    CHECK_EQ(tintinnabuliEmit(67, r), 52);       // +1 = C5 − 12 = 60 > 58 → −1 = E4 − 12 = 52
}
