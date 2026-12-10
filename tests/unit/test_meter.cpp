// Meters of eighths (6/8, 7/8 …) beside meters of quarters: the bar's length, the phrase's accents, the written
// time signature and its beats, the MIDI file's time signature.
#include <cstdio>
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/host_c.h"
#include "genseq/json.hpp"
#include "genseq/midi.hpp"
#include "genseq/notation.hpp"
#include "genseq/phrase.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
SceneConfig sceneOf(int beats, int unit) {
    std::string text = R"({"name":"m","tempo":90,"beatsPerBar":)" + std::to_string(beats);
    if (unit) text += R"(,"beatUnit":)" + std::to_string(unit);
    text += R"(,"voices":[{"id":"a","engine":"steps","channel":1,"step":"1/16"}]})";
    Json j; std::string e; SceneConfig sc;
    if (!Json::parse(text, j, &e) || !parseScene(j, sc, &e)) { std::printf("  parse: %s\n", e.c_str()); sc.beatsPerBar = -99; }
    return sc;
}
} // namespace

TEST_CASE("meter: a bar of eighths is as long as its eighths; quarters as before") {
    CHECK_EQ(sceneOf(4, 0).beatsPerBar, 4);
    CHECK_EQ(sceneOf(4, 0).barTime(), 4 * kQuarter);
    CHECK_EQ(sceneOf(3, 4).barTime(), 3 * kQuarter);
    CHECK_EQ(sceneOf(6, 8).barTime(), 3 * kQuarter);
    CHECK_EQ(sceneOf(7, 8).barTime(), 7 * kQuarter / 2);
    CHECK_EQ(sceneOf(5, 3).beatUnit, 4);                        // only quarters and eighths
    Engine e;
    REQUIRE(e.prepare(sceneOf(7, 8)));
    CHECK_EQ(e.barLength(), 7 * kQuarter / 2);
    CHECK(!sceneOf(6, 8).sameMeter(sceneOf(3, 4)));             // the same length, another meter
    CHECK(sceneOf(6, 8).sameMeter(sceneOf(6, 8)));
}

TEST_CASE("meter: eighths fall in threes, the last one or two groups of two") {
    const int e = kPhraseTPQ / 2;
    auto groups = [&](int n) {
        std::vector<int> g;
        for (int k = 0; k < n; ++k) if (phraseStrength(k * e, n * e, 8) >= 3) g.push_back(k);
        return g;
    };
    CHECK(groups(6) == (std::vector<int>{0, 3}));
    CHECK(groups(7) == (std::vector<int>{0, 3, 5}));
    CHECK(groups(5) == (std::vector<int>{0, 3}));
    CHECK(groups(9) == (std::vector<int>{0, 3, 6}));
    CHECK(groups(12) == (std::vector<int>{0, 3, 6, 9}));
    CHECK_EQ(phraseStrength(6 * e, 12 * e, 8), 4);              // 12/8: its half bar
    CHECK_EQ(phraseStrength(e, 6 * e, 8), 2);
    // quarters as before: 3/4 and 6/8 are the same length and differ
    CHECK_EQ(phraseStrength(2 * e, 6 * e, 4), 3);
    CHECK_EQ(phraseStrength(2 * e, 6 * e, 8), 2);
}

