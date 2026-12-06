// genseq — the ostinato (docs/ENSEMBLE.md §4), after Nils Frahm: a few notes, a rhythm, accents and octaves, each a
// cycle of its own length, so they meet differently each time round; a pedal note returning; syncopation; room
// left in the rhythm for a delay's echoes; and a slow development, one audible change at a time.
//
// Everything here is a pure function of its inputs. The ostinato is a pattern whose layers have their own lengths
// (pitch and accents advance with each note, the rhythm with each sixteenth), so the engine plays the cycles
// against each other as it would any pattern.
#pragma once
#include <cstdint>
#include "genseq/pattern.hpp"
#include "genseq/phrase.hpp"

namespace genseq {

struct OstinatoSpec {
    FixedVector<int8_t, 8> vocab;          // the notes it may use, as scale degrees (2 … 8)
    FixedVector<uint8_t, 16> order;        // the pitch cycle, as indices into vocab (empty: the vocabulary in order)
    int steps = 16;                        // the rhythm cycle, in sixteenths (2 … 32)
    int pulses = 7;                        // notes in it, spread evenly (Euclidean)
    int rotation = 0;
    int syncopation = 0;                   // per mille of the notes on a beat (the first excepted) moved off it
    FixedVector<uint8_t, 16> accents;      // the accent cycle, per note (1 accent; empty: none)
    FixedVector<int8_t, 8> octaves;        // the octave cycle, per note of the line (empty: none)
    int pedal = 0;                         // the pedal: a scale degree, an octave below
    int pedalEvery = 0;                    // every k-th note is the pedal (0 none, else 2 … 8)
    int delaySteps = 0;                    // an external delay: an echo every this many sixteenths (0: none)
    int delayRepeats = 0;                  // echoes that are heard
    int velLow = 72, velHigh = 104;        // unaccented and accented
    int gate = 450;                        // per mille of a sixteenth's span to the next note
    uint32_t drawn = 0;                    // a rhythm drawn by hand: bit i a note on sixteenth i (0: the Euclidean one)
    bool avoidEchoes = true;               // a note of the line that would make a second or seventh with an echo still
                                           // sounding takes the nearest note of the vocabulary that does not
};

// The onsets of one rhythm cycle (1 a note), after rotation, syncopation and the room left for the delay's echoes:
// a note is left out where an echo of a note before it in the cycle will sound. Returns the number of notes.
int ostinatoOnsets(const OstinatoSpec& s, uint8_t* on);
// Notes in the pitch layer's cycle (the line and the pedal together), and what the n-th note plays.
int ostinatoPitchCycle(const OstinatoSpec& s);
PitchRef ostinatoPitch(const OstinatoSpec& s, int n);
// The pitch layer as played: the pitch cycle, or, where notes are moved away from the echoes, as many notes as
// take the pitches and the rhythm round together (when that fits in `cap`). Returns its length.
int ostinatoLine(const OstinatoSpec& s, PitchRef* out, int cap);
void ostinatoPattern(const OstinatoSpec& s, Pattern& out);
// Sixteenths until notes, rhythm, accents and octaves line up again.
int64_t ostinatoPeriod(const OstinatoSpec& s);
// The first `steps` sixteenths as a phrase, for drawing and the score (degrees in a scale of `scaleSize` notes).
void ostinatoPhrase(const OstinatoSpec& s, int steps, int barTicks, int scaleSize, Phrase& out);
// The ostinato after `stage` changes drawn from `seed` (stage 0: as given). `what` is the last change, or null.
OstinatoSpec ostinatoDevelop(const OstinatoSpec& s, uint32_t seed, int stage, const char** what);

} // namespace genseq
