// genseq — chords, harmonic progressions and voice leading (spec §8, §21; ARCHITECTURE §5.7).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "genseq/pitch.hpp"
#include "genseq/time.hpp"

namespace genseq {

// ---------------------------------------------------------------------------
// Chord shapes, as stacked scale degrees above the root (diatonic chords).
enum class ChordShape : uint8_t { Triad, Seventh, Ninth, Sus2, Sus4, Add9, Six, Power, Quartal, Quartal4 };
const char* toString(ChordShape s);
bool parseChordShape(std::string_view s, ChordShape& out);
// Degrees of a shape; returns the count.
int chordShapeDegrees(ChordShape s, std::array<int8_t, 7>& degs);
void setDiatonicChord(HarmonicContext& h, int rootDegree, ChordShape shape);
void setChromaticChord(HarmonicContext& h, int rootPc, PitchClassSet intervalsFromRoot);

// A chord symbol such as "I", "ii7", "V", "bVII", "iv", "viiø7", "IVsus4", "vi9", "Iadd9".
// Without an accidental the chord is built from the scale (diatonic), unless the numeral's
// case or quality mark contradicts the scale, as "V" in a minor key or "iv" in a major key does;
// then, as with any accidental, the chord takes the written quality on that root.
struct ChordSymbol {
    int8_t accidental = 0;        // semitones (b = −1, # = +1)
    int8_t degree = 0;            // 0-based scale degree
    bool caseGiven = false;       // a roman numeral (true) or a bare degree number (false)
    bool upper = true;            // upper-case numeral: major third expected
    uint8_t mark = 0;             // 0 none, 1 diminished (°), 2 augmented (+), 3 half-diminished (ø)
    ChordShape shape = ChordShape::Triad;
    bool maj7 = false;            // "maj7": a major seventh on a chromatic chord
    bool exact7 = false;          // the seventh is as given (minor; major with maj7; diminished with °), even on a scale degree
};
bool parseChordSymbol(std::string_view s, ChordSymbol& out);
// A chord symbol as one integer (for commands and saved state), and back.
int32_t packChordSymbol(const ChordSymbol& c);
ChordSymbol unpackChordSymbol(int32_t v);
// Writes the chord into h; h's tonic and scale must already be set.
void applyChordSymbol(HarmonicContext& h, const ChordSymbol& c);

// Chord recognition (Phase 5b): the chord a set of played pitch classes most likely is.
// The bass (the lowest note played, −1 unknown) is preferred as the root; a missing fifth is allowed.
struct DetectedChord {
    int root = -1;                // pitch class, −1 if nothing was played
    int third = 0;                // 3 minor, 4 major, 0 none (sus, power)
    ChordSymbol symbol;           // in the key it was read against
};
// key: the key and scale the chord is named in (its chord fields are ignored). A single note is
// the diatonic triad on it (a major triad if it is outside the scale).
DetectedChord detectChord(PitchClassSet played, int bassPc, const HarmonicContext& key);
// Number of pitch classes shared by the diatonic triads (or shapes) on two roots.
int commonTones(const HarmonicContext& h, int rootA, int rootB, ChordShape shape);

// ---------------------------------------------------------------------------
// The harmonic timeline (scene "harmony" block).
struct HarmonyItem {
    int tonic = -1;               // −1: keep the current key
    int scaleIndex = -1;          // −1: keep the current scale
    bool hasChord = true;
    ChordSymbol chord;
    bool shapeGiven = false;      // "type" overrides the symbol's shape
    ChordShape shape = ChordShape::Triad;
    int8_t pedal = kNoPedal;      // scale degree; kNoPedal = none
    int8_t inversion = -1;        // how a Chords voice voices it: 0 root position … 3 third; −1 its own choice
    int8_t bass = kNoPedal;       // a bass note other than the chord's (scale degree), for a Chords voice
    MusicalTime dur = 0;          // 0: the harmonic rhythm
};

struct HarmonyConfig {
    enum class Mode : uint8_t { Static, Progression, Weighted, Fifths, Relative, ModalDrift, CommonTone };
    Mode mode = Mode::Static;
    std::vector<HarmonyItem> items;               // Progression
    bool loop = true;                             // Progression: start again after the last item
    std::vector<MusicalTime> rhythm;              // harmonic rhythm, cycled (default 2 bars)
    ChordShape shape = ChordShape::Triad;         // generated chords
    int tensionPermille = 0;                      // chance of a seventh on each generated chord
    int ratePermille = 1000;                      // harmonic rhythm: 2000 chords twice as often (the live rate starts here)
    int resolutionPermille = 0;                   // harmonic resolution: toward stable relationships, sevenths let go (0: none, unresolved is fine)
    int startDegree = 0;
    std::array<std::array<uint16_t, 7>, 7> weights{};   // Weighted: from-root × to-root
    int commonTonePermille = 500;                 // Weighted: extra weight per shared tone
    bool fifthsUp = false;                        // Fifths: direction (default descending)
    bool fifthsKeys = false;                      // Fifths: move the key (true) or the chord root in the key
    std::vector<int16_t> modes;                   // ModalDrift: scale indices, brightest first
    int stayPermille = 500;                       // ModalDrift: chance of staying at each change
    int8_t pedal = kNoPedal;                      // a pedal under every generated chord
    int phraseBars = 4;                           // the phrase, for changes quantised to phrase boundaries
    bool active() const { return mode != Mode::Static || pedal != kNoPedal; }
    bool changesChords() const { return mode == Mode::Progression || mode == Mode::Weighted || mode == Mode::Fifths || mode == Mode::CommonTone; }
};
// The functional default for Weighted: strong pulls toward IV, V and I, few retrogressions.
std::array<std::array<uint16_t, 7>, 7> functionalWeights();

// Runtime state of the timeline: plain integers plus one random stream (saved and resumed).
struct HarmonyState {
    int index = 0;                // Progression item
    int rhythmIndex = 0;
    int root = 0;                 // generated chord root (degree)
    int drift = 0;                // ModalDrift position in `modes`
    bool relative = false;        // Relative: at the relative key
    bool seventh = false;         // the current generated chord carries a seventh
    int tonic = 0, scaleIndex = 0;   // the current key (commands and progression key changes move it)
    int baseTonic = 0, baseScaleIndex = 0;
    MusicalTime next = kNever;    // master time of the next change
    // live control
    bool hold = false;            // the current chord holds until released
    int tensionPermille = -1;     // live tension and resolution, 0–1000; −1: the scene's (no bias)
    int ratePermille = 1000;      // speed of harmonic change (2000: twice as often)
    bool manual = false;          // the current chord was chosen by hand
    int32_t manualChord = 0;      // packed ChordSymbol
    bool resolveNext = false;     // a cadence is under way: the next change goes to I
    MusicalTime chordStart = 0, chordDur = 0;   // when the current chord began, and its scheduled length
    // Harmonic Gravity: set by the engine before each change (−1 off); changes since the tonic chord.
    int gravityPermille = -1;
    int sinceTonic = 0;
    // Harmonic resolution: set by the engine before each change (0 none).
    int resolutionPermille = 0;
};

// Context for the current state.
HarmonicContext harmonyContext(const HarmonyConfig& cfg, const HarmonyState& st);
// Duration of the segment that starts now (advances the rhythm counter). With a live rate other
// than 1, the duration is scaled and rounded to whole beats (at least one).
MusicalTime harmonyTakeDuration(const HarmonyConfig& cfg, HarmonyState& st, MusicalTime barLen);
// Live tension: with st.tensionPermille ≥ 0, the chance of a seventh, and in weighted and
// common-tone modes a bias toward I, IV and V (low tension, resolution) or away from them (high).
int harmonyTension(const HarmonyConfig& cfg, const HarmonyState& st);
// Choose a chord by hand: it sounds until the next change. With substitute, it takes the place of
// the progression's next chord, and the progression continues after it; generated progressions
// continue from it.
void harmonySelect(const HarmonyConfig& cfg, HarmonyState& st, const ChordSymbol& c, bool substitute = true);
// Move a written progression to its next item (false at the end of one that does not loop).
bool progressionStep(const HarmonyConfig& cfg, HarmonyState& st);
// Reset to the start of the timeline in the given key.
void harmonyStart(const HarmonyConfig& cfg, HarmonyState& st, int tonic, int scaleIndex, Rng& rng);
// Move to the next harmony. Returns false when a non-looping progression has ended.
// After a cadence (resolveNext) the next chord is I; after a hand-chosen chord a progression
// continues where it was.
bool harmonyAdvance(const HarmonyConfig& cfg, HarmonyState& st, Rng& rng);

// ---------------------------------------------------------------------------
// Voice leading (spec §21): choose MIDI pitches for a chord that move as little as possible
// from the previous chord. Exhaustive over a few candidates per voice, so the result is exact
// and deterministic.
struct VoicingSpec {
    enum class Spacing : uint8_t { Close, Open, Spread };
    enum class Bass : uint8_t { None, Root, Pedal, Free };
    int voices = 4;               // including the bass, if there is one
    int low = 48, high = 79;      // range of the upper voices
    int bassLow = 36, bassHigh = 55;
    Spacing spacing = Spacing::Close;
    Bass bass = Bass::Root;
    int inversion = -1;           // −1 any; 0 root position, 1 first, 2 second, 3 third (sevenths)
    int maxMove = 7;              // largest movement of one upper voice, in semitones
    int commonTonePermille = 800; // preference for keeping common tones in place
    bool allowCrossing = false;
    int parallelPermille = 600;   // how strongly to avoid parallel fifths and octaves
};
constexpr int kMaxVoicing = 8;
// Bound on the search, in nodes, so a chord change has a fixed worst-case cost in the audio
// thread. Candidates are tried nearest first, so the best voicing is normally found long before:
// over 8,000 random chord changes of 4–8 voices, all but one (8 voices) matched the unbounded search.
constexpr long kVoiceLeadBudget = 4000;
// prev: the previous voicing (bottom to top, `nPrev` pitches; 0 = first chord).
// Returns the number of pitches written to out (bottom to top).
int voiceLead(PitchClassSet chord, int rootPc, int pedalPc, const int* prev, int nPrev, const VoicingSpec& spec, int* out,
              long nodeBudget = kVoiceLeadBudget);

} // namespace genseq
