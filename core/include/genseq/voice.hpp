// genseq — voice configuration, per-engine parameters and voice runtime state (§7).
//
// Implementation note: components are a closed set selected by EngineType and
// stored by value (no heap, no virtual dispatch in the real-time path). The
// interfaces in ARCHITECTURE §7.2 describe the contract each one fulfils.
#pragma once
#include <bitset>
#include <cstdint>
#include <string>
#include "genseq/harmony.hpp"
#include "genseq/counterpoint.hpp"
#include "genseq/pattern.hpp"
#include "genseq/ornament.hpp"
#include "genseq/motif.hpp"
#include "genseq/markov.hpp"
#include "genseq/pitch.hpp"
#include "genseq/random.hpp"
#include "genseq/time.hpp"
#include "genseq/variation.hpp"

namespace genseq {

constexpr int kMaxVoices = 16;
constexpr int kMaxPorts = 8;
using VoiceUuid = uint64_t;

enum class EngineType : uint8_t { Steps, Turing, Euclidean, Drone, TintMelody, Tintinnabuli,
                                  Isorhythm, Pendulum, Additive, Canon, Chords, Counterpoint, Echo, Live, Motif,
                                  Markov, Cellular, Coincide };
const char* toString(EngineType t);
bool parseEngineType(std::string_view s, EngineType& out);

enum class MutationBoundary : uint8_t { Never, Step, Cycle, Bars, External };

struct MutationConfig {
    MutationBoundary every = MutationBoundary::Never;
    int bars = 8;                  // for Bars
    Prob prob = 0;
    int maxPerCycle = 1;           // per rhythm cycle
    int count = 1;                 // changes per mutation event
    int magnitude = 2;             // max scale-degree distance for pitch changes
    uint16_t wPitch = 6, wOctave = 1, wRhythm = 2, wVelocity = 1;
};

struct ExplicitLayers {            // optional user-entered layers (override generation)
    bool hasPitch = false, hasRhythm = false, hasVelocity = false, hasGate = false;
    FixedVector<PitchStep, kMaxSteps> pitch;
    FixedVector<RhythmStep, kMaxSteps> rhythm;
    FixedVector<uint8_t, kMaxSteps> velocity;
    FixedVector<uint16_t, kMaxSteps> gate;
};

// A deliberate, note-specific exception to generated material (e.g. the C# in the
// T-voice of Für Alina). The rules underneath keep running unchanged: only what
// sounds is altered. Matched by the voice's n-th note event (1-based) or by bar/beat.
struct NoteException {
    int32_t note = 0;                  // 1-based ordinal of the voice's note events; 0 = use bar/beat
    int32_t bar = 0;                   // 1-based
    MusicalTime beatOffset = 0;        // from the start of the bar (quarter-note beats)
    MusicalTime at = -1;               // resolved logical time (prepare)
    int16_t pitch = -1;                // replacement pitch, −1 = keep
    int16_t velocity = -1;             // replacement velocity, −1 = keep
    bool rest = false;                 // silence this note
};

struct StepsConfig {
    int pitchLen = 8, rhythmLen = 16, velLen = 16, articLen = 16;
    int densityPermille = 600;
    bool anchorFirst = true;
};

struct TuringConfig {
    int length = 16;               // 2..64
    int knob = 1000;               // −1000 (locked, inverted ×2) … 0 (random) … +1000 (locked)
    bool extended = false;         // pattern-memory mode
    int pitchBits = 8;
    bool weighted = true;          // map through degree weights (else linear)
    int density = 8;               // 0..8: trigger when 3 gate bits < density
    uint64_t initial = 0;          // 0 = derive from seed
    uint64_t bitLocks = 0;         // bit k set: the bit entering at cycle position k never flips
};

struct EuclidConfig {
    int steps = 16, pulses = 5, rotation = 0;
    int accentPulses = 0, accentRotation = 0, accentBoost = 20;
    bool controlOnly = false;      // emit graph events only (e.g. mutation triggers)
    int pitchLen = 1;              // 1 = single fixed degree
    int degree = 0;
};

struct DroneConfig {
    // Chord: every tone of the current chord, voice-led; Bass: the harmony's pedal, or else its chord root.
    enum class Mode : uint8_t { Tonic, TonicFifth, Triad, Pedal, Chord, Bass } mode = Mode::TonicFifth;
    FixedVector<int16_t, kMaxChord> pedal;   // degrees for Pedal mode
    int retriggerBars = 0;                    // 0 = hold
    bool followHarmony = true;
};

struct TintMelodyConfig {
    // AscendAway … AscendToward are the four melodic modes described by Hillier and
    // implemented in Algo Pärt (mode1–mode4): a phrase of length n spans n scale steps
    // and includes the centre once (n + 1 notes). Expand / Toward / Ascend / Descend
    // are this engine's own conventions.
    enum class Mode : uint8_t { Expand, Ascend, Descend, Toward, Sequence,
                                AscendAway, DescendAway, DescendToward, AscendToward } mode = Mode::Expand;
    FixedVector<Mode, 8> modeCycle;           // if non-empty: one mode per phrase, cycling (overrides mode)
    int center = 0;                           // scale degree
    int direction = 1;
    bool alternate = true;                    // alternate direction each phrase (Expand / Toward only)
    bool returnToCenter = true;
    FixedVector<uint8_t, 64> phraseLengths;   // default 1,2,3,4,5,6,7
    FixedVector<int16_t, kMaxSteps> sequence; // for Sequence mode
    // Phrase articulation (first-class): when enabled the melody generates its own
    // rhythm layer — one step per note, a longer final note, a rest after each phrase,
    // and a defined treatment of a centre note shared by two adjacent phrases.
    enum class Boundary : uint8_t { Retrigger, Rest, Tie, Merge, Omit, Extend };
    struct Phrasing {
        bool enabled = false;
        Boundary boundary = Boundary::Retrigger;
        int finalSteps = 1;                   // length of each phrase's final note, in steps
        int restSteps = 0;                    // rest after each phrase, in steps
    } phrasing;
};

// --- Phase 2 -----------------------------------------------------------------

// Isorhythm: a talea (rhythm cycle) and a color (pitch cycle) of independent lengths.
// Either may come from another voice's layer, e.g. a Turing color over a Euclidean talea.
struct IsorhythmConfig {
    FixedVector<PitchStep, kMaxSteps> color;        // explicit color (degrees, notes, chords)
    int colorGenerate = 0;                          // > 0: generate a color of this length
    FixedVector<RhythmStep, kMaxSteps> talea;       // explicit talea: durations in steps, rests
    int euclidPulses = -1, euclidSteps = 0, euclidRotation = 0;   // talea from E(k, n)
    int colorRotation = 0, taleaRotation = 0;
    FixedVector<uint8_t, kMaxSteps> accents;        // independent accent cycle (1 = accent)
    bool accentsGraded = false;                     // accents hold velocities (1–127) instead of on/off
    std::string colorFrom, taleaFrom;               // follow another voice's pitch / rhythm layer
    int colorFromIndex = -1, taleaFromIndex = -1;   // resolved at prepare
};

// Pendulum: movement through the scale around a centre, with an amplitude envelope.
struct PendulumConfig {
    enum class Side : uint8_t { Both, Above, Below } side = Side::Both;
    enum class Envelope : uint8_t { Constant, Expand, Contract, Breathe, Damped } envelope = Envelope::Constant;
    int center = 0;                 // scale degree
    int amplitude = 3;              // initial amplitude, scale degrees
    int minAmp = 1, maxAmp = 7;
    int startDir = 1;               // +1 first moves up, −1 down
    int stride = 1;                 // degrees per step (2 skips a degree)
    int growth = 1;                 // degrees per swing (Expand / Contract / Breathe)
    int dampPermille = 800;         // Damped: amplitude × this per swing
    bool restart = true;            // on reaching its limit the envelope starts again
    int repeatExtremes = 0;         // extra repetitions of each turning note
    int holdCenter = 0;             // extra repetitions of the centre
    int centerEvery = 0;            // swings between centre changes (0 = fixed centre)
    int centerStep = 0;             // centre change per move, if no path
    FixedVector<int16_t, 16> centerPath;   // centres visited in turn
    bool physicalTiming = false;    // notes lengthen toward the turning points
    int slowest = 3;                // longest note (steps) with physicalTiming
    bool fullPeriod = true;         // envelope and centre motion count full periods (false: every return to the centre)
};

// Additive and subtractive processes on a phrase of elements (notes or rests).
struct AdditiveConfig {
    enum class Mode : uint8_t { Expand, Reveal, Extend, Fill } mode = Mode::Expand;
    enum class Order : uint8_t { Start, End, Center, List, Random, Probability } order = Order::Start;
    enum class Process : uint8_t { Add, Subtract, AddSubtract, SubtractAdd } process = Process::Add;
    bool loop = false;
    FixedVector<PitchStep, kMaxSteps> phrase;       // an element with no notes is a rest
    FixedVector<uint16_t, kMaxSteps> durations;     // steps per element (cycled; default 1)
    FixedVector<uint8_t, kMaxSteps> listOrder;      // for Order::List (element indices)
    FixedVector<uint16_t, 32> repeats;              // cycles per stage, cycled (default 2)
    int perStage = 1;
    int probPermille = 500;                         // Order::Probability
    int minimum = 1;                                // fewest elements present (Expand / Reveal)
    int maxRepeat = 3;                              // Extend: most repetitions of one element
    int fillOffset = 1;                             // Fill: copy the element this many places earlier
    bool subtractReverse = true;                    // remove in the reverse of the adding order
};

// Canon: imitation of a source voice.
struct CanonConfig {
    enum class Mode : uint8_t { Events, Pattern } mode = Mode::Events;
    enum class Inversion : uint8_t { None, Chromatic, Diatonic } inversion = Inversion::None;
    enum class Range : uint8_t { Keep, Fold, Rest } range = Range::Keep;
    std::string sourceId; int sourceIndex = -1;
    MusicalTime delay = 0;           // time offset (logical)
    int eventOffset = 0;             // Events: pitch of the source event this many events earlier
    int transpose = 0;               // semitones
    int interval = 0;                // scale steps (interval canon), applied before transpose
    int axis = 60;                   // inversion axis (MIDI note)
    bool retrograde = false;         // Pattern mode
    int64_t scaleNum = 1, scaleDen = 1;   // Pattern mode: rhythmic scaling (2/1 = augmentation)
    int probPermille = 1000;         // imitation probability (Events)
    FixedVector<uint8_t, 64> partial; // which source events are imitated (cycled; empty = all)
    bool followPerformed = false;    // Events: follow performed time instead of logical
    bool live = true;                // Pattern: refresh from the source at every cycle
};

// Phasing: a process on a voice's clock or play position.
// Chordal voice leading (spec §21).
struct ChordsConfig {
    VoicingSpec voicing;                            // ranges are filled in from the voice at load
    bool bassRangeGiven = false;
    bool ownShape = false;                          // a chord shape of its own on the harmony's root
    ChordShape shape = ChordShape::Triad;
    PitchClassSet custom;                           // a custom collection above the chord root (mask ≠ 0)
    int tensionPermille = 0;                        // chance of adding a seventh to a triad at each chord
    int retriggerBars = 0;                          // with a held chord: strike it again every n bars
    int nParts = 0;                                 // parts: each chord voice plays its own rhythm
    std::array<FixedVector<char, 64>, kMaxVoicing> parts;
    // Collection fit: the chance (per chord) that chord tones outside a pitch collection are moved to its
    // nearest members. 0 (default) leaves the harmony free to go beyond the melody's collection; 1 is strict.
    int fitPermille = 0;
    std::string fitVoiceId;                         // the collection: another voice's scale …
    int8_t fitVoice = -1;
    int16_t fitScale = -1;                          // … or a named scale on this voice's tonic (default: this voice's scale)
};

// Rule-weighted counterpoint (spec §20) against one or more source voices.
struct CounterpointConfig {
    enum class Rhythm : uint8_t { Against, Own } rhythm = Rhythm::Against;
    std::array<std::string, kMaxCpSources> sourceIds;
    std::array<int8_t, kMaxCpSources> sourceIndex{-1, -1, -1, -1};
    int nSources = 0;
    int ratio = 1;                   // Against: notes per source note (2: second species, passing tones)
    CpRules rules;                   // range filled in from the voice at load
    bool positionGiven = false;      // otherwise above or below by register
    bool chordTonesGiven = false;
    bool durationSource = true;      // Against, ratio 1: last as long as the source note (else own gate)
    bool followPerformed = true;     // Against: follow the source's played timing
    // Where the line opens on a perfect consonance: the first note of the piece only (default),
    // the first note of every cycle of the primary source (own rhythm: of its own rhythm), or nowhere.
    enum class Opening : uint8_t { Composition, Cycle, None } opening = Opening::Composition;
    int velocityPermille = 1000;     // Against: relative to the source's velocity
};

struct PhasingConfig {
    enum class Mode : uint8_t { None, Continuous, Discrete } mode = Mode::None;
    enum class After : uint8_t { Stabilize, Continue, Return, Cycle } after = After::Stabilize;
    int offsetSteps = 0;             // initial displacement (play positions)
    MusicalTime shift = 0;           // displacement per transition (voice time; 0 = one step)
    int direction = 1;               // +1 ahead, −1 behind
    MusicalTime transition = 0;      // Continuous: master time over which one shift accrues
    MusicalTime hold = 0;            // master time between transitions
    MusicalTime start = 0;           // master time of the first transition
    int transitions = 1;             // transitions per excursion (Continue ignores it)
    bool smooth = false;             // Continuous: ease into and out of the faster or slower tempo
    bool manual = false;             // directed live: nothing moves until asked (PhaseOp)
};

enum class RegisterPolicy : uint8_t { KeepPosition, Rest, ReflectPosition, OctaveFold };
enum class TintDuration : uint8_t { Source, OwnGate, UntilNext };
// Positions: a fixed position, or a cycling sequence of positions (Hillier's constant and
// alternating positions). Step: the stepwise process reconstructed for Summa by Cornelissen
// (Algo Pärt §4.2): move to a neighbouring triad note while staying at least in position p.
enum class TintProcess : uint8_t { Positions, Step };
// Unisons and octaves between M and T. Exclude (Hillier's convention, default): pitches of
// m's pitch class are not counted as positions. Rest: count them, but do not play a T-note
// that doubles m. Allow: count and play them.
enum class OctavePolicy : uint8_t { Exclude, Rest, Allow };
// What advances an alternating / sequenced position: sounding M-notes only (default), or
// every rhythmic event of the source, rests included.
enum class AltAdvance : uint8_t { Notes, Events };
struct TintConfig {
    std::string sourceId;
    int sourceIndex = -1;                          // resolved at load
    FixedVector<int8_t, 16> positions;             // e.g. {−1} or {+1, −1}
    bool allowUnison = false;                      // extension: counts m itself as rank ±1
    int octaveShift = 0;                           // octaves added after rank selection (−4..4)
    OctavePolicy octaves = OctavePolicy::Exclude;
    AltAdvance advance = AltAdvance::Notes;
    bool phraseReset = false;                      // restart the position sequence at each M phrase
    TintProcess process = TintProcess::Positions;
    RegisterPolicy registerPolicy = RegisterPolicy::KeepPosition;
    int triadTonic = -1;                           // −1 = scene tonic
    PitchClassSet triad = PitchClassSet::of({0, 4, 7});  // relative to triadTonic
    bool extended = false;                          // allow non-traditional triads/OctaveFold
    int followEvery = 1;
    TintDuration duration = TintDuration::Source;
    int velocityPermille = 800;
    bool followPerformed = true;                    // sound together with the source
    bool followChord = false;                       // extended: the T-collection is the current chord of the harmony
    bool randomOrder = false;                       // extended: each T-note takes a position at random from the list
};

// Humanisation (Phase 4): small deviations applied when a note is performed, never to the
// pitch logic. Followers by ear hear the deviated timing.
struct HumanizeConfig {
    MusicalTime timing = 0;          // largest timing deviation, either way (ticks; written in ms)
    int timingMs10 = 0;              // as written, in tenths of a millisecond (for saving)
    int driftPermille = 0;           // 0 = each note independent … 1000 = a slow random walk (rushing, dragging)
    int velocity = 0;                // largest velocity deviation, either way
    int gatePermille = 0;            // largest change of note length, as a fraction of it
    int scalePermille = 1000;        // overall amount (the Humanize parameter; Motion)
    bool enabled() const { return timing > 0 || velocity > 0 || gatePermille > 0; }
};
// MIDI echo (Phase 4): real repeated notes of another voice, each repeat quieter, optionally
// transposed within the scale and played with a probability. Echoes are marked as such, and
// other transformers ignore them.
// Coincidence (docs/INTERFERENCE.md): a note where two voices' onsets meet. It has no rhythm of its own; its
// rhythm is the points where its two sources coincide.
struct CoincideConfig {
    enum class Pitch : uint8_t { Root, Higher, Lower };
    std::array<std::string, 2> sourceIds;
    std::array<int, 2> sourceIndex{-1, -1};
    MusicalTime tolerance = 0;       // onsets this close (logical time) count as one meeting
    Pitch pitch = Pitch::Root;       // the chord's root, or the higher or lower of the two notes that met
    MusicalTime length = 0;          // 0: the voice's step × gate
    int velocityPermille = 1000;     // of the louder of the two
};

struct EchoConfig {
    std::string sourceId; int sourceIndex = -1;
    MusicalTime time = 0;            // between repeats (written as a note value, or in ms)
    int timeMs10 = 0;                // as written in ms (tenths), 0 if a note value
    int repeats = 3;                 // 1 … 16
    int feedbackPermille = 600;      // velocity of each repeat relative to the one before
    int transpose = 0;               // scale degrees per repeat
    int probPermille = 1000;         // chance of each repeat
    bool acceptEchoes = false;       // also echo the source's own echoes
    bool followPerformed = true;
};
// A live voice (Phase 5b): notes played on a MIDI input, published to the voice graph like any
// source's (so tintinnabuli, counterpoint, canons and echoes can answer a player), and optionally
// passed through to the voice's own port and channel.
struct LiveConfig {
    int8_t channel = -1;             // input channel 0–15, −1 any
    int8_t port = -1;                // input port, −1 any
    int low = 0, high = 127;         // only notes in this range (a keyboard split)
    bool thru = true;                // sound the played notes on the voice's own output
    enum class Quantize : uint8_t { None, Scale, Chord } quantize = Quantize::None;   // pull each note to the harmony
    int velocity = -1;               // −1 as played, else fixed
    int transpose = 0;               // semitones
};
// Delay awareness: how a voice listens to the echoes predicted for an external delay.
struct DelayAwareConfig {
    int densityPermille = 0;         // fewer notes where predicted echo energy is high (0 … 1000)
    bool pitch = false;              // move off pitches that clash with echoes left over from an earlier harmony
};

// Ratchets: a trigger repeated quickly within its own duration.
enum class RatchetSpacing : uint8_t { Even, Accelerando, Ritardando };
struct RatchetConfig {
    Prob prob = 0;                   // chance that a trigger is ratcheted (written ratchets always are)
    int minCount = 2, maxCount = 3;  // repeats of a generated ratchet (2..8)
    int rampPermille = 0;            // velocity of the last repeat relative to the first (−1000 … +1000)
    RatchetSpacing spacing = RatchetSpacing::Even;
};

// A take: notes as they sounded, at the engine's full time resolution (performed onsets and lengths,
// ornaments and humanisation included). `on` is from the take's start, or a master time while heard.
// Markov chains (docs/MARKOV.md): learned from written phrases, a MIDI file, or another voice as it plays.
struct MarkovConfig {
    int order = 2;                         // pitch: 1 or 2 notes of context
    int rhythmOrder = 1;                   // rhythm: 1 or 2 lengths of context
    int length = 16;                       // events kept in the pattern (what loops when change < 1)
    int changePermille = 1000;             // chance each event is drawn afresh (0: the pattern loops, as a locked Turing Machine)
    int noveltyPermille = 0;               // chance a note is chosen by the voice's own weights instead of the chain
    FixedVector<MarkovEvent, kMarkovCorpus> corpus;   // written phrases and MIDI-file material, learned at the start
    std::string learnFromId;               // another voice to learn from as it plays (a live voice: what is played)
    int8_t learnFrom = -1;
    bool listen = true;                    // with a source: learning from the start (live: markovListen)
    bool hasModel = false;                 // a model as saved (what it had learned): taken as it is, instead of the corpus
    MarkovModel model;
};

// Cellular automata (docs/CELLULAR.md). Elementary: a row of cells, one per step; a live cell plays,
// and its neighbourhood (left, self, right: 0–7) picks the degree. Life: a grid, steps across and pitch
// rows up; each live cell in a column sounds its row's degree. A generation passes every `every` cycles.
constexpr int kMaxCellRows = 16;
struct CellularConfig {
    enum class Kind : uint8_t { Elementary, Life } kind = Kind::Elementary;
    int rule = 90;                          // elementary: Wolfram's rule number, 0–255
    uint16_t birth = 1u << 3;               // life: neighbour counts that bring a cell to life (B3) …
    uint16_t survive = (1u << 2) | (1u << 3);   // … and that keep one alive (S23)
    int width = 16;                         // cells across = steps (1–64)
    int rows = 8;                           // life: pitch rows (1–16)
    enum class Start : uint8_t { Centre, Random, Written } start = Start::Centre;
    int densityPermille = 350;              // a random start: the share of cells alive
    std::array<uint64_t, kMaxCellRows> written{};   // a written start, one bit per cell (row 0 the lowest)
    bool wrap = true;                       // the edges join (else cells beyond them are dead)
    int every = 1;                          // cycles per generation
    FixedVector<int16_t, kMaxCellRows> degrees;   // elementary: degree per neighbourhood 0–7; life: per row (default: thirds up)
    int maxNotes = 3;                       // life: notes sounding at once in a column (the lowest rows first)
    bool reseed = true;                     // a generation that dies out or repeats an earlier one starts afresh (random)
};

struct TakeNote { MusicalTime on = 0, len = -1; uint32_t token = 0; uint8_t pitch = 0, vel = 0; };
constexpr int kMaxTake = 256;

struct VoiceConfig {
    std::string id, name;
    VoiceUuid uuid = 0;
    EngineType engine = EngineType::Steps;
    uint8_t port = 0, channel = 0;                  // channel 0..15
    MusicalTime stepLen = noteValue(1, 16);
    int64_t rateNum = 1, rateDen = 1;
    int registerBase = 48;                          // tonic placed nearest this note
    int tonicOverride = -1;
    std::string scaleOverride;
    DegreeWeights weights{};
    MelodicConstraints constraints;
    // Harmonic Gravity as written for this voice: −1 the scene's; anchor −1 the scene's (else as
    // MelodicConstraints::anchor), pull −1 the scene's.
    int gravityOwn = -1;
    // Contextual chromaticism (docs/SATIE.md): ornaments over what the voice plays; never written into its patterns.
    OrnamentConfig orn;
    int chromaticPermille = 0;                      // runtime: the chromaticism in force (own, else the scene's; modulated)
    int8_t gravityAnchor = -1, gravityAnchorPc = -1;
    int gravityPull = -1;
    int gravityStable = -1;           // the voice's own stable extensions (a mask), −1 the scene's
    RemapPolicy remap = RemapPolicy::Auto;
    int velLow = 70, velHigh = 100;
    int gatePermille = 500, gateVariation = 0;
    int swingPermille = 500;
    MusicalTime microOffset = 0;                    // ≥ 0
    bool mono = true;
    bool muted = false;
    bool steady = false;                            // a pulse kept exactly (docs/PULSE.md): see the strictness guard
    MutationConfig mutation;
    ExplicitLayers explicitLayers;
    StepsConfig steps;
    TuringConfig turing;
    EuclidConfig euclid;
    DroneConfig drone;
    TintMelodyConfig melody;
    TintConfig tint;
    IsorhythmConfig iso;
    PendulumConfig pend;
    AdditiveConfig add;
    MotifConfig motif;
    MarkovConfig markov;
    CellularConfig cell;
    CanonConfig canon;
    PhasingConfig phasing;
    ChordsConfig chords;
    CounterpointConfig cp;
    EchoConfig echo;
    CoincideConfig coincide;
    LiveConfig live;
    DelayAwareConfig aware;
    HumanizeConfig human;
    RatchetConfig ratchet;
    // Performance controls (Phase 4): neutral unless written or modulated.
    int densityPermille = 1000;                     // scales every trigger's probability
    int velOffset = 0;                              // added to every velocity
    int gateScale = 1000;                           // scales every note length
    int noteGate = 0;                               // 0: as written; else the share of each note's value that sounds,
                                                    // per mille (50 … 1500; past 1000 the notes overlap), whatever its written gate
    int octave = 0;                                 // moves what sounds by octaves
    int8_t chordFollow = -1;                        // as written: ChordFollow (−1 the scene's default)
    int8_t followMode = 0;                          // resolved at load (and changed live): 0 key, 1 root, 2 tones, 3 fixed
    RemapPolicy remapWritten = RemapPolicy::Auto;   // the remap policy as written, before following is resolved
    std::string streamId;                           // random-stream identity (copies share it)
    uint64_t sourceHash = 0;                        // the voice as written (a transition keeps an unchanged voice playing)
    FixedVector<NoteException, 32> exceptions;
};

// A voice that only derives notes from other voices' events (no rhythm of its own).
inline bool isTransformer(const VoiceConfig& c) {
    return c.engine == EngineType::Tintinnabuli || c.engine == EngineType::Echo || c.engine == EngineType::Live ||
           c.engine == EngineType::Coincide || (c.engine == EngineType::Canon && c.canon.mode == CanonConfig::Mode::Events) ||
           (c.engine == EngineType::Counterpoint && c.cp.rhythm == CounterpointConfig::Rhythm::Against);
}

// "No T-pitch": the pitch-class set is empty, or no previous note in a process.
constexpr int kNoTPitch = -100000;

struct TuringFlip { int64_t step; int bit; };

// The unmodulated values of the parameters modulation reaches (set at start and by live commands).
struct ModBase {
    int density = 1000, velOffset = 0, gateScale = 1000, swing = 500, human = 1000;
    int knob = 1000, pulses = 0, octave = 0, strictness = 0, choice = 0, aware = 0, echoFeedback = 0;
    Prob ratchet = 0, mutation = 0;
    int develop = 600, silence = 1000;
    int ornRate = 0, ornRes = 0, resolution = 0, phrase = 0, chordTension = 0;
};

// A scheduled note of a delayed canon (logical onset, performed on/off, pitch, velocity, lineage).
struct VoiceEventLite {
    MusicalTime time = 0, on = 0, off = 0;
    int16_t pitch = 0;
    uint8_t velocity = 0, lineage = 0;
    bool operator==(const VoiceEventLite&) const = default;
};

// Runtime state of one voice. Everything needed for exact continuation.
struct Voice {
    VoiceConfig cfg;
    int index = 0, topo = 0;
    VoiceClock clock;
    PatternMemory mem;
    HarmonicContext ctx;

