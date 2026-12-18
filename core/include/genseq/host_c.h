/* genseq — the engine for a real-time host: a plain C API (docs/APPLE.md).
 *
 * The host owns one engine and turns host time (nanoseconds on a monotonic clock, such as
 * mach_absolute_time converted, or CLOCK_MONOTONIC) into musical time. A real-time thread calls
 * gs_host_process() every few milliseconds; each call renders up to `lookahead` ahead and hands the
 * MIDI to a sink with the host time each message is due. Interface threads send commands, MIDI
 * input arrives from the MIDI thread, and the interface reads snapshots: none of these block the
 * real-time thread, which never allocates.
 *
 * Threads: one real-time thread (process), one interface thread (load, play, stop, tempo, commands,
 * snapshot), one MIDI input thread (midi_in). Load only while stopped. */
#ifndef GENSEQ_HOST_C_H
#define GENSEQ_HOST_C_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GS_MAX_VOICES 16
#define GS_MACROS 9
/* A voice on this output port plays what the musician plays (a Live voice monitoring a keyboard): the app decides
 * whether it is heard on the device, sent out, or not at all (docs/DIRECTION.md §5.1). */
#define GS_MONITOR_PORT 7

typedef struct gs_host gs_host;

/* One MIDI message, due at host_ns (already past if `late`). */
typedef struct {
    uint64_t host_ns;
    uint8_t port, len, late;
    uint8_t bytes[3];
} gs_midi;
typedef void (*gs_sink)(void* ctx, const gs_midi* events, int count);

typedef struct {
    int64_t step;                /* rhythm steps taken */
    uint64_t notes[2];           /* the pitches sounding now (bit n: MIDI note n) */
    uint8_t muted;
    uint8_t channel;             /* 1 … 16 */
    uint8_t engine;              /* gs_engine_name(engine): "steps", "turing", "markov" … */
    uint8_t take;                /* 0 none, 1 kept, 2 playing in the voice's place */
    uint8_t locks;               /* pattern layers locked against mutation: bit 0 pitch, 1 rhythm, 2 velocity */
    int8_t follow;               /* how it follows the harmony: 0 key, 1 root, 2 tones, 3 fixed */
    uint8_t motif_locked, markov_listening;
    uint8_t euclid_pulses, euclid_steps;
    int16_t turing_knob;         /* −1000 … 1000 */
    uint16_t undo;               /* pattern changes that can be undone */
    int16_t density, octave, velocity, length, swing;   /* as gs_host_voice_set sets them */
    int16_t gate;                /* 0 as written, else per mille of each note's value that sounds (gs_host_voice_set 6) */
    uint8_t varies;              /* 1: the voice takes variations (gs_host_voice_vary) */
    uint8_t var_undo, var_redo;  /* variations that can be undone, redone */
    uint8_t var_pending;         /* 1: a variation (or recall) waits for its moment */
    uint8_t var_slots;           /* bit n: slot n holds a pattern */
    uint8_t var_frozen;          /* 1: the voice's own evolution is frozen */
    uint8_t var_differs;         /* 1: what plays is not the reference (Keep would make it so) */
    uint8_t var_lanes;           /* the lanes a variation may change (bits as gs_host_voice_vary's targets) */
    uint32_t var_serial;         /* variations asked for (each has its own random stream) */
    double var_at;               /* when the waiting variation lands, in beats; −1 none, −2 at the voice's next cycle */
    double phase_offset;         /* a phasing voice: how far from alignment, in its steps (+ ahead) */
    uint8_t phase_state;         /* 0 still, 1 moving (one step asked for), 2 moving by itself, 3 gliding back */
    uint8_t phase_mode;          /* 0 none, 1 continuous, 2 discrete */
    int8_t phase_direction;      /* +1 ahead, −1 behind */
    double phase_transition, phase_hold;   /* beats */
    uint32_t cycles;             /* times the voice's pattern has come round */
    int32_t cycle_pos, cycle_len;   /* where in its pattern it is, and the pattern's length, in rhythm steps */
    int16_t register_base;       /* the MIDI note its tonic is placed nearest */
    double cycle_start;          /* beats: where its pattern last began, at or before now (−1: not known) */
    double cycle_beats;          /* the pattern's written length in beats */
    double phase_goal;           /* phase_state 3: where the glide goes, in steps ahead (0: unison) */
    uint32_t markov_heard;       /* a Markov voice: events learned by listening, beyond its written material */
    uint32_t motif_phrases;      /* a motif voice: phrases stated */
    uint8_t motif_moved;         /* a motif voice: what it has become differs from the motif as written */
} gs_voice_state;

