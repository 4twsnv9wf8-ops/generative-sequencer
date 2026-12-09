# Numerus: from generator to instrument

Status: **in progress**. First round of removals done (app surfaces only; see §3.7). First playable drawing
(the coincidence player and its interference field) built for evaluation: docs/INTERFERENCE.md. The app is
organized as ordered stages, 1 Line → 2 Arrange → 3 Form → 4 Perform, with the Library of pieces beside them. Each
page states its purpose, what it needs and what it hands on, and each control lives on one page (docs/UNIFIED.md,
"Stages"). Line makes the line, the melody's or a second melody's, and edits it by hand (Score › Edit); Arrange sets
the players (among them Satie and Markov players) and keeps the piece's arrangements; Perform holds every live
control (tempo, meter, key, chords, solo and mute, directing processes, Record, Export, and moving between
sections), and every page marks whether anything drifts or all holds; Form puts the piece's arrangements in order as sections, each with its key, tempo,
meter, length and way into the next (a cut, or a transition over bars) (docs/UNIFIED.md, "Form and sections"). The
ensemble's clock runs under every page. The engine and scene format are unchanged; the host's scene change takes a
transition length (`EngineHost::change`, `gs_host_change_json_over`; live edits in place: `gs_host_edit_json`). Checkpoints: `checkpoint-before-collaborative`
(before the new direction), `checkpoint-before-pruning` (before the first removals), `checkpoint-before-stages`
(before the stages), `checkpoint-before-form` (before Form), `checkpoint-before-lines` (before Line chose whose
line, Satie and Markov players, and the drifting/holding marks), `checkpoint-before-levels` (before material,
technique and direction were kept apart in the engine: docs/UNIFIED.md, "Rules").

Sources: the briefs *From generator to instrument* (01–07), *Musical seeds & collaborative architecture*, and the
notes that followed them (three responsibilities, constrained unpredictability, continuous processes, harmonic
authority, ensemble relationships, continuous expressive control, simplicity), and the clarification on
compositional techniques (Reich, Glass, Pärt, Frahm, independent cycles, delay).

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
| **Conductor** | Direct performance and development in real time. | Directives at musical boundaries. Process transport: start, hold, advance, reverse, faster, slower, return. One *movement* continuum per voice. A few continuous gestures with audible meaning. |

### Character, material, technique

These are three separate things, and the architecture keeps them apart.

| | What it is | Examples | Where it acts |
|---|---|---|---|
| **Character** | The expressive qualities of the music. | Contemplative, driving, sparse, bright, dark, tender. | It shapes how material is generated, and how directions and movement choose among valid options. It never selects a technique. |
| **Material** | The notes. | Motifs, melodies, rhythms, ostinati, bass figures, chord progressions, harmonic ideas. | The library. It is stable until you change it. |
| **Technique** | A compositional process applied to material, invoked deliberately by name. | Reich phasing, Glass canon and interlock, additive and subtractive processes, rests replaced by notes, independent pitch and rhythm cycles, Pärt's tintinnabuli, Frahm-style ostinato. | Voices and the conductor. |

A technique is never something you stumble upon through Generate, Develop or More like this. You choose it, set it
up, start it and direct it. Generate makes material. Character colours material. A technique is a process you invoke.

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
8. **The core compositional techniques are requirements, not candidates for removal.** Consolidation may change how
   they are implemented: as techniques and processes rather than engines. It must not remove any of their
   capabilities (§2.2).
9. **A process does not rewrite material.** Phasing, canon, additive growth and cycle offsets change the
   relationship between voices, or how much of a phrase sounds. The kept phrase itself stays as it is. A process
   moves only when it is running or you move it, and it can always be held, reversed or returned.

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

### 2.2 Voices, techniques and processes

A **voice** plays material from the library, or follows another voice, through one **technique**. It also has a
**movement** setting and an output (MIDI port and channel).

Some techniques are **static**. They have a fixed relationship to their material: harmonize it, answer it, play it
in counterpoint. Others are **processes**. They have a position that moves over time: a phase offset, a stage of
growth, a point in a cycle. Every process is driven by the conductor in the same way (§2.2.2).

