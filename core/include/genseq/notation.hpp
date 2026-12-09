// genseq — phrases as notation: measures, note values, ties, beams and spelled pitches; MusicXML and MIDI files.
//
// Notation is a reading of the phrase, never its storage. Phrases keep exact tick times (kPhraseTPQ to the
// quarter); notation reads them to the nearest sixty-fourth (kNotationUnit) and spells their values with ties at
// the meter's boundaries. A finer value, or a tuplet, changes only this reading: nothing stored depends on it.
// Parts are lists, so several voices can be written together.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "genseq/phrase.hpp"

namespace genseq {

constexpr int kNotationUnit = kPhraseTPQ / 16;     // a sixty-fourth: the finest value written today
constexpr int8_t kNoAccidental = 99;

struct NotationKey { int tonic = 0; int scale = 0; };   // pitch class; index into the ScaleLibrary

enum class NoteType : uint8_t { Whole, Half, Quarter, Eighth, N16, N32, N64 };

struct NEvent {
    int32_t at = 0, dur = 0;                 // ticks from the start
    bool rest = false, wholeRest = false;    // wholeRest: a whole measure's rest, whatever the meter
    NoteType type = NoteType::Quarter;
    uint8_t dots = 0;
    bool tieStart = false, tieEnd = false;   // tied to the next / from the previous
    int16_t midi = 0;
    int8_t letter = 0, octave = 4, alter = 0;   // letter 0 C … 6 B; octave as in C4 = middle C
    int8_t accidental = kNoAccidental;          // shown: −2 … 2 (0 a natural), or none
    int16_t beam = -1;                          // events with the same id share a beam
    uint16_t measure = 0;
    uint8_t vel = 0;
    uint16_t gate = 0;
    int16_t source = -1;                        // the phrase note it writes
};
// How many beams a value has: an eighth one, a sixteenth two …
inline int beamsOf(NoteType t) { return t >= NoteType::Eighth ? static_cast<int>(t) - 2 : 0; }

struct NMeasure { int32_t start = 0, length = 0; uint8_t num = 4, den = 4; bool showTime = false; };

struct NStaff {
    uint8_t clef = 0;                // 0 treble, 1 bass
    int8_t fifths = 0;               // key signature: sharps (+) or flats (−)
    std::vector<NMeasure> measures;
    std::vector<NEvent> events;
};

int keyFifths(const NotationKey& key);
// The phrase written out once.
void notate(const Phrase& p, const NotationKey& key, int registerBase, NStaff& out);

struct NotePart { const Phrase* phrase = nullptr; int registerBase = 60; std::string name; int channel = 1; };
// The parts written together. Each phrase repeats (as it does when it plays) to the length of the longest.
std::string scoreMusicXML(const std::vector<NotePart>& parts, const NotationKey& key, double bpm);
std::vector<uint8_t> scoreMidiFile(const std::vector<NotePart>& parts, const NotationKey& key, double bpm);
// A recorded performance (a standard MIDI file, a track a voice) as a score: each voice one line, read to the
// nearest thirty-second; where a voice sounds several notes at once, its highest. `parts` gets the number written.
// Empty if the file holds no notes.
std::string recordingMusicXML(const uint8_t* smf, std::size_t n, const NotationKey& key, int beatsPerBar, int* parts);

// The full score (docs/FORM.md, "The full score"): every part through every section, as played.
struct ScoreNote { int32_t at = 0, len = 0; int16_t midi = 60; };   // ticks from the start (kPhraseTPQ a quarter)
struct ScorePart { std::string name; std::vector<ScoreNote> notes; };
struct ScoreSection { std::string name; int32_t start = 0, length = 0; NotationKey key; int bar = 4 * kPhraseTPQ; double bpm = 80; };
constexpr int kScoreGrid = kPhraseTPQ / 4;          // the score is read to the nearest sixteenth
// Notes sounding together are written as one chord; a note held while another enters is tied across it. A part
// that spans both clefs widely is written on two staves (a grand staff: middle C and up above). At each section: a
// rehearsal mark with its name, and the key, meter and tempo where they change. Parts with no notes are left out.
std::string fullScoreMusicXML(const std::vector<ScorePart>& parts, const std::vector<ScoreSection>& sections);

} // namespace genseq