    // play state
    int rpos = 0, ppos = 0, vpos = 0, apos = 0, prpos = 0;
    int64_t stepIndex = 0;                 // rhythm steps taken
    MusicalTime nextVoiceTime = 0;         // voice-time of next rhythm step
    MusicalTime lastStepMaster = -1;
    MusicalTime cycleStart = -1, cycleStartBefore = -1;   // when its pattern last began (master time), and the time before
    int64_t cycles = 0;
    int mutationsThisCycle = 0;
    int pendingMutations = 0;              // requested by graph / commands
    bool cycleWrapped = false;
    int prevPitch = -1, prevDir = 0, stepsSinceTonic = 0;

    // random streams (each with a stable identity)
    Rng rGen, rMutWhen, rMutWhat, rProb, rTuring;

    // Turing Machine
    uint64_t reg = 0, regInitial = 0;
    RingBuffer<TuringFlip, 64> flips;

    // Euclidean pending change (applied at cycle boundary)
    int pendingPulses = -1, pendingSteps = -1;

    // Tintinnabuli melody: phrase starts by pitch-layer index (derived from config)
    std::bitset<kMaxSteps> phraseStart;

    // Tintinnabuli transformer
    uint32_t tintCount = 0, tintPosIdx = 0;
    int tintPrev = kNoTPitch;
    int heldSrc = -1;                      // the source pitch the held note answers (live sources release it)
    uint32_t eventCount = 0;               // note events produced (for note-specific exceptions)