#### 2.2.1 The core techniques

They are listed below. Each preserves the existing capability in full, and adds live control where it is missing.

| Technique | Capabilities that must be preserved or added | Built from (existing) |
|---|---|---|
| **Play** (exact) | Material as kept. Rate, register, dynamics. | Steps, explicit layers |
| **Phase** (Reich) | A duplicate of the material, displaced against the original. **Continuous** (a slightly different tempo, linear or eased) or **discrete** (jumps by whole steps). Settings: rate of displacement, shift per stage, hold time at each stage, direction, number of stages. Afterwards it stabilizes, continues, returns or cycles. **Live, new:** start, hold the current relationship, advance or reverse one stage by hand, faster, slower, return to unison. | Phasing clock (continuous, smooth and discrete), `copyOf` |
| **Canon / interlock** (Glass) | Imitation with an adjustable time offset (in steps, beats or events). Interval (diatonic or chromatic), transposition, inversion (diatonic or chromatic, about an axis), retrograde, augmentation and diminution (any ratio), partial imitation (which notes are imitated), range handling. Interlocking: two voices sharing one cell, offset so their notes fill each other's rests. **Live, new:** change offset, interval or ratio at a boundary; hold; return. | Canon (event and pattern modes), Echo |
| **Additive / subtractive** (Glass) | Material grown or reduced element by element. Order (from the start, the end, the centre, a written list, at random, or by chance). Process (add, subtract, add then subtract, subtract then add). Repetitions per stage, elements per stage, minimum size, loop. **Live, new:** start, hold at any stage, advance or reverse one stage, repetitions between stages, return to the full or empty phrase. | Additive (Expand, Extend) |
| **Rests into notes** (Reich) | The full time span of the material is kept, with notes revealed in place of rests, or rests filled with copies of earlier notes. This builds a pattern up from silence, or dissolves one back into it, under the same live control as additive. | Additive (Reveal, Fill) |
| **Independent cycles** (isorhythm) | Pitch cycle (color) and rhythm cycle (talea) of independent lengths. Either may come from another voice's material. Rotation of each, an accent cycle of its own (on/off or graded), Euclidean taleas. **Live, new:** rotate either cycle, change its length, hold or realign. | Isorhythm |
| **Tintinnabuli** (Pärt) | M-voice (from material, or one of the melodic modes) and T-voice. Positions (fixed or alternating), superior and inferior, the stepwise process, octave and unison policy, register policy, the T-triad or the current chord, phrase reset, durations. | Tintinnabuli, TintMelody modes |
| **Ostinato** (Frahm) | See §2.2.3. | Turing (locked), Euclidean accents, Drone pedal, a new ostinato builder |
| **Harmonize** | Voice-led chords, pedal and bass under a melody, collection fit. | Chords, Drone |
| **Counter** | A complementary line against one or more voices. Species ratio, own rhythm or against, opening. | Counterpoint |
| **Delay as structure** | See §2.2.4. | Delay model, delay awareness, MIDI echo |

These techniques combine freely, because they act on shared material. For example: a recorded motif, duplicated
into a second voice with *Phase*, a third voice harmonizing the first with *Tintinnabuli*, and the whole played
through a dotted-eighth delay that the voices leave room for.

#### 2.2.2 Directing a process

Every process has the same small set of controls. They appear only where they make sense.

| Control | Meaning | Applies to |
|---|---|---|
| **Start** / **Stop** | The process moves, or stands still where it is. | All processes |
| **Hold** | Stays at the current stage or relationship indefinitely: the "interesting intermediate state". | All |
| **Advance** / **Back** | One stage forward or back by hand, at the next boundary. | Discrete phase, additive and subtractive, rests into notes, cycle rotation |
| **Faster** / **Slower** | Rate of displacement, or repetitions per stage. | Continuous phase, additive, rests into notes |
| **Return** | Back to the starting relationship (unison, full or empty phrase, aligned cycles), at a boundary or gradually. | All |
| **Reverse** | Runs the process the other way from where it stands. | Phase, additive and subtractive, rests into notes |