/* A note starting or ending, as it sounds: for drawing what the voices play. */
typedef struct {
    double beats;                /* musical time in quarter notes from the start */
    uint32_t seq;                /* 1, 2, 3 … since the host was created */
    int8_t voice;
    uint8_t note, on, pad_;
} gs_note_event;
#define GS_NOTE_LOG 256

typedef struct {
    uint64_t serial;             /* increments with every snapshot */
    uint8_t playing;
    double bpm;
    int beats_per_bar;           /* the meter's count … */
    int beat_unit;               /* … of quarters (4) or eighths (8) */
    int64_t bar;                 /* from 0 */
    double beat;                 /* within the bar, from 0 */
    int tonic, scale;            /* pitch class; index into the scale library */
    uint16_t chord_pcs;          /* the chord's pitch classes (bit n: pitch class n) */
    int chord_root;              /* pitch class, −1 none */
    int16_t macros[GS_MACROS];   /* 0 … 1000: where the hand, the automation or the form set each macro */
    int16_t macros_live[GS_MACROS];            /* 0 … 1000: with its modulator, as the music hears it now */
    uint8_t lfo_shape[GS_MACROS];              /* each macro's modulator: 0 sine, 1 triangle, 2 ramp up, 3 ramp down, 4 square, 5 random, 6 smooth */
    int16_t lfo_depth[GS_MACROS];              /* −1000 … 1000; 0: off */
    double lfo_beats[GS_MACROS];               /* period in quarter notes; 0: off */
    int form_section, form_bar, form_passes;   /* section −1: no form */
    uint8_t form_ended;
    uint8_t auto_state[GS_MACROS];             /* 0 empty, 1 armed, 2 recording, 3 playing, 4 stopped */
    uint16_t auto_pos[GS_MACROS];              /* position in the lane, permille */
    uint16_t auto_held;                        /* bit k: a hand holds macro k */
    int voice_count;
    gs_voice_state voices[GS_MAX_VOICES];
    uint32_t late_events;        /* messages that were due before they were rendered (since play) */
    uint16_t auto_lo[GS_MACROS], auto_hi[GS_MACROS];   /* each lane's range, permille (both 0: empty) */
    int16_t form_target[GS_MACROS];            /* where the form is taking each macro, permille; −1: it is not */
    int16_t gravity, chromaticism;             /* the scene's, live; gravity −1: off */
    int16_t harmony_tension, harmony_rate;     /* tension −1: as written; rate permille (1000: as written) */
    int16_t tension_budget;                    /* −1: none */
    double position_beats;                     /* now, in quarter notes from the start */
    uint32_t note_log_end;                     /* events logged so far: the last is note_log[(end − 1) % GS_NOTE_LOG] */
    gs_note_event note_log[GS_NOTE_LOG];
    int scene_tonic, scene_scale;              /* the key the scene is written in */
    uint8_t harmony_hold;                      /* the chord is held until resumed */
    uint8_t harmony_moves;                     /* the scene has a harmonic timeline (chords change by themselves) */
    uint32_t scene_generation;                 /* moves on when a scene loaded or changed is the one playing */
    uint8_t recording;                         /* 0 off, 1 waiting for the bar line (or play), 2 recording, 3 full */
    uint32_t recorded;                         /* events recorded so far */
    uint8_t clock_following;                   /* 1: the tempo is the MIDI clock's coming in */
} gs_snapshot;

gs_host* gs_host_create(void);
void gs_host_destroy(gs_host* h);

/* Scenes (interface thread, transport stopped). Return 1 on success; on failure `err` explains. */
int gs_host_load_json(gs_host* h, const char* json, char* err, int err_len);
/* The same piece written again (stopped): as gs_host_load_json, but each Markov voice taught the same material as
 * one of the same id in the scene before keeps what that one learned by listening. */
int gs_host_reload_json(gs_host* h, const char* json, char* err, int err_len);
/* An edited scene in place of the one playing, without stopping: at the next bar line. Voices written as
 * before play straight on; the form stays in its section (form_section −1) or goes to one. Another number of
 * beats per bar starts the scene afresh at that bar line instead, at the tempo playing, with the hand's
 * macros and controls kept. Stopped: a load. 0 with `err` if refused (the last change still arriving). */
/* MIDI clock out: 24 clocks a quarter note, Start on play and Stop on stop, on every port, in time with the
 * notes as heard. Off by default. */
