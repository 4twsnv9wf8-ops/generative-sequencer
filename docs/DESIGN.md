# Numerus: interface design direction

Status: partly built, partly superseded. The principles and the light/dark switch are built; palette, type and navigation now follow the ink shell (docs/UNIFIED.md) and the stages (docs/DIRECTION.md). The Performance controls, fader and scene browser below were not built. The concept canvas is "Numerus — home page, three directions", page "Revised direction". The code before the redesign is on the branch `checkpoint/before-redesign`.

## Principles

- An instrument, not a dashboard. The references are Braun and Rams, Bauhaus, Olivetti, Swiss modernism and Monome.
- Group by alignment, whitespace, type and fine rules. Avoid rounded cards, shadows, glows, gradients and textures.
- The interface becomes interesting because of what the music is doing, not because of decoration.
- Legibility and touch come first: text at least 12 pt, and 15–18 pt for anything read while playing. Touch targets are at least 44 pt. Text contrast is at least 4.5:1 in both appearances, so the app stays comfortable in a dim studio.

## Appearance

(Superseded by the ink shell, docs/UNIFIED.md: this is the earlier Paper/Studio palette.)

Light and dark are one design system with the same type, proportions and layout. Only the palette changes. The user chooses with a switch.

| Role | Light | Dark |
|---|---|---|
| Ground | ivory #EEE9DD | warm charcoal #2A2925 |
| Surface (top bar, tone changes) | limestone #E2DCCD | #33322C |
| Ink | graphite #343731 | ivory #E6DFCE |
| Quiet text | #5C6054 | #A8A291 |
| Rules | #C6BFAF | #4D4B42 |
| Fader track | #A3A092 | #6A675B |
| Range band | olive at 22% | ivory at 13% |
| Accent (live value, current, playing) | vermilion #A44F38 | ochre #C9A06A |

## Type

(In the ink shell: one sans, Helvetica Neue for now, in two weights, with tabular figures; see docs/UNIFIED.md.)

All three are system fonts, so nothing needs licensing:

- **Avenir Next** for the interface text.
- **New York** for composition titles.
- **System monospaced digits** for tempo, position and values.

Use a sentence-case, human name for every control, for example "Phrase length", never `phraseLength`.

## Navigation

Show only pages that exist. As built, the top bar shows the stages, numbered in order (1 Line, 2 Arrange, 3 Form, 4 Perform), then the transport, Library, Save… and Settings (MIDI out, preview sound, clock, appearance).

## Performance page

The page answers three questions in order:

1. **What is playing:** the composition title, transport, tempo (swipe), bar and beat, key and chord.
2. **Where it is:** the form as a thin proportional timeline.
3. **What the voices are doing and how to change it:** voices on the left as small piano rolls of real notes, and performance controls on the right.

## Performance controls

- Each scene saves its own pinned layout of up to eight controls. The user customizes it, and "Reset to scene layout" restores the scene's own.
- A control that the form, a recorded loop or a modulator is moving is always visible. "Also moving" lists the unpinned ones, each with a Pin button. Setting: "Always" (default) or "Pinned only".
- "All controls" lists every live control: the nine macros, plus Gravity, Chromaticism, Harmony tension, Harmony rate and Tension budget.

## Fader

A flat vertical fader with calibration ticks (major ticks at 0, 0.5 and 1), a 2 pt track, and the name above and the value below.

| Mark | Meaning |
|---|---|
| Handle (solid, slightly rounded) | The setting: the hand's, the loop's or the form's |
| Dot (accent) | The live value the music hears, with the modulator applied. It glides between frames; a stepped shape steps |
| Band (pale, centred on the track) | The range of movement: the modulator's swing, or the loop's range |
| Ring (accent outline) | Where the form is taking the control |
| Grey outline band | A loop waiting while the hand holds the control |
| Hollow handle at zero | Off in this scene |

The value shown is always the setting. The caption says what moves it, for example "LFO 7 bars, now 0.70".

## Scenes

(Not built. The Library lists saved pieces and kept passages; the scene browser below was not made.)

The browser shows tags instead of fixed categories, with favourites, recently played and user tags. Built-in tags replace title prefixes, so "Satie Mode: Gnossienne" becomes "Gnossienne", tagged satie.

## Engine data still needed

- The loop's range in the snapshot.
- The form's destination value for each macro.
- Gravity, Chromaticism, Harmony tension and rate, and Tension budget as snapshot values.