A process's position (phase offset, stage, cycle rotation) is part of the voice's state. It is saved with the piece
and undone with its own history, separate from the material's. Directing a process never changes the material, and
a direction on the material never resets the process. Changes land at the next step, beat, bar or cycle, as
Variation's do.

#### 2.2.3 Ostinato (Frahm)

This is a technique in its own right, because it is not just repetition. It combines:
- strong rhythmic identity: a cell of 8–16 steps, with meaningful **accents** (an independent accent cycle) and
  gate shape;
- a **limited vocabulary**: root, fifth, octave, perhaps one colour tone;
- **octave displacement**, as a pattern of its own (which notes jump an octave);
- **pedal tones**: a held or repeated bass under the figure, or the figure turning around a pedal;
- **arpeggiated forms** on the current chord;
- **very slow development**: one note or one accent changing after many repetitions, by Movement (*Restrained*) or by
  your direction, then returning.

It is built from the locked Turing register (a cell of fixed bits), Euclidean accent patterns, the Drone pedal, and a
new **ostinato builder**. The builder generates and edits the five components above separately, so each can be
directed separately: *same notes, new accents*, *move the octave jumps*, *add the pedal*. The `frahm_ostinato` and
`delay_ostinato` scenes are the reference for how it should sound.

#### 2.2.4 Delay as structure

In this music the delay is part of the rhythm. The capability is **kept and promoted** from an abstract feature to a
technique:
- the scene describes the external delay (time as a note value or in milliseconds, feedback, level);
- voices can leave room for its predicted echoes (density) and step off pitches that would clash with old echoes;
- MIDI echo voices play real, controllable repeats inside the sequencer (time, count, feedback, transposition per
  repeat).

**New:** delay time chosen musically, as a dotted eighth, a triplet quarter or a phase-like near-miss, as part of
setting up an ostinato or a phase.

### 2.3 Generators become sources of seeds

Generators stop playing continuously. They produce a phrase when you press **Generate** or **More like this**:

| Source | Contribution to a seed |
|---|---|
| Motif generation (Satie) | Melodic seeds within a restricted vocabulary, with phrase endings. |
| Tintinnabuli melodic modes and pendulum contours | Contour archetypes: arch, ascent, descent, around a centre. |
| Turing (locked) | Ostinati with a recurring cell. |
| Euclidean | Rhythmic cells. |
| Markov (later) | *More like this*, trained only on phrases you kept. |

Generate takes two independent choices:
- **what to make**: the material type, such as a motif, an ostinato, a bass figure, a rhythmic figure or a
  progression;
- **a Character**: the expressive qualities, such as contemplative, driving or sparse. Each sets vocabulary, register,
  density and rests with good defaults.

The defaults matter: one touch must already sound considered. Generate's success depends on the quality of these
seeds more than on anything else. Generate never selects a technique. You apply phasing, a canon or an additive
process to the result deliberately.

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
- **follow**: Canon, or the same rhythm;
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

*As built (step 3 of the next phase):* the ensemble gestures are four direction axes on Perform (Activity,
Independence, Stability, Pace), each a fixed blend of macros, read back in words from the live macro values, and
recordable as looping automation of those macros. The axes are the only surface for the macros; the macros
themselves are not shown. Dynamics, register and tempo stay as they are (velocity through relationships, octave on
Arrange, tempo on Perform). See docs/UNIFIED.md, "Direction".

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
| External-delay model and delay awareness (density, stale-echo pitch) | **Keep**: promoted | Delay is part of the rhythmic structure of this music. It becomes the *Delay as structure* technique (§2.2.4). |
| Controller-output lanes driven by modulation sources | **Remove** | Depend on modulation, which goes. CC output from gestures may return. |
| Per-note exceptions in scenes | **Remove** | Superseded by editing phrases directly. |
| Scene transitions | **Remove** for now | A scene becomes a piece rather than a preset to switch between. Could return. |

### 3.2 Engines

