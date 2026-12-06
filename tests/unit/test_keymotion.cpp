// Harmonic motion (docs/ENSEMBLE.md §5): distance, home pull, ambiguity; transpose and reinterpret.
#include <bit>
#include <set>
#include "genseq/host_c.h"
#include "genseq/keymotion.hpp"
#include "genseq/pitch.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr uint16_t kIonian = 0b101010110101;
constexpr uint16_t kAeolian = 0b010110101101;      // 0 2 3 5 7 8 10
constexpr uint16_t kDorian = 0b011010101101;       // 0 2 3 5 7 9 10
constexpr uint16_t kLydian = 0b101011010101;       // 0 2 4 6 7 9 11
const KeyPlace C{0, kIonian};

int midiOf(const PhraseNote& n, int rb, KeyPlace k) {
    const ScaleShape sh = ScaleShape::fromSet(PitchClassSet{k.pcs});
    return tonicMidi(rb, k.tonic) + sh.offset(n.degree) + n.alter;
}
}

TEST_CASE("keymotion: levels and words") {
    CHECK_EQ(keyLevel(C, C), 0);
    CHECK_EQ(keyLevel(C, KeyPlace{9, kAeolian}), 1);                  // the relative: the same notes
    CHECK_EQ(keyLevel(C, KeyPlace{0, kLydian}), 1);                   // a mode brighter
    CHECK_EQ(keyLevel(C, KeyPlace{7, kIonian}), 2);                   // a fifth
    CHECK_EQ(keyLevel(C, KeyPlace{4, kIonian}), 3);                   // a chromatic mediant
    CHECK_EQ(keyLevel(C, KeyPlace{0, kAeolian}), 3);                  // the parallel minor: three notes changed
    CHECK(std::string(keyMoveWords(C, KeyPlace{7, kIonian})) == "up a fifth");
    CHECK(std::string(keyMoveWords(C, KeyPlace{0, kLydian})) == "a mode brighter");
    CHECK(std::string(keyMoveWords(C, KeyPlace{2, kDorian})) == "the same notes, another tonic");
}

TEST_CASE("keymotion: distance bounds and weights the moves") {
    for (int d = 0; d < 3; ++d) {
        KeyMotionSpec s; s.distance = static_cast<KeyDistance>(d);
        int atTarget = 0;
        for (uint64_t seed = 1; seed <= 200; ++seed) {
            KeyMove m = transposeMove(C, s, seed);
            CHECK(m.kind == KeyMoveKind::Transpose);
            CHECK(m.level >= 1 && m.level <= d + 1);
            if (m.level == d + 1) ++atTarget;
        }
        CHECK(atTarget > 100);                                          // mostly as far as asked
    }
}

TEST_CASE("keymotion: home pull grows with time away; 100 always returns, 0 never") {
    const KeyPlace G{7, kIonian};
    KeyMotionSpec s; s.homePull = 100;
    for (uint64_t seed = 1; seed <= 50; ++seed) CHECK(nextKeyMove(C, G, 1, 0, s, seed).kind == KeyMoveKind::Home);
    s.homePull = 0;
    for (uint64_t seed = 1; seed <= 50; ++seed) CHECK(nextKeyMove(C, G, 9, 0, s, seed).kind != KeyMoveKind::Home);
    s.homePull = 40;
    int early = 0, late = 0;
    for (uint64_t seed = 1; seed <= 400; ++seed) {
        early += nextKeyMove(C, G, 1, 0, s, seed).kind == KeyMoveKind::Home;
        late += nextKeyMove(C, G, 6, 0, s, seed).kind == KeyMoveKind::Home;
    }
    CHECK(late > early + 80);
    for (uint64_t seed = 1; seed <= 50; ++seed) CHECK(nextKeyMove(C, C, 0, 0, s, seed).kind != KeyMoveKind::Home);
}

TEST_CASE("keymotion: ambiguity favours pivots that keep most notes") {
    auto common = [](int amb) {
        KeyMotionSpec s; s.distance = KeyDistance::Far; s.ambiguity = amb;
        int sum = 0;
        for (uint64_t seed = 1; seed <= 300; ++seed) {
            KeyMove m = transposeMove(C, s, seed);
            sum += std::popcount(static_cast<uint16_t>(keyPitchClasses(C) & keyPitchClasses(m.to)));
        }
        return sum;
    };
    CHECK(common(100) > common(0) + 60);
}

TEST_CASE("keymotion: a reinterpretation keeps every note of the melody; the pitches sound the same") {
    Phrase p;
    for (int d : {0, 2, 4, 3, 7, 6, -1}) { PhraseNote n; n.degree = static_cast<int16_t>(d); p.notes.push_back(n); }
    p.notes[3].alter = 1;                                             // F♯: in G major and E minor, not in C
    const uint16_t pcs = phrasePitchClasses(p, C);
    CHECK_EQ(std::popcount(pcs), 5);                                  // C E F♯ G B
    KeyMotionSpec s; s.distance = KeyDistance::Middle; s.rehear = 100;
    std::set<int> tonics;
    for (uint64_t seed = 1; seed <= 100; ++seed) {
        KeyMove m = reinterpretMove(C, pcs, s, seed);
        CHECK(m.kind == KeyMoveKind::Reinterpret);
        CHECK((keyPitchClasses(m.to) & pcs) == pcs);
        tonics.insert(m.to.tonic);
        Phrase q = p;
        reinterpretPhrase(q, 60, C, m.to);
        for (std::size_t i = 0; i < p.notes.size(); ++i) {
            CHECK_EQ(midiOf(q.notes[i], 60, m.to), midiOf(p.notes[i], 60, C));
            CHECK(q.notes[i].alter == 0);                             // every note is in the new key
        }
    }
    CHECK(tonics.size() >= 2);
    Phrase q = p;                                                     // into a key without F♯: the same pitches, altered
    reinterpretPhrase(q, 57, C, KeyPlace{5, kIonian});
    for (std::size_t i = 0; i < p.notes.size(); ++i) CHECK_EQ(midiOf(q.notes[i], 57, KeyPlace{5, kIonian}), midiOf(p.notes[i], 57, C));
}

TEST_CASE("keymotion: through the C API") {
    gs_key_move m{};
    CHECK(gs_key_move_op(0, 0, kIonian, 7, kIonian, 1, 0, 0, 100, 0, 0, 3, &m) == 1);
    CHECK_EQ(m.kind, 3);                                              // home
    CHECK_EQ(m.tonic, 0);
    gs_phrase p{};
    p.length = 1920; p.bar = 1920; p.count = 2;
    p.notes[0].degree = 4; p.notes[0].len = 480; p.notes[0].vel = 80; p.notes[0].gate = 900;
    p.notes[1].degree = 7; p.notes[1].at = 480; p.notes[1].len = 480; p.notes[1].vel = 80; p.notes[1].gate = 900;
    CHECK_EQ(gs_phrase_pitch_classes(&p, 0, kIonian), static_cast<uint16_t>((1u << 7) | 1u));
    gs_phrase_reinterpret(&p, 60, 0, kIonian, 9, kAeolian);
    CHECK_EQ(p.notes[0].degree, 6);                                   // G4: the 7th of A minor, from A3
    CHECK_EQ(p.notes[1].degree, 9);                                   // C5: its third, an octave up
    CHECK_EQ(p.notes[0].alter, 0);
}
