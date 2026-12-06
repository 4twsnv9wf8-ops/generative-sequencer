// Notation: phrases written in the meter's values with ties and beams, pitches spelled in the key; MusicXML and MIDI.
#include <string>
#include <vector>
#include "genseq/notation.hpp"
#include "genseq/pitch.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr int Q = kPhraseTPQ, E8 = Q / 2, S16 = Q / 4;
int sc(const char* k) { return ScaleLibrary::builtin().indexOf(k); }
Phrase line(std::initializer_list<std::array<int, 3>> notes, int length, int bar = 4 * Q) {   // degree, at, len
    Phrase p; p.length = length; p.bar = bar;
    for (auto n : notes) { PhraseNote x; x.degree = static_cast<int16_t>(n[0]); x.at = n[1]; x.len = n[2]; x.vel = 90; x.gate = 900; p.notes.push_back(x); }
    return p;
}
int count(const std::string& s, const std::string& what) {
    int n = 0;
    for (std::size_t i = s.find(what); i != std::string::npos; i = s.find(what, i + 1)) ++n;
    return n;
}
std::vector<const NEvent*> notesOf(const NStaff& st) {
    std::vector<const NEvent*> v;
    for (const auto& e : st.events) if (!e.rest) v.push_back(&e);
    return v;
}
} // namespace

TEST_CASE("notation: key signatures from the tonic and the mode") {
    CHECK_EQ(keyFifths({9, sc("aeolian")}), 0);
    CHECK_EQ(keyFifths({2, sc("dorian")}), 0);
    CHECK_EQ(keyFifths({4, sc("major")}), 4);
    CHECK_EQ(keyFifths({5, sc("major")}), -1);
    CHECK_EQ(keyFifths({10, sc("aeolian")}), -5);
    CHECK_EQ(keyFifths({3, sc("major")}), -3);
    CHECK_EQ(keyFifths({7, sc("mixolydian")}), 0);
}

TEST_CASE("notation: pitches spelled by degree; accidentals against the key, held through the measure") {
    NStaff st;
    notate(line({{0, 0, Q}, {2, Q, Q}, {-5, 2 * Q, Q}, {7, 3 * Q, Q}}, 4 * Q), {9, sc("aeolian")}, 69, st);
    auto n = notesOf(st);
    REQUIRE(n.size() == 4);
    CHECK_EQ(n[0]->letter, 5); CHECK_EQ(n[0]->octave, 4); CHECK_EQ(n[0]->midi, 69);     // A4
    CHECK_EQ(n[1]->letter, 0); CHECK_EQ(n[1]->octave, 5);                               // C5
    CHECK_EQ(n[2]->letter, 0); CHECK_EQ(n[2]->octave, 4); CHECK_EQ(n[2]->midi, 60);        // C4
    CHECK_EQ(n[3]->letter, 5); CHECK_EQ(n[3]->octave, 5);                               // A5
    for (auto* e : n) CHECK_EQ(e->accidental, kNoAccidental);
    CHECK_EQ(st.clef, 0);

    // E♭ major: A♭ needs no sign; A natural does, once in its measure, and again in the next
    Phrase p = line({{3, 0, Q}, {3, Q, Q}, {3, 2 * Q, Q}, {0, 3 * Q, Q}, {3, 4 * Q, Q}}, 8 * Q);
    p.notes[1].alter = 1; p.notes[2].alter = 1; p.notes[4].alter = 1;
    notate(p, {3, sc("major")}, 63, st);
    CHECK_EQ(st.fifths, -3);
    n = notesOf(st);
    REQUIRE(n.size() == 5);
    CHECK_EQ(n[0]->letter, 5); CHECK_EQ(n[0]->alter, -1); CHECK_EQ(n[0]->accidental, kNoAccidental);   // A♭
    CHECK_EQ(n[1]->alter, 0); CHECK_EQ(n[1]->accidental, 0);                                            // A♮
    CHECK_EQ(n[2]->accidental, kNoAccidental);                                                          // held
    CHECK_EQ(n[3]->letter, 2); CHECK_EQ(n[3]->alter, -1);                                               // E♭
    CHECK_EQ(n[4]->accidental, 0);                                                                      // a new measure

    // A harmonic minor: the seventh is G♯, written
    Phrase h = line({{6, 0, Q}, {7, Q, Q}}, 4 * Q);
    notate(h, {9, sc("harmonic-minor")}, 69, st);
    n = notesOf(st);
    REQUIRE(n.size() == 2);
    CHECK_EQ(n[0]->letter, 4); CHECK_EQ(n[0]->alter, 1); CHECK_EQ(n[0]->accidental, 1);

    // low lines go in the bass clef
    notate(line({{-14, 0, Q}, {-10, Q, Q}}, 4 * Q), {9, sc("aeolian")}, 57, st);
    CHECK_EQ(st.clef, 1);
}

