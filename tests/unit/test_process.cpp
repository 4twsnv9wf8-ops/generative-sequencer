// Processes on a phrase (docs/DIRECTION.md §5.1): Glass's cells repeated and shortened, Reich's construction of a
// pattern within its fixed cycle; a stage lands where the voice's pattern comes round.
#include <cmath>
#include <set>
#include <vector>
#include "genseq/host_c.h"
#include "genseq/phrase.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
bool wellFormed(const Phrase& p) {
    if (p.notes.empty() || p.length <= 0 || p.length > kMaxSteps * kPhrase16) return false;
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const auto& n = p.notes[i];
        if (n.len < 1 || n.at < 0 || n.at + n.len > p.length) return false;
        if (i + 1 < p.notes.size() && n.at + n.len > p.notes[i + 1].at) return false;
    }
    return true;
}
Phrase eighths(int n) {                                  // n eighth notes, degrees 0 1 2 …, in a 4/4 bar
    Phrase p;
    p.bar = 4 * kPhraseTPQ; p.length = ((n + 7) / 8) * p.bar;
    for (int i = 0; i < n; ++i) { PhraseNote x; x.degree = static_cast<int16_t>(i); x.at = i * 2 * kPhrase16; x.len = 2 * kPhrase16; x.vel = 90; x.gate = 800; p.notes.push_back(x); }
    return p;
}
} // namespace

TEST_CASE("Glass cells: level 0 as written; repeated cell by cell; shortened from the last cell back") {
    const Phrase p = eighths(8);                                         // cells: 0 1 | 2 3 | 4 5 | 6 7
    std::array<uint8_t, 16> sh{};
    REQUIRE(phraseCellsShape(p, 0, sh.data(), 16) == 4);
    const PhraseRange r = phraseCellsRange(p);
    CHECK_EQ(r.lo, -4);
    CHECK_EQ(r.hi, 12);
    Phrase q;
    REQUIRE(phraseCells(p, 0, q));
    CHECK(q == p);
    REQUIRE(phraseCells(p, 1, q));                                        // the first cell twice: 0 1 0 1 2 3 …
    CHECK_EQ(q.length, p.length + 2 * 2 * kPhrase16);
    REQUIRE(q.notes.size() == 10);
    CHECK_EQ(q.notes[2].degree, 0); CHECK_EQ(q.notes[3].degree, 1); CHECK_EQ(q.notes[4].degree, 2);
    REQUIRE(phraseCells(p, -1, q));                                       // the last cell loses its last note
    CHECK_EQ(q.length, p.length - 2 * kPhrase16);
    CHECK_EQ(q.notes.size(), 7u);
    REQUIRE(phraseCells(p, -4, q));                                       // one note per cell: 0 2 4 6
    CHECK_EQ(q.notes.size(), 4u);
    CHECK_EQ(q.notes[1].degree, 2); CHECK_EQ(q.notes[1].at, 2 * kPhrase16);
    CHECK(!phraseCells(p, -5, q));
    CHECK(!phraseCells(p, 13, q));
    phraseCellsShape(p, 5, sh.data(), 16);
    CHECK(sh[0] == 3); CHECK(sh[1] == 2); CHECK(sh[3] == 2);
    phraseCellsShape(p, -2, sh.data(), 16);
    CHECK(sh[0] == 2); CHECK(sh[2] == 1); CHECK(sh[3] == 1);
}

TEST_CASE("Glass cells: every level of generated phrases is well formed and within a pattern") {
    for (int k = 0; k < 3; ++k)
        for (int bars : {1, 2, 4})
            for (uint32_t seed = 1; seed < 20; ++seed) {
                Phrase p, q;
                phraseGenerate(static_cast<PhraseKind>(k), PhraseCharacter::Driving, bars, 4, seed, seed, p);
                const PhraseRange r = phraseCellsRange(p);
                CHECK(r.lo <= 0); CHECK(r.hi >= 0);
                for (int l = r.lo; l <= r.hi; ++l) {
                    REQUIRE(phraseCells(p, l, q));
                    REQUIRE(wellFormed(q));
                    if (l < 0) CHECK(q.length < p.length);
                    if (l > 0) CHECK(q.length > p.length);
                }
            }
}

