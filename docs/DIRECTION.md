# Numerus: from generator to instrument

Status: **proposal for review**. Nothing listed for removal has been removed. The checkpoint before any deletion is
the git tag `checkpoint-before-collaborative`.

Sources: the briefs *From generator to instrument* (01–07), *Musical seeds & collaborative architecture*, and the
notes that followed them (three responsibilities, constrained unpredictability, continuous processes, harmonic
authority, ensemble relationships, continuous expressive control, simplicity).

---

## 1. Direction

**The machine supplies possibilities. The musician supplies judgment, direction and intention.**

Today a scene is a seed and a set of engines. You choose an algorithm and listen to what it produces, and every note
originates in the machine. That makes Numerus sound like machine music, however good each engine is.

In the new model, you choose or make a musical idea. You then decide which compositional techniques to apply to it,
and which results to keep. Numerus has three responsibilities. They are not necessarily three pages.

| Responsibility | What it does | In practice |
|---|---|---|
| **Composer** | Discover, generate and establish ideas. | **Generate** (one touch), **Record** (a keyboard or the pattern editor), **Discover** (capture from something playing). **More like this**, **Keep**. |
| **Arranger** | Develop and harmonize ideas, and relate them to one another. | Techniques such as imitate, harmonize, counter and phase. Directions such as *keep the rhythm, change the melody*. The library of ideas. |
| **Conductor** | Direct performance and development in real time. | Directives at musical boundaries. One *movement* continuum per voice. A few continuous gestures with audible meaning. |

### Principles

1. **Material is stable by default.** Once you keep an idea, nothing changes it unless you ask.
2. **Stillness of material is not stillness of music.** A phrase can stay fixed while its relationship to other
   material keeps developing: phasing, independent pitch and rhythm cycles, gradual augmentation, addition and
   subtraction, harmonic movement underneath it.
3. **Constrained unpredictability, not arbitrary randomness.** When surprise is wanted, every random choice is drawn
   only from musically valid candidates: the scale, chord tones on strong beats, the phrase's contour, its rhythmic
   cell and its vocabulary. Each choice comes from its own seeded stream, so it can be reproduced and undone.
   Deterministic transformations and intelligent exploration coexist.
4. **Directions have predictable consequences.** *Make it more spacious* always removes weak-beat notes and lengthens
   rests. It never redraws the phrase.
5. **Harmonic authority stays with the musician.** You can move the harmony directly, and reharmonize a phrase without
   rewriting its melody. Analysis may find several valid interpretations. Numerus keeps them as alternatives and does
   not force one.
6. **Continuous controls must have audible meaning.** Examples are dynamics, activity, register, harmonic tension and
   tempo. Abstract algorithmic properties such as Memory, Complexity or Evolution go.
7. **Aggressive consolidation.** It is better to have a few exceptionally musical, flexible techniques than many
   superficially different algorithms. Nothing is kept because work went into it.

---

## 2. Target architecture

### 2.1 Material and the library

A **phrase** is a short musical statement. It holds:
- its **notes**: pitch as scale degree (with chromatic alteration), onset, length and dynamic;
- its **description**: contour, rhythmic cell, pitch vocabulary, register, length, and repetition plan (for
  example a a′ b a);
- its **harmonic readings**: one or more ranked interpretations;
- its **role**: principal, secondary, answer or contrast;
- its **origin**: generated (with seed and constraints), recorded, or captured;
- its **history**: what it came from, and by which direction.

The **library** holds the phrases of a piece: the ones you kept, the alternatives you set aside, and earlier states.
*Return to an earlier idea* reads from it.

Its foundations already exist:

| Existing | Role in the new model |
|---|---|
| Pattern layers in scale degrees (`PitchStep`, `RhythmStep`, velocity, gate) and `ExplicitLayers` | The phrase's notes. Locks stay as per-note protection. |
| Motif sequences (`MotifSeq`: degree and duration) | Already a phrase representation. Merged into the above. |
| Variation: reference, Keep, undo and redo, four slots, the log | Reference becomes *the kept phrase*. Slots and undo become the library and its history. |
| Takes and capture (tick-exact), *Make it the pattern* | **Discover**. |

