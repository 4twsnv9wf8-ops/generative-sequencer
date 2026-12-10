// Phrases: made once and played exactly; developed, simplified and answered by the musician's request;
// handed to a voice at a bar line with undo, kept through Stop then Play.
#include <cmath>
#include <set>
#include <string>
#include <vector>
#include "genseq/host_c.h"
#include "genseq/phrase.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
bool wellFormed(const Phrase& p) {
    if (p.notes.empty() || p.length <= 0 || p.length > kPhraseMaxBars * p.bar) return false;
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const auto& n = p.notes[i];
        if (n.len < 1 || n.at < 0 || n.at + n.len > p.length || n.vel < 1 || n.vel > 127) return false;
        if (i + 1 < p.notes.size() && n.at + n.len > p.notes[i + 1].at) return false;   // in order, none overlapping
    }
    return true;
}
int pc(int d) { return ((d % 7) + 7) % 7; }
} // namespace

TEST_CASE("phrases: every kind and character, 1 to 8 bars, well formed and repeatable") {
    for (int k = 0; k < 3; ++k)
        for (int c = 0; c < 4; ++c)
            for (int bars : {1, 2, 4, 8})
                for (uint32_t seed = 1; seed < 40; ++seed) {
                    Phrase a, b;
                    phraseGenerate(static_cast<PhraseKind>(k), static_cast<PhraseCharacter>(c), bars, 4, seed, seed * 7, a);
                    phraseGenerate(static_cast<PhraseKind>(k), static_cast<PhraseCharacter>(c), bars, 4, seed, seed * 7, b);
                    REQUIRE(wellFormed(a));
                    CHECK(a == b);
                    CHECK_EQ(a.length, bars * 4 * kPhraseTPQ);
                    CHECK(a.notes.size() >= 2);
                    if (k == 0) CHECK_EQ(pc(a.notes[a.notes.size() - 1].degree), 0);   // a motif closes on the tonic
                    if (k == 1) {                                                         // an ostinato's few words
                        std::set<int> w;
                        for (const auto& n : a.notes) w.insert(pc(n.degree));
                        CHECK(w.size() <= 4);
                    }
                    if (k == 2) {                                                         // a bass sits low
                        int sum = 0;
                        for (const auto& n : a.notes) { sum += n.degree; CHECK(n.degree <= 5); }
                        CHECK(sum < 0);
                    }
                }
}

TEST_CASE("phrases: more like this keeps the rhythm and the plan, and says it another way") {
    int differ = 0;
    for (uint32_t seed = 1; seed < 60; ++seed) {
        Phrase a, b;
        phraseGenerate(PhraseKind::Motif, PhraseCharacter::Tender, 2, 4, seed, 1, a);
        phraseMore(a, 2, b);
        REQUIRE(wellFormed(b));
        REQUIRE(a.notes.size() == b.notes.size());
        bool pitches = false;
        for (std::size_t i = 0; i < a.notes.size(); ++i) {
            CHECK_EQ(a.notes[i].at, b.notes[i].at);
            pitches |= a.notes[i].degree != b.notes[i].degree;
        }
        differ += pitches;
        CHECK_EQ(b.shape, a.shape);
    }
    CHECK(differ > 40);
}

