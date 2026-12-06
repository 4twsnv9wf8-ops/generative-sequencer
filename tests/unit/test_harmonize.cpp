// Harmonize: readings of a fixed melody, chords that hold it, voiced below it with little motion.
#include <set>
#include <string>
#include "genseq/harmonize.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
constexpr int Q = kPhraseTPQ;
const int8_t kIonian[7] = {0, 2, 4, 5, 7, 9, 11};
const int8_t kAeolian[7] = {0, 2, 3, 5, 7, 8, 10};
Phrase melody(std::initializer_list<int> degrees, int perNote = Q) {
    Phrase p; p.bar = 4 * Q;
    int at = 0;
    for (int d : degrees) { PhraseNote x; x.degree = static_cast<int16_t>(d); x.at = at; x.len = perNote; x.vel = 90; x.gate = 900; p.notes.push_back(x); at += perNote; }
    p.length = at;
    return p;
}
bool wellFormed(const Phrase& p, int length) {
    if (p.notes.empty() || p.length != length) return false;
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const auto& n = p.notes[i];
        if (n.len < 1 || n.at < 0 || n.at + n.len > p.length) return false;
        if (i + 1 < p.notes.size() && n.at + n.len > p.notes[i + 1].at) return false;
    }
    return true;
}
int degreeAt(const Phrase& p, int t) {
    for (const auto& n : p.notes) if (n.at <= t && t < n.at + n.len) return n.degree;
    return 1000;
}
} // namespace

TEST_CASE("harmonize: a plain reading of a cadential line is I IV V I") {
    const Phrase m = melody({0, 2, 4, 2, 3, 5, 7, 5, 4, 6, 8, 6, 7, 4, 2, 0});   // C E G E | F A C A | G B D B | C G E C
    Harmonization h;
    REQUIRE(harmonize(m, kIonian, 7, HarmonyStyle::Plain, HarmonyTexture::Held, 4 * Q, 0, h));
    REQUIRE(h.slots == 4);
    CHECK_EQ(h.root[0], 0); CHECK_EQ(h.root[1], 3); CHECK_EQ(h.root[2], 4); CHECK_EQ(h.root[3], 0);
    CHECK_EQ(h.quality[0], 0); CHECK_EQ(h.quality[2], 0);
    for (const Phrase* p : {&h.upper, &h.middle, &h.bass}) CHECK(wellFormed(*p, m.length));
    for (int s = 0; s < 4; ++s) {                                         // stacked below the melody, in order
        const int t = s * 4 * Q;
        int lo = 1000;
        for (const auto& n : m.notes) if (n.at >= t && n.at < t + 4 * Q) lo = std::min<int>(lo, n.degree);
        const int a = degreeAt(h.upper, t), b = degreeAt(h.middle, t), c = degreeAt(h.bass, t);
        CHECK(a < lo); CHECK(b < a); CHECK(c < b);
        CHECK_EQ(((c % 7) + 7) % 7, h.root[static_cast<std::size_t>(s)]);
    }
}

TEST_CASE("harmonize: other readings differ, hold the melody, and mostly come home") {
    Phrase m;
    phraseGenerate(PhraseKind::Motif, PhraseCharacter::Contemplative, 4, 4, 7, 9, m);
    std::set<std::string> readings;
    int home = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed) {
        Harmonization h;
        REQUIRE(harmonize(m, kAeolian, 7, HarmonyStyle::Plain, HarmonyTexture::Held, 2 * Q, seed, h));
        std::string k;
        for (int s = 0; s < h.slots; ++s) k += static_cast<char>('0' + h.root[static_cast<std::size_t>(s)]);
        readings.insert(k);
        if (h.root[static_cast<std::size_t>(h.slots - 1)] == 0) ++home;
        int held = 0, strong = 0;                                         // notes on the beat are chord tones
        for (const auto& n : m.notes) {
            if (n.at % Q) continue;
            ++strong;
            const int s = n.at / h.slotLen, r = h.root[static_cast<std::size_t>(s)], d = (((n.degree - r) % 7) + 7) % 7;
            if (d == 0 || d == 2 || d == 4) ++held;
        }
        CHECK(held * 10 >= strong * 6);
    }
    CHECK(readings.size() >= 5);
    CHECK(home >= 18);
}