**More like this** works only if a phrase has a description. It keeps the description and redraws the surface.
**Keep the rhythm, change the melody** replaces one component and leaves the rest. Generated phrases carry their
description from birth. Recorded and captured phrases get one by **analysis**: their contour, cell, vocabulary, key
and possible chords. Analysis is new work, and it carries more risk than anything else on the Arranger side.

### 2.2 Voices: material through a technique

A **voice** plays one phrase from the library, or follows another voice, through one **technique**. It also has a
**movement** setting and an output (MIDI port and channel).

The consolidated techniques are below. Each is an existing engine or a merger of several.

| Technique | What it does | Built from |
|---|---|---|
| **Play** | The phrase as kept. Options: separate pitch and rhythm cycle lengths (isorhythm), a phase or rate relation to another voice, additive or subtractive presentation over time, gradual augmentation. | Steps, Isorhythm, phasing clock, Additive (add and subtract only), Canon pattern mode (scaling) |
| **Imitate** | Another voice's material at a delay, interval or inversion, in retrograde, augmented, or as decaying repeats. *Answer* and *follow* use it. | Canon, Echo |
| **Harmonize** | Under or around a melody: tintinnabuli (T-voice), voice-led chords, pedal or bass. | Tintinnabuli, Chords, Drone |
| **Counter** | A complementary line against a melody. | Counterpoint |
| **Rhythm** | Gives a melody a new rhythm (Euclidean or a rhythmic cell). It is used by directions and by Generate, not as a voice. | Euclidean |

### 2.3 Generators become sources of seeds

Generators stop playing continuously. They produce a phrase when you press **Generate** or **More like this**:

| Source | Contribution to a seed |
|---|---|
| Motif generation (Satie) | Melodic seeds within a restricted vocabulary, with phrase endings. |
| Tintinnabuli melodic modes and pendulum contours | Contour archetypes: arch, ascent, descent, around a centre. |
| Turing (locked) | Ostinati with a recurring cell. |
| Euclidean | Rhythmic cells. |
| Markov (later) | *More like this*, trained only on phrases you kept. |

A **Character** sets most constraints at once with good defaults: material type, length, vocabulary, register,
density and rests. The defaults matter: one touch must already sound considered. Generate's success depends on the
quality of these seeds more than on anything else.

### 2.4 Directions: phrase → phrase

Directions are transformations of a phrase. Each is applied at a musical boundary and can be undone. Most are
deterministic: the same phrase gives the same result.

| Direction | Musical consequence | Built from |
|---|---|---|
| Repeat / Hold | Nothing changes. | — |
| Develop | A named technique, chosen by role and context: sequence, inversion, augmentation or diminution, fragmentation, extension, ornament, modal reading. | Motif developments (`MotifOp`) |
| Simplify / to its essentials | Keeps strong beats and contour extremes. Weak-beat notes become rests. | New (small) |
| More spacious | Thins weak beats and lengthens rests. | New (small) |
| Elaborate | Passing and neighbour notes, ornaments. | Motif Ornament, contextual chromaticism |
| Keep rhythm, change melody (and the reverse) | Replaces one component and keeps the other. | Variation lanes (pitch and rhythm independent) |
| Repeat the first half / change the ending | Works on part of the phrase. | Variation extent, on a chosen region |
| Higher / lower register | Moves it by octave or by register. | — |
| Answer | A consequent: a sequence or an inversion that ends on a stable degree. | Motif Transpose and Invert, Gravity |
| Contrast | A new phrase with the opposite contour, density and register. | Generate, with constraints opposite to the source's |
| Reharmonize | The same melody under another of its harmonic readings. | Motif Reharmonize, harmony readings |
| Return | An earlier phrase from the library. | Variation slots and history |

Randomness enters through **Explore** (the *Free* end of movement) and through *More like this*, always constrained as
in principle 3.

### 2.5 Movement: one continuum per voice

**Still** – **Restrained** – **Developing** – **Free**. This replaces the per-voice evolution settings (`MutationConfig`),
the Evolution and Memory macros, and automatic variation.
- **Still** (the default): the material repeats exactly.
- **Restrained**: occasional single-note changes after a minimum number of repetitions, then a return to the kept
  phrase.
- **Developing**: directions applied by Numerus itself, on the same terms as yours.
- **Free**: constrained exploration.

None of these overrides an explicit Hold or Repeat.

### 2.6 Harmony