void gs_host_clock_out(gs_host* h, int on);
/* Following MIDI clock in, from every source: Start and Continue play from the start at the next clock, Stop
 * stops, and the tempo and beat follow the clocks. The tempo set returns when the clock stops coming. Off by default. */
void gs_host_clock_in(gs_host* h, int on);

/* Recording what is played, as a Standard MIDI File. On: from the next bar line (or from play), every message
 * sent, with tempo and meter. Off: stops; the recording is kept until the next one starts. */
int gs_host_record(gs_host* h, int on);
/* The recording as a type 1 MIDI file: a conductor track (tempo, meter) and a track per voice, named. Notes
 * still sounding end at the last event. NULL if nothing was recorded. Free with gs_free. */
unsigned char* gs_host_record_smf(gs_host* h, int* length);

int gs_host_change_json(gs_host* h, const char* json, int form_section, char* err, int len);
/* The same, as a transition over `bars` bars from the next bar line (0: at once). Another meter is a cut. */
int gs_host_change_json_over(gs_host* h, const char* json, int form_section, int bars, char* err, int len);
/* An edit of the scene playing (as change_json with form_section -1, at the next bar line), in which the written
   chords go on from the chord they are at rather than from their first: for a chord edited while it plays
   (docs/SECTION_HARMONY.md, D3). A section with chords of its own is a change_json: it begins at its first. */
int gs_host_edit_json(gs_host* h, const char* json, char* err, int len);
int gs_host_load_file(gs_host* h, const char* path, char* err, int err_len);
const char* gs_host_scene_name(const gs_host* h);
int gs_host_voice_count(const gs_host* h);
const char* gs_host_voice_name(const gs_host* h, int voice);
const char* gs_host_voice_id(const gs_host* h, int voice);
const char* gs_macro_name(int macro);
const char* gs_scale_name(int scale);                       /* the display name of a scale index ("" if none) */
int gs_scale_count(void);
const char* gs_scale_key(int scale);   /* its name in scene files: "natural-minor" */
uint16_t gs_scale_pcs(int scale);   /* its pitch classes above the tonic (bit n: n semitones) */
int gs_scale_phrase_frame(int scale);  /* the seven-note mode phrases are read in, in this scale (pitch.hpp) */
int gs_scale_phrase_degree(int scale, int degree);  /* a phrase's degree as the scale's degree it plays at */
int gs_scale_canonical(int scale);  /* an alias's scale (aeolian → natural minor), else the scale itself */
int gs_scale_category(int scale);   /* 0 traditional, 1 diatonic modes, 2 melodic minor, 3 harmonic minor, 4 pentatonic, 5 symmetric, 6 Messiaen, 7 custom; −1: an alias, not for a picker */
int gs_host_form_section_count(const gs_host* h);             /* 0: the scene has no form */
const char* gs_host_form_section_name(const gs_host* h, int section);
int gs_host_form_section_bars(const gs_host* h, int section);

/* Transport and tempo (interface thread); the real-time thread acts on its next call. */
void gs_host_play(gs_host* h);
void gs_host_stop(gs_host* h);
void gs_host_set_tempo(gs_host* h, double bpm);
void gs_host_set_lookahead_ms(gs_host* h, double ms);   /* 2 … 100, default 15 */

/* The real-time thread. */
void gs_host_process(gs_host* h, uint64_t now_ns, gs_sink sink, void* ctx);

/* A plug-in's render block (AUv3): its host's sample clock and transport drive the music instead of host time
 * and a lookahead. Each call renders exactly the block; the events' host_ns is their sample offset within it
 * (0 … frames − 1). With a beat from the host (has_beat), its transport plays and stops, its tempo is the tempo,
 * and the music's time is the host's beat: from wherever the host starts (or jumps, or loops to), the music is
 * what the song has there, played through in silence to it. Without one, gs_host_play, gs_host_stop and the tempo set
 * work as usual on the sample clock. Do not mix with gs_host_process on the same host. */
typedef struct {
    int64_t sample_time;         /* the block's first sample, on the host's sample clock */
    double sample_rate;
    uint32_t frames;
    uint8_t has_beat, playing;   /* the host's transport, if it has one */
    double beat;                 /* the host's position at the block's first sample, in quarter notes */
    double bpm;                  /* the host's tempo */
} gs_block;
void gs_host_process_block(gs_host* h, const gs_block* b, gs_sink sink, void* ctx);