TEST_CASE("phrases: develop, simplify and answer, each an audible step that keeps the phrase whole") {
    std::set<int> steps;
    for (uint32_t seed = 1; seed < 80; ++seed) {
        Phrase a, d, s, q;
        phraseGenerate(PhraseKind::Motif, static_cast<PhraseCharacter>(seed % 4), 2, 4, seed, seed, a);
        const PhraseDev op = phraseDevelop(a, seed, d);
        REQUIRE(op != PhraseDev::Count);
        steps.insert(static_cast<int>(op));
        CHECK(std::string(phraseDevName(op)).size() > 0);
        CHECK(wellFormed(d));
        CHECK(!(d == a));
        CHECK_EQ(d.length, a.length);
        if (phraseSimplify(a, s)) {
            CHECK(wellFormed(s));
            CHECK(s.notes.size() < a.notes.size());
            CHECK_EQ(s.notes[0].at, a.notes[0].at);
            CHECK_EQ(s.notes[s.notes.size() - 1].degree, a.notes[a.notes.size() - 1].degree);
            CHECK_EQ(s.length, a.length);
        }
        phraseAnswer(a, q);
        CHECK(wellFormed(q));
        CHECK_EQ(q.length, 2 * a.length);
        CHECK_EQ(pc(q.notes[q.notes.size() - 1].degree), 0);
        int half = 0;                                                  // the question ends open
        for (const auto& n : q.notes) if (n.at < a.length) half = n.degree;
        CHECK(pc(half) != 0);
    }
    CHECK(steps.size() >= 5);                                          // the kinds of development are all reachable
    Phrase big, ans;
    phraseGenerate(PhraseKind::Motif, PhraseCharacter::Contemplative, 8, 4, 5, 5, big);
    phraseAnswer(big, ans);
    CHECK(wellFormed(ans));
    CHECK_EQ(ans.length, 8 * 4 * kPhraseTPQ);                                     // cannot grow: its second half answers
    Phrase x = big, y;                                                 // simplify until it cannot: two notes at least
    int rounds = 0;
    while (phraseSimplify(x, y) && rounds < 100) { x = y; ++rounds; }
    CHECK(x.notes.size() >= 2);
}

TEST_CASE("phrases: to a pattern and back, exactly") {
    for (uint32_t seed = 1; seed < 30; ++seed) {
        Phrase a, b;
        phraseGenerate(static_cast<PhraseKind>(seed % 3), static_cast<PhraseCharacter>(seed % 4), 1 + static_cast<int>(seed % 4), 4, seed, seed + 3, a);
        Pattern p;
        phraseToPattern(a, p);
        REQUIRE(phraseFromPattern(p, 4 * kPhraseTPQ, b));
        REQUIRE(a.notes.size() == b.notes.size());
        CHECK_EQ(b.length, a.length);
        for (std::size_t i = 0; i < a.notes.size(); ++i) {
            CHECK_EQ(a.notes[i].degree, b.notes[i].degree);
            CHECK_EQ(a.notes[i].at, b.notes[i].at);
            CHECK_EQ(a.notes[i].len, b.notes[i].len);
            CHECK_EQ(int(a.notes[i].vel), int(b.notes[i].vel));
        }
    }
}

namespace {
struct On { uint64_t ns; int note; };
void ons(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<On>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0) v->push_back({ev[i].host_ns, ev[i].bytes[1]});
}
gs_phrase flat(int degree, int bars) {      // a note on every quarter, all one degree
    gs_phrase p{};
    p.length = 4 * GS_PHRASE_TPQ * bars; p.bar = 4 * GS_PHRASE_TPQ;
    for (int i = 0; i < 4 * bars; ++i) p.notes[p.count++] = {static_cast<int16_t>(degree), 0, 90, 800, GS_PHRASE_TPQ * i, GS_PHRASE_TPQ / 2};
    return p;
}
} // namespace

