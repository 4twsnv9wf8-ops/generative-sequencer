#pragma once
// Harmonic motion (docs/ENSEMBLE.md §5): where the key goes next, how far, how strongly it is drawn home, how veiled
// the moves are; and the two kinds of move — transpose (the material moves with the key) and reinterpret (the
// material's pitches stay; only the key under them changes).
#include <cstdint>
#include "genseq/phrase.hpp"

namespace genseq {

// A key: a tonic (pitch class) and the pitch classes above it (bit n: n semitones; bit 0 always set).
struct KeyPlace {
    int tonic = 0;
    uint16_t pcs = 0;
    bool operator==(const KeyPlace&) const = default;
};

enum class KeyDistance : uint8_t { Near, Middle, Far };

struct KeyMotionSpec {
    KeyDistance distance = KeyDistance::Near;   // how far a move may go: Near, also Middle, also Far
    int homePull = 50;                          // 0–100: the chance of heading home grows with time away; 100 always
    int ambiguity = 0;                          // 0–100: favour pivots (moves that keep most notes) over clear arrivals
    int rehear = 0;                             // 0–100: how often a move reinterprets rather than transposes
};

enum class KeyMoveKind : uint8_t { Stay, Transpose, Reinterpret, Home };

struct KeyMove {
    KeyMoveKind kind = KeyMoveKind::Stay;
    KeyPlace to;
    int level = 0;            // 0 the same key, 1 near, 2 middle, 3 far
    const char* what = "";    // in words: "up a fifth", "a mode brighter", "the same notes, another tonic" …
};

// The pitch classes a key sounds (bit n: pitch class n).
uint16_t keyPitchClasses(KeyPlace k);
// How far apart two keys are: 0 the same, 1 near (another mode on the tonic a note apart, the same notes on
// another tonic), 2 middle (a fifth, or two notes changed), 3 far (thirds, chromatic mediants, the tritone, more).
int keyLevel(KeyPlace from, KeyPlace to);
// Words for a move from one key to another.
const char* keyMoveWords(KeyPlace from, KeyPlace to);

// The next move. `away` counts the moves since home. `melodyPcs` (pitch classes) is what a reinterpretation must
// keep in the new key; 0 means none is possible. Deterministic in `seed`.
KeyMove nextKeyMove(KeyPlace home, KeyPlace now, int away, uint16_t melodyPcs, const KeyMotionSpec& spec, uint64_t seed);
// A reinterpretation of `melodyPcs` as near as the spec allows (Stay if none holds all of them, or all but one).
KeyMove reinterpretMove(KeyPlace now, uint16_t melodyPcs, const KeyMotionSpec& spec, uint64_t seed);
// A transposition as the spec allows (never Home, never Stay unless no key qualifies).
KeyMove transposeMove(KeyPlace now, const KeyMotionSpec& spec, uint64_t seed);

// The pitch classes a phrase sounds in a key.
uint16_t phrasePitchClasses(const Phrase& p, KeyPlace k);
// The same pitches written in another key: each note's degree and alteration recomputed for `to`, so that a voice
// at `registerBase` sounds exactly what it sounded in `from`. Notes outside `to` take the nearest degree below,
// raised (or above, lowered, when that is nearer the note as written).
void reinterpretPhrase(Phrase& p, int registerBase, KeyPlace from, KeyPlace to);

}  // namespace genseq
