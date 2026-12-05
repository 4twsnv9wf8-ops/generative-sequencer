// genseq — phrases: material a musician adopts, directs and keeps (docs/DIRECTION.md §2.1, §5).
//
// A phrase is a short monophonic line on a sixteenth-note grid: scale degrees from the voice's tonic, with
// onsets, lengths and dynamics. It is made once (generated, recorded or developed) and then played exactly:
// nothing in it changes unless the musician asks. Every operation here is a pure function of its inputs.
#pragma once
#include <cstdint>
#include "genseq/pattern.hpp"
#include "genseq/util.hpp"

namespace genseq {

constexpr int kPhraseNotes = 96;
constexpr int kPhraseMaxSteps = kMaxSteps;      // 8 bars of 4/4 in sixteenths

enum class PhraseKind : uint8_t { Motif, Ostinato, Bass, Count };
enum class PhraseCharacter : uint8_t { Contemplative, Driving, Sparse, Tender, Count };

struct PhraseNote {
    int16_t degree = 0;           // scale degree from the tonic (7 = an octave in a seven-note scale)
    int8_t alter = 0;             // semitones off the scale
    uint8_t at = 0;               // onset, in sixteenths from the phrase's start
    uint8_t len = 1;              // length, in sixteenths
    uint8_t vel = 80;
    uint16_t gate = 900;          // per mille of the length that sounds
    bool operator==(const PhraseNote&) const = default;
};

struct Phrase {
    FixedVector<PhraseNote, kPhraseNotes> notes;   // in order of onset, none overlapping
    uint8_t steps = 16;                            // the phrase's length, in sixteenths
    uint8_t bar = 16;                              // sixteenths in a bar
    PhraseKind kind = PhraseKind::Motif;
    PhraseCharacter character = PhraseCharacter::Contemplative;
    uint32_t shape = 0;                            // what it is: its rhythm cell, contour and plan
    uint32_t surface = 0;                          // how it is said: the pitches within that shape
    bool operator==(const Phrase& o) const {
        if (steps != o.steps || notes.size() != o.notes.size()) return false;
        for (std::size_t i = 0; i < notes.size(); ++i) if (!(notes[i] == o.notes[i])) return false;
        return true;
    }
};

// A new phrase of `bars` bars (1 … 8, within 128 sixteenths).
void phraseGenerate(PhraseKind kind, PhraseCharacter ch, int bars, int beatsPerBar, uint32_t shape, uint32_t surface, Phrase& out);
// The same shape said another way: rhythm cell, contour and plan kept, the pitches drawn again.
void phraseMore(const Phrase& in, uint32_t surface, Phrase& out);

enum class PhraseDev : uint8_t { Sequence, Ornament, TurnedEnding, Fragment, NewEnding, Octave, Rhythm, Count };
const char* phraseDevName(PhraseDev d);
// One audible step of development, its length kept. Returns the step taken (Count: nothing could change).
PhraseDev phraseDevelop(const Phrase& in, uint32_t seed, Phrase& out);
// Fewer notes: the weakest metrically go, the notes before them sound on. False if it cannot be simpler.
bool phraseSimplify(const Phrase& in, Phrase& out);
// The phrase as a question followed by its answer (twice as long, within 128 sixteenths; when it cannot
// grow, its second half becomes the answer to its first). The answer closes on the tonic.
void phraseAnswer(const Phrase& in, Phrase& out);

// The phrase as a step pattern (one step = one sixteenth) and back.
void phraseToPattern(const Phrase& ph, Pattern& p);
bool phraseFromPattern(const Pattern& p, int bar, Phrase& out);

} // namespace genseq