TEST_CASE("phrases: a voice adopts a phrase at the bar line, undoes it, and keeps it through Stop then Play") {
    gs_host* h = gs_host_create();
    char err[256];
    const char* json = R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "pattern": { "pitch": [0], "rhythm": "x..." } } ] })";
    REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
    std::vector<On> got;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, ons, &got); };
    run(0.05);
    gs_phrase g = flat(2, 1), back{};                                  // stopped: at once
    REQUIRE(gs_host_voice_set_phrase(h, 0, &g, 2) == 1);
    REQUIRE(gs_host_voice_get_phrase(h, 0, &back) == 1);
    CHECK_EQ(int(back.count), 4);
    CHECK_EQ(int(back.notes[0].degree), 2);
    gs_host_play(h); run(1.5);
    std::set<int> heard;
    for (const auto& o : got) heard.insert(o.note);
    REQUIRE(heard.size() == 1);
    const int e = *heard.begin();                                      // degree 2: E
    got.clear();
    gs_phrase gg = flat(4, 1);                                         // mid-bar: waits for the bar line (2 s at 120)
    const uint64_t asked = ns;
    REQUIRE(gs_host_voice_set_phrase(h, 0, &gg, 2) == 1);
    run(2.0);
    uint64_t first = 0;
    for (const auto& o : got) if (o.note == e + 3 && !first) first = o.ns;   // G
    CHECK(first > 0);
    bool oldAfter = false;
    for (const auto& o : got) if (o.note == e && first && o.ns > first) oldAfter = true;
    CHECK(!oldAfter);
    CHECK(first > asked + 300'000'000);                                // not at once: at the bar
    REQUIRE(gs_host_voice_vary_memory(h, 0, 0, 0, 0) == 1);           // undo
    run(0.6);
    got.clear(); run(1.0);
    for (const auto& o : got) CHECK_EQ(o.note, e);
    gs_host_stop(h); run(0.1);
    got.clear();
    gs_host_play(h); run(1.0);                                         // kept through Stop then Play
    CHECK(!got.empty());
    for (const auto& o : got) CHECK_EQ(o.note, e);
    gs_phrase c = flat(0, 1);                                          // a request still waiting can be dropped
    REQUIRE(gs_host_voice_set_phrase(h, 0, &c, 4) == 1);
    REQUIRE(gs_host_voice_vary_memory(h, 0, 9, 0, 0) == 1);
    got.clear(); run(4.5);
    for (const auto& o : got) CHECK_EQ(o.note, e);
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}

namespace {
struct Ev { uint64_t ns; int ch, note; };
void chans(void* ctx, const gs_midi* ev, int n) {
    auto* v = static_cast<std::vector<Ev>*>(ctx);
    for (int i = 0; i < n; ++i) if ((ev[i].bytes[0] & 0xF0) == 0x90 && ev[i].bytes[2] > 0) v->push_back({ev[i].host_ns, ev[i].bytes[0] & 0x0F, ev[i].bytes[1]});
}
} // namespace

TEST_CASE("compose scene: a generated phrase, each way of accompanying it, and a phrase taken from the keyboard") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, GENSEQ_SOURCE_DIR "/presets/compose.json", err, 256) == 1);
    std::vector<Ev> got;
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, chans, &got); };
    run(0.05);
    gs_phrase g{};
    gs_phrase_generate(0, 0, 2, 4, 4, 7, 7, &g);
    REQUIRE(gs_host_voice_set_phrase(h, 0, &g, 2) == 1);
    gs_host_play(h);
    auto count = [&](int ch) { int n = 0; for (const auto& e : got) n += e.ch == ch; return n; };
    run(6.0);                                                          // a 2-bar phrase at 80: 6 s
    CHECK_EQ(count(0), int(g.count));
    CHECK(count(1) > 0);                                               // the T-voice
    for (int other : {2, 3, 4}) {                                      // counter, canon, second phrase: one at a time
        gs_host_mute(h, 1, 1); gs_host_mute(h, 2, other != 2); gs_host_mute(h, 3, other != 3); gs_host_mute(h, 4, other != 4);
        if (other == 4) { gs_phrase b{}; gs_phrase_generate(2, 0, 2, 4, 4, 3, 3, &b); REQUIRE(gs_host_voice_set_phrase(h, 4, &b, 2) == 1); }
        run(3.0); got.clear(); run(6.0);
        CHECK(count(1) > 0);
        CHECK(count(0) > 0);
    }
    // the keyboard: four notes in a bar, then that bar becomes the phrase
    got.clear();
    run(3.0 - std::fmod(static_cast<double>(ns - 1'000'000) / 1e9, 3.0) + 0.01);   // to just after a bar line (3 s a bar at 80)
    const int played[4] = {69, 72, 76, 74};
    for (int k = 0; k < 4; ++k) {
        const uint8_t on[3] = {0x90, static_cast<uint8_t>(played[k]), 90}, off[3] = {0x80, static_cast<uint8_t>(played[k]), 0};
        gs_host_midi_in(h, ns, 0, on, 3);
        run(0.5);
        gs_host_midi_in(h, ns, 0, off, 3);
        run(0.25);
    }
    run(0.1);                                                          // past the next bar line
    REQUIRE(gs_host_voice_record(h, 6, 5, 1) == 1);
    run(0.1);
    gs_phrase t{};
    REQUIRE(gs_host_voice_get_phrase(h, 6, &t) == 1);
    CHECK_EQ(int(t.count), 4);
    CHECK_EQ(t.length, 4 * GS_PHRASE_TPQ);
    if (t.count == 4) {
        CHECK_EQ(int(t.notes[0].degree), 0);                           // A, C, E, D in A aeolian
        CHECK_EQ(int(t.notes[1].degree), 2);
        CHECK_EQ(int(t.notes[2].degree), 4);
        CHECK_EQ(int(t.notes[3].degree), 3);
        CHECK_EQ(t.notes[1].at, GS_PHRASE_TPQ);
    }
    gs_host_stop(h); run(0.1);
    gs_host_destroy(h);
}

