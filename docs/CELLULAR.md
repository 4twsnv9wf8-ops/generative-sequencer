# Cellular automata

A cellular voice (`"engine": "cellular"`) plays the cells of a cellular automaton. A new generation is computed every `every` cycles, so each pattern is heard `every` times before it changes.

## Elementary (one row)

A row of `width` cells, one cell per step. A live cell plays; a dead cell rests.

**Pitch.** Each live cell's neighbourhood picks its degree. The neighbourhood is left, self and right, read as a number from 0 to 7. A lone cell is 2, a cell with a neighbour to its right is 3, one with a neighbour to its left is 6, and one between two is 7. So the shape of the pattern becomes the shape of the melody. `degrees` maps the eight values to scale degrees; by default value n is degree n.

**Rule.** `rule` is Wolfram's numbering, 0–255. Some rules worth trying:

- **90:** Sierpinski's triangle from a single cell.
- **30:** chaotic, never settles.
- **110:** structures that travel.
- **184:** traffic.

## Life (a grid)

A grid `width` steps across and `rows` pitch rows high. Each live cell in a column sounds its row's degree, so a column is a chord. At most `maxNotes` notes sound together, taken from the lowest rows. By default the rows are a third apart (degrees 0, 2, 4, …); `degrees` sets them.

**Rule.** `lifeRule` gives the birth and survival counts, for example `"B3/S23"` (Conway's Game of Life, the default), `"B36/S23"` (HighLife) or `"B2/S"` (Seeds).

## Start, edges, renewal

**Start.** `start` is one of:

- `"centre"` (default): one live cell, in the middle row for a grid;
- `"random"`: `density` of the cells are alive;
- written rows of `x` (alive) and `.` (dead). For a grid this is a list of rows, the first the lowest.

**Edges.** `wrap` (default true) joins the edges. Without it, cells beyond the edges are dead.

**Renewal.** With `reseed` (default true), a generation that dies out, or repeats one of the last 16, starts again from a random row or grid. So the music never stops on silence or a fixed loop. Turn it off to hear a cycle as it is, for example a blinker alternating between a three-note chord and three single notes.

**Pattern memory.** Each generation is written into the pattern. Step locks keep their steps, and snapshots, recall and takes work as usual. The automaton (its cells, generation count and recent history) is saved with the runtime state.

## Scene

```json
{ "id": "ca", "engine": "cellular", "step": "1/16",
  "cellular": { "type": "elementary", "rule": 90, "width": 16, "start": "centre", "every": 1,
                "degrees": [0, 2, 1, 3, 4, 5, 6, 7], "wrap": true, "reseed": true } }
```

```json
{ "id": "life", "engine": "cellular", "step": "1/8", "mono": false,
  "cellular": { "type": "life", "lifeRule": "B3/S23", "width": 16, "rows": 7, "every": 2,
                "start": "random", "density": 0.3, "maxNotes": 3 } }
```

Example presets: `presets/cellular_sierpinski.json` and `presets/cellular_life_chords.json`.

## Interface (proposal)

- **Elementary.** The voice page shows the generations scrolling down as rows of cells, with the current row lit as it plays. Tapping a cell toggles it in the next generation.
- **Life.** The grid itself is the page, with the playing column lit.
- **Controls.** Rule (a dial with named stops), Every, Density, and a Reseed button.