/* A beat shared with other apps on gs_host_process's own clock (Ableton Link, in the app). gs_host_process_follow is
 * gs_host_process led by `f`, as a plug-in's block is led by its host's beat: f->playing plays and stops (before beat 0
 * the music waits for it; after it, the music is played through in silence to where the beat is), the tempo is f->bpm,
 * the music's beat follows f->beat, and a beat that moves from the music's by more than an eighth of a beat starts it
 * again from there. gs_host_play, gs_host_stop and gs_host_set_tempo are overridden while it leads. With f NULL it is
 * gs_host_process: the beat no longer leads, and the music goes on as it was, at the tempo it had, without a jump. */
typedef struct {
    uint64_t ns;                 /* a time on the process clock (usually now_ns) */
    double beat;                 /* the music's beat at `ns` (quarter notes from its start; < 0: its start is coming) */
    double bpm;                  /* the shared tempo, 10 … 400 */
    uint8_t playing;
} gs_follow;
void gs_host_process_follow(gs_host* h, uint64_t now_ns, const gs_follow* f, gs_sink sink, void* ctx);
/* The real-time thread, between calls: the music's beat at `ns` as gs_follow counts it, or NaN when it is not playing. */
double gs_host_beat_at(gs_host* h, uint64_t ns);

/* MIDI input (the MIDI thread): one channel message, received at host_ns. */
void gs_host_midi_in(gs_host* h, uint64_t host_ns, int port, const uint8_t* bytes, int len);

/* Commands (interface thread). Return 0 when the queue is full. */
int gs_host_set_macro(gs_host* h, int macro, double value);
/* A modulator on a macro (−1: every macro): shape as in gs_snapshot.lfo_shape, period in quarter notes
 * (¼ … 4096 bars), depth −1 … 1 (±1 swings the macro ±0.5 around where it is set). depth 0: off. */
int gs_host_macro_lfo(gs_host* h, int macro, int shape, double beats, double depth);
/* Scene-wide live controls (−1: back to the scene's own; budget −2: none). Rate: 0.125 … 8, 1 as written. */
int gs_host_set_gravity(gs_host* h, double value);
int gs_host_set_chromaticism(gs_host* h, double value);
int gs_host_set_harmony_tension(gs_host* h, double value);
int gs_host_set_harmony_rate(gs_host* h, double rate);
int gs_host_set_tension_budget(gs_host* h, double value);
/* Harmony (quantize: 0 now, 1 next bar, 2 next beat, 3 when the chord would change, 4 next phrase).
 * The key stays when play starts again; −1, −1 returns to the scene's key. */
int gs_host_set_key(gs_host* h, int tonic, int scale, int quantize);
int gs_host_harmony(gs_host* h, int op, int quantize);      /* 0 next chord, 1 hold, 2 resume, 3 resolve (a cadence) */
int gs_host_harmony_select(gs_host* h, const char* symbol, int quantize);   /* "IV", "ii7", "bVII"…; 0 if unreadable */
int gs_host_auto_record(gs_host* h, int macro, int bars);   /* macro −1: every macro */
int gs_host_auto_lane(gs_host* h, int macro, int op);       /* 0 stop, 1 play, 2 clear */
int gs_host_form_goto(gs_host* h, int section);             /* −1: the next */
int gs_host_mute(gs_host* h, int voice, int muted);
/* A voice, live. */
const char* gs_engine_name(int engine);
int gs_host_voice_set(gs_host* h, int voice, int what, int value);   /* 0 density 0…2000 (1000 as written), 1 octave −3…3, 2 velocity −64…64, 3 length 100…2000, 4 swing 500…750, 5 MIDI channel 1…16, 6 gate: 0 as written, else 50…1500 per mille of each note's value */
int gs_host_voice_pattern(gs_host* h, int voice, int op);            /* 0 mutate now, 1 undo, 2 back to the original */
int gs_host_voice_lock(gs_host* h, int voice, int layer, int on);
/* Variation (docs/VARIATION.md). op: 0 vary, 1 regenerate, 2 rotate, 3 reverse, 4 invert.
   targets: bit 0 pitch, 1 rhythm, 2 velocity, 3 gate, 4 octave. extent: 0 one, 1 a few, 2 half, 3 most, 4 all.
   intensity 0 … 1000. source: 0 from the reference, 1 from what plays.
   when: 0 next step, 1 next beat, 2 next bar, 3 the voice's next cycle, 4 next phrase. A newer request replaces one waiting. */
int gs_host_voice_vary(gs_host* h, int voice, int op, int targets, int extent, int intensity, int source, int when);
/* op: 0 undo, 1 redo, 2 back to the original, 3 keep in slot b, 4 recall slot b, 5 promote (what plays becomes
   the reference), 6 back to the reference, 7 freeze evolution on (b = 1) or off.
   Undo, redo, original, recall and reference land at `when`; the others act at once. 9 drops a request still
   waiting (a variation or a phrase), at once. */