TEST_CASE("phrase gestures: a traced contour is followed; the rhythm and what lies outside the span stay") {
    Phrase p;
    p.length = p.bar = 4 * kPhraseTPQ;
    for (int i = 0; i < 8; ++i) { PhraseNote x; x.degree = static_cast<int16_t>(i % 2 ? 2 : 0); x.at = i * kPhraseTPQ / 2; x.len = kPhraseTPQ / 2; p.notes.push_back(x); }
    const float rising[2] = {0.0f, 1.0f}, arch[3] = {0.0f, 1.0f, 0.0f};
    for (uint32_t seed : {0u, 1u, 7u, 99u}) {
        Phrase out;
        REQUIRE(phraseContour(p, 0, p.length, rising, 2, seed, out));
        REQUIRE(out.notes.size() == p.notes.size());
        for (std::size_t i = 0; i < out.notes.size(); ++i) {
            CHECK_EQ(out.notes[i].at, p.notes[i].at);                   // the rhythm stays
            CHECK_EQ(out.notes[i].len, p.notes[i].len);
        }
        int ups = 0;                                                    // read as a shape: it rises overall,
        for (std::size_t i = 1; i < out.notes.size(); ++i) if (out.notes[i].degree > out.notes[i - 1].degree) ++ups;
        CHECK(out.notes.back().degree - out.notes[0].degree >= 5);
        CHECK(ups >= 4);
        for (std::size_t i = 1; i < out.notes.size(); ++i) CHECK(out.notes[i].degree - out.notes[i - 1].degree <= 4);   // no wild leaps
        const int pc = ((out.notes.back().degree % 7) + 7) % 7;          // and the phrase ends somewhere stable
        CHECK((pc == 0 || pc == 2 || pc == 4));
        REQUIRE(phraseContour(p, 0, p.length, arch, 3, seed, out));
        int top = 0;
        for (std::size_t i = 1; i < out.notes.size(); ++i) if (out.notes[i].degree > out.notes[static_cast<std::size_t>(top)].degree) top = static_cast<int>(i);
        CHECK(top >= 2); CHECK(top <= 5);                                // the highest in the middle
        CHECK(out.notes.back().degree < out.notes[static_cast<std::size_t>(top)].degree);
        CHECK(out.notes[0].degree < out.notes[static_cast<std::size_t>(top)].degree);
    }
    Phrase half;                                                        // over the second half only
    REQUIRE(phraseContour(p, 2 * kPhraseTPQ, 4 * kPhraseTPQ, rising, 2, 3, half));
    for (int i = 0; i < 4; ++i) CHECK(half.notes[static_cast<std::size_t>(i)] == p.notes[static_cast<std::size_t>(i)]);
    Phrase none;
    CHECK(!phraseContour(p, 4 * kPhraseTPQ, 5 * kPhraseTPQ, rising, 2, 3, none));   // no note there
}