| Engine | Verdict | New role |
|---|---|---|
| Steps | **Adapt** | *Play*: the core technique. |
| Phasing (voice clock: continuous, smooth, discrete) | **Keep**: core | *Phase*. Live transport is added (§2.2.2). |
| Canon (event and pattern modes; interval, inversion, retrograde, augmentation and diminution, partial imitation) | **Keep**: core | *Canon / interlock*. Interlocking is added explicitly, along with live changes of offset, interval and ratio. |
| Additive (Expand, Extend, Reveal, Fill; every order and process) | **Keep**: core | *Additive / subtractive* and *Rests into notes*. Live transport is added. **Correction:** the first draft dropped the order and fill modes, but Reveal and Fill are Reich's rest replacement and stay. |
| Isorhythm | **Keep**: core | *Independent cycles*. Live rotation, length and realignment are added. |
| Tintinnabuli (T-voice) | **Keep**: core | *Tintinnabuli*. |
| Tintinnabuli melody modes | **Keep**: core | The M-voice side of *Tintinnabuli*, and contour archetypes for Generate. |
| Turing (locked register) | **Adapt** | The cell inside *Ostinato*, and a seed source. It is no longer a free-running random voice. |
| Euclidean | **Adapt** | Taleas for *Independent cycles*, accent patterns for *Ostinato*, rhythmic cells for Generate. |
| Drone | **Adapt**: merged | Pedal and bass in *Harmonize* and *Ostinato*. |
| Echo (MIDI echo) | **Keep** | Part of *Delay as structure*. Decaying repeats also serve *Canon*. |
| Chords | **Keep** in *Harmonize* | Voice-led chords. |
| Counterpoint | **Keep** as *Counter* | A complementary line. |
| Motif (Satie) | **Adapt**: split | Its developments become the Develop, Answer and Reharmonize directions. Its generation becomes a seed source. Its A A′ B forms inform the library. It is no longer a voice type. |
| Markov | **Adapt, deferred** | *More like this*, trained on kept phrases. It is not in the prototype. Removed if it doesn't prove itself. |
| Pendulum | **Remove** | One contour archetype survives in Generate. The engine adds nothing the core techniques need. |
| Cellular automata | **Remove** | Arbitrary output, with no collaborative role. |

The result is a set of named techniques that act on shared material, and that you invoke and direct deliberately:
- **Processes:** Phase, Canon/interlock, Additive/subtractive, Rests into notes, Independent cycles.
- **Static techniques:** Play, Tintinnabuli, Ostinato, Harmonize, Counter, Delay as structure.

Three engine types go: Pendulum, Cellular, and Motif as a voice type. Every technique of Reich, Glass, Pärt and Frahm
in the requirements survives with its full capability.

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

- **Presets** (34 scenes, 3 variants, 5 performances): **remove** most of them. Keep one reference scene per core
  technique, rewritten in the new format as demonstrations and Discover sources:
  - Reich phase: Phase.
  - Glass Canon: Canon and interlock.
  - Additive motion: Additive and subtractive, and rests into notes.
  - Isorhythmic study: Independent cycles.
  - Tintinnabuli duet: Tintinnabuli.
  - Frahm Ostinato and Delay ostinato: Ostinato, Delay as structure.
  - Species counterpoint: Counter.
  - Gymnopédie: harmony and Gravity.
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

### 3.7 Removed, first round (app surfaces)

- Compose: the classic boxed shell and its shell setting (the ink page is the page); the Touch surface (the Score
  surface does everything it did).
- Performance: the macro panel (pinned faders, *Also moving*, Record moves, Modulate, Customize, All controls),
  the form timeline and form editor, the voice catalog (*Add a voice*), the voice-definition editor and its
  pattern page, favourites and tags in the header.
- Scenes: the built-in preset library, its tags, favourites, recent list and search, and *New scene*. The page
  lists your own scenes to open, rename and delete. The built-in scenes stay in the app: Compose starts from one.
- Files: Controls.swift, FormEditor.swift, VoiceCatalog.swift, VoiceEditor.swift. The self-test's form, catalog
  and definition checks went with them.