    // Pendulum
    int pendPos = 0, pendDir = 1, pendHold = 0, pendCenter = 0, pendCenterIdx = 0, pendBreathe = 1;
    int32_t pendAmpPermille = 0;
    uint32_t pendSwings = 0;
    bool pendStarted = false;

    // Additive
    FixedVector<uint8_t, kMaxSteps> addCount;      // per element: 0 absent, 1 present, >1 repeated
    FixedVector<uint8_t, kMaxSteps> addOrder;      // derived at prepare
    uint32_t addStage = 0, addRepeat = 0;
    uint8_t addPhase = 0;                          // 0 first direction, 1 second direction, 2 finished

    // Motif (Satie addendum): the motif as first stated, as it stands now, and the phrase playing
    Rng rMotif;
    FixedVector<MotifSeq, kMaxMotifs> motifOrig, motifCur;   // per motif (A, B, …): as first stated, as it stands
    MotifSeq motifPhraseSeq, motifVariant;         // the phrase playing; the development shared by a run of varied statements
    uint32_t motifPhrase = 0;                      // phrases stated
    int motifAway = 0;                             // phrases since one ended on the Gravity anchor
    int8_t motifSlot = 0;                          // the motif the phrase playing states
    std::array<uint32_t, static_cast<std::size_t>(OrnKind::Count)> ornCount{};   // ornaments sounded, by function (a report, not saved)
    uint32_t ornUnresolved = 0;                    // of those, left unresolved (a report, not saved)
    std::array<WrittenOrn, kMaxSteps> ornHeard{};  // per pitch step: the ornament (or none) last heard there, ready to commit
    int8_t motifLastOp = -1;                       // the development of the phrase playing (−1 the motif as it stands)
    // Takes: what the voice sounded lately; a captured take, looped in place of the voice while it plays
    RingBuffer<TakeNote, kMaxTake> heard;
    FixedVector<TakeNote, kMaxTake> take;
    MusicalTime takePeriod = 0, takeStart = 0;
    uint32_t takeCycle = 0;
    uint16_t takeNext = 0;
    bool takePlaying = false, takeEmit = false;
    int8_t motifMode = -1, motifVariantMode = -1;  // modal reinterpretation (index into motif.modes) of the phrase playing, and of the variant
    FixedVector<int8_t, kMaxMotif> motifHarm, motifVariantHarm;   // reharmonization: per note, the chord root below it (0, −2, −4 degrees); empty as written
    bool motifReturn = false;                      // return to the original at the next phrase (live)