TEST_CASE("phrase gestures: a tapped rhythm puts a note at each tap, the span's pitches spread over them") {
    Phrase p;
    p.length = p.bar = 4 * kPhraseTPQ;
    for (int i = 0; i < 4; ++i) { PhraseNote x; x.degree = static_cast<int16_t>(i * 2); x.at = i * kPhraseTPQ; x.len = kPhraseTPQ; p.notes.push_back(x); }
    // the second half (degrees 4, 6) tapped as five sixteenths
    const int32_t at[5] = {2 * kPhraseTPQ, 2 * kPhraseTPQ + kPhrase16, 2 * kPhraseTPQ + 3 * kPhrase16, 3 * kPhraseTPQ, 3 * kPhraseTPQ + 2 * kPhrase16};
    const uint8_t vel[5] = {110, 60, 70, 100, 50};
    Phrase out;
    REQUIRE(phraseRhythm(p, 2 * kPhraseTPQ, 4 * kPhraseTPQ, at, vel, 5, 0, out));
    REQUIRE(out.notes.size() == 7u);
    CHECK(out.notes[0] == p.notes[0]); CHECK(out.notes[1] == p.notes[1]);
    for (int i = 0; i < 5; ++i) {
        const auto& x = out.notes[static_cast<std::size_t>(2 + i)];
        CHECK_EQ(x.at, at[i]);
        CHECK_EQ(x.vel, vel[i]);
        CHECK(x.degree >= 4); CHECK(x.degree <= 6);                     // between the span's own pitches
    }
    CHECK_EQ(out.notes[2].degree, 4);                                   // from its first pitch to its last
    CHECK_EQ(out.notes[6].degree, 6);
    CHECK_EQ(out.notes[6].at + out.notes[6].len, p.length);
    // fewer taps than notes: one note, the span's first pitch
    const int32_t one[1] = {0};
    REQUIRE(phraseRhythm(p, 0, 2 * kPhraseTPQ, one, vel, 1, 0, out));
    CHECK_EQ(out.notes.size(), 3u);
    CHECK_EQ(out.notes[0].degree, 0);
    CHECK_EQ(out.notes[0].len, 2 * kPhraseTPQ);
}

TEST_CASE("phrase gestures: a contour is read as an overall shape, the phrase's own detail kept on it") {
    // a line with a turn in it: up, a neighbour back, up again
    Phrase p;
    p.length = p.bar = 4 * kPhraseTPQ;
    const int deg[8] = {0, 2, 1, 3, 2, 4, 3, 5};
    for (int i = 0; i < 8; ++i) { PhraseNote x; x.degree = static_cast<int16_t>(deg[i]); x.at = i * kPhraseTPQ / 2; x.len = kPhraseTPQ / 2; p.notes.push_back(x); }
    const float rising[2] = {0.1f, 0.9f};
    int notEveryHigher = 0;
    for (uint32_t seed : {0u, 1u, 7u, 99u}) {
        Phrase out;
        REQUIRE(phraseContour(p, 0, p.length, rising, 2, seed, out));
        CHECK(out.notes.back().degree > out.notes[0].degree);           // it rises overall
        bool all = true;
        for (std::size_t i = 1; i < out.notes.size(); ++i) if (out.notes[i].degree <= out.notes[i - 1].degree) all = false;
        if (!all) ++notEveryHigher;
    }
    CHECK(notEveryHigher >= 2);                                          // the turns survive, not a literal staircase
}

