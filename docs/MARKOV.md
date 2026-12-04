# Markov chains

A Markov voice (`"engine": "markov"`) learns which note tends to follow which, and how long notes and rests last. It then generates new lines with the same tendencies. It can learn from three sources:

- phrases written in the scene;
- a MIDI file;
- another voice as it plays. This includes a live keyboard voice, so it can answer a player in their own manner.

## How it works

**Two chains.** Pitch and rhythm are learned separately.

- **Pitch** works on scale degrees, from −16 to +15 around the voice's tonic. The next degree depends on the last one (`order` 1) or the last two (`order` 2, the default). Order 2 keeps a line's turns. For example, a line that rises to the sixth and turns back keeps doing so, where order 1 may turn anywhere.
- **Rhythm** works on lengths in voice steps: notes of 1–8 steps and rests of 1–8 steps. It uses `rhythmOrder` 1 (default) or 2.

**Falling back.** A context the chain has never seen falls back to a shorter one: order 2, then order 1, then the plain frequency of each state.

- If it knows nothing at all, a pitch comes from the voice's own weighted choice (its `weights`, `melodic` constraints and Gravity), and a rhythm is a note one step long. So a voice that has learned nothing yet still plays in the scale.

**Novelty.** `novelty` is the chance that a note ignores the chain and uses the voice's own choice. It lets a learned style stray a little.

**Change.** `change` is the chance that each event is drawn afresh.

- At 1 (the default) the line never repeats.
- At 0 the pattern (`length` events, default 16) loops like a locked Turing Machine.
- In between, the loop is rewritten slowly.

The Evolution macro moves `change`, the same way it moves a motif voice's development.

**Pattern memory.** The voice writes each event into its pattern. Step locks, snapshots, recall, takes and recording all work as for any pattern voice.

**Register.** MIDI material (a file, or a voice it listens to) is moved by whole octaves so that it sits in the middle of the voice's own range. A melody played high is answered in the voice's register. A generated note outside the range is folded back by octaves.

**Capacity.** Tables are fixed in size: 256 contexts per chain, with no allocation while playing.

- A full table keeps counting the contexts it has, and ignores new ones.
- When a count reaches its limit, the whole row is halved. Proportions stay the same, and old material weighs a little less.

## Scene

```json
{ "id": "line", "engine": "markov", "step": "1/8",
  "markov": { "order": 2, "rhythmOrder": 1, "change": 1.0, "novelty": 0.08, "length": 16,
              "learn": [ { "notes": [0, 1, 2, null, 4], "durations": [1, 1, 2, 1, 4] } ],
              "learnFile": "phrases.mid",
              "from": "kb", "listen": true } }
```

| Key | Meaning |
|---|---|
| `order` | Pitch context: 1 or 2 notes (default 2). |
| `rhythmOrder` | Rhythm context: 1 or 2 lengths (default 1). |
| `change` | Chance each event is drawn afresh, 0–1 (default 1). Moved by Evolution. |
| `novelty` | Chance a note is the voice's own choice instead of the chain's, 0–1 (default 0). |
| `length` | Events kept in the pattern (default 16). |
| `learn` | Phrases. Each has `notes` (scale degrees, note names, or `null` for a rest) and `durations` (steps or note values, longer than 8 steps counted as 8). No transition is learned across two phrases. |
| `learnFile` | A MIDI file, relative to the scene file. It can be a plain path, or `{ "file", "track", "channel" }` to take one track or channel. Its top line is learned: the highest note at each onset, with rests between notes, and a silence of two bars or more ending a phrase. The loader writes it into `learn` as MIDI pitches, so a saved scene carries the material with it. |
| `from` | A voice to learn from as it plays: its sounded notes, the top note of each chord, with lengths and rests measured in this voice's steps. |
| `listen` | With `from`: whether it is learning from the start (default true). |

Example presets:

- `presets/markov_modal_line.json`: written phrases.
- `presets/markov_answer.json`: answers a keyboard. To hear it without a keyboard, use `presets/performances/markov_answer_player.json`.

## Live control

| Command | Effect |
|---|---|
| `cmdMarkov(voice, MarkovOp::Learn, from, bars)` | Learns now what voice `from` sounded in the last `bars` bars, for example a phrase just played. |
| `cmdMarkov(voice, MarkovOp::Listen, 1 / 0)` | Starts or stops learning from the scene's `from` voice. Starting learns from that moment on; stopping keeps the style learned so far. |
| `cmdMarkov(voice, MarkovOp::Forget)` | Goes back to what the scene taught it (`learn`, `learnFile`). |
| `cmdMarkov(voice, MarkovOp::Clear)` | Forgets everything. |

In a performance:

```json
{ "bar": 17, "do": "markovLearn", "voice": "answer", "from": "kb", "bars": 4 }
```

`"markovListen"` (with `"value"`), `"markovForget"` and `"markovClear"` work the same way.

The model (both tables, the histories, and where listening has reached) is saved with the runtime state, so a resumed scene continues exactly.

## Interface (proposal)

- **Voice page.** A small transition grid shows the pitch chain: rows are the current degree, columns the next, and darkness is probability. The degrees actually played are traced over it.
- **Controls.** Order (1/2), Change (shared with Evolution) and Novelty as knobs. A Learn button learns the last N bars of a chosen voice. A Listen toggle, and Forget.
- **Learning count.** A counter shows how much has been learned, so a player can see the answer filling up.