TEST_CASE("notation: values, dots and ties that show the beat") {
    NStaff st;
    const NotationKey k{9, sc("aeolian")};
    // dotted quarter, eighth, half: as written
    notate(line({{0, 0, Q + E8}, {1, Q + E8, E8}, {2, 2 * Q, 2 * Q}}, 4 * Q), k, 69, st);
    REQUIRE(st.events.size() == 3);
    CHECK(st.events[0].type == NoteType::Quarter); CHECK_EQ(st.events[0].dots, 1);
    CHECK(st.events[1].type == NoteType::Eighth);
    CHECK(st.events[2].type == NoteType::Half);
    // eighth, quarter, eighth: the quarter is two tied eighths across the beat
    notate(line({{0, 0, E8}, {1, E8, Q}, {2, E8 + Q, E8}}, 2 * Q, 2 * Q), k, 69, st);
    auto n = notesOf(st);
    REQUIRE(n.size() == 4);
    CHECK(n[1]->type == NoteType::Eighth); CHECK(n[1]->tieStart); CHECK(n[2]->tieEnd); CHECK(!n[2]->tieStart);
    // a half note on beat two crosses the middle of the bar: two tied quarters
    notate(line({{0, 0, Q}, {1, Q, 2 * Q}, {2, 3 * Q, Q}}, 4 * Q), k, 69, st);
    n = notesOf(st);
    REQUIRE(n.size() == 4);
    CHECK(n[1]->type == NoteType::Quarter); CHECK(n[1]->tieStart);
    // across the bar line
    notate(line({{0, 0, 3 * Q}, {1, 3 * Q, 2 * Q}, {2, 5 * Q, 3 * Q}}, 8 * Q), k, 69, st);
    n = notesOf(st);
    REQUIRE(n.size() == 5);
    CHECK_EQ(n[1]->measure, 0); CHECK_EQ(n[2]->measure, 1); CHECK(n[1]->tieStart); CHECK(n[2]->tieEnd);
    CHECK(n[0]->type == NoteType::Half); CHECK_EQ(n[0]->dots, 1);
    // rests: a quarter then the rest of the bar; an empty bar is one whole rest
    notate(line({{0, 0, Q}}, 8 * Q), k, 69, st);
    REQUIRE(st.events.size() == 4);
    CHECK(st.events[1].rest); CHECK(st.events[1].type == NoteType::Quarter);
    CHECK(st.events[2].rest); CHECK(st.events[2].type == NoteType::Half);
    CHECK(st.events[3].wholeRest); CHECK_EQ(st.events[3].measure, 1);
    // times off the grid are read to the nearest sixty-fourth; the phrase is not changed
    Phrase odd = line({{0, 7, Q - 7}, {1, Q + 3, Q}}, 2 * Q, 2 * Q);
    notate(odd, k, 69, st);
    n = notesOf(st);
    REQUIRE(n.size() == 2);
    CHECK_EQ(n[0]->at, 0); CHECK_EQ(n[1]->at, Q);
    CHECK_EQ(odd.notes[0].at, 7);
}