TEST_CASE("Reich construction: one note at a time, the strongest first, the cycle kept") {
    Phrase p;
    phraseGenerate(PhraseKind::Ostinato, PhraseCharacter::Driving, 1, 4, 3, 3, p);
    const int n = static_cast<int>(p.notes.size());
    REQUIRE(n >= 4);
    Phrase prev;
    for (int c = 1; c <= n; ++c) {
        Phrase q;
        phraseBuild(p, c, 0, q);
        CHECK_EQ(q.length, p.length);
        CHECK_EQ(static_cast<int>(q.notes.size()), c);
        for (const auto& x : prev.notes) {                               // what was there stays
            bool kept = false;
            for (const auto& y : q.notes) kept = kept || y == x;
            CHECK(kept);
        }
        if (c == 1) CHECK_EQ(q.notes[0].at, 0);                          // the downbeat first
        prev = q;
    }
    CHECK(prev == p);
    std::set<int> firsts;                                                // other seeds, other orders
    for (uint32_t s = 1; s < 12; ++s) { Phrase q; phraseBuild(p, n / 2, s, q); int h = 0; for (const auto& x : q.notes) h = h * 31 + x.at; firsts.insert(h); }
    CHECK(firsts.size() > 1);
}

TEST_CASE("a stage lands where the pattern comes round, in time") {
    gs_host* h = gs_host_create();
    char err[256];
    REQUIRE(gs_host_load_file(h, GENSEQ_SOURCE_DIR "/presets/compose.json", err, 256) == 1);
    uint64_t ns = 1'000'000;
    auto run = [&](double s) { for (uint64_t end = ns + static_cast<uint64_t>(s * 1e9); ns < end; ns += 2'000'000) gs_host_process(h, ns, nullptr, nullptr); };
    auto snap = [&] { gs_snapshot s{}; gs_host_snapshot(h, &s); return s; };
    const double bar = 3.0;
    run(0.05);
    gs_phrase a{};
    a.length = 6 * GS_PHRASE_TPQ / 2; a.bar = 4 * GS_PHRASE_TPQ;     // three quarters: 12 sixteenths
    for (int i = 0; i < 6; ++i) a.notes[a.count++] = {static_cast<int16_t>(i), 0, 90, 800, i * GS_PHRASE_TPQ / 2, GS_PHRASE_TPQ / 2};
    REQUIRE(gs_host_voice_set_phrase(h, 0, &a, 2) == 1);
    gs_host_play(h);
    run(bar * 0.5);
    gs_snapshot s = snap();
    CHECK_EQ(s.voices[0].cycle_len, 12);
    const uint32_t c0 = s.voices[0].cycles;
    gs_phrase b{};
    REQUIRE(gs_phrase_cells(&a, 2, &b) == 1);                            // two cells twice: 20 sixteenths
    REQUIRE(gs_host_voice_set_phrase(h, 0, &b, 3) == 1);
    run(0.01);
    s = snap();
    CHECK(s.voices[0].var_at == -2.0);
    for (int i = 0; i < 200 && snap().voices[0].var_pending; ++i) run(0.02);
    s = snap();
    CHECK(!s.voices[0].var_pending);
    CHECK_EQ(s.voices[0].cycle_len, 20);
    CHECK(s.voices[0].cycles == c0 + 1);
    CHECK(s.voices[0].cycle_pos <= 2);                                   // it began at the top of the cycle
    int lo = 0, hi = 0;
    gs_phrase_cells_range(&a, &lo, &hi);
    CHECK_EQ(lo, -3);
    gs_host_destroy(h);
}
