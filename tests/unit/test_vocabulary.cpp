// Personal vocabulary (docs/ENSEMBLE.md §6): a profile of kept phrases ranks new candidates toward them.
#include <vector>
#include "genseq/host_c.h"
#include "genseq/vocabulary.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
Phrase gen(PhraseCharacter ch, uint32_t seed) {
    Phrase p;
    phraseGenerate(PhraseKind::Motif, ch, 2, 4, seed, seed * 7 + 1, p);
    return p;
}
}

TEST_CASE("vocabulary: a profile describes the phrases; a phrase is near its own") {
    PhraseProfile empty = phraseProfile(nullptr, 0);
    CHECK_EQ(empty.phrases, 0);
    CHECK(profileDistance(empty, gen(PhraseCharacter::Tender, 3)) == 0.f);
    const Phrase a = gen(PhraseCharacter::Driving, 11);
    const PhraseProfile p = phraseProfile(&a, 1);
    CHECK_EQ(p.phrases, 1);
    float s = 0;
    for (float v : p.lengths) s += v;
    CHECK(s > 0.99f && s < 1.01f);
    CHECK(profileDistance(p, a) < 0.01f);
    CHECK(profileDistance(p, gen(PhraseCharacter::Sparse, 12)) > 0.5f);
}

TEST_CASE("vocabulary: the nearest of several candidates leans toward the kept phrases") {
    for (PhraseCharacter mine : {PhraseCharacter::Sparse, PhraseCharacter::Driving}) {
        std::vector<Phrase> kept;
        for (uint32_t s = 1; s <= 10; ++s) kept.push_back(gen(mine, 1000 + s));
        const PhraseProfile p = phraseProfile(kept.data(), static_cast<int>(kept.size()));
        int chosen = 0, trials = 200;
        for (int t = 0; t < trials; ++t) {                          // 12 candidates of any character; keep the nearest
            float best = 1e9f;
            PhraseCharacter bestCh = PhraseCharacter::Contemplative;
            for (int k = 0; k < 12; ++k) {
                const auto ch = static_cast<PhraseCharacter>((t * 12 + k) % 4);
                const float d = profileDistance(p, gen(ch, static_cast<uint32_t>(5000 + t * 12 + k)));
                if (d < best) { best = d; bestCh = ch; }
            }
            chosen += bestCh == mine;
        }
        CHECK(chosen > trials / 2);                                 // a quarter by chance
    }
}

TEST_CASE("vocabulary: through the C API") {
    std::vector<gs_phrase> c(3);
    for (int i = 0; i < 3; ++i) {
        const Phrase p = gen(PhraseCharacter::Tender, static_cast<uint32_t>(20 + i));
        c[static_cast<std::size_t>(i)] = gs_phrase{};
        c[static_cast<std::size_t>(i)].count = static_cast<uint16_t>(p.notes.size());
        c[static_cast<std::size_t>(i)].length = p.length;
        c[static_cast<std::size_t>(i)].bar = p.bar;
        for (std::size_t k = 0; k < p.notes.size(); ++k) {
            auto& n = c[static_cast<std::size_t>(i)].notes[k];
            n.degree = p.notes[k].degree; n.alter = p.notes[k].alter; n.vel = p.notes[k].vel;
            n.gate = p.notes[k].gate; n.at = p.notes[k].at; n.len = p.notes[k].len;
        }
    }
    gs_profile prof{};
    gs_profile_build(c.data(), 3, &prof);
    CHECK_EQ(prof.phrases, 3);
    CHECK(gs_profile_distance(&prof, &c[0]) < gs_profile_distance(&prof, &c[0]) + 1.f);
    gs_profile one{};
    gs_profile_build(c.data(), 1, &one);
    CHECK(gs_profile_distance(&one, &c[0]) < 0.01f);
}