    // Markov: the model, the generation's history, and listening to a source
    MarkovModel mk;
    MarkovHist mkGen, mkHear;
    Rng rMarkov;
    MusicalTime mkSeen = -1;                       // the latest source onset taken in
    TakeNote mkPend{};                             // the source note waiting for its successor (len −2: none)
    int8_t mkShift = 0;                            // octaves added to what is heard, set by the first note, so it lands in this voice's register
    bool mkShiftSet = false;
    bool mkListening = false;
    uint32_t mkTrained = 0;                        // what the model had learned when the scene's material was taught

    // Cellular automaton: the current generation (one bit per cell) and its recent history
    std::array<uint64_t, kMaxCellRows> caRows{};   // elementary: row 0; life: one row per pitch row
    RingBuffer<uint64_t, 16> caSeen;               // hashes of recent generations (to notice a cycle)
    uint32_t caGen = 0, caReseeds = 0;
    Rng rCell;

    // Canon (Events mode)
    FixedVector<VoiceEventLite, 256> canonPending; // sorted by onset
    RingBuffer<int16_t, 64> canonHistory;          // recent source pitches (event offset)
    uint32_t canonCount = 0;

    // Coincidence: each source's latest onset (logical time), its pitches, loudness and performed time, and
    // whether it has already met the other
    std::array<MusicalTime, 2> coAt{kNever, kNever}, coPerf{0, 0};
    std::array<int16_t, 2> coHi{0, 0}, coLo{0, 0};
    std::array<uint8_t, 2> coVel{0, 0}, coLineage{0, 0};
    std::array<bool, 2> coUsed{true, true};