int gs_host_voice_vary_memory(gs_host* h, int voice, int op, int b, int when);    /* layer 0 pitch, 1 rhythm, 2 velocity */
int gs_host_voice_follow(gs_host* h, int voice, int mode);           /* 0 key, 1 root, 2 tones, 3 fixed */
int gs_host_voice_take(gs_host* h, int voice, int bars);             /* > 0 loop the last bars it played, 0 release, −1 play the kept take again */
int gs_host_voice_record(gs_host* h, int voice, int source, int bars);   /* what source (−1 itself) played in the last bars becomes its pattern */
int gs_host_voice_turing(gs_host* h, int voice, int op, int value);  /* 0 knob −1000…1000, 1 rotate by value, 2 invert */
int gs_host_voice_pulses(gs_host* h, int voice, int pulses);         /* a Euclidean voice, from its next cycle */
int gs_host_voice_motif_lock(gs_host* h, int voice, int on);
int gs_host_voice_markov(gs_host* h, int voice, int op, int b, int c);   /* 0 forget what it learned since the scene, 1 clear, 2 learn voice b's last c bars, 3 listen b = 1/0 */
int gs_host_command(gs_host* h, int type, int voice, int32_t a, int32_t b, int32_t c);   /* any engine Command */
/* Directing a phasing voice. op: 0 go (by itself), 1 hold (where it is), 2 one step ahead, 3 one step behind,
 * 4 return to alignment, 5 mode (value 0 continuous, 1 discrete), 6 transition length, 7 hold length (value in
 * 1/96 of a quarter), 8 reverse. At once. */
int gs_host_voice_phase(gs_host* h, int voice, int op, int value);

/* Phrases (docs/DIRECTION.md): a short line that a voice plays exactly. Degrees are scale degrees from the voice's
 * tonic (7 = an octave in a seven-note scale); at, len, length and bar in ticks, GS_PHRASE_TPQ to the quarter note. */
#define GS_PHRASE_NOTES 256
#define GS_PHRASE_TPQ 480
typedef struct { int16_t degree; int8_t alter; uint8_t vel; uint16_t gate; int32_t at, len; } gs_phrase_note;
typedef struct {
    gs_phrase_note notes[GS_PHRASE_NOTES];
    uint16_t count;                  /* notes */
    int32_t length, bar;             /* ticks */
    uint8_t kind;                    /* 0 motif, 1 ostinato, 2 bass */
    uint8_t character;               /* 0 contemplative, 1 driving, 2 sparse, 3 tender */
    uint8_t unit;                    /* the meter's unit: 4 quarters, 8 eighths (0: 4) */
    uint32_t shape, surface;         /* what it is; how it is said (shape 0: not generated) */
} gs_phrase;
void gs_phrase_generate(int kind, int character, int bars, int beats_per_bar, int beat_unit, uint32_t shape, uint32_t surface, gs_phrase* out);
void gs_phrase_more(const gs_phrase* in, uint32_t surface, gs_phrase* out);          /* the same shape, said again */
int gs_phrase_develop(const gs_phrase* in, uint32_t seed, gs_phrase* out);          /* the step taken (−1: none) */
const char* gs_phrase_develop_name(int step);
int gs_phrase_simplify(const gs_phrase* in, gs_phrase* out);                        /* 0: it cannot be simpler */
void gs_phrase_answer(const gs_phrase* in, gs_phrase* out);
/* docs/TERRITORY.md: one named step of development (0 Sequence … 6 Rhythm); augmentation and diminution (num/den,
   1/4 … 4; restate: a diminution stated again to keep the length); syncopation; displacement. Each returns 1 if
   the phrase changed. */
int gs_phrase_develop_step(const gs_phrase* in, int step, uint32_t seed, gs_phrase* out);
int gs_phrase_scale(const gs_phrase* in, int num, int den, int restate, gs_phrase* out);
int gs_phrase_syncopate(const gs_phrase* in, uint32_t seed, gs_phrase* out);
int gs_phrase_displace(const gs_phrase* in, int ticks, gs_phrase* out);
/* Gestures on the phrase (phrase.hpp): a traced contour; a tapped rhythm. Over the span [from, to) in ticks. 0 if
   nothing changed (out is then the phrase as it was). */