**Kept:**
- the harmonic timeline;
- the live chord and key controls with quantized changes;
- Harmonic Gravity;
- contextual chromaticism and modal borrowing;
- Resolution;
- per-voice following (key, root, chord tones, fixed).

**Consolidated:** the timeline modes become three:
- *still* (static);
- *as chosen* (a progression you set, or play live);
- *moving*: weighted functional motion, with common-tone and modal-drift options folded in.

The separate modes Fifths, Relative, CommonTone and ModalDrift go.

**New:** harmonic readings of a phrase, as a ranked set. Reharmonize steps through them, and so do Harmonize voices.
Ambiguity is kept until you choose.

### 2.7 Ensemble relationships (later; designed for now)

A voice can relate to another voice:
- **follow**: Imitate, or the same rhythm;
- **support**: Harmonize, or bass under it;
- **contrast**: fills the other voice's rests, with opposite contour;
- **withdraw**: thins out while the other is active;
- **respond**: answers in the other voice's rests.

Each relation is a parameter of an existing technique plus an activity measure of the other voice. None is a new
engine. The prototype includes only *Answer*.

### 2.8 Continuous gestures

Per voice and for the ensemble, with audible meaning:
- **Dynamics**: velocity.
- **Activity**: density and rests.
- **Register**.
- **Harmonic tension**: tension budget, gravity and resolution together.
- **Tempo**.

Continuous technique parameters (phase rate, augmentation) are gestures too. LFOs on abstract macros, and automation
of them, go.

### 2.9 Real time, determinism, threads

- **Unchanged:**
  - exact integer musical time;
  - counter-based random streams (one per phrase operation);
  - note ownership, with no hanging notes;
  - changes land only between steps.
- **New:**
  - **Generation and analysis run off the audio thread.** They are bounded but not trivial. The results are handed
    to the engine through a preallocated slot and applied at the boundary. The host's pattern request and answer
    mechanism is the precedent.
  - **Directions run on the engine thread**, as Variation does now, in preallocated memory.

---

## 3. Inventory: keep, adapt, remove

The reasons are against the collaborative workflow. **Remove** means removed from the active product (the app, the
engine, the scene format and the presets). It stays recoverable from the checkpoint tag.

### 3.1 Engine infrastructure

| Item | Verdict | Reason |
|---|---|---|
| Musical time, tempo, MIDI clock send and follow, lookahead scheduling, note ownership | **Keep** | Reliable performance. |
| Counter-based random streams, determinism | **Keep** | Reproducible, undoable exploration. |
| Host facade, C API, CoreMIDI, per-voice port and channel, recording to a MIDI file | **Keep** | Reliable performance, and output to the rest of the studio. |
| Preview synth (three sounds) | **Keep** | iPad-only work needs sound. |
| AUv3 plug-in | **Keep**, adapt later | Use in a DAW. It must follow the new scene format (see §4). |
| Scale library, degree mapping, remap policies, ranges, degree weights | **Keep** | The pitch foundation of phrases. |
| Pattern layers and locks | **Adapt** | They become the phrase's notes and per-note protection. |
| Variation (reference, Keep, undo, slots, quantized landing, independent lanes) | **Adapt** | The mechanics behind directions and the library. Random *Vary* as a primary action goes. |
| Per-voice evolution (`MutationConfig`), mutation connections between voices | **Remove** | Replaced by *movement*. |
| Takes and capture, recording a pattern from a voice | **Keep** | Discover. |
| Live input voice (MIDI keyboard), with scale and chord quantizing | **Adapt** | Record into the library. |
| Chord and key detection from played input | **Adapt** | The start of harmonic analysis. |
| MIDI controller bindings and note pads (actions) | **Adapt** | Gestures and directives from hardware. The Turing-knob and mutate actions go. |
| Humanize | **Keep** | Performance quality, invisible. |
| Ratchets | **Remove** | Superficial. It doesn't serve authorship. |
| External-delay awareness, MIDI-delay unit model | **Remove** | Niche and abstract. An external delay still works as before. |
| Controller-output lanes driven by modulation sources | **Remove** | Depend on modulation, which goes. |
| Per-note exceptions in scenes | **Remove** | Superseded by editing phrases directly. |
| Scene transitions | **Remove** for now | A scene becomes a piece rather than a preset to switch between. Could return. |

### 3.2 Engines

