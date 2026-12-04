// genseq — rule-weighted counterpoint (spec §20).
//
// A line is written note by note against one or more sounding voices. Every candidate pitch in
// range and in the current scale is scored by weighted rules: vertical consonance, the kind of
// motion against the primary source, melodic interval, leap recovery, parallel perfect intervals,
// hidden fifths and octaves, voice crossing and spacing, dissonance treatment (passing tones,
// stepwise resolution), and a preference for chord tones when a harmony is running. Strictness
// turns rules from preferences into prohibitions.
//
// This is a stylistic generator in the spirit of species writing (first species, and second and
// third species with passing tones), not a complete implementation of historical species counterpoint:
// there are no suspensions (fourth species), no cambiata or nota cambiata figures, no cadence
// formulas and no whole-line planning; each note is chosen from what has already sounded.
#pragma once
#include <cstdint>
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"

namespace genseq {

enum class Strictness : uint8_t { Strict, Moderate, Loose, Free };
const char* toString(Strictness s);
bool parseStrictness(const char* s, Strictness& out);

constexpr int kMaxCpSources = 4;

struct CpRules {
    Strictness strictness = Strictness::Moderate;
    int low = 48, high = 84;          // range of the line
    int position = 1;                 // +1 above the sources, −1 below, 0 either (crossing allowed)
    int maxLeap = 12;                 // largest melodic interval considered
    int maxSpacing = 19;              // wider than this from the nearest source is discouraged
    int chordTonePermille = 2000;     // multiplier for chord tones while a harmony is running
    int choicePermille = 700;         // 0: always the best-scoring pitch; 1000: weighted choice
};

// What the line remembers between notes (plain integers; saved and resumed).
struct CpState {
    int prev = -1;                    // previous pitch of the line (−1: none yet)
    int lastInterval = 0;             // previous melodic interval (signed semitones)
    int prevSource = -1;              // primary source pitch under the previous note
    bool prevDissonant = false;       // the previous note was a dissonance, to be left by step
    int parallelRun = 0;              // consecutive notes at the same imperfect interval, moving together
};

// Where a note falls against the source note it sounds with.
enum class CpBeat : uint8_t {
    Strong,      // with the source note (or a line with its own rhythm)
    Inner,       // unaccented, followed by another note against the same source note: a passing
                 // dissonance here resolves against a known note (third species)
    Last         // unaccented, the last before the next source note, which is not yet known: strict
                 // writing allows no dissonance here; moderate and loose accept the risk of a leap
};
// Choose the next pitch. src holds the sounding source pitches (−1 = silent), src[0] being the
// primary source.
// phraseStart: open with a perfect consonance. Exactly two draws are made from rng.
// Returns −1 only when no pitch of the scale lies in range.
int counterpointChoose(const CpRules& rules, CpState& st, const HarmonicContext& ctx, const int* src, int nSrc,
                       CpBeat beat, bool phraseStart, Rng& rng);

// Rule queries, exposed for tests and analysis.
bool cpDissonant(int a, int b, bool bassIsLower);   // b: the lower pitch is the lowest sounding voice
bool cpParallelPerfect(int prevA, int prevB, int a, int b);
bool cpHiddenPerfect(int prevA, int prevB, int a, int b);

} // namespace genseq