int gs_phrase_contour(const gs_phrase* in, int from, int to, const float* curve, int n, uint32_t seed, gs_phrase* out);
int gs_phrase_rhythm(const gs_phrase* in, int from, int to, const int32_t* at, const uint8_t* vel, int n, uint32_t seed, gs_phrase* out);
/* Notation (notation.hpp): the phrase written once in the key (tonic pitch class, scale index) as a voice with this
   register base plays it. Fills up to `cap` events and `mcap` measures; returns the events (−1: too many). */
typedef struct {
    int32_t at, dur;                 /* ticks */
    uint8_t rest, whole_rest;
    uint8_t type;                    /* 0 whole, 1 half, 2 quarter, 3 eighth, 4 16th, 5 32nd, 6 64th */
    uint8_t dots, tie_start, tie_end;
    int8_t letter, octave, alter;    /* letter 0 C … 6 B; C4 is middle C */
    int8_t accidental;               /* shown: −2 … 2 (0 a natural); 99 none */
    int16_t midi, beam, source;      /* beam: events sharing an id share a beam (−1 none); source: the phrase note */
    uint16_t measure;
    uint8_t vel;
} gs_nevent;
typedef struct { int32_t start, length; uint8_t num, den, show_time; } gs_nmeasure;
typedef struct { uint8_t clef; int8_t fifths; int32_t measures; } gs_ninfo;   /* clef 0 treble, 1 bass */
int gs_notate(const gs_phrase* p, int tonic, int scale, int register_base, gs_nevent* events, int cap,
              gs_nmeasure* measures, int mcap, gs_ninfo* info);
/* Several phrases written together, each repeated to the longest. Return the full size in bytes (written when it
   fits `cap`; the text is NUL-terminated within cap). */
int gs_score_musicxml(const gs_phrase* const* phrases, const int* register_bases, const char* const* names, int n,
                      int tonic, int scale, double bpm, char* out, int cap);
/* A recorded performance (a MIDI file as gs_host_record_smf gives it) as a MusicXML score: a part a voice, each one
   line read to the nearest thirty-second (its highest note where it sounds several). Size and writing as
   gs_score_musicxml; 0 if there are no notes. `parts` gets the number of parts. */
int gs_score_recording_musicxml(const unsigned char* smf, int length, int tonic, int scale, int beats_per_bar, int beat_unit,
                                char* out, int cap, int* parts);
int gs_score_midi(const gs_phrase* const* phrases, const int* register_bases, const char* const* names, const int* channels,
                  int n, int tonic, int scale, double bpm, uint8_t* out, int cap);
/* One line of a tape (Sequencer.tape: a call the app made to the engine, written as text) applied to the host.
   1 if understood and done; 0 with the reason in err. */
int gs_host_tape(gs_host* h, const char* line, char* err, int err_len);
/* The full score (docs/FORM.md, "The full score"). Each section is a tape (its lines separated by newlines: the
   scene loaded fresh and every call after it), played offline in a host of its own for its bars, one after the
   other; every note is kept, by channel. The parts are written in the order given, each the notes of its channel
   (1–16) under its name; other channels are left out. Each section is marked with its name, in the key, meter and
   tempo it plays in. Returns MusicXML to free with gs_free; NULL with the reason in err. */
char* gs_render_score(const char* const* tapes, const char* const* section_names, const int* bars, int n_sections,
                      const int* channels, const char* const* part_names, int n_parts, char* err, int err_len);
/* The same score laid out to be drawn (the score view on Form), as JSON (notation.hpp, fullScoreJSON). */
char* gs_render_score_layout(const char* const* tapes, const char* const* section_names, const int* bars, int n_sections,
                             const int* channels, const char* const* part_names, int n_parts, char* err, int err_len);
/* Harmonize (harmonize.hpp): a reading of the melody in the scale (an index), in a style (0 plain, 1 modal, 2 rich,
   3 pedal; + 16 veiled: no tonic confirmed at the ends, seconds for thirds) and texture (0 held, 1 pulsed), a chord every slot_len ticks; seed 0 the plainest, others other readings.
   The chords come back as three phrases below the melody. 0 if the melody is empty. */
typedef struct {
    int32_t slots, slot_len;
    int8_t root[64];             /* scale degree */
    uint8_t quality[64];         /* 0 major, 1 minor, 2 diminished, 3 augmented, 4 other */
    uint8_t seventh[64];
} gs_harmony_info;
int gs_phrase_harmonize(const gs_phrase* melody, int scale, int style, int texture, int slot_len, uint32_t seed,
                        gs_phrase* upper, gs_phrase* middle, gs_phrase* bass, gs_harmony_info* info);
