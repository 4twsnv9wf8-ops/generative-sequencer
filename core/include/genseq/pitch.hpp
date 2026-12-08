// genseq — pitch-class sets, scale library, harmonic context, pitch references,
// realisation/remapping, stability and degree weighting (ARCHITECTURE §5).
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "genseq/random.hpp"
#include "genseq/util.hpp"

namespace genseq {

// ---------------------------------------------------------------------------
struct PitchClassSet {
    uint16_t mask = 0;                                   // bit n = semitone n above root
    constexpr bool has(int pc) const { return (mask >> floorMod(pc, 12)) & 1; }
    constexpr int count() const { return __builtin_popcount(mask); }
    constexpr PitchClassSet transposed(int t) const {
        t = floorMod(t, 12);
        uint32_t m = mask;
        return {static_cast<uint16_t>(((m << t) | (m >> (12 - t))) & 0xFFF)};
    }
    // Number of distinct transpositions (12 for ordinary scales; 2 for whole tone).
    constexpr int distinctTranspositions() const {
        for (int t = 1; t < 12; ++t) if (transposed(t).mask == mask) return t;
        return 12;
    }
    static constexpr PitchClassSet of(std::initializer_list<int> pcs) {
        uint16_t m = 0;
        for (int p : pcs) m |= static_cast<uint16_t>(1u << floorMod(p, 12));
        return {m};
    }
    bool operator==(const PitchClassSet&) const = default;
};

// Ordered degrees of a scale: offs[0..n-1] semitones above tonic, ascending.
struct ScaleShape {
    uint8_t n = 0;
    std::array<int8_t, 12> offs{};
    static ScaleShape fromSet(PitchClassSet s);
    // Semitone offset of degree d (any integer; wraps by octave).
    int offset(int d) const { int q = floorDivInt(d, n); return offs[floorMod(d, n)] + 12 * q; }
    bool operator==(const ScaleShape&) const = default;
};

enum class ScaleCategory : uint8_t { Traditional, Diatonic, MelodicMinor, HarmonicMinor, Pentatonic, Symmetric, Messiaen, Custom };

struct ScaleDef {
    std::string key;            // stable identifier used in scene files, e.g. "dorian"
    std::string name;           // display name
    ScaleCategory category;
    PitchClassSet pcs;
    std::string aliasOf;        // non-empty if identical content to another entry
    std::string note;           // source / convention remark
};

class ScaleLibrary {
public:
    static const ScaleLibrary& builtin();
    const ScaleDef* find(std::string_view key) const;
    int indexOf(std::string_view key) const;
    const ScaleDef& at(int i) const { return defs_[static_cast<std::size_t>(i)]; }
    int size() const { return static_cast<int>(defs_.size()); }
    // Entries shown in the main picker: one per distinct content+rotation.
    std::vector<int> pickerEntries() const;
    // Custom scales (user library). Returns index.
    int addCustom(std::string key, std::string name, PitchClassSet pcs);

private:
    std::vector<ScaleDef> defs_;
};

// ---------------------------------------------------------------------------
// Stability: lower rank = more stable relative to the tonic (ARCHITECTURE §5.5).
int stabilityRankOfInterval(int semitones);   // 0 (unison) … 7 (tritone)

struct DegreeFunctions { int root = 0, third = -1, fifth = -1; };
DegreeFunctions locateFunctions(const ScaleShape& s);

enum class WeightPreset : uint8_t {
    RootAnchored, RootAndFifth, Triadic, Stepwise, Modal, PentatonicEmphasis, ChromaticallyAdventurous, Equal
};
using DegreeWeights = std::array<uint32_t, 12>;   // indexed by scale degree (mod n)
DegreeWeights presetWeights(WeightPreset p, const ScaleShape& s);
const char* toString(WeightPreset p);
bool parseWeightPreset(std::string_view s, WeightPreset& out);

// ---------------------------------------------------------------------------
constexpr int8_t kNoPedal = -128;
struct HarmonicContext {
    int8_t tonic = 0;                 // pitch class
    int16_t scaleIndex = 0;           // into ScaleLibrary
    ScaleShape scale;
    // The current chord. Diatonic: stacked scale degrees above chordRootDegree (default a triad).
    // Chromatic (chordPcs ≠ 0): absolute pitch classes, rooted at chordRootPc; chordRootDegree is
    // the nearest scale degree, used for chord-relative remapping.
    int8_t chordRootDegree = 0;
    uint8_t chordSize = 3;
    std::array<int8_t, 7> chordDegs{0, 2, 4};
    uint16_t chordPcs = 0;
    int8_t chordRootPc = -1;
    int8_t pedalDegree = kNoPedal;    // a pedal tone (scale degree), if the harmony has one
    // How a written chord asks to be voiced (a progression item's "inversion" and "bass"): −1 / kNoPedal when it does
    // not say. A Chords voice takes them for this chord in place of its own inversion and bass.
    int8_t inversion = -1;            // 0 root position, 1 first, 2 second, 3 third
    int8_t bassDegree = kNoPedal;     // a bass note (scale degree) other than the chord's: a slash chord
    int32_t epoch = 0;                // increments on every harmonic change
    bool sameHarmony(const HarmonicContext& o) const {
        return tonic == o.tonic && scale == o.scale && chordRootDegree == o.chordRootDegree && chordSize == o.chordSize &&
               chordDegs == o.chordDegs && chordPcs == o.chordPcs && chordRootPc == o.chordRootPc && pedalDegree == o.pedalDegree &&
               inversion == o.inversion && bassDegree == o.bassDegree;
    }
};
// Absolute pitch classes of the current chord, and its root.
PitchClassSet chordPitchClasses(const HarmonicContext& h);
int chordRootPitchClass(const HarmonicContext& h);
HarmonicContext makeContext(int tonic, std::string_view scaleKey);

// MIDI note of the tonic nearest to a voice's register base (within −6…+5).
constexpr int tonicMidi(int registerBase, int tonic) { return registerBase + floorMod(tonic - registerBase + 6, 12) - 6; }

struct PitchRef {
    enum class Kind : uint8_t { ScaleDegree, Absolute, Rest };
    Kind kind = Kind::ScaleDegree;
    int16_t degree = 0;      // scale degree relative to the voice tonic, or MIDI note if Absolute
    int8_t octave = 0;
    int8_t alteration = 0;
    bool operator==(const PitchRef&) const = default;
};

enum class RemapPolicy : uint8_t { Auto, DegreePreservation, NearestPitch, Proportional, ChordRelative, AbsolutePreserve };
const char* toString(RemapPolicy p);
bool parseRemapPolicy(std::string_view s, RemapPolicy& out);

struct RealizeArgs {
    int registerBase = 48;
    RemapPolicy policy = RemapPolicy::Auto;
    int prevPitch = -1;        // for tie-breaking direction; −1 = none
    int prevDirection = 0;     // −1, 0, +1
};
// Realise a pitch reference authored in `authored` into the `current` context.
int realize(const PitchRef& r, const HarmonicContext& authored, const HarmonicContext& current, const RealizeArgs& a);
// Simple realisation in one context.
int realizeIn(const PitchRef& r, const HarmonicContext& ctx, int registerBase);
// Nearest pitch in `ctx` to MIDI note m, deterministic tie-breaking (§5.4).
int nearestScalePitch(int m, const HarmonicContext& ctx, int prevDirection);
// Degree index (relative to tonicMidi) of an in-scale MIDI pitch, or INT16_MIN.
int degreeOfPitch(int midi, const HarmonicContext& ctx, int registerBase);
// Phrases (Line, the ostinato, Harmonize's parts) are written in seven degrees. In a scale of another size they are
// read in the seven-note mode on the same tonic that shares most of its notes (on a tie, one whose third the scale
// has; then the first of Ionian, Aeolian, Dorian, Lydian, Mixolydian, Phrygian, Locrian), then played at the
// scale's nearest note. A seven-note scale is its own frame.
ScaleShape phraseFrame(const ScaleShape& s);
int phraseFrameIndex(int scaleIndex);                 // the library index of a scale's frame
int realizePhrase(const PitchRef& r, const HarmonicContext& ctx, int registerBase);
int phraseDegreeIn(int scaleIndex, int degree);        // a phrase's degree as the degree it plays at, in that scale (tonic chord)

// ---------------------------------------------------------------------------
// Weighted pitch choice with melodic constraints (§5.6, §7).
struct MelodicConstraints {
    int low = 36, high = 60;           // MIDI range
    int maxInterval = 12;              // semitones
    uint8_t chordFollow = 0;           // 0 scale only; 1 weights follow the chord root; 2 and favour chord tones
    int chordTonePermille = 1000;      // chord-tone weight multiplier (chordFollow 2)
    int repeatPermille = 1000;         // multiplier ×1000 for repeated notes
    int stepPermille = 1000;           // multiplier for stepwise motion (1–2 semitones, adjacent degree)
    int leapPermille = 1000;           // multiplier for intervals > step
    int octavePermille = 1000;         // multiplier for exact octave jumps
    int upPermille = 1000, downPermille = 1000; // directional preference
    int tensionPermille = 0;           // 0..1000
    int resolutionPermille = 0;        // 0..1000
    // Harmonic Gravity (docs/SATIE.md): how strongly choices are drawn to an anchor. −1: off, and
    // choices are exactly as without it; 0 … 1000 otherwise (0 removes the attraction term).
    int gravityPermille = -1;
    uint8_t anchor = 0;                // 0 the key's tonic, 1 the current chord's root, 2 anchorPc
    int8_t anchorPc = -1;              // anchor 2: a pitch class
    int pullPermille = 500;            // how much more likely a return grows the longer a line stays away
    uint16_t stableMask = 0;           // intervals above the anchor heard as stable (level 2): bit 11 maj7, 2 the ninth, 9 the sixth …
};
// Gravity: the anchor's pitch class, a pitch class's stability against it (4 the anchor, 3 its fifth,
// 2 its triad (the chord's tones for the chord anchor), 1 the scale, 0 outside), and a weight
// multiplied by e^(logit/1000), bounded to ±6 so no candidate is ever excluded by it.
int gravityAnchorPc(const HarmonicContext& h, const MelodicConstraints& c);
int gravityLevel(int pc, const HarmonicContext& h, const MelodicConstraints& c);
uint32_t expWeight(uint32_t w, int64_t logitMilli);
// The logit for a candidate at `level` among candidates of mean level `meanMilli` (×1000), after
// `since` choices away from the anchor.
int64_t gravityLogit(int gravityPermille, int pullPermille, int level, int64_t meanMilli, int since);
// Apply tension/resolution to base weights.
DegreeWeights shapeWeights(const DegreeWeights& w, const ScaleShape& s, int tensionPermille,
                           int resolutionPermille, int stepsSinceTonic);
// Returns a ScaleDegree PitchRef (degree relative to the voice's tonic MIDI note).
PitchRef choosePitch(const HarmonicContext& ctx, int registerBase, const DegreeWeights& weights,
                     const MelodicConstraints& c, int prevPitch, int stepsSinceTonic, Rng& rng);

// Parse note names: "C", "F#", "Bb" → pitch class; "D2" → MIDI 38 (C4 = 60).
bool parsePitchClass(std::string_view s, int& pc);
bool parseNoteName(std::string_view s, int& midi);

} // namespace genseq