| Engine | Verdict | New role |
|---|---|---|
| Steps | **Adapt** | *Play*: the core technique. |
| Isorhythm | **Adapt**: merged | An option of *Play* (separate pitch and rhythm cycles). |
| Phasing (voice clock) | **Keep** as a process | An option of *Play*: phase relation to another voice. |
| Additive | **Adapt**: merged, reduced | An option of *Play*: add and subtract over time. The order and fill modes go. |
| Canon | **Keep** as *Imitate* | Answer, follow, delayed or inverted imitation. |
| Echo | **Adapt**: merged | Decaying repeats, an option of *Imitate*. |
| Tintinnabuli | **Keep** in *Harmonize* | The T-voice under or over any phrase. |
| Chords | **Keep** in *Harmonize* | Voice-led chords. |
| Drone | **Adapt**: merged | Pedal and bass, an option of *Harmonize*. |
| Counterpoint | **Keep** as *Counter* | A complementary line. |
| Motif (Satie) | **Adapt**: split | Its developments become the Develop, Answer and Reharmonize directions. Its generation becomes a seed source. Its A A′ B forms inform the library. It is no longer a voice type. |
| Tintinnabuli melody modes | **Adapt** | Contour archetypes for Generate. Not a voice type. |
| Turing | **Adapt** | A seed source (ostinati). Not a voice type. |
| Euclidean | **Adapt** | Rhythmic cells, for Generate and for *new rhythm* directions. Not a voice type. |
| Markov | **Adapt, deferred** | *More like this* trained on kept phrases. It is not in the prototype. Removed if it doesn't prove itself. |
| Pendulum | **Remove** | One contour archetype survives in Generate. The engine adds nothing beyond that. |
| Cellular automata | **Remove** | Arbitrary output, with no collaborative role. |

The result is four techniques (*Play*, *Imitate*, *Harmonize*, *Counter*), one *Rhythm* operation and one *Generate*,
instead of 17 engine types.

### 3.3 Harmony

| Item | Verdict | Reason |
|---|---|---|
| Harmonic timeline, live chord and key selection, quantized changes, Resolve and Hold | **Keep** | Harmonic authority. |
| Harmonic Gravity, contextual chromaticism, modal borrowing, Resolution (three parts), tension budget | **Keep** | Requested explicitly. These are musically meaningful controls. |
| Timeline modes Fifths, Relative, CommonTone, ModalDrift | **Remove**: merged | They become options of one *moving* harmony. |
| Collection fit (Gnossienne-strict), chord parts | **Keep** inside Harmonize | They affect what you hear. |

### 3.4 Performance, modulation, form

| Item | Verdict | Reason |
|---|---|---|
| The nine macros (Memory, Density, Complexity, Evolution, Tension, Space, Motion, Phrase length, Resolution) | **Adapt**: reduced | Only audible gestures remain: Activity (Density and Space), Tension, Resolution. The others are removed. |
| Macro LFOs, modulation sources and routes, the Modulate editor | **Remove** | Abstract. Continuous processes live in techniques instead. |
| Automation recording and loops | **Remove** | Records abstract macros. Gesture recording could return later. |
| Form (sections of macro targets and mutes), the form editor | **Remove** | The library and returning to earlier ideas replace it. Arrangement may return in the new model. |
| Customizable fader panel, *All controls* | **Remove** | Replaced by the few gestures. |

### 3.5 App

| Item | Verdict | Reason |
|---|---|---|
| Top bar, transport, tempo, key, MIDI menu, appearance | **Keep** | — |
| Harmony panel (key picker, chord buttons, Resolve, timing) | **Keep** | Harmonic authority. |
| Voice rows with the piano roll, mute, the pending-change marker | **Adapt** | They become the conductor surface: phrase, directives, Keep and Undo. |
| Performance panel (faders, Record moves, Modulate, Customize) | **Remove** | See §3.4. |
| Voice page: MIDI channel, follow mode, dynamics, length, octave | **Keep** | Direct, audible. |
| Voice page: Variation section | **Adapt** | It becomes the directions. |
| Voice page: engine-specific controls (Turing knob, pulses, motif lock, Markov, take loop) | **Remove**, or move into the techniques | — |
| Scenes page: user scenes, save and open | **Keep** | Pieces. |
| Scenes page: preset library, new scene from voices, voice catalog | **Remove** | Replaced by Generate and the library. |
| Voice definition editor | **Remove**. Its pattern page becomes the **pattern editor** for Compose. | — |
| Self-test, UI tests | **Keep**, rewritten for the new flows | — |

