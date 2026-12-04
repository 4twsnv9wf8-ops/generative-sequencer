// Time, randomness, pitch and pattern-memory tests.
#include <cmath>
#include <map>
#include <set>
#include "genseq/pattern.hpp"
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"
#include "genseq/time.hpp"
#include "test.hpp"

using namespace genseq;

// --------------------------------------------------------------------------- time
TEST_CASE("time: grid is exact for common subdivisions") {
    for (int d : {1, 2, 4, 8, 16, 32, 64, 128}) CHECK_EQ((kQuarter * 4) % d, 0);
    for (int tup : {3, 5, 6, 7, 12, 24}) CHECK_EQ(kQuarter % tup, 0);
    CHECK_EQ(noteValue(1, 4), kQuarter);
    CHECK_EQ(noteValue(3, 16) * 4, noteValue(3, 4));
}

TEST_CASE("time: voice clock inverse is exact and rate changes are continuous") {
    VoiceClock c; c.rateNum = 401; c.rateDen = 400;
    const MusicalTime L = noteValue(1, 16);
    for (int64_t k = 0; k < 5000; k += 7) {
        MusicalTime t = c.masterTimeOf(k * L);
        CHECK(c.voiceTime(t) >= k * L);
        CHECK(c.voiceTime(t - 1) < k * L);
    }
    MusicalTime t0 = 1000 * kQuarter + 12345;
    MusicalTime before = c.voiceTime(t0);
    c.setRate(t0, 3, 2);
    CHECK_EQ(c.voiceTime(t0), before);
    CHECK_EQ(c.voiceTime(t0 + 2 * kQuarter) - before, 3 * kQuarter);
}

TEST_CASE("time: no drift over 60 minutes of continuous phasing") {
    // A voice at 401/400 for 60 minutes at 120 BPM (7200 quarters): every step time
    // equals the closed form ceil(k·L·400/401) — no accumulated error.
    VoiceClock c; c.rateNum = 401; c.rateDen = 400;
    const MusicalTime L = noteValue(1, 16);
    for (int64_t k = 0; k < 7200 * 4; k += 97) {
        i128 num = static_cast<i128>(k * L) * 400;
        CHECK_EQ(c.masterTimeOf(k * L), ceilDiv(num, 401));
    }
}

TEST_CASE("time: tempo map converts both ways") {
    TempoMap m(120.0);
    CHECK(std::abs(m.secondsAt(kQuarter) - 0.5) < 1e-12);
    m.setTempo(4 * kQuarter, 60.0);
    CHECK(std::abs(m.secondsAt(5 * kQuarter) - 3.0) < 1e-12);
    CHECK(std::llabs(m.musicalAt(3.0) - 5 * kQuarter) <= 1);
    CHECK(std::llabs(m.musicalAt(1.0) - 2 * kQuarter) <= 1);
}

// --------------------------------------------------------------------------- random
TEST_CASE("random: streams are reproducible, independent and resumable") {
    Rng a(42, streamId(7, "x")), b(42, streamId(7, "x")), c(42, streamId(7, "y"));
    bool differ = false;
    for (int i = 0; i < 100; ++i) { uint64_t x = a.next(); CHECK_EQ(x, b.next()); differ |= x != c.next(); }
    CHECK(differ);
    Rng r(9, 1); for (int i = 0; i < 37; ++i) r.next();
    Rng s(9, 1); s.setCounter(r.counter());
    for (int i = 0; i < 10; ++i) CHECK_EQ(r.next(), s.next());
}

TEST_CASE("random: chance and weighted choice follow their probabilities") {
    Rng r(1, 2);
    int hits = 0; const int N = 200000;
    for (int i = 0; i < N; ++i) hits += r.chance(probFromPermille(250));
    CHECK(std::abs(hits / double(N) - 0.25) < 0.005);
    std::array<uint32_t, 4> w = {10, 20, 30, 40};
    std::array<int, 4> cnt{};
    for (int i = 0; i < N; ++i) ++cnt[static_cast<std::size_t>(r.weighted(w))];
    // chi-squared with 3 degrees of freedom; 16.27 = p < 0.001
    double chi = 0;
    for (int i = 0; i < 4; ++i) { double e = N * w[static_cast<std::size_t>(i)] / 100.0; chi += (cnt[static_cast<std::size_t>(i)] - e) * (cnt[static_cast<std::size_t>(i)] - e) / e; }
    CHECK(chi < 16.27);
    std::array<uint32_t, 3> z{};
    CHECK_EQ(r.weighted(z), -1);
}