    // Chords / chord drones
    FixedVector<int, kMaxVoicing> chordPrev;       // the current voicing, bottom to top
    uint32_t chordStep = 0;                        // parts: step counter

    // Counterpoint
    CpState cp;
    std::array<int16_t, kMaxCpSources> cpSrc{-1, -1, -1, -1};   // the sources' current pitches (−1 silent)
    Rng rChoice;

    // Performance (Phase 4)
    Rng rHuman, rRatchet, rFill;
    // Ornaments (Satie addendum)
    Rng rOrn;
    Rng rFit;                                      // chords: collection fit, per chord
    int ornPrev = -1;                              // the last pitch that sounded (an ornament's included)
    int32_t ornEpoch = -1;                         // the harmony at that note
    MusicalTime ornTargetAt = kNever;              // a planned resolution: the next note sounds this pitch at this step
    int ornTargetPitch = -1;
    int32_t humanWalk = 0;                         // drift: the walk's position, −1000 … 1000

    // Modulation (Phase 4)
    ModBase mb;
    uint32_t modMask = 0;                          // parameters with at least one route (bit per ParamId)
    int64_t modBar = INT64_MIN;                    // the bar last evaluated (Bar parameters)

    // Live input (Phase 5b): notes held from the input, with what they sound as
    struct LiveNote { uint8_t in, out; uint32_t token; bool operator==(const LiveNote&) const = default; };
    FixedVector<LiveNote, 32> liveHeld;

