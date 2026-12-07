// genseq — Markov chains over scale degrees and rhythm (docs/MARKOV.md).
//
// A Markov voice learns which note tends to follow which, and how long notes and rests last,
// from written phrases, a MIDI file, or another voice as it plays (a live keyboard voice
// included). It then generates new lines with the same tendencies. Pitch and rhythm are two
// separate chains: pitch of order 1 or 2 (the next scale degree given the last one or two),
// rhythm of order 1 or 2 over note and rest lengths in voice steps. An unseen context falls back
// to a shorter one, and then to the voice's own weighted pitch choice.
//
// Tables have fixed capacity (no allocation): a full table keeps counting the contexts it has
// and ignores new ones. Counts halve when one reaches its limit, so old material fades slowly.
#pragma once
#include <array>
#include <cstdint>
#include "genseq/random.hpp"
#include "genseq/util.hpp"

namespace genseq {

constexpr int kMarkovStates = 32;        // pitch: degrees −16 … 15 from the voice's tonic; rhythm: 16 states used
constexpr int kMarkovDegLo = -16;
constexpr int kMarkovRows = 256;         // contexts per table
constexpr int kMarkovCorpus = 1024;      // written / file material, events
constexpr int kMarkovMaxSteps = 8;       // note and rest lengths, in voice steps (longer ones are clamped)

// A context: no history (0), one state (order 1), or two (order 2).
inline uint16_t markovCtx1(int a) { return static_cast<uint16_t>(0x400 | a); }
inline uint16_t markovCtx2(int a, int b) { return static_cast<uint16_t>(0x800 | (a * kMarkovStates + b)); }

struct MarkovRow {
    uint16_t ctx = 0;
    uint32_t total = 0;
    std::array<uint16_t, kMarkovStates> n{};
};

struct MarkovTable {
    FixedVector<MarkovRow, kMarkovRows> rows;
    const MarkovRow* find(uint16_t ctx) const;
    void add(uint16_t ctx, int next);    // one observation; a new context is ignored when the table is full
    void clear() { rows.clear(); }
    uint32_t observations() const;
};

// Pitch and rhythm states.
inline int markovPitchState(int degree) { return clampv(degree - kMarkovDegLo, 0, kMarkovStates - 1); }
inline int markovDegree(int state) { return state + kMarkovDegLo; }
inline int markovRhythmState(bool rest, int steps) { return (rest ? kMarkovMaxSteps : 0) + clampv(steps, 1, kMarkovMaxSteps) - 1; }
inline bool markovRhythmRest(int state) { return state >= kMarkovMaxSteps; }
inline int markovRhythmSteps(int state) { return state % kMarkovMaxSteps + 1; }

// One element of learning material: a note (a scale degree, or a MIDI pitch to convert when the
// voice knows its key) or a rest, with a length in voice steps. `start` begins a new phrase: no
// transition is learned across it.
struct MarkovEvent {
    int16_t pitch = 0;
    uint8_t steps = 1;
    bool rest = false, midi = false, start = false;
    bool operator==(const MarkovEvent&) const = default;
};

// What a learning stream has seen last (each source keeps its own, so phrases do not run together).
struct MarkovHist {
    int8_t p1 = -1, p2 = -1;              // the last two pitch states (p2 the latest)
    int8_t r1 = -1, r2 = -1;              // the last two rhythm states
    void reset() { p1 = p2 = r1 = r2 = -1; }
};

struct MarkovModel {
    MarkovTable pitch, rhythm;
    uint32_t learned = 0;                 // events learned
    void clear() { pitch.clear(); rhythm.clear(); learned = 0; }
    // Learns one event (degree for a note; ignored for a rest) after the history `h`, then advances `h`.
    void learn(MarkovHist& h, bool rest, int degree, int steps);
};

// The next state from a table, given the last two states (−1 unknown). Tries order 2 (when asked
// and known), then order 1, then the order-0 row. Returns −1 when the table knows nothing. One draw always.
int markovDraw(const MarkovTable& t, int order, int a, int b, Rng& r, int* usedOrder = nullptr);

} // namespace genseq