// --------------------------------------------------------------------------- scales
TEST_CASE("scales: library contents and duplicates") {
    const auto& lib = ScaleLibrary::builtin();
    CHECK(lib.size() >= 40);
    std::set<std::string> keys;
    for (int i = 0; i < lib.size(); ++i) {
        const auto& d = lib.at(i);
        CHECK(keys.insert(d.key).second);
        CHECK(d.pcs.has(0));
        if (!d.aliasOf.empty()) { REQUIRE(lib.find(d.aliasOf)); CHECK(lib.find(d.aliasOf)->pcs == d.pcs); }
    }
    auto picker = lib.pickerEntries();
    CHECK(picker.size() < static_cast<std::size_t>(lib.size()));
    // Musically distinct rotations are kept: Dorian is a rotation of major but listed.
    CHECK(lib.find("dorian")->pcs == lib.find("major")->pcs.transposed(-2));
    CHECK(lib.find("dorian")->aliasOf.empty());
}

TEST_CASE("scales: Messiaen modes have 2,3,4,6,6,6,6 transpositions") {
    const auto& lib = ScaleLibrary::builtin();
    const int expect[7] = {2, 3, 4, 6, 6, 6, 6};
    for (int m = 1; m <= 7; ++m)
        CHECK_EQ(lib.find("messiaen-" + std::to_string(m))->pcs.distinctTranspositions(), expect[m - 1]);
    CHECK_EQ(lib.find("major")->pcs.distinctTranspositions(), 12);
}

TEST_CASE("pitch: realisation and tonic placement") {
    HarmonicContext c = makeContext(2, "dorian");   // D dorian
    CHECK_EQ(tonicMidi(38, 2), 38);
    CHECK_EQ(tonicMidi(48, 2), 50);                  // nearest D to C3 is D3
    PitchRef r; r.degree = 0;
    CHECK_EQ(realizeIn(r, c, 38), 38);
    r.degree = 7; CHECK_EQ(realizeIn(r, c, 38), 50);
    r.degree = -3; CHECK_EQ(realizeIn(r, c, 38), 33);  // A1, fifth below
    r.degree = 2; CHECK_EQ(realizeIn(r, c, 38), 41);   // F2, minor third
    for (int m = 30; m < 70; ++m) {
        int d = degreeOfPitch(m, c, 38);
        if (d == INT16_MIN) continue;
        PitchRef x; x.degree = static_cast<int16_t>(d);
        CHECK_EQ(realizeIn(x, c, 38), m);
    }
}

TEST_CASE("pitch: remapping policies") {
    HarmonicContext maj = makeContext(0, "major"), min = makeContext(0, "natural-minor"), pent = makeContext(0, "major-pentatonic");
    RealizeArgs a; a.registerBase = 60;
    PitchRef e; e.degree = 2;                                   // E in C major
    a.policy = RemapPolicy::Auto;
    CHECK_EQ(realize(e, maj, min, a), 63);                     // same cardinality → degree → E♭
    a.policy = RemapPolicy::AbsolutePreserve;
    CHECK_EQ(realize(e, maj, min, a), 63);                     // E not in C minor → nearest; E♭ (D vs E♭ vs F)
    PitchRef f; f.degree = 3;                                   // F in C major
    a.policy = RemapPolicy::Auto;                               // 7 → 5 notes → nearest pitch
    int m = realize(f, maj, pent, a);
    CHECK(m == 64);                                             // F → E (1 semitone) rather than G (2)
    a.policy = RemapPolicy::Proportional;
    PitchRef g; g.degree = 4;                                   // G (index 4 of 7) → round(4·5/7)=3 → G in pentatonic
    CHECK_EQ(realize(g, maj, pent, a), 67);
    a.policy = RemapPolicy::DegreePreservation;
    PitchRef top; top.degree = 6;                               // degree 6 wraps in a 5-note scale: index 1, next octave → D5
    CHECK_EQ(realize(top, maj, pent, a), 74);
    // identical contexts: never altered
    for (auto p : {RemapPolicy::NearestPitch, RemapPolicy::Proportional, RemapPolicy::ChordRelative})
        { a.policy = p; CHECK_EQ(realize(e, maj, maj, a), 64); }
}