Still to come (engine, scene format, presets, plug-in): §3.1–3.4 and §3.6, in a later round.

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
3. **Accompany**: voice 2 is *Tintinnabuli*, *Harmonize* (chords), *Counter*, or *Canon* (a simple answer at an offset).
4. Directives on either voice, at the next bar: **Develop**, **Simplify**, **Answer**, **Hold**, **Undo**, **Keep**.
5. The library holds what you kept. You can return to an earlier phrase.

The prototype does not include the process techniques, but its voice model is the one they need: a voice is
material plus a technique plus a process position. Whether *duplicate into another voice and start Phase* fits
naturally is a test of the prototype's architecture. The first process technique to follow it is **Phase**, then
**Additive**.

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

### 5.1 As built

- **Compose** is the app's first page; it plays `presets/compose.json` (A aeolian, 80 bpm). Performance and Scenes
  are unchanged.
- Phrases live in the core (`phrase.hpp`). A phrase is a monophonic line on a sixteenth grid, in seven scale degrees
  (in a scale of another size, read as docs/SCALES.md describes).
  Its `shape` (rhythm cell, contour, repetition plan) is kept apart from its `surface` (the pitches drawn within it).
  The functions are pure and deterministic: generate (Motif, Ostinato or Bass line; Contemplative, Driving, Sparse or
  Tender; 1, 2 or 4 bars), more like this (a new surface on the same shape), develop (one named step that keeps the
  length: sequence, ornament, turned ending, fragment, new ending, octave, rhythm), simplify (the weakest notes
  metrically go, and the notes before them sound on), answer (question and answer; the answer closes on the tonic).
- A phrase reaches a voice through the variation path (`VaryMemOp::Phrase`). The host hands the pattern to the
  real-time thread, and the phrase lands at the next bar line, or at once while stopped. Undo and Stop/Play carry it,
  as for a variation. Hold drops a change still waiting.
- **Ensemble** (docs/ENSEMBLE.md, stage A): the melody and up to seven players, shown as a row of tiles under the
  melody. "+" adds a player (T-voice, Counter-line, Canon, Phase, Harmonize, Process, Second melody) or begins from a
  line-up (Phase pair, Canon trio, Tintinnabuli, Glass, Chorale, Counterpoint); tapping a tile opens that player's
  panel. Each player has a technique, a source (the melody or an earlier player), its own MIDI channel (the first
  free one, in order of adding), an octave, mute and solo. The tile's light shows when it sounds.
  - The ensemble is written as a scene (`Ensemble.swift`) and handed to the engine at the next bar line. A voice
    written as before plays straight on, keeping its phrase, its phasing, its cycle count and everything set live
    (channel, octave, mute, the key); a player's settings that are written in the scene (a canon's delay, a T-voice's
    side, counterpoint's rules, a source) write that player again.
  - A player that plays its source's phrase (Phase, Process, Harmonize) comes in where its source's pattern comes
    round, so it starts in line with it; a Second melody comes in at the next bar line. The tile says "coming in"
    until then.
  - Removing a player hands whoever followed it to what it followed.
- **Ostinato** (a player; docs/ENSEMBLE.md stage B): a figure built from layers that each keep their own cycle —
  notes (root and fifth, triad, seventh, suspended, five notes; up, up and down, leaping), a Euclidean rhythm
  (notes in so many sixteenths, turned, syncopated), accents every 3/4/5/7 notes, octave displacements, a pedal (every
  2nd/3rd/4th note, or held below). The panel says when the whole comes round. A delay time (⅛, dotted ⅛, ¼, dotted ¼)
  is composed into the rhythm: notes an echo would cover are left out. Echoes come from your own delay (only the dry
  notes are sent) or are written as MIDI; the music is the same either way. *Develop* makes one change at a time, each
  stage playing a set number of cycles; Stay, Stage back, Stage on, Turn round, As written and Another way direct it.
  Line-ups "Ostinato and bass" and "Through a delay" start from it.