    // Scene transition (Phase 5c)
    int8_t txFade = 0;                             // −1 fading out, +1 fading in, 0 neither
    bool txLerp = false;                           // performance values move from txA to txB
    bool txSwitch = false;                         // takes the target scene's pattern at its next cycle
    ModBase txA, txB;

    // Phasing
    MusicalTime phaseNext = kNever;                // master time of the next phasing boundary
    int32_t phaseDone = 0;                         // transitions completed in this excursion
    uint8_t phaseStage = 0;                        // 0 holding, 1 in transition
    int8_t phaseDir = 1;                           // current direction (+1 / −1)
    uint8_t phaseSeg = 0;                          // smooth transition: current segment
    MusicalTime phaseT0 = 0;                       // smooth transition: start time
    VoiceClock phaseRef;                           // the clock as it would run unphased: the offset is measured against it
    int32_t phaseSkips = 0;                        // whole steps skipped (+) or played again (−) by discrete phasing
    bool phaseAuto = false;                        // transitions follow one another by themselves
    bool phaseReturn = false;                      // a glide back into alignment (or to a chosen offset) is under way
    double phaseGoal = 0;                          // where that glide goes, in steps ahead
    int heldPitch = -1;                    // UntilNext / Drone single held note bookkeeping
    uint32_t heldToken = 0;