TEST_CASE("phrase gestures: a tapped rhythm keeps the pitch sequence") {
    Phrase p;
    p.length = p.bar = 4 * kPhraseTPQ;
    const int deg[4] = {0, 4, 2, 7};
    for (int i = 0; i < 4; ++i) { PhraseNote x; x.degree = static_cast<int16_t>(deg[i]); x.alter = static_cast<int8_t>(i == 2 ? 1 : 0); x.at = i * kPhraseTPQ; x.len = kPhraseTPQ; p.notes.push_back(x); }
    // as many taps as notes: the same pitches, alterations included, in the new rhythm
    const int32_t four[4] = {0, kPhrase16 * 3, kPhraseTPQ * 2, kPhraseTPQ * 2 + kPhrase16 * 2};
    const uint8_t vel[6] = {100, 70, 90, 60, 80, 80};
    Phrase out;
    REQUIRE(phraseRhythm(p, 0, p.length, four, vel, 4, 5, out));
    REQUIRE(out.notes.size() == 4u);
    for (int i = 0; i < 4; ++i) { CHECK_EQ(int(out.notes[static_cast<std::size_t>(i)].degree), deg[i]); CHECK_EQ(out.notes[static_cast<std::size_t>(i)].at, four[i]); }
    CHECK_EQ(int(out.notes[2].alter), 1);
    // more taps: every pitch still there, in order
    const int32_t six[6] = {0, kPhrase16 * 2, kPhraseTPQ, kPhraseTPQ * 2, kPhraseTPQ * 3, kPhraseTPQ * 3 + kPhrase16 * 2};
    REQUIRE(phraseRhythm(p, 0, p.length, six, vel, 6, 0, out));
    REQUIRE(out.notes.size() == 6u);
    int j = 0;
    for (const auto& x : out.notes) if (j < 4 && x.degree == deg[j]) ++j;
    CHECK_EQ(j, 4);
    // fewer taps: the strongest notes stay (the downbeat and beat three), in order
    const int32_t two[2] = {kPhrase16, kPhraseTPQ * 2};
    REQUIRE(phraseRhythm(p, 0, p.length, two, vel, 2, 0, out));
    REQUIRE(out.notes.size() == 2u);
    CHECK_EQ(int(out.notes[0].degree), 0);
    CHECK_EQ(int(out.notes[1].degree), 2);
}

TEST_CASE("phrases: augmentation, diminution, syncopation, displacement and named steps (docs/TERRITORY.md)") {
    for (uint32_t seed = 1; seed < 60; ++seed) {
        Phrase a, x, y;
        phraseGenerate(static_cast<PhraseKind>(seed % 2), static_cast<PhraseCharacter>(seed % 4), 1 + static_cast<int>(seed % 3), 4, seed, seed + 7, a);
        // augmentation: twice as long, the same notes at twice the times
        REQUIRE(phraseScale(a, 2, 1, false, x));
        CHECK(wellFormed(x));
        CHECK_EQ(x.length, std::min(2 * a.length, kPhraseMaxBars * a.bar));
        CHECK_EQ(x.notes.size(), a.notes.size());
        for (std::size_t i = 0; i < x.notes.size(); ++i) { CHECK_EQ(x.notes[i].at, 2 * a.notes[i].at); CHECK_EQ(x.notes[i].degree, a.notes[i].degree); }
        // three halves: rounded up to whole bars
        REQUIRE(phraseScale(a, 3, 2, false, y));
        CHECK(wellFormed(y));
        CHECK_EQ(y.length % a.bar, 0);
        CHECK(y.length >= a.length * 3 / 2);
        // diminution, restated: the same length, the statement heard twice
        REQUIRE(phraseScale(a, 1, 2, true, x));
        CHECK(wellFormed(x));
        CHECK_EQ(x.length, a.length);
        CHECK_EQ(x.notes.size(), 2 * a.notes.size());
        for (std::size_t i = 0; i < a.notes.size(); ++i) CHECK_EQ(x.notes[i].at, a.notes[i].at / 2);
        // repeatable: the same input, the same result
        phraseScale(a, 1, 2, true, y);
        CHECK(x == y);
        // diminution not restated: rounded up to a bar
        phraseScale(a, 1, 2, false, y);
        CHECK(wellFormed(y));
        CHECK_EQ(y.notes.size(), a.notes.size());
        // displacement: the same notes, moved round
        REQUIRE(phraseDisplace(a, kPhraseTPQ / 2, x));
        CHECK(wellFormed(x));
        CHECK_EQ(x.length, a.length);
        CHECK_EQ(x.notes.size(), a.notes.size());
        std::multiset<int> da, dx;
        for (const auto& n : a.notes) da.insert(n.degree);
        for (const auto& n : x.notes) dx.insert(n.degree);
        CHECK(da == dx);
        // syncopation, where there is a note on a beat to anticipate
        if (phraseSyncopate(a, seed, x)) {
            CHECK(wellFormed(x));
            CHECK_EQ(x.notes.size(), a.notes.size());
            int moved = 0;
            for (std::size_t i = 0; i < a.notes.size(); ++i) if (x.notes[i].at != a.notes[i].at) { ++moved; CHECK_EQ(x.notes[i].at, a.notes[i].at - kPhraseTPQ / 2); }
            CHECK(moved >= 1);
            phraseSyncopate(a, seed, y);
            CHECK(x == y);
        }
        // a named step is that step, and repeatable
        if (phraseDevelopStep(a, PhraseDev::Rhythm, seed, x)) {
            CHECK(wellFormed(x));
            CHECK(x.notes.size() != a.notes.size());
            phraseDevelopStep(a, PhraseDev::Rhythm, seed, y);
            CHECK(x == y);
        }
    }
    Phrase a, x;
    phraseGenerate(PhraseKind::Motif, PhraseCharacter::Tender, 2, 4, 3, 3, a);
    CHECK(!phraseScale(a, 1, 1, false, x));                           // no change, no ratio out of range
    CHECK(!phraseScale(a, 5, 1, false, x));
    CHECK(!phraseScale(a, 1, 5, false, x));
    CHECK(!phraseDisplace(a, a.length, x));
    // the C API: the same
    gs_phrase c{}, d{};
    gs_phrase_generate(0, 3, 2, 4, 4, 3, 3, &c);
    CHECK_EQ(gs_phrase_scale(&c, 2, 1, 0, &d), 1);
    CHECK_EQ(d.length, 2 * c.length);
    CHECK_EQ(gs_phrase_develop_step(&c, 99, 1, &d), 0);
}

