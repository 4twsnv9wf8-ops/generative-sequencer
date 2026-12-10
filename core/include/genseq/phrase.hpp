// genseq — phrases: material a musician adopts, directs and keeps (docs/DIRECTION.md §2.1, §5).
//
// A phrase is a short monophonic line: scale degrees from the voice's tonic, with onsets, lengths and dynamics in
// ticks (kPhraseTPQ to the quarter note), so any rhythm can be written: the sixteenth grid is only how the
// generator thinks. It is made once (generated, recorded or developed) and then played exactly: nothing in it
// changes unless the musician asks. Every operation here is a pure function of its inputs.
#pragma once
#include <cstdint>
#include "genseq/pattern.hpp"
#include "genseq/util.hpp"

namespace genseq {

constexpr int kPhraseTPQ = 480;                  // ticks to the quarter note
constexpr int kPhrase16 = kPhraseTPQ / 4;        // a sixteenth
constexpr int kPhraseNotes = 256;
constexpr int kPhraseMaxBars = 8;

enum class PhraseKind : uint8_t { Motif, Ostinato, Bass, Count };
enum class PhraseCharacter : uint8_t { Contemplative, Driving, Sparse, Tender, Count };

struct PhraseNote {
    int16_t degree = 0;           // scale degree from the tonic (7 = an octave in a seven-note scale)
    int8_t alter = 0;             // semitones off the scale
    uint8_t vel = 80;
    uint16_t gate = 900;          // per mille of the length that sounds
    int32_t at = 0;               // onset, in ticks from the phrase's start
    int32_t len = kPhrase16;      // length, in ticks
    bool operator==(const PhraseNote&) const = default;
};

struct Phrase {
    FixedVector<PhraseNote, kPhraseNotes> notes;   // in order of onset, none overlapping
    int32_t length = 4 * kPhraseTPQ;               // the phrase's length, in ticks
    int32_t bar = 4 * kPhraseTPQ;                  // a bar, in ticks
    uint8_t unit = 4;                              // the meter's unit: 4 quarters, 8 eighths (6/8 groups in threes)
    PhraseKind kind = PhraseKind::Motif;
    PhraseCharacter character = PhraseCharacter::Contemplative;
    uint32_t shape = 0;                            // what it is: its rhythm cell, contour and plan (0: not generated)
    uint32_t surface = 0;                          // how it is said: the pitches within that shape
    int bars() const { return bar > 0 ? (length + bar - 1) / bar : 1; }
    bool operator==(const Phrase& o) const {
        if (length != o.length || notes.size() != o.notes.size()) return false;
        for (std::size_t i = 0; i < notes.size(); ++i) if (!(notes[i] == o.notes[i])) return false;
        return true;
    }
};

// A new phrase of `bars` bars (1 … 8).
void phraseGenerate(PhraseKind kind, PhraseCharacter ch, int bars, int beatsPerBar, uint32_t shape, uint32_t surface, Phrase& out);
// The same in a meter of `beatsPerBar` eighths (beatUnit 8: 4 … 16 of them, grouped in threes, the last group or two
// of two: 7/8 is 3 + 2 + 2) or quarters (beatUnit 4).
void phraseGenerate(PhraseKind kind, PhraseCharacter ch, int bars, int beatsPerBar, int beatUnit, uint32_t shape, uint32_t surface, Phrase& out);
// How strong a position (ticks from the phrase's start) is in bars of `bar` ticks in this unit: 5 the downbeat,
// 4 the half bar, 3 a beat (in eighth meters the start of a group), 2 an eighth, 1 a sixteenth, 0 off the grid.
int phraseStrength(int at, int bar, int unit);
// The same shape said another way: rhythm cell, contour and plan kept, the pitches drawn again.
void phraseMore(const Phrase& in, uint32_t surface, Phrase& out);

enum class PhraseDev : uint8_t { Sequence, Ornament, TurnedEnding, Fragment, NewEnding, Octave, Rhythm, Count };
const char* phraseDevName(PhraseDev d);
// One audible step of development, its length kept. Returns the step taken (Count: nothing could change).
PhraseDev phraseDevelop(const Phrase& in, uint32_t seed, Phrase& out);
// Fewer notes: the weakest metrically go, the notes before them sound on. False if it cannot be simpler.
bool phraseSimplify(const Phrase& in, Phrase& out);
// The phrase as a question followed by its answer (twice as long, within 8 bars; when it cannot grow, its second
// half becomes the answer to its first). The answer closes on the tonic.
void phraseAnswer(const Phrase& in, Phrase& out);

// --- in time and rhythm (docs/TERRITORY.md) ------------------------------------------------------------
// One named step of development (as phraseDevelop takes one by chance). False if it could not change the phrase.
bool phraseDevelopStep(const Phrase& in, PhraseDev step, uint32_t seed, Phrase& out);
// Augmentation (num/den above 1) and diminution (below 1), from 1/4 to 4: every onset and length scaled. The length
// becomes the scaled length rounded up to a whole bar, at most kPhraseMaxBars bars; notes that would begin beyond it
// are left out. With `restate`, a diminution is stated again until it fills the original length, which it keeps.
// False if nothing changed.
bool phraseScale(const Phrase& in, int num, int den, bool restate, Phrase& out);
// Syncopation: notes on a beat (not the first note) anticipated by an eighth, half of them (at least one), chosen by
// `seed`; the note before gives way. False if none could move.
bool phraseSyncopate(const Phrase& in, uint32_t seed, Phrase& out);
// Displacement: the line moved later by `ticks` within its own length; what passes the end comes round to the start.
bool phraseDisplace(const Phrase& in, int ticks, Phrase& out);

// --- gestures on the phrase (docs/TOUCH.md) ------------------------------------------------------------
// A contour traced over the span [from, to): `curve` holds n heights (0 low … 1 high) spread evenly across it. The
// notes in the span keep their times and take pitches that follow the curve: where it rises by half a scale
// step or more between two notes, the second is higher; where it falls, lower. `seed` makes other choices where the curve
// allows them. False if no note is in the span or nothing changed.
bool phraseContour(const Phrase& in, int from, int to, const float* curve, int n, uint32_t seed, Phrase& out);
// A rhythm tapped over the span: a note at each of the n onsets (ticks, within [from, to)) with its velocity. The
// span's pitches, in their order, are spread over the new notes (passing between them where there are more notes
// than pitches; `seed` chooses which way). Notes outside the span stay. False if nothing changed.
bool phraseRhythm(const Phrase& in, int from, int to, const int32_t* at, const uint8_t* vel, int n, uint32_t seed, Phrase& out);

// --- processes (docs/DIRECTION.md §5.1) ---------------------------------------------------------------
// Glass's additive and subtractive cells. The phrase falls into cells (two to four notes, each beginning on a beat
// where it can). Level 0 is the phrase as written. Above 0 the cells are repeated, one more time each level, cell by
// cell from the first; below 0 they are shortened, one note fewer each level, from the last cell back, until each
// is a single note. The length changes with the level.
struct PhraseRange { int lo = 0, hi = 0; };
PhraseRange phraseCellsRange(const Phrase& in);
bool phraseCells(const Phrase& in, int level, Phrase& out);              // false: level out of range
// Per cell: how many times it sounds (level ≥ 0) or how many of its notes it keeps (level < 0). Returns the cells.
int phraseCellsShape(const Phrase& in, int level, uint8_t* out, int max);
// Reich's construction within a fixed cycle: `count` of the phrase's notes sound, the rest are rests. The notes
// come in one at a time, the strongest place first, then most often next to what is already there; `seed` gives
// another order. The length never changes.
void phraseBuild(const Phrase& in, int count, uint32_t seed, Phrase& out);

// The phrase as a step pattern and back. A Steps voice plays a grid: today one step is a sixteenth, and what lies
// between is moved to the nearest sixteenth (the phrase itself keeps its exact times).
constexpr int kPhraseStepTicks = kPhrase16;
void phraseToPattern(const Phrase& ph, Pattern& p);
bool phraseFromPattern(const Pattern& p, int barTicks, Phrase& out);

} // namespace genseq
