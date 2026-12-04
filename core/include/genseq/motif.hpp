// genseq — motif memory and development (Satie addendum, docs/SATIE.md).
//
// A motif is a short line of scale degrees and durations (in voice steps). A motif voice states
// it phrase by phrase: each phrase is the motif as it stands or one development of it, followed
// by silence and, optionally, a sustained chord in answer. Developments are pure functions of a
// motif and one random stream, so a phrase can be recomputed exactly.
#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include "genseq/random.hpp"
#include "genseq/util.hpp"

namespace genseq {

constexpr int kMaxMotif = 32;
constexpr int kMaxMotifDur = 64;          // steps per element

struct MotifNote {
    int16_t degree = 0;
    uint16_t dur = 1;                      // voice steps
    bool rest = false;
    bool operator==(const MotifNote&) const = default;
};
using MotifSeq = FixedVector<MotifNote, kMaxMotif>;

// The addendum's developments, plus inversion (off unless weighted).
enum class MotifOp : uint8_t { Repeat, Transpose, Augment, Diminish, Extend, Fragment, Ornament, Invert, Count };
constexpr int kMotifOps = static_cast<int>(MotifOp::Count);
const char* toString(MotifOp op);
bool parseMotifOp(std::string_view s, MotifOp& out);

struct MotifConfig {
    MotifSeq motif;                        // as written; empty = generate one (`generate` notes)
    int generate = 5;
    FixedVector<uint16_t, 16> durations;   // durations for a generated motif, cycled (default: drawn from 1, 2, 2, 3)
    // Relative weights of the developments. Default: repetition 3, transposition 3, augmentation 1,
    // diminution 1, extension 2, fragmentation 2, ornamentation 2, inversion 0.
    std::array<uint16_t, kMotifOps> weights{3, 3, 1, 1, 2, 2, 2, 0};
    int developPermille = 600;             // chance a phrase is developed rather than stated as it stands
    int driftPermille = 0;                 // chance a development becomes the motif from then on
    int returnEvery = 0;                   // phrases: state the original every n (0 never)
    bool locked = false;                   // never developed
    int transposeMax = 3;                  // scale degrees either way
    int restMin = 2, restMax = 4;          // silence after a phrase, in steps
    int silencePermille = 1000;            // scales the silence (live; modulation target `silence`)
    FixedVector<int16_t, 8> response;      // a chord answering each phrase: degrees relative to its last note
    int responseSteps = 0;                 // its length; 0 = all the silence after the phrase
    int responseVelocityPermille = 700;
    bool responseFromTonic = false;        // degrees relative to the tonic instead of the last note
};

// Development. Returns false, leaving `out` equal to `in`, when the development does not fit (too
// few notes to fragment, nothing to ornament, a limit reached).
bool developMotif(const MotifSeq& in, MotifOp op, Rng& rng, int transposeMax, MotifSeq& out);
// A new motif of n notes: mostly steps, a few skips, starting on the tonic, third or fifth.
void generateMotif(int n, const FixedVector<uint16_t, 16>& durations, Rng& rng, MotifSeq& out);
// Sounding notes in a motif.
int motifNotes(const MotifSeq& m);
// Total length in steps.
int motifSteps(const MotifSeq& m);

} // namespace genseq