/* Glass's cells: level 0 as written, > 0 cells repeated, < 0 cells shortened (see phrase.hpp). */
void gs_phrase_cells_range(const gs_phrase* in, int* lo, int* hi);
int gs_phrase_cells(const gs_phrase* in, int level, gs_phrase* out);                /* 0: level out of range */
int gs_phrase_cells_shape(const gs_phrase* in, int level, uint8_t* out, int max);   /* the number of cells */
/* Reich's construction: `count` of the notes sound, in an order that `seed` varies. */
void gs_phrase_build(const gs_phrase* in, int count, uint32_t seed, gs_phrase* out);
/* The voice plays the phrase from its start at `when` (as vary: 0 step, 1 beat, 2 bar, 3 its cycle, 4 phrase;
 * at once while stopped), undoable with vary_memory. Interface thread; waits for the real-time thread. */
int gs_host_voice_set_phrase(gs_host* h, int voice, const gs_phrase* phrase, int when);
/* The same, going on from where the phrase before had reached rather than from its beginning (in_place 1): for a
   change heard on the beat without moving the line against the bar (docs/TERRITORY.md). */
int gs_host_voice_set_phrase_in_place(gs_host* h, int voice, const gs_phrase* phrase, int when);
/* The ostinato (docs/ENSEMBLE.md §4): a few notes, a rhythm, accents and octaves, each a cycle of its own length;
 * a pedal every k-th note; syncopation; room for an external delay's echoes. */
typedef struct {
    int8_t vocab[8]; int32_t vocab_count;          /* scale degrees */
    uint8_t order[16]; int32_t order_count;        /* the pitch cycle: indices into vocab (0: in order) */
    int32_t steps, pulses, rotation, syncopation;  /* the rhythm: E(pulses, steps) on sixteenths; syncopation per mille */
    uint8_t accents[16]; int32_t accent_count;     /* per note, 1 accent */
    int8_t octaves[8]; int32_t octave_count;       /* per note of the line */
    int32_t pedal, pedal_every;                    /* degree; every k-th note (0 none) */
    int32_t delay_steps, delay_repeats;            /* an external delay: echoes every n sixteenths, how many heard */
    int32_t vel_low, vel_high, gate;
    uint32_t drawn;                                /* a rhythm drawn by hand: bit i a note on sixteenth i (0: Euclidean) */
    int32_t avoid_echoes;                          /* 1: the line moves off a second or seventh with an echo still sounding */
    /* Chords to follow (set_ostinato only): the root of each slot of voice chord_voice's cycle, slot = chord_slot of
       its steps; the notes move with the root. chord_count 0: the roots that voice holds (gs_host_voice_chords).
       chord_voice −1: the key alone. */
    int32_t chord_voice, chord_slot, chord_count;
    int8_t chord_roots[64];
} gs_ostinato;
/* The ostinato to a voice, landing as a phrase does (when: 2 the bar, 3 the voice's cycle). */
int gs_host_voice_set_ostinato(gs_host* h, int voice, const gs_ostinato* o, int when);
/* The chords a voice follows (as gs_ostinato's chord_*), changed without restarting what it plays; chord_voice −1
   with roots: roots the voice holds for others to follow. with_phrase 1: they land with a phrase waiting to (as a
   Harmonize reading's chords with its bass), else at once. */
int gs_host_voice_chords(gs_host* h, int voice, int chord_voice, int slot, const int8_t* roots, int count, int with_phrase);
int64_t gs_ostinato_period(const gs_ostinato* o);                 /* sixteenths until everything lines up again */
int gs_ostinato_onsets(const gs_ostinato* o, uint8_t* on);        /* one rhythm cycle (steps entries); the notes */
void gs_ostinato_phrase(const gs_ostinato* o, int steps, int bar_ticks, int scale_size, gs_phrase* out);
/* After `stage` changes drawn from `seed`; `what` names the last ("" none). */
void gs_ostinato_develop(const gs_ostinato* in, uint32_t seed, int stage, gs_ostinato* out, char* what, int len);

/* Harmonic motion (docs/ENSEMBLE.md §5). A key is a tonic and its pitch classes above it (bit n: n semitones).
 * kind: 0 stay, 1 transpose, 2 reinterpret, 3 home. level: 0 the same, 1 near, 2 middle, 3 far. */
typedef struct { int32_t kind, tonic, level; uint16_t pcs; char what[48]; } gs_key_move;
/* A move. op: 0 the next by the settings (home pull, then rehear, then a transposition), 1 a transposition,
 * 2 a reinterpretation. distance 0 near, 1 middle, 2 far; pull, ambiguity and rehear 0–100; away: moves since
 * home; melody_pcs: the pitch classes a reinterpretation keeps (0: none). Returns 1 if there is a move. */
