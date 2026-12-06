#pragma once
// Personal vocabulary (docs/ENSEMBLE.md §6): a profile of the phrases a person keeps — intervals and contour, note
// lengths, register and range, how phrases end, how much they repeat themselves — and a distance from it, so the
// generator's candidates can be ranked toward that way of writing without being restricted to it.
#include <array>
#include <cstdint>
#include "genseq/phrase.hpp"

namespace genseq {

struct PhraseProfile {
    int phrases = 0;
    std::array<float, 15> intervals{};   // steps between notes, −7…+7 degrees (wider counted at the ends); shares
    std::array<float, 3> contour{};      // down, same, up; shares
    std::array<float, 6> lengths{};      // 1, 2, 3, 4, 6, 8+ sixteenths; shares
    std::array<float, 7> endings{};      // the last note's degree in the octave; shares
    float endLong = 0;                   // share of phrases ending on a note of a quarter or more
    float centre = 0, range = 0;         // mean degree; mean span in degrees
    float density = 0;                   // notes per bar
    float repeats = 0;                   // share of bars whose rhythm an earlier bar already had
    float silence = 0;                   // share of the phrase's time without a note
    float velocity = 0, gate = 0;        // mean velocity (0–127), mean gate (per mille): how it is played
    std::array<float, 4> onsets{};       // where notes start in the beat: on it, a sixteenth in, an eighth, three in
};

// The profile of `n` phrases (empty when n is 0).
PhraseProfile phraseProfile(const Phrase* phrases, int n);
// How far a phrase is from a profile: 0 alike; larger, less alike. 0 for an empty profile.
float profileDistance(const PhraseProfile& p, const Phrase& x);

}  // namespace genseq
