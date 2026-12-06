// genseq — harmonizing a fixed melody: several readings of the same line (docs/DIRECTION.md §5.1).
//
// The melody is a phrase in scale degrees and is never changed. A reading is a chord on each slot of harmonic rhythm
// (a bar or half a bar), chosen for the whole phrase at once (the best path, Viterbi) by how well the chord holds the
// melody's notes (long and strong ones most) and how one chord goes to the next in the reading's style. A seed shakes
// the choice so "another reading" finds a different, still fitting, path. The chords come back as three phrases
// below the melody (upper, middle, bass), voiced with the smallest motion, so they play, notate and export as any
// other phrase.
#pragma once
#include <array>
#include <cstdint>
#include "genseq/phrase.hpp"

namespace genseq {

enum class HarmonyStyle : uint8_t {
    Plain,      // functional: fifths down, tonic at both ends, few diminished chords
    Modal,      // stepwise and plagal motion, no pull to a dominant
    Rich,       // sevenths, a change on every slot
    Pedal,      // the tonic held in the bass, chords moving above it
    Count
};
enum class HarmonyTexture : uint8_t { Held, Pulsed, Count };

constexpr int kHarmonySlots = 64;

struct Harmonization {
    int slots = 0, slotLen = 0;
    std::array<int8_t, kHarmonySlots> root{};        // scale degree 0 … n−1
    std::array<uint8_t, kHarmonySlots> quality{};    // 0 major, 1 minor, 2 diminished, 3 augmented, 4 other
    std::array<uint8_t, kHarmonySlots> seventh{};    // 1: the seventh sounds
    Phrase upper, middle, bass;
};

// `offs`: the scale's semitones above the tonic, `n` of them (n ≥ 5). False if the melody is empty.
// `veiled` (docs/ENSEMBLE.md §5, ambiguity): no pull to the tonic chord at either end, and the chords' thirds give
// way to the second above the root, so arrivals are open rather than confirmed.
bool harmonize(const Phrase& melody, const int8_t* offs, int n, HarmonyStyle style, HarmonyTexture texture, int slotLen,
               uint32_t seed, Harmonization& out, bool veiled = false);

} // namespace genseq
