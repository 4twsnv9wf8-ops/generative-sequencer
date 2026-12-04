// genseq — contextual chromaticism (Satie addendum, docs/SATIE.md): ornaments chosen with their
// target first, as a layer over what a voice plays. Nothing here writes a pattern: the plan replaces
// one note's sounding with up to four sub-notes and leaves the written line as it was.
#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"
#include "genseq/time.hpp"

namespace genseq {

// Which functions a voice may use (the addendum's six modes).
enum class OrnMode : uint8_t { Strict, Ornamental, Expressive, Modal, Ambiguous, Free };
// What a note may become.
enum class OrnKind : uint8_t { None, Passing, Neighbor, Appoggiatura, Approach, Enclosure, Suspension, Anticipation, Escape, Borrowed, Color, Count };
// How dissonance is let go.
enum class OrnResolution : uint8_t { Immediate, Delayed, Phrase, Harmony, None };

const char* toString(OrnMode m);
const char* toString(OrnKind k);
bool parseOrnMode(std::string_view s, OrnMode& out);
bool parseOrnResolution(std::string_view s, OrnResolution& out);
// Ornamental resolution as an amount: 1000 resolves at once … 0 may stay unresolved.
OrnResolution ornResolutionOf(int permille);
int ornResolutionPermille(OrnResolution r);

struct OrnamentConfig {
    bool enabled = false;
    OrnMode mode = OrnMode::Ornamental;
    int ratePermille = 250;                 // chance that a note is ornamented, where one fits
    MusicalTime length = 0;                 // an ornament note; 0 = a sixteenth
    OrnResolution resolution = OrnResolution::Immediate;
    int chromaticOwn = -1;                  // the voice's own chromaticism; −1 the scene's
};

// What the planner knows about the note it may ornament. Times are master (musical) times relative
// to the note's onset: the note sounds [0, dur); the next note (if known) starts at `next`.
struct OrnInput {
    int prev = -1;                          // the previous note that sounded (−1 none)
    int cur = 0;                            // the note as written (the target of head ornaments)
    int next = -1;                          // the next note, if it is known (tail ornaments need it)
    MusicalTime dur = 0;                    // how long the note sounds
    MusicalTime gap = 0;                    // onset to the next onset (0 unknown)
    MusicalTime unit = 0;                   // ornament note length
    bool harmonyChanged = false;            // the chord changed since the previous note
    bool phraseEnd = false;                 // the next note begins a phrase (nothing is left unresolved here)
    int low = 0, high = 127;                // the voice's range
    int chromaticPermille = 0;              // chance a chromatic form is used where one exists
};

struct OrnNote { MusicalTime at = 0, len = 0; int pitch = 0; bool accent = false; };
struct OrnPlan {
    OrnKind kind = OrnKind::None;
    uint8_t n = 0;
    std::array<OrnNote, 4> notes{};         // replace the note: sorted by time, inside [0, gap or dur)
    int target = -1;                        // tail ornaments: the pitch the next note must sound
    bool unresolved = false;                // a colour left standing
    void add(MusicalTime at, MusicalTime len, int pitch, bool accent = false) { if (n < 4) notes[n++] = {at, len, pitch, accent}; }
};

// Kinds a mode allows, as relative weights (0 = never).
std::array<uint16_t, static_cast<std::size_t>(OrnKind::Count)> ornWeights(OrnMode m);
// Choose and shape one ornament, or none. One `rng.below` draw for the kind and at most two more
// for its form; a kind that does not fit falls back to none (no further draws). Pitches stay in
// range; a strict mode, or chromaticism 0, keeps every pitch in the scale.
OrnPlan planOrnament(const OrnInput& in, const HarmonicContext& h, OrnMode mode, OrnResolution res, Rng& rng);
// The ensemble tension a plan adds: each sub-note outside the chord, weighted by its length (beats),
// its roughness against the chord (a semitone from a chord tone counts most), accent and register.
int ornTension(const OrnPlan& p, const HarmonicContext& h);

} // namespace genseq