int gs_key_move_op(int op, int home_tonic, uint16_t home_pcs, int tonic, uint16_t pcs, int away, uint16_t melody_pcs,
                   int distance, int pull, int ambiguity, int rehear, uint64_t seed, gs_key_move* out);
/* The pitch classes (bit n: pitch class n) a phrase sounds in a key. */
uint16_t gs_phrase_pitch_classes(const gs_phrase* p, int tonic, uint16_t pcs);
/* Personal vocabulary (docs/ENSEMBLE.md §6): the profile of kept phrases, and a phrase's distance from it. */
typedef struct {
    int32_t phrases;
    float intervals[15];            /* steps −7…+7 degrees, shares */
    float contour[3];               /* down, same, up */
    float lengths[6];               /* 1, 2, 3, 4, 6, 8+ sixteenths */
    float endings[7];               /* the last note's degree in the octave */
    float end_long, centre, range, density, repeats, silence, velocity, gate;
    float onsets[4];                /* on the beat, a sixteenth in, an eighth, three in */
} gs_profile;
void gs_profile_build(const gs_phrase* phrases, int n, gs_profile* out);
float gs_profile_distance(const gs_profile* p, const gs_phrase* x);   /* 0 alike; 0 for an empty profile */
/* The same pitches written in another key, for a voice at register_base. */
void gs_phrase_reinterpret(gs_phrase* p, int register_base, int from_tonic, uint16_t from_pcs, int to_tonic, uint16_t to_pcs);

/* What the voice plays now, as a phrase (its pattern read on a sixteenth grid). 0 if it has no notes. */
int gs_host_voice_get_phrase(gs_host* h, int voice, gs_phrase* out);

/* Scene files (any thread). The strings returned are the caller's: free them with gs_free.
 * A scene file with what was set live (key, tempo, macros and modulators, the scene-wide controls, each
 * voice's performance values, following and mute), named `name`; NULL on failure, `err` explains. */
char* gs_scene_with_live(const char* json, const gs_snapshot* snapshot, const char* name, char* err, int err_len);
/* A scene file as it loads: a variant merged over its base. */
/* As gs_scene_with_live, from the host's own snapshot, and with each voice's pattern written out where it
 * has moved since the scene loaded (steps and euclidean voices). */
char* gs_host_scene_with_live(gs_host* h, const char* json, const char* name, char* err, int err_len);
char* gs_scene_resolve_file(const char* path, char* err, int err_len);
char* gs_scene_renamed(const char* json, const char* name);   /* the same scene under another name */
/* The scene with one top-level member replaced (value JSON text; NULL removes it), checked: NULL with
 * `err` if the result would not load. */
char* gs_scene_with_member(const char* json, const char* key, const char* value, char* err, int err_len);
/* A voice from the scene `from` (with the voices it names) added; a voice removed; a new scene with
 * one voice taken from `from`. NULL with `err` on failure. */
char* gs_scene_add_voice(const char* scene, const char* from, const char* voice_id, char* err, int err_len);
char* gs_scene_remove_voice(const char* scene, const char* voice_id, char* err, int err_len);
char* gs_scene_new(const char* name, double bpm, int tonic, int scale, int beats_per_bar, int beat_unit, const char* from, const char* voice_id, char* err, int err_len);
/* One voice's definition (JSON), or NULL. And the scene with one member of a voice's definition set
 * (`value` JSON; NULL removes it), or with the whole definition replaced (`key` NULL). Checked. */
char* gs_scene_voice(const char* json, const char* voice_id);
char* gs_scene_with_voice(const char* json, const char* voice_id, const char* key, const char* value, char* err, int err_len);
void gs_free(char* p);

/* The latest snapshot (interface thread). Returns 1 if it is newer than the last one read. */
int gs_host_snapshot(gs_host* h, gs_snapshot* out);
/* A passage kept (docs/LISTENING.md). Request: the engine's whole state at the next bar line while playing; returns a
 * token, 0 when not playing. Take: the state (free with gs_free) once it is there, and the bar (from 0) it was taken
 * at; NULL until then. Load resumed (stopped): the scene with that state; Play goes on from it, once. */
int gs_host_capture_request(gs_host* h);
char* gs_host_capture_take(gs_host* h, int token, int64_t* bar);
int gs_host_load_resumed(gs_host* h, const char* json, const char* state, char* err, int err_len);

#ifdef __cplusplus
}
#endif
#endif