- **The key moving** (docs/ENSEMBLE.md stage C): Move key carries the music into another key; Rehear keeps the
  melody's pitches and puts another key under them (C major material heard over A aeolian, F lydian, D dorian), the
  harmony, bass, ostinato and T-voice changing with it. Left to move by itself: how often (bars, the melody's cycle,
  irregular), how far (near, middle, far), how strongly drawn home, clear or veiled arrivals, how often a move
  rehears rather than carries, and whether the Harmonize bass holds a pedal through each arrival.
- **Your vocabulary** (docs/ENSEMBLE.md stage D): phrases kept in the library, and at half the weight melodies let
  play twice round, teach it a way of writing — motion, rhythm, register, endings, repetition, touch. New material
  leans Standard, Blend or Mine: Generate, More like this and Develop choose among more candidates the one nearest it;
  an ostinato's development and a build-up's order lean the same way. What it has learned can be read, and learning can start
  again.
- **Counter-line against everyone**: written against its source and up to three other players at once (or its
  source alone).
- **Kept between launches**: the ensemble, its phrases and settings, the key's motion and the tempo come back as
  they were left. **Export** adds a score (MusicXML) of the last recording, a part a voice.
- **Take from keyboard**: while playing, the last 1, 2 or 4 bars played on a keyboard become the phrase, quantized to
  sixteenths.
- **Keep** stores the phrase in a library on the device. From there it goes back to either voice.
- Undo is the page's own history of phrases for each voice, so it always matches what is drawn.
- Phrase times are in ticks (480 to the quarter). The generator still thinks in sixteenths, but nothing stored is
  tied to that grid, so notation and finer rhythm can come later without changing the representation.
- **Hear what you play** (Settings menu): a keyboard is heard on this iPad, sent to MIDI out, or not at all. "On this iPad" is heard even when Preview sound is off. Sent to MIDI
  out, it never goes back to the device it came from, so a synth with its own keys does not double.
- **Phase** (a player): a copy of its source's phrase drifts against it. *Gliding* moves the copy smoothly
  over a set time (Reich's *Piano Phase*); *By steps* jumps a whole sixteenth at a time. Go lets it drift by itself
  (each step drifts over its time, then stays in place for its hold); Hold stops it where it is; Step ahead and Step
  behind move one step; Return glides (or jumps) back to unison; Reverse changes direction. The offset is shown in
  steps.
  - *Pace*: the time each step takes, from ¼ bar to 256 bars (at 80 bpm in 4/4, ¾ s to 12 min 48 s a step), shown in
    bars and in seconds at the tempo. Gliding, it is the glide's length, and *Then stays in place for* (none to 32
    bars) pauses after each step; set it to none for an unbroken drift. By steps, it is the wait between jumps. A
    step is a sixteenth: at 128 bars a step (6 min 24 s at 80 bpm) the copy is at most 20 ms off after 40 s (less, as the
    glide eases in), about where the two parts are first heard to part. A new pace is taken at once, mid-glide or mid-wait (the glide under way stops
    where it is and the next begins at the new pace).
  - The pace is kept with the player (saved with the piece, its arrangements and sections) and given to the engine
    live each time what is live is set again; the scene is written the same whatever the pace, so changing it never
    restarts the copy. A piece made before keeps 4 bars and 4 bars, as the scene writes it. A new phrase lands in both voices at the same bar and keeps the
  offset. Several phasing players can drift against the same melody, each directed on its own.
- **Process** (each voice): a process runs on the phrase stage by stage, and each stage lands exactly where the
  voice's pattern comes round (the voice's cycle, not the bar line, since a stage can change the length).
  - *Grow cells* (Glass): the phrase falls into cells of two to four notes, each beginning on a beat where it can.
    It starts from one note in each cell; each stage gives a cell one more note (from the first cell on) until the
    phrase is as written, then each stage repeats one more cell once more (up to four times each). Below the
    written phrase the cells are shortened from the last cell back. The length changes with every stage, so the
    music falls across the bar lines, as in Glass.
  - *Build up* (Reich, Drumming): the cycle's length never changes. It starts from one note (the phrase's first
    downbeat); each stage replaces a rest with one of the phrase's notes, usually next to what is already there,
    until the pattern is whole, then takes them away again. *Another order* draws a new order.
  - Directed by: Go on / Stay, Stage on, Stage back (one stage, then it stays), Turn round, As written / Whole (back
    to the phrase, and it stays), how many times each stage plays (1 to 8 cycles), and at either end Turn back or
    Stop. Choosing a process starts it from its smallest stage, growing.
  - New material (Generate, Develop, a phrase from the library …) goes through the process at its current stage:
    the process carries on with what was asked for. Keep keeps the stage as it sounds.
  - Players that take their source's phrase follow its stages. A *Process* player is a copy of its source under a
    process of its own, so the same melody can be heard as written, in growing cells, and building up at once.
