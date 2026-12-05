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
    gs_phrase_generate(0, 0, 2, 4, 7, 7, &g);
    REQUIRE(gs_host_voice_set_phrase(h, 0, &g, 2) == 1);
    gs_host_play(h);
    auto count = [&](int ch) { int n = 0; for (const auto& e : got) n += e.ch == ch; return n; };
    run(6.0);                                                          // a 2-bar phrase at 80: 6 s
    CHECK_EQ(count(0), int(g.count));
    CHECK(count(1) > 0);                                               // the T-voice
    for (int other : {2, 3, 4}) {                                      // counter, canon, second phrase: one at a time
        gs_host_mute(h, 1, 1); gs_host_mute(h, 2, other != 2); gs_host_mute(h, 3, other != 3); gs_host_mute(h, 4, other != 4);
        if (other == 4) { gs_phrase b{}; gs_phrase_generate(2, 0, 2, 4, 3, 3, &b); REQUIRE(gs_host_voice_set_phrase(h, 4, &b, 2) == 1); }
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