### 3.6 Presets, tools, documents

- **Presets** (34 scenes, 3 variants, 5 performances): **remove** almost all of them. Keep about five as sources for
  Discover and as demonstrations of the techniques:
  - Glass Canon: Imitate.
  - Tintinnabuli duet: Harmonize.
  - Species counterpoint: Counter.
  - Reich phase: Play with phase.
  - Gymnopédie: Motif and harmony.

  They will be rewritten in the new format.
- **Tools:**
  - **Keep** `genseq-render` and `render-audio` for offline listening tests.
  - **Keep** `tools/satie` metrics only if they evaluate seeds and directions. Otherwise remove them.
- **Docs:**
  - this document and an updated ARCHITECTURE replace PHASE2–5, CELLULAR, MACRO_MODULATION, AUTOMATION and FORM, which
    are removed;
  - SATIE keeps only Gravity, chromaticism and Resolution;
  - VARIATION becomes the directions;
  - MARKOV is deferred along with Markov;
  - TINTINNABULI, SCALES, APPLE, APPSTORE and PRIVACY are kept.

My estimate, not yet measured: the engine's C++ shrinks by about 40%. Scene parsing (3,100 lines) shrinks the most.

---

## 4. Compatibility and migration

- **Scene format:** version 1 is engine-based. The new format, version 2, holds a library of phrases and voices with
  techniques. A version-1 scene that uses only surviving pieces can be converted, as follows:
  - Steps layers, written motifs and takes become phrases.
  - Canon, Tintinnabuli, Counterpoint, Chords and Drone become techniques.
  - Generative voices (Turing, Euclidean, Markov and the rest) are **converted by capture**. Because the engine is
    deterministic, the old scene can be rendered offline and each such voice's first N bars kept as a phrase. You get
    what you heard, now stable.
  - Anything left over (modulation, form, automation, removed engines) is dropped. The converter reports what it
    dropped.
- **Your saved scenes** are JSON files in the app's Documents/Scenes folder, which is visible in the Files app
  because file sharing is on. They stay on disk untouched. The new version converts copies of them. The originals
  remain readable with the checkpoint build.
- **Recordings** (MIDI files) are unaffected.
- **AUv3 projects in a DAW** store the scene JSON in the plug-in's state. The plug-in converts it on load like any
  other version-1 scene. A project that relied on a removed engine plays its captured phrases instead.
- **Rollback:** the tag `checkpoint-before-collaborative` builds the current app exactly.

---

## 5. The first prototype

Two voices. Everything stays still unless directed.

1. **Generate** a phrase with one touch, using a Character with defaults. **More like this** and **Keep**. Or
   **Record** one from a keyboard, bar-aligned, with a chosen length and light quantizing. Both give the same phrase.
2. Voice 1 plays it exactly (*Play*).
3. **Accompany**: voice 2 is *Harmonize* (tintinnabuli or chords), *Counter*, or *Imitate*.
4. Directives on either voice, at the next bar: **Develop**, **Simplify**, **Answer**, **Hold**, **Undo**, **Keep**.
5. The library holds what you kept. You can return to an earlier phrase.

**Out of scope** for the prototype:
- movement other than Still;
- ensemble relations other than Answer;
- gestures beyond dynamics and activity;
- harmonic analysis beyond key and chord candidates for Harmonize;
- Markov;
- the pattern editor;
- conversion of old scenes.

The current app is untouched until you approve this inventory. The prototype is built alongside it, on the surviving
engine pieces.

The prototype is judged by the brief's own measures:
- kept material remains stable;
- directives are musically distinct;
- changes are safe during playback;
- you can regain control at once;
- above all, it feels like making music with an instrument.

## 6. Open questions for you

1. **Characters:** which four to six should Generate start with? Some suggestions: *Contemplative*, *Ostinato*,
   *Bass*, *Chorale*, *Sparse*, *Pulse*. Each fixes material type, length, vocabulary and density.
2. **Keyboard recording:** should a recording be quantized to the grid, or kept as played with the timing feel
   preserved?
3. **Presets:** are those five the right ones to keep, or should every preset go?
4. **Form and automation:** do they go now, or wait until arrangement in the new model is designed?