- **Staff** (each voice; Roll is the other view): the phrase on a staff in Bravura (SMuFL, SIL Open Font License),
  read only. Clef by register, key signature from the key and mode, time signature (a length off the bar shows its
  own meter: 3/8, 5/16 …), values split at the beat and the middle of the bar with ties, beams within the beat,
  accidentals against the key held through the measure, rests. The notes the last change brought are drawn in the
  accent colour. Where the music is shows as a line.
  - Notation is a reading, not the storage (core `notation.hpp`). The phrase keeps exact ticks; notation reads to
    the nearest sixty-fourth and spells the values. Tuplets or finer values change only that reading. Parts are a
    list, so a score of several voices is the same code with more parts.
  - **Export** writes the players that play phrases (melody, second melody, phase and process copies, the three
    harmony parts) as MusicXML 4.0 and as a standard MIDI file, and opens the share sheet (Files, AirDrop, a
    notation app). Each phrase repeats to the length of the longest.
  - **Record** captures the realized performance from the next bar line: every note every player sent, the engine's
    own (T-voice, counter-line, canon) and phasing drift included, one named track per voice on its channel, with
    tempo and meter. Export then adds it as "… performance.mid". A score of the recording is not written yet.
- **Harmonize** (a player): its source's phrase read in chords, played as three phrases below it (upper,
  middle, bass on channel 3), so the chords notate and export like any phrase (core `harmonize.hpp`). The melody is
  never changed. A reading chooses a chord for every slot (a bar, or half a bar) for the whole phrase at once: the
  chord that holds the melody's long and strong notes, moving to the next as the style prefers.
  - Styles: *Plain* (functional: fifths down, home at both ends), *Modal* (stepwise and plagal motion, no pull to a
    dominant), *Rich* (sevenths, a change on every slot), *Pedal* (the tonic held in the bass).
  - Texture: *Held* chords or *Pulsed* (eighths above, quarters in the bass). *Another reading* finds other chords
    that still hold the melody. The chords are shown as Roman numerals in the key that sounds.
  - It follows the melody: a new phrase, a development or a process stage is harmonized again and lands with it.
- **Key** (the key in the transport opens a panel). Nothing requires setting it; the scene starts in A Aeolian.
  - *Direct it*: Brighter and Darker (the next mode around the same tonic: Lydian … Locrian), Up or Down a fifth,
    Relative (major or minor), Home. Changes land at the next bar line; phrases are in degrees, so they follow.
  - *Let it move by itself*: every eight bars a near key (a mode brighter or darker, a fifth, the relative), drawn
    home the further it has gone.
  - *Open: no home note*: pentatonic, whole tone or octatonic. New phrases do not close on the tonic, and moving by
    itself drifts the collection by a half or whole step.
  - *Choose*: any tonic and mode by hand.

## 6. Open questions for you

1. **Characters:** which four to six should Generate start with? Some suggestions: *Contemplative*, *Driving*,
   *Sparse*, *Bright*, *Dark*, *Tender*. These are expressive qualities. Material type (motif, ostinato, bass figure,
   progression) is a separate choice.
2. **Keyboard recording:** should a recording be quantized to the grid, or kept as played with the timing feel
   preserved?
3. **Presets:** are those five the right ones to keep, or should every preset go?
4. **Form and automation:** do they go now, or wait until arrangement in the new model is designed?
5. **Order after the prototype:** I propose Phase first, then Additive and rests into notes, then Ostinato, then
   Independent cycles. Does that match your priorities?
