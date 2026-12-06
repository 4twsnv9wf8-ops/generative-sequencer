// genseq — layered patterns and pattern memory (ARCHITECTURE §6).
#pragma once
#include <array>
#include <cstdint>
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"
#include "genseq/util.hpp"

namespace genseq {

constexpr int kMaxSteps = 128;
constexpr int kMaxChord = 8;
constexpr int kHistory = 256;
constexpr int kSnapshots = 32;

// An ornament written into a step (committed from what was heard, docs/SATIE.md). Pitches are
// semitones from the note as it sounds; times are 1/240 of the span the ornament had (the note's
// onset to the next onset, or its length), so a written ornament follows the note if it moves.
struct WrittenOrn {
    uint8_t state = 0;                         // 0 none (ornaments chosen live), 1 written plain, 2 written ornament
    uint8_t kind = 0, n = 0, accents = 0;      // OrnKind; sub-notes; accent bits
    int8_t target = -128;                      // tail ornaments: the next note's pitch, from this one (−128 none)
    std::array<int8_t, 4> offset{};
    std::array<uint8_t, 4> at{}, len{};
    bool operator==(const WrittenOrn&) const = default;
};

struct PitchStep {
    FixedVector<PitchRef, kMaxChord> notes;     // empty = rest
    WrittenOrn orn;                             // a committed ornament (state 0: none)
    bool operator==(const PitchStep&) const = default;
    static PitchStep single(int degree) { PitchStep s; PitchRef r; r.degree = static_cast<int16_t>(degree); s.notes.push_back(r); return s; }
};
struct RhythmStep {
    enum class Type : uint8_t { Rest, Trigger, Tie };
    Type type = Type::Trigger;
    uint16_t duration = 1;   // in voice steps (talea values); 0 = hold until released
    uint8_t ratchet = 1;     // a trigger repeated this many times within its duration (1 = once)
    bool operator==(const RhythmStep&) const = default;
};
struct VelocityStep { uint8_t value = 96; bool accent = false; bool operator==(const VelocityStep&) const = default; };
struct ArticStep { uint16_t gatePermille = 500; bool operator==(const ArticStep&) const = default; };
struct ProbStep { Prob threshold = kProbOne; bool operator==(const ProbStep&) const = default; };

enum class LayerKind : uint8_t { Pitch, Rhythm, Velocity, Artic, Prob, Count };
enum class AdvanceMode : uint8_t { PerTrigger, PerStep };

struct LockMask {
    std::array<uint64_t, 2> bits{};
    bool get(int i) const { return (bits[static_cast<std::size_t>(i >> 6)] >> (i & 63)) & 1; }
    void set(int i, bool v) {
        auto& w = bits[static_cast<std::size_t>(i >> 6)];
        uint64_t m = 1ull << (i & 63);
        w = v ? (w | m) : (w & ~m);
    }
    void setRange(int from, int to, bool v) { for (int i = from; i < to; ++i) set(i, v); }
    bool operator==(const LockMask&) const = default;
};

template <typename T>
struct Layer {
    std::array<T, kMaxSteps> steps{};
    uint16_t length = 16;
    LockMask locks;
    bool locked = false;                       // whole-layer lock
    AdvanceMode advance = AdvanceMode::PerTrigger;
    bool isLocked(int i) const { return locked || locks.get(i); }
    T& at(int i) { return steps[static_cast<std::size_t>(i)]; }
    const T& at(int i) const { return steps[static_cast<std::size_t>(i)]; }
    bool operator==(const Layer& o) const {
        if (length != o.length || locked != o.locked || !(locks == o.locks) || advance != o.advance) return false;
        for (int i = 0; i < length; ++i) if (!(steps[static_cast<std::size_t>(i)] == o.steps[static_cast<std::size_t>(i)])) return false;
        return true;
    }
};

// Who a protection keeps out. Every check goes through isProtected, so protection from autonomous evolution and
// protection from the musician's variations can become independent later; today both read the same locks.
enum class Agent : uint8_t { Evolution, Variation };
template <typename L> bool isProtected(const L& layer, int i, Agent) { return layer.isLocked(i); }

struct Pattern {
    Layer<PitchStep> pitch;
    Layer<RhythmStep> rhythm;
    Layer<VelocityStep> velocity;
    Layer<ArticStep> artic;
    Layer<ProbStep> prob;
    HarmonicContext authored;      // context the pitch layer was written in
    // Chords to follow: the root (a scale degree) of each slot of another voice's cycle, read where that voice is
    // now; with no roots of its own, the roots that voice holds. The pitches move with the root by the smaller way
    // round. Live only; not kept in scenes.
    struct ChordTrack {
        int8_t voice = -1;         // whose cycle (−1: none; a voice may hold roots for others to follow)
        uint16_t slot = 0;         // the voice's steps a chord lasts
        FixedVector<int8_t, 64> roots;
        bool operator==(const ChordTrack& o) const {
            if (voice != o.voice || slot != o.slot || roots.size() != o.roots.size()) return false;
            for (std::size_t i = 0; i < roots.size(); ++i) if (roots[i] != o.roots[i]) return false;
            return true;
        }
    } chords;
    bool operator==(const Pattern& o) const {
        return pitch == o.pitch && rhythm == o.rhythm && velocity == o.velocity && artic == o.artic && prob == o.prob && chords == o.chords;
    }
    Pattern() {
        // sensible defaults: single-step layers so that the shortest cycle is explicit
        pitch.length = rhythm.length = velocity.length = artic.length = prob.length = 1;
    }
};

// A reversible mutation: list of step changes (and optional layer-length changes).
struct StepValue {
    PitchStep p; RhythmStep r; VelocityStep v; ArticStep a; ProbStep pr;
    bool operator==(const StepValue&) const = default;
};
struct DeltaEntry {
    LayerKind layer = LayerKind::Pitch;
    int16_t step = 0;                  // −1 = layer length change
    StepValue before, after;
    uint16_t lenBefore = 0, lenAfter = 0;
};
struct Delta {
    FixedVector<DeltaEntry, 8> entries;
    bool empty() const { return entries.empty(); }
};

StepValue readStep(const Pattern& p, LayerKind k, int i);
void writeStep(Pattern& p, LayerKind k, int i, const StepValue& v);
int layerLength(const Pattern& p, LayerKind k);
void setLayerLength(Pattern& p, LayerKind k, int len);
bool stepLocked(const Pattern& p, LayerKind k, int i);

// Pattern memory: original, current, undo history, snapshots (§6.2).
class PatternMemory {
public:
    void establish(const Pattern& p) { original_ = p; current_ = p; history_.clear(); }
    const Pattern& current() const { return current_; }
    Pattern& currentMutable() { return current_; }          // for direct writes (e.g. shift register capture)
    const Pattern& original() const { return original_; }
    void setOriginal(const Pattern& p) { original_ = p; }

    // Records a step change; call commit() to push as one undoable delta.
    void change(LayerKind k, int i, const StepValue& v);
    void changeLength(LayerKind k, int len);
    bool commit();                           // returns false if nothing changed
    bool undo();
    void restoreOriginal();                  // undoable
    void capture() { snapshots_.push(current_); }
    bool recall(std::size_t idxFromNewest);  // undoable via auto-capture of current
    std::size_t snapshotCount() const { return snapshots_.size(); }
    const Pattern& snapshot(std::size_t idxFromOldest) const { return snapshots_[idxFromOldest]; }
    void pushSnapshot(const Pattern& p) { snapshots_.push(p); }
    std::size_t historySize() const { return history_.size(); }
    const Delta& historyAt(std::size_t i) const { return history_[i]; }
    void pushHistory(const Delta& d) { history_.push(d); }

private:
    Pattern original_, current_;
    RingBuffer<Delta, kHistory> history_;
    RingBuffer<Pattern, kSnapshots> snapshots_;
    Delta pending_;
};

} // namespace genseq