TEST_CASE("harmonize: styles and textures") {
    const Phrase m = melody({4, 2, 3, 1, 2, 0, 1, -1, 0}, Q);
    Harmonization h;
    REQUIRE(harmonize(m, kAeolian, 7, HarmonyStyle::Pedal, HarmonyTexture::Held, 2 * Q, 3, h));
    for (const auto& n : h.bass.notes) CHECK_EQ(n.degree, -14);
    CHECK(h.bass.notes.size() == 1);                                      // one held pedal
    REQUIRE(harmonize(m, kAeolian, 7, HarmonyStyle::Rich, HarmonyTexture::Pulsed, 2 * Q, 3, h));
    int sevenths = 0;
    for (int s = 0; s < h.slots; ++s) sevenths += h.seventh[static_cast<std::size_t>(s)];
    CHECK(sevenths >= h.slots - 1);
    CHECK_EQ(static_cast<int>(h.upper.notes.size()), m.length / (Q / 2));   // eighths
    CHECK_EQ(static_cast<int>(h.bass.notes.size()), m.length / Q);         // quarters
    for (int st = 0; st < static_cast<int>(HarmonyStyle::Count); ++st)
        for (int kind = 0; kind < 3; ++kind)
            for (uint32_t seed = 0; seed < 8; ++seed) {
                Phrase g;
                phraseGenerate(static_cast<PhraseKind>(kind), PhraseCharacter::Driving, 2, 4, seed + 1, seed + 2, g);
                REQUIRE(harmonize(g, kIonian, 7, static_cast<HarmonyStyle>(st), HarmonyTexture::Held, 4 * Q, seed, h));
                CHECK(wellFormed(h.upper, g.length)); CHECK(wellFormed(h.middle, g.length)); CHECK(wellFormed(h.bass, g.length));
            }
    const int8_t penta[5] = {0, 2, 4, 7, 9};                              // an open collection: still voiced
    REQUIRE(harmonize(m, penta, 5, HarmonyStyle::Modal, HarmonyTexture::Held, 2 * Q, 1, h));
    CHECK(wellFormed(h.upper, m.length));
}

TEST_CASE("harmonize: veiled, nothing confirms the tonic at the ends and seconds stand for thirds") {
    const Phrase m = melody({0, 2, 4, 2, 3, 5, 7, 5, 4, 6, 8, 6, 7, 4, 2, 0});
    int tonicEnds = 0, thirds = 0, seconds = 0;
    for (uint32_t seed = 0; seed < 20; ++seed) {
        Harmonization h;
        REQUIRE(harmonize(m, kIonian, 7, HarmonyStyle::Plain, HarmonyTexture::Held, 4 * Q, seed, h, true));
        for (const Phrase* p : {&h.upper, &h.middle, &h.bass}) CHECK(wellFormed(*p, m.length));
        tonicEnds += (h.root[0] == 0) + (h.root[static_cast<std::size_t>(h.slots - 1)] == 0);
        for (int s = 0; s < h.slots; ++s) {
            const int rt = h.root[static_cast<std::size_t>(s)];
            for (const Phrase* p : {&h.upper, &h.middle}) {
                const int d = ((degreeAt(*p, s * 4 * Q) - rt) % 7 + 7) % 7;
                thirds += d == 2;
                seconds += d == 1;
            }
        }
    }
    int plainEnds = 0;
    for (uint32_t seed = 0; seed < 20; ++seed) {
        Harmonization h;
        REQUIRE(harmonize(m, kIonian, 7, HarmonyStyle::Plain, HarmonyTexture::Held, 4 * Q, seed, h));
        plainEnds += (h.root[0] == 0) + (h.root[static_cast<std::size_t>(h.slots - 1)] == 0);
    }
    CHECK(tonicEnds * 2 <= plainEnds);                                    // a line that spells the tonic still may
    CHECK_EQ(thirds, 0);
    CHECK(seconds > 0);
    Harmonization plain;
    REQUIRE(harmonize(m, kIonian, 7, HarmonyStyle::Plain, HarmonyTexture::Held, 4 * Q, 0, plain));
    CHECK_EQ(plain.root[3], 0);
}