TEST_CASE("pitch: nearest-pitch tie-breaking is deterministic") {
    HarmonicContext c = makeContext(0, "major");
    CHECK_EQ(nearestScalePitch(66, c, 0), 67);    // F# → F or G: G is a chord tone of C
    HarmonicContext d = makeContext(0, "whole-tone");
    CHECK_EQ(nearestScalePitch(61, d, 0), 60);    // C# → C (stable) rather than D
    CHECK_EQ(nearestScalePitch(61, d, 0), nearestScalePitch(61, d, 0));
}

TEST_CASE("pitch: weighting presets locate functions in any scale") {
    auto wt = presetWeights(WeightPreset::RootAndFifth, ScaleShape::fromSet(ScaleLibrary::builtin().find("whole-tone")->pcs));
    CHECK(wt[3] >= 50);                                   // no perfect fifth: the tritone (closest, lower on ties) stands in
    auto lo = presetWeights(WeightPreset::RootAndFifth, ScaleShape::fromSet(ScaleLibrary::builtin().find("locrian")->pcs));
    CHECK(lo[4] >= 50);                                   // diminished fifth in Locrian
    auto eg = presetWeights(WeightPreset::Triadic, ScaleShape::fromSet(ScaleLibrary::builtin().find("egyptian")->pcs));
    int strong = 0; for (int i = 1; i < 5; ++i) strong += eg[static_cast<std::size_t>(i)] >= 35;
    CHECK(strong >= 2);                                   // missing third reassigned to a stable degree
}

TEST_CASE("pitch: weighted choice respects scale, range, max interval and weights") {
    HarmonicContext c = makeContext(9, "natural-minor");
    MelodicConstraints k; k.low = 45; k.high = 64; k.maxInterval = 5;
    auto w = presetWeights(WeightPreset::RootAnchored, c.scale);
    Rng r(3, 4);
    int prev = 57, roots = 0;
    for (int i = 0; i < 20000; ++i) {
        PitchRef p = choosePitch(c, 57, w, k, prev, 1, r);
        int m = realizeIn(p, c, 57);
        CHECK(m >= k.low && m <= k.high);
        CHECK(std::abs(m - prev) <= k.maxInterval);
        CHECK(degreeOfPitch(m, c, 57) != INT16_MIN);
        roots += floorMod(m - 57, 12) == 0;
        prev = m;
    }
    CHECK(roots > 20000 / 3);   // strongly root-anchored
}

TEST_CASE("pitch: tension raises unstable degrees without leaving the scale") {
    HarmonicContext c = makeContext(0, "major");
    auto w = presetWeights(WeightPreset::Equal, c.scale);
    auto t = shapeWeights(w, c.scale, 1000, 0, 0);
    CHECK(t[3] > t[0]);              // F (4th) heavier than C
    CHECK(t[6] > t[4]);              // B heavier than G
    auto r = shapeWeights(w, c.scale, 0, 1000, 8);
    CHECK(r[0] > 4 * r[1]);          // resolution pulls toward tonic
}

TEST_CASE("pitch: note names") {
    int m = 0, pc = 0;
    CHECK(parseNoteName("C4", m) && m == 60);
    CHECK(parseNoteName("A-1", m) && m == 9);
    CHECK(parseNoteName("Bb2", m) && m == 46);
    CHECK(parseNoteName("F#3", m) && m == 54);
    CHECK(parsePitchClass("Db", pc) && pc == 1);
    CHECK(!parseNoteName("H2", m));
}

// --------------------------------------------------------------------------- pattern memory
TEST_CASE("pattern memory: change, undo, restore, snapshots") {
    Pattern p; p.pitch.length = 4;
    for (int i = 0; i < 4; ++i) p.pitch.at(i) = PitchStep::single(i);
    PatternMemory mem; mem.establish(p);
    StepValue v; v.p = PitchStep::single(9);
    mem.change(LayerKind::Pitch, 2, v);
    mem.changeLength(LayerKind::Pitch, 3);
    CHECK(mem.commit());
    CHECK_EQ(mem.current().pitch.at(2).notes[0].degree, 9);
    CHECK_EQ(mem.current().pitch.length, 3);
    CHECK(mem.undo());
    CHECK(mem.current() == p);
    mem.change(LayerKind::Pitch, 0, v); mem.commit();
    Pattern evolved = mem.current();
    mem.restoreOriginal();
    CHECK(mem.current() == p);
    CHECK(mem.recall(0));                        // the evolved pattern was kept
    CHECK(mem.current() == evolved);
    CHECK(!mem.commit());                        // nothing pending
}
