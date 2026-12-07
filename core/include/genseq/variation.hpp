// genseq — Variation: changes the musician asks for, as opposed to the engine's own evolution (docs/VARIATION.md).
//
// A variation is one operation over chosen events of chosen lanes, with an extent (how many events) and an
// intensity (how far, with a musical meaning per lane). It changes the voice's material (its pattern, or a
// Turing register and the layer over it), never its performance values. It lands at a musical boundary, never
// restarts the voice, and is kept in a history of its own. Protected steps and lanes are never changed.
// Everything is fixed-size: no allocation on the real-time thread.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include "genseq/pattern.hpp"
#include "genseq/random.hpp"
#include "genseq/time.hpp"

namespace genseq {

enum class VaryOp : uint8_t { Vary, Regenerate, Rotate, Reverse, Invert, Count };
constexpr int kVaryOps = static_cast<int>(VaryOp::Count);
const char* toString(VaryOp op);

// The lanes a variation may change (a mask).
enum VaryTarget : uint8_t { VaryPitch = 1, VaryRhythm = 2, VaryVelocity = 4, VaryGate = 8, VaryOctave = 16, VaryAll = 31 };

// How many of the eligible events change (for Rotate, Reverse, Invert: how long a stretch).
enum class VaryExtent : uint8_t { One, Few, Half, Most, All };
int varyCount(VaryExtent e, int eligible);

// When it lands. Step: the next step.
enum class VaryWhen : uint8_t { Step, Beat, Bar, Cycle, Phrase };

// What it starts from: the reference (independent alternatives to one idea) or what plays now (development).
enum class VarySource : uint8_t { Reference, Current };

struct VarySpec {
    VaryOp op = VaryOp::Vary;
    uint8_t targets = VaryPitch;
    VaryExtent extent = VaryExtent::Few;
    int intensity = 500;          // 0 … 1000
    VarySource source = VarySource::Reference;
};

// A Turing register's own layer (register mode): what a pitch-only or rhythm-only variation writes, per cycle
// position, over the register's output, since the register's bits move through both pitch and rhythm.
constexpr int kTuringMax = 64;
struct TuringOverlay {
    std::array<int8_t, kTuringMax> degree{};     // degrees added to the register's note
    std::array<uint8_t, kTuringMax> gate{};      // 0 the register's, 1 a rest, 2 a note
    bool operator==(const TuringOverlay&) const = default;
};

// A voice's material as a variation sees it.
struct VarSnap {
    Pattern p;
    uint64_t reg = 0;
    TuringOverlay ov;
    int64_t step = 0;             // the voice's step count when kept (a register put back keeps turning in time)
};

enum class VaryMemOp : int32_t {
    Undo = 0, Redo = 1, Original = 2,
    Store = 3,           // b = slot 0 … 3 (at once)
    Recall = 4,          // b = slot
    Promote = 5,         // what plays becomes the reference (at once)
    Reference = 6,       // back to the reference
    Freeze = 7,          // b = 1: the voice's own evolution is held (its draws go on); 0: it goes on (at once)
    Phrase = 8,          // the material handed in (VarState::incoming) becomes what plays, from its start
    Cancel = 9           // a request still waiting is dropped (at once)
};

constexpr int kVarHistory = 12;
constexpr int kVarSlots = 4;
constexpr int kVarLog = 32;

struct VarLogEntry {
    uint32_t serial = 0;
    MusicalTime at = 0;
    VarySpec spec;
};

struct VarState {
    std::array<VarSnap, kVarHistory> undo, redo;   // rings, newest last
    int undoN = 0, undoHead = 0, redoN = 0, redoHead = 0;
    std::array<VarSnap, kVarSlots> slots;
    uint8_t slotMask = 0;
    VarSnap reference;                             // set to the original when the pattern is first made
    TuringOverlay ov;                              // the live layer over a register (register mode)
    bool freeze = false;
    bool touched = false;                          // varied, promoted or recalled: kept through Stop and Play
    bool differs = false;                          // what plays is not the reference (as of the last change made here)
    VarSnap work;                                  // scratch (a Pattern is too large for the stack)
    VarSnap incoming;                              // material handed in by the musician, waiting to be adopted
    // A request waiting for its moment; a newer one replaces it.
    bool pending = false, pendingCycle = false, pendingMem = false;
    MusicalTime pendingAt = 0;
    int32_t pendingA = 0, pendingB = 0;
    bool pendingInPlace = false;                    // a phrase waiting: it goes on from where the one before had reached
    // Each variation draws from its own stream: (seed, serial).
    uint64_t seed = 0;
    uint32_t serial = 0;
    std::array<VarLogEntry, kVarLog> log{};
    uint32_t logN = 0;                             // entries written (the ring holds the last kVarLog)
};

// Packing for Command a / b.
inline int32_t packVary(const VarySpec& s, VaryWhen w) {
    return static_cast<int32_t>(static_cast<uint32_t>(s.op) | (static_cast<uint32_t>(s.targets) << 8) |
                                (static_cast<uint32_t>(s.extent) << 16) | (static_cast<uint32_t>(w) << 24) |
                                (static_cast<uint32_t>(s.source) << 28));
}
inline VarySpec unpackVary(int32_t a, int32_t b) {
    VarySpec s;
    const auto u = static_cast<uint32_t>(a);
    s.op = static_cast<VaryOp>(std::min<uint32_t>(u & 0xFF, kVaryOps - 1));
    s.targets = static_cast<uint8_t>((u >> 8) & VaryAll);
    s.extent = static_cast<VaryExtent>(std::min<uint32_t>((u >> 16) & 0xFF, 4));
    s.source = ((u >> 28) & 0xF) ? VarySource::Current : VarySource::Reference;
    s.intensity = b < 0 ? 0 : (b > 1000 ? 1000 : b);
    return s;
}
inline VaryWhen unpackVaryWhen(int32_t a) { return static_cast<VaryWhen>(std::min<uint32_t>((static_cast<uint32_t>(a) >> 24) & 0xF, 4)); }

struct Voice;
// Whether a voice's engine takes variations (stage 1: Steps, Euclidean, Turing).
bool voiceVaries(const Voice& v);
// The lanes the voice's engine lets a variation change (Euclidean: not its rhythm).
uint8_t varyLanes(const Voice& v);
// The variation itself, at once (the engine calls it when the moment comes). True if the material changed.
bool varyVoice(Voice& v, const VarySpec& s, MusicalTime barLen, MusicalTime at);
// Memory operations, at once. True if the material changed.
bool varyMemory(Voice& v, VaryMemOp op, int slot);
// When the pattern is first made: a fresh history, the reference = the original.
void varyReset(Voice& v);
// Keep the voice's material in v.var.work (before the voice is rebuilt for Stop then Play) …
void varyKeep(Voice& v);
// … and put it back after, every kept state moved onto the new timeline (step 0).
void varyCarry(Voice& v);

} // namespace genseq
