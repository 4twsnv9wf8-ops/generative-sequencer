// genseq — Variation: changes the musician asks for, as opposed to the engine's own evolution (docs/VARIATION.md).
//
// A variation is one operation over chosen events of chosen lanes, with an extent (how many events) and an
// intensity (how far each moves). It lands at a musical boundary, never restarts the voice, and is kept in a
// history of its own (undo, redo, back to the original), apart from the engine's mutations. Protected steps
// and lanes (the pattern's locks) are never changed. Everything is fixed-size: no allocation on the
// real-time thread.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include "genseq/pattern.hpp"
#include "genseq/random.hpp"
#include "genseq/time.hpp"

namespace genseq {

enum class VaryOp : uint8_t {
    Vary,         // move the chosen events a little (or a lot, with intensity), musically weighted
    Regenerate,   // draw the chosen events afresh from the voice's own tendencies
    Rotate,       // shift the lanes by `amount` steps (protected steps stay where they are)
    Reverse,      // play the lanes backwards
    Invert,       // mirror pitches within their range; rests ↔ notes; loud ↔ soft
    Transpose,    // move the chosen notes by `amount` scale degrees
    Simplify,     // fewer notes: weak positions first; ratchets and chords reduced
    Elaborate,    // more notes: rests on weak positions filled; some notes ratcheted
    Accents,      // displace the accents by `amount` steps
    Count
};
constexpr int kVaryOps = static_cast<int>(VaryOp::Count);
const char* toString(VaryOp op);

// The lanes a variation may change (a mask).
enum VaryTarget : uint8_t {
    VaryPitch = 1, VaryRhythm = 2, VaryVelocity = 4, VaryGate = 8, VaryOctave = 16, VaryProb = 32, VaryAll = 63
};

// How many of the eligible events change.
enum class VaryExtent : uint8_t { One, Few, Half, Most, All };
int varyCount(VaryExtent e, int eligible);

// When it lands.
enum class VaryWhen : uint8_t { Step, Beat, Bar, Cycle, Phrase };

struct VarySpec {
    VaryOp op = VaryOp::Vary;
    uint8_t targets = VaryPitch | VaryRhythm;
    VaryExtent extent = VaryExtent::Few;
    int intensity = 500;          // 0 … 1000
    int amount = 0;               // Rotate / Accents: steps; Transpose: degrees (0: chosen by intensity)
};

// What the musician's history keeps: the pattern, and the register of a Turing Machine.
struct VarSnap {
    Pattern p;
    uint64_t reg = 0;
    int64_t step = 0;             // the voice's step count when kept (a register put back keeps turning in time)
};

enum class VaryMemOp : int32_t {
    Undo = 0, Redo = 1, Original = 2,
    Store = 3,         // b = slot 0 … 3
    Recall = 4,        // b = slot (lands at `when`)
    Reference = 5,     // b = 1: vary from what is playing now, kept as the reference, from now on; 0: vary from what plays
    Freeze = 6         // b = 1: the engine's own evolution stops (mutation, the Turing register); 0: it goes on
};

constexpr int kVarHistory = 12;
constexpr int kVarSlots = 4;

struct VarState {
    std::array<VarSnap, kVarHistory> undo, redo;   // newest last (rings)
    int undoN = 0, undoHead = 0, redoN = 0, redoHead = 0;
    std::array<VarSnap, kVarSlots> slots;
    uint8_t slotMask = 0;
    VarSnap reference;
    bool hasReference = false;
    bool freeze = false;
    VarSnap work;                                  // scratch (kept here: a Pattern is too large for the stack)
    // A request waiting for its moment.
    bool pending = false, pendingCycle = false;
    MusicalTime pendingAt = 0;
    int32_t pendingA = 0, pendingB = 0, pendingC = 0;
    bool pendingMem = false;
    uint32_t applied = 0;                          // variations landed (a report)
    Rng rVary;
};

// Packing for Command a/b/c.
inline int32_t packVary(const VarySpec& s, VaryWhen w) {
    return static_cast<int32_t>(static_cast<uint32_t>(s.op) | (static_cast<uint32_t>(s.targets) << 8) |
                                (static_cast<uint32_t>(s.extent) << 16) | (static_cast<uint32_t>(w) << 24));
}
inline VarySpec unpackVary(int32_t a, int32_t b, int32_t c) {
    VarySpec s;
    const auto u = static_cast<uint32_t>(a);
    s.op = static_cast<VaryOp>(std::min<uint32_t>(u & 0xFF, kVaryOps - 1));
    s.targets = static_cast<uint8_t>((u >> 8) & VaryAll);
    s.extent = static_cast<VaryExtent>(std::min<uint32_t>((u >> 16) & 0xFF, 4));
    s.intensity = b < 0 ? 0 : (b > 1000 ? 1000 : b);
    s.amount = c;
    return s;
}
inline VaryWhen unpackVaryWhen(int32_t a) { return static_cast<VaryWhen>(std::min<uint32_t>((static_cast<uint32_t>(a) >> 24) & 0xFF, 4)); }

struct Voice;
// Whether a voice's engine takes variations (phase 1: the patterned engines and the Turing register).
bool voiceVaries(const Voice& v);
// The variation itself, at once (the engine calls it when the moment comes). True if anything changed.
bool varyVoice(Voice& v, const VarySpec& s, MusicalTime barLen);
// Memory operations, at once. True if the pattern changed.
bool varyMemory(Voice& v, VaryMemOp op, int slot);
// Called when the voice's pattern is first established (the original for "back to the original").
void varyReset(Voice& v);

} // namespace genseq