    // Variation (docs/VARIATION.md): the musician's history, slots and a request waiting for its moment
    VarState var;

    // Drone
    FixedVector<int8_t, kMaxChord> droneHeld;
    FixedVector<uint32_t, kMaxChord> droneTokens;
    int32_t droneEpoch = 0;

    MusicalTime nextMasterTime() const {
        return nextVoiceTime == kNever ? kNever : clock.masterTimeOf(nextVoiceTime);
    }
};

// --- engine functions (engines.cpp) ---------------------------------------
void euclidPattern(int pulses, int steps, int rotation, FixedVector<uint8_t, kMaxSteps>& out);
// Tintinnabuli rank selection: the |position|-th pitch of the (absolute) pitch-class set
// strictly above (+) or below (−) m; with allowUnison, m itself counts as rank ±1.
// The result is a signed integer and may lie outside MIDI 0..127; it is validated only
// at emission. Returns kNoTPitch only if the set is empty.
int tintinnabuliRank(int m, PitchClassSet triadAbsolute, int position, bool allowUnison,
                     bool excludeOctaves = false);
// Convenience: tintinnabuliRank restricted to MIDI 0..127 (−1 outside).
int tintinnabuliPitch(int m, PitchClassSet triadAbsolute, int position, bool allowUnison);

// The complete emission rule of one T-note, in order:
//   1. rank selection (signed; octaves of m skipped under Exclude)   2. + 12·octaveShift
//   3. octave-equivalence rest (OctavePolicy::Rest)
//   4. register policy for the voice range   5. validation against MIDI 0..127.
struct TintRule {
    PitchClassSet triad;               // absolute pitch classes
    int position = -1;
    bool allowUnison = false;
    int octaveShift = 0;
    OctavePolicy octaves = OctavePolicy::Exclude;
    RegisterPolicy policy = RegisterPolicy::KeepPosition;
    int low = 0, high = 127;
    bool extended = false;
};
int tintinnabuliEmit(int m, const TintRule& r);      // −1 = rest
// Steps 2–5 for a logical T-pitch already chosen (by the Step process).
int tintinnabuliEmitLogical(int m, int logicalT, const TintRule& r);
// Step process (p = r.position): returns the next logical T-pitch, given the previous one
// (kNoTPitch at the start, where it returns T_p(m)).
int tintinnabuliStep(int m, int prevT, PitchClassSet triad, int position);

void seedVoiceStreams(Voice& v, uint64_t sceneSeed);
void generatePattern(Voice& v, MusicalTime barLen);       // establishes pattern memory
void turingClock(Voice& v);                                // authentic: shift and write layers
void turingRotate(Voice& v, int steps);                    // rotate the register (shifts the loop's start)
void turingInvert(Voice& v);                               // invert every bit
bool mutateVoice(Voice& v);                                // one mutation event; true if changed
bool undoVoice(Voice& v);
void restoreVoiceOriginal(Voice& v);
// Phase 2
void pendulumClock(Voice& v);                              // next pendulum note → layers
void additiveRebuild(Voice& v);                            // stage counts → layers
void additiveAdvance(Voice& v);                            // next stage
void motifAdvance(Voice& v);                               // the next phrase: the motif, or one development of it
void markovTrain(Voice& v);                                // the written / file material → the model; histories reset
void markovClock(Voice& v);                                // the event at this step: drawn afresh (by chance) or kept
// The same written material to learn from (both Markov voices, taught the same phrases): what one learned
// beyond it, by listening, may be carried to the other.
bool markovSameMaterial(const VoiceConfig& a, const VoiceConfig& b);
// A model learned beyond the material (`trained` events of it written), taken into a voice taught the same
// material: it goes on from what it heard, and its line is drawn again from what it knows.
void markovAdopt(Voice& v, const MarkovModel& m, uint32_t trained);
// Takes in a source voice's notes with onsets in [from, upTo): each note's pitch (top note of a chord),
// length and the rest after it, measured in this voice's steps. With `live`, continues from where it left off.
void markovHear(Voice& v, const Voice& src, MusicalTime from, MusicalTime upTo, bool live);
void cellularStart(Voice& v, Pattern& p);                   // the first generation (written, centre or random) → p
void cellularAdvance(Voice& v);
// Record into pattern memory: the notes with onsets in [w0, w1) become the voice's pattern on its own step grid
// (onsets → triggers, lengths → ties and gates, same-step notes → chords, pitches → degrees with alterations).
// The pattern before is kept as a snapshot (recall brings it back). Play positions restart. False if no notes.
bool recordPatternWindow(Voice& v, const FixedVector<TakeNote, kMaxTake>& notes, MusicalTime w0, MusicalTime w1);                            // the next generation → the layers
bool skipStepSilently(Voice& v);                           // advance play positions by one rhythm step
bool rewindStep(Voice& v);                                 // move play positions back one rhythm step
int diatonicShift(int midi, int steps, const HarmonicContext& ctx, int registerBase);
int diatonicMirror(int midi, int axis, const HarmonicContext& ctx, int registerBase);
int canonPitch(int midi, const CanonConfig& c, const HarmonicContext& ctx, int registerBase);

} // namespace genseq