TEST_CASE("meter: a phrase in 6/8 and 7/8 has bars of their length and is accented in its groups") {
    for (int beats : {5, 6, 7, 9, 12})
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 4; ++c)
                for (uint32_t seed = 1; seed < 12; ++seed) {
                    Phrase p;
                    phraseGenerate(static_cast<PhraseKind>(k), static_cast<PhraseCharacter>(c), 2, beats, 8, seed, seed + 1, p);
                    REQUIRE(!p.notes.empty());
                    CHECK_EQ(p.bar, beats * kPhraseTPQ / 2);
                    CHECK_EQ(p.length, 2 * p.bar);
                    CHECK_EQ(p.unit, 8);
                    for (std::size_t i = 0; i < p.notes.size(); ++i) {
                        CHECK(p.notes[i].at >= 0);
                        CHECK(p.notes[i].at + p.notes[i].len <= p.length);
                    }
                    Phrase more;
                    phraseMore(p, seed + 7, more);
                    CHECK_EQ(more.bar, p.bar);
                    CHECK_EQ(more.unit, 8);
                }
    // the same seeds in quarters are unchanged by the meter's unit
    Phrase a, b;
    phraseGenerate(PhraseKind::Motif, PhraseCharacter::Tender, 2, 4, 5, 6, a);
    phraseGenerate(PhraseKind::Motif, PhraseCharacter::Tender, 2, 4, 4, 5, 6, b);
    CHECK(a == b);
    CHECK_EQ(a.unit, 4);
    // the C API carries the unit
    gs_phrase g{};
    gs_phrase_generate(0, 0, 2, 7, 8, 3, 4, &g);
    CHECK_EQ(g.bar, 7 * GS_PHRASE_TPQ / 2);
    CHECK_EQ(g.unit, 8);
}

TEST_CASE("meter: 6/8 is written in 6/8 with dotted-quarter beats, 3/4 as before") {
    Phrase p;
    p.bar = 3 * kPhraseTPQ; p.length = p.bar; p.unit = 8;
    PhraseNote n;
    n.at = 0; n.len = 3 * kPhraseTPQ / 2; p.notes.push_back(n);        // a dotted quarter
    n.at = 3 * kPhraseTPQ / 2; n.len = kPhraseTPQ / 2; p.notes.push_back(n);
    n.at = 2 * kPhraseTPQ; n.len = kPhraseTPQ / 2; p.notes.push_back(n);
    n.at = 5 * kPhraseTPQ / 2; n.len = kPhraseTPQ / 2; p.notes.push_back(n);
    NStaff st;
    notate(p, NotationKey{0, 0}, 60, st);
    REQUIRE(st.measures.size() == 1);
    CHECK_EQ(st.measures[0].num, 6);
    CHECK_EQ(st.measures[0].den, 8);
    REQUIRE(st.events.size() == 4);
    CHECK_EQ(st.events[0].dur, 3 * kPhraseTPQ / 2);                     // one dotted quarter, not tied
    CHECK_EQ(st.events[0].dots, 1);
    CHECK(st.events[1].beam >= 0);                                     // the three eighths of the second beat beamed
    CHECK_EQ(st.events[1].beam, st.events[3].beam);
    p.unit = 4;
    notate(p, NotationKey{0, 0}, 60, st);
    CHECK_EQ(st.measures[0].num, 3);
    CHECK_EQ(st.measures[0].den, 4);
    // a half note across the 6/8 bar's middle is written as its beats, tied
    Phrase h;
    h.bar = 3 * kPhraseTPQ; h.length = h.bar; h.unit = 8;
    n.at = 0; n.len = 2 * kPhraseTPQ; h.notes.push_back(n);
    notate(h, NotationKey{0, 0}, 60, st);
    REQUIRE(st.events.size() >= 2);
    CHECK_EQ(st.events[0].dur, 3 * kPhraseTPQ / 2);
    CHECK(st.events[0].tieStart);
}

TEST_CASE("meter: the MIDI file and the full score carry eighths") {
    const auto f = writeSmf({}, TempoMap(90), 480, 7, 8);
    bool found = false;
    for (std::size_t i = 0; i + 4 < f.size(); ++i)
        if (f[i] == 0xFF && f[i + 1] == 0x58 && f[i + 2] == 4) { found = true; CHECK_EQ(f[i + 3], 7); CHECK_EQ(f[i + 4], 3); }
    CHECK(found);
    ScoreSection sec;
    sec.name = "A"; sec.start = 0; sec.bar = 3 * kPhraseTPQ; sec.length = 2 * sec.bar; sec.unit = 8;
    ScorePart part;
    part.name = "P";
    part.notes.push_back({0, 3 * kPhraseTPQ / 2, 64});
    const FullScore s = layoutFullScore({part}, {sec});
    REQUIRE(!s.measures.empty());
    CHECK_EQ(s.measures[0].num, 6);
    CHECK_EQ(s.measures[0].den, 8);
}