TEST_CASE("notation: beams within the beat; a length off the bar shows its own meter") {
    NStaff st;
    const NotationKey k{9, sc("aeolian")};
    Phrase p;
    p.length = p.bar = 4 * Q;
    for (int i = 0; i < 16; ++i) { PhraseNote x; x.degree = static_cast<int16_t>(i % 5); x.at = i * S16; x.len = S16; x.vel = 80; x.gate = 800; p.notes.push_back(x); }
    notate(p, k, 69, st);
    REQUIRE(st.events.size() == 16);
    for (int i = 0; i < 16; ++i) CHECK_EQ(st.events[static_cast<std::size_t>(i)].beam, i / 4);
    // twelve sixteenths in a 4/4 phrase: one measure of 3/4
    Phrase g = line({{0, 0, E8}, {1, E8, E8}, {2, Q, E8}, {3, Q + E8, E8}, {4, 2 * Q, Q}}, 3 * Q);
    notate(g, k, 69, st);
    REQUIRE(st.measures.size() == 1);
    CHECK_EQ(st.measures[0].num, 3); CHECK_EQ(st.measures[0].den, 4); CHECK(st.measures[0].showTime);
    CHECK_EQ(st.events[0].beam, st.events[1].beam); CHECK(st.events[1].beam != st.events[2].beam);
    // five sixteenths after two bars of 4/4: 5/16
    Phrase f = line({{0, 0, 8 * Q}, {1, 8 * Q, 5 * S16}}, 8 * Q + 5 * S16);
    notate(f, k, 69, st);
    REQUIRE(st.measures.size() == 3);
    CHECK_EQ(st.measures[2].num, 5); CHECK_EQ(st.measures[2].den, 16); CHECK(st.measures[2].showTime); CHECK(!st.measures[1].showTime);
}

TEST_CASE("notation: generated phrases always write out to their length") {
    for (int kind = 0; kind < 3; ++kind)
        for (int ch = 0; ch < 4; ++ch)
            for (uint32_t seed = 1; seed < 30; ++seed) {
                Phrase p;
                phraseGenerate(static_cast<PhraseKind>(kind), static_cast<PhraseCharacter>(ch), 2, 4, seed, seed + 5, p);
                NStaff st;
                notate(p, {9, sc("aeolian")}, 69, st);
                int t = 0;
                std::size_t notes = 0;
                for (const auto& e : st.events) {
                    CHECK_EQ(e.at, t);
                    t += e.dur;
                    if (!e.rest && !e.tieEnd) ++notes;
                    if (!e.wholeRest) { NoteType ty; uint8_t d; (void)ty; (void)d; CHECK(e.dur > 0); }
                }
                CHECK_EQ(t, p.length);
                CHECK_EQ(notes, p.notes.size());
            }
}

TEST_CASE("notation: MusicXML and a MIDI file of two parts") {
    Phrase a = line({{0, 0, Q}, {1, Q, Q}, {2, 2 * Q, E8}, {3, 2 * Q + E8, E8}, {4, 3 * Q, Q}}, 4 * Q);
    Phrase b = line({{-7, 0, 2 * Q}, {-3, 2 * Q, 2 * Q}}, 8 * Q);
    std::vector<NotePart> parts{{&a, 69, "First voice & co", 1}, {&b, 57, "Second voice", 2}};
    const NotationKey k{9, sc("aeolian")};
    const std::string x = scoreMusicXML(parts, k, 80);
    CHECK(x.find("<score-partwise version=\"4.0\">") != std::string::npos);
    CHECK(x.find("First voice &amp; co") != std::string::npos);
    CHECK(x.find("<fifths>0</fifths><mode>minor</mode>") != std::string::npos);
    CHECK(x.find("<per-minute>80</per-minute>") != std::string::npos);
    CHECK_EQ(count(x, "<measure "), 4);                                   // the first part repeats to two bars
    CHECK_EQ(count(x, "<step>"), 12);                                     // the first part twice, the second once
    CHECK_EQ(count(x, "<beam number=\"1\">begin</beam>"), 2);
    CHECK_EQ(count(x, "</part>"), 2);
    CHECK_EQ(count(x, "<note>"), count(x, "</note>"));

    const std::vector<uint8_t> m = scoreMidiFile(parts, k, 80);
    REQUIRE(m.size() > 14);
    CHECK(m[0] == 'M' && m[1] == 'T' && m[2] == 'h' && m[3] == 'd');
    CHECK_EQ(m[11], 3);                                                    // a tempo track and two parts
    int ons = 0;
    for (std::size_t i = 0; i + 2 < m.size(); ++i) if ((m[i] & 0xF0) == 0x90 && m[i + 1] < 128 && m[i + 2] > 0 && m[i + 2] < 128) ++ons;
    CHECK(ons >= 12);
}