TEST_CASE("phrases: handed over on the beat in place, the new line goes on from where the old had reached") {
    auto stair = [](int from) {                                        // a note on each quarter: from, from+1, from+2, from+3
        gs_phrase p{};
        p.length = 4 * GS_PHRASE_TPQ; p.bar = 4 * GS_PHRASE_TPQ;
        for (int i = 0; i < 4; ++i) p.notes[p.count++] = {static_cast<int16_t>(from + i), 0, 90, 800, GS_PHRASE_TPQ * i, GS_PHRASE_TPQ / 2};
        return p;
    };
    for (int inPlace = 0; inPlace < 2; ++inPlace) {
        gs_host* h = gs_host_create();
        char err[256];
        const char* json = R"({ "seed": 3, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
            { "id": "a", "engine": "steps", "channel": 1, "step": "1/16", "pattern": { "pitch": [0], "rhythm": "x..." } } ] })";
        REQUIRE(gs_host_load_json(h, json, err, 256) == 1);
        std::vector<On> got;
        uint64_t ns = 1'000'000;
        auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, ons, &got); };
        run(0.05);
        gs_phrase a = stair(0), b = stair(7);
        REQUIRE(gs_host_voice_set_phrase(h, 0, &a, 2) == 1);
        gs_host_play(h); run(2.0);                                     // a bar of 0 1 2 3
        REQUIRE(!got.empty());
        int base = 127;
        for (const auto& o : got) base = std::min(base, o.note);
        run(0.7);                                                      // into the second bar's second beat
        got.clear();
        REQUIRE((inPlace ? gs_host_voice_set_phrase_in_place(h, 0, &b, 1) : gs_host_voice_set_phrase(h, 0, &b, 1)) == 1);
        run(1.0);
        int first = -1;
        for (const auto& o : got) if (o.note >= base + 12) { first = o.note; break; }
        // in place: the third beat of the bar plays the new line's third note (degree 9: E an octave up); otherwise
        // the new line starts from its first (degree 7: C an octave up)
        CHECK_EQ(first, inPlace ? base + 16 : base + 12);
        gs_host_stop(h); run(0.1);
        gs_host_destroy(h);
    }
}
