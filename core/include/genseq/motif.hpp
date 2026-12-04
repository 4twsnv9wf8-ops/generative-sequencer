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

constexpr int kMaxMotif = 48;
constexpr int kMaxMotifs = 4;              // motifs a voice keeps (A, B, C, D)
constexpr int kMaxMotifDur = 64;          // steps per element

struct MotifNote {
    int16_t degree = 0;
    uint16_t dur = 1;                      // voice steps
    bool rest = false;
    bool operator==(const MotifNote&) const = default;
};
using MotifSeq = FixedVector<MotifNote, kMaxMotif>;

// The addendum's developments, plus inversion, modal reinterpretation and reharmonization (off unless
// weighted). The last two leave the line's degrees as they are: one restates it in another mode on the
// same tonic (`modes`), the other keeps the line and re-reads each note under a different chord (textures).
enum class MotifOp : uint8_t { Repeat, Transpose, Augment, Diminish, Extend, Fragment, Ornament, Invert, Modal, Reharmonize, Count };
constexpr int kMotifOps = static_cast<int>(MotifOp::Count);
const char* toString(MotifOp op);
bool parseMotifOp(std::string_view s, MotifOp& out);

// One statement in a form: which motif, and whether it is a varied restatement (A′). Consecutive
// varied statements of the same motif share one development.
struct MotifFormItem { int8_t motif = 0; bool varied = false; bool operator==(const MotifFormItem&) const = default; };
// How a statement is scored: each note becomes these scale degrees relative to it (0 the note itself;
// empty = the note alone), at this velocity (−1 the phrase's own arch).
struct MotifTexture { FixedVector<int16_t, 8> chord; int velocity = -1; };

struct MotifConfig {
    FixedVector<MotifSeq, kMaxMotifs> motifs;   // as written; empty = generate `generateCount` motifs of `generate` notes
    int generate = 5;
    int generateCount = 1;
    int finalSteps = 0;                    // generated motifs: the last note lasts at least this long
    FixedVector<uint16_t, 16> durations;   // durations for a generated motif, cycled (default: drawn from 1, 2, 2, 3)
    FixedVector<MotifFormItem, 32> form;   // the order of statements, repeated (empty: motif A, developed by chance)
    int introSteps = 0;                    // silence before the first phrase (the other voices play)
    FixedVector<MotifTexture, 8> textures; // scorings taken in turn, one per phrase (empty: the line alone)
    // Relative weights of the developments. Default: repetition 3, transposition 3, augmentation 1,
    // diminution 1, extension 2, fragmentation 2, ornamentation 2, inversion 0, modal 0, reharmonization 0.
    std::array<uint16_t, kMotifOps> weights{3, 3, 1, 1, 2, 2, 2, 0, 0, 0};
    FixedVector<int16_t, 8> modes;         // modal reinterpretation: scales (library indices) on the same tonic
    uint8_t readings = 7;                  // reharmonization: the note as root (1), third (2), fifth (4) of its chord
    bool consonant = false;                // textures: a chord that would hold a tritone (a diminished triad) is re-read
                                           // with the note as fifth, third or root of a major or minor chord instead
    int developPermille = 600;             // chance a phrase is developed rather than stated as it stands
    int driftPermille = 0;                 // chance a development becomes the motif from then on
    int returnEvery = 0;                   // phrases: state the original every n (0 never)
    bool locked = false;                   // never developed
    int transposeMax = 3;                  // scale degrees either way
    int restMin = 2, restMax = 4;          // silence after a phrase, in steps
    int silencePermille = 1000;            // scales the silence (live; modulation target `silence`)
    int phrasePermille = 0;                // −1000 shorter … 1000 longer: tilts the developments (live; modulation target `phraseLength`)
    FixedVector<int16_t, 8> response;      // a chord answering each phrase: degrees relative to its last note
    int responseSteps = 0;                 // its length; 0 = all the silence after the phrase
    int responseVelocityPermille = 700;
    bool responseFromTonic = false;        // degrees relative to the tonic instead of the last note
};

// Development. Returns false, leaving `out` equal to `in`, when the development does not fit (too
// few notes to fragment, nothing to ornament, a limit reached).
bool developMotif(const MotifSeq& in, MotifOp op, Rng& rng, int transposeMax, MotifSeq& out);
// A new motif of n notes: mostly steps, a few skips, starting on the tonic, third or fifth.
void generateMotif(int n, const FixedVector<uint16_t, 16>& durations, int finalSteps, Rng& rng, MotifSeq& out);
// Sounding notes in a motif.
int motifNotes(const MotifSeq& m);
// Total length in steps.
int motifSteps(const MotifSeq& m);

} // namespace genseq
