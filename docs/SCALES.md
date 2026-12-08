# Scale library

Pitch collections built into the engine (`core/src/pitch.cpp`). Intervals are semitones above the tonic; the note column spells each from C.

Entries marked *alias* have identical content to another entry and are hidden from the main picker (still loadable by key). Rotations of the same collection (e.g. Dorian vs. major) are kept, because they are musically distinct.

Where sources disagree, the convention used is noted. Those choices can be changed without affecting anything else.


## Traditional

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `major` | Major | 0 2 4 5 7 9 11 | C D E F G A B |  |
| `natural-minor` | Natural minor | 0 2 3 5 7 8 10 | C D E♭ F G A♭ B♭ |  |
| `harmonic-minor` | Harmonic minor | 0 2 3 5 7 8 11 | C D E♭ F G A♭ B |  |
| `melodic-minor` | Melodic minor | 0 2 3 5 7 9 11 | C D E♭ F G A B | Ascending form; also mode 1 of the melodic-minor family |
| `harmonic-major` | Harmonic major | 0 2 4 5 7 8 11 | C D E F G A♭ B |  |
| `major-pentatonic` | Major pentatonic | 0 2 4 7 9 | C D E G A |  |
| `minor-pentatonic` | Minor pentatonic | 0 3 5 7 10 | C E♭ F G B♭ |  |

## Diatonic

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `ionian` | Ionian | 0 2 4 5 7 9 11 | C D E F G A B | *alias of `major`*.  |
| `dorian` | Dorian | 0 2 3 5 7 9 10 | C D E♭ F G A B♭ |  |
| `phrygian` | Phrygian | 0 1 3 5 7 8 10 | C C♯ E♭ F G A♭ B♭ |  |
| `lydian` | Lydian | 0 2 4 6 7 9 11 | C D E F♯ G A B |  |
| `mixolydian` | Mixolydian | 0 2 4 5 7 9 10 | C D E F G A B♭ |  |
| `aeolian` | Aeolian | 0 2 3 5 7 8 10 | C D E♭ F G A♭ B♭ | *alias of `natural-minor`*.  |
| `locrian` | Locrian | 0 1 3 5 6 8 10 | C C♯ E♭ F F♯ A♭ B♭ |  |

## MelodicMinor

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `dorian-b2` | Dorian ♭2 | 0 1 3 5 7 9 10 | C C♯ E♭ F G A B♭ |  |
| `lydian-augmented` | Lydian augmented | 0 2 4 6 8 9 11 | C D E F♯ A♭ A B |  |
| `lydian-dominant` | Lydian dominant | 0 2 4 6 7 9 10 | C D E F♯ G A B♭ |  |
| `mixolydian-b6` | Mixolydian ♭6 | 0 2 4 5 7 8 10 | C D E F G A♭ B♭ |  |
| `locrian-nat2` | Locrian ♮2 | 0 2 3 5 6 8 10 | C D E♭ F F♯ A♭ B♭ |  |
| `altered` | Altered | 0 1 3 4 6 8 10 | C C♯ E♭ E F♯ A♭ B♭ | Super-Locrian |

## HarmonicMinor

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `locrian-nat6` | Locrian ♮6 | 0 1 3 5 6 9 10 | C C♯ E♭ F F♯ A B♭ |  |
| `ionian-augmented` | Ionian augmented | 0 2 4 5 8 9 11 | C D E F A♭ A B |  |
| `dorian-sharp4` | Dorian ♯4 | 0 2 3 6 7 9 10 | C D E♭ F♯ G A B♭ | Ukrainian Dorian |
| `phrygian-dominant` | Phrygian dominant | 0 1 4 5 7 8 10 | C C♯ E F G A♭ B♭ |  |
| `lydian-sharp2` | Lydian ♯2 | 0 3 4 6 7 9 11 | C E♭ E F♯ G A B |  |
| `ultralocrian` | Ultralocrian | 0 1 3 4 6 8 9 | C C♯ E♭ E F♯ A♭ A | Super-Locrian ♭♭7 |

## Pentatonic

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `egyptian` | Egyptian pentatonic | 0 2 5 7 10 | C D F G B♭ | Suspended pentatonic; rotation of major pentatonic |
| `hirajoshi` | Hirajoshi | 0 2 3 7 8 | C D E♭ G A♭ | Burrows convention; Sachs/Slonimsky variant is 0 4 6 7 11 |
| `insen` | Insen | 0 1 5 7 10 | C C♯ F G B♭ |  |
| `iwato` | Iwato | 0 1 5 6 10 | C C♯ F F♯ B♭ |  |
| `kumoi` | Kumoi | 0 2 3 7 9 | C D E♭ G A | Varies by source; this is the common Western-reference form |
| `yo` | Yo | 0 2 5 7 9 | C D F G A | Rotation of major pentatonic |
| `chinese` | Chinese pentatonic | 0 4 6 7 11 | C E F♯ G B | Lydian-type form; the gong mode is identical to major pentatonic |
| `blues` | Blues | 0 3 5 6 7 10 | C E♭ F F♯ G B♭ |  |

## Symmetric

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `whole-tone` | Whole tone | 0 2 4 6 8 10 | C D E F♯ A♭ B♭ | *alias of `messiaen-1`*.  |
| `half-whole-dim` | Half–whole diminished | 0 1 3 4 6 7 9 10 | C C♯ E♭ E F♯ G A B♭ | *alias of `messiaen-2`*.  |
| `whole-half-dim` | Whole–half diminished | 0 2 3 5 6 8 9 11 | C D E♭ F F♯ A♭ A B | Rotation of Messiaen mode 2 |
| `augmented` | Augmented | 0 3 4 7 8 11 | C E♭ E G A♭ B |  |
| `double-harmonic` | Double harmonic major | 0 1 4 5 7 8 11 | C C♯ E F G A♭ B |  |
| `hungarian-minor` | Hungarian minor | 0 2 3 6 7 8 11 | C D E♭ F♯ G A♭ B |  |
| `hungarian-major` | Hungarian major | 0 3 4 6 7 9 10 | C E♭ E F♯ G A B♭ |  |
| `neapolitan-major` | Neapolitan major | 0 1 3 5 7 9 11 | C C♯ E♭ F G A B |  |
| `neapolitan-minor` | Neapolitan minor | 0 1 3 5 7 8 11 | C C♯ E♭ F G A♭ B |  |
| `enigmatic` | Enigmatic | 0 1 4 6 8 10 11 | C C♯ E F♯ A♭ B♭ B |  |
| `persian` | Persian | 0 1 4 5 6 8 11 | C C♯ E F F♯ A♭ B |  |
| `prometheus` | Prometheus | 0 2 4 6 9 10 | C D E F♯ A B♭ |  |
| `bebop-major` | Major bebop | 0 2 4 5 7 8 9 11 | C D E F G A♭ A B |  |
| `bebop-dominant` | Dominant bebop | 0 2 4 5 7 9 10 11 | C D E F G A B♭ B |  |
| `gnossienne` | Gnossienne collection | 0 2 3 6 7 8 10 | C D E♭ F♯ G A♭ B♭ | Hungarian minor with a flat seventh (Satie addendum); on F: F G A♭ B C D♭ E♭ |

## Messiaen

| Key | Name | Intervals | From C | Notes |
|---|---|---|---|---|
| `messiaen-1` | Messiaen mode 1 | 0 2 4 6 8 10 | C D E F♯ A♭ B♭ | 2 transpositions |
| `messiaen-2` | Messiaen mode 2 | 0 1 3 4 6 7 9 10 | C C♯ E♭ E F♯ G A B♭ | 3 transpositions |
| `messiaen-3` | Messiaen mode 3 | 0 2 3 4 6 7 8 10 11 | C D E♭ E F♯ G A♭ B♭ B | 4 transpositions |
| `messiaen-4` | Messiaen mode 4 | 0 1 2 5 6 7 8 11 | C C♯ D F F♯ G A♭ B | 6 transpositions |
| `messiaen-5` | Messiaen mode 5 | 0 1 5 6 7 11 | C C♯ F F♯ G B | 6 transpositions |
| `messiaen-6` | Messiaen mode 6 | 0 2 4 5 6 8 10 11 | C D E F F♯ A♭ B♭ B | 6 transpositions |
| `messiaen-7` | Messiaen mode 7 | 0 1 2 3 5 6 7 8 9 11 | C C♯ D E♭ F F♯ G A♭ A B | 6 transpositions |

## Custom scales

Any 12-bit pitch-class set can be added at run time (`ScaleLibrary::addCustom`). The tonic is always included.

## Phrases in scales that do not have seven notes

Phrases (Line, the ostinato, Harmonize's parts, the pedal through an arrival) are written in seven degrees: the
tonic is degree 0 and 7, the fifth 4, and the phrase code's endings, answers and octaves count in sevens. In a
scale of another size (the pentatonics, whole tone, the octatonic scales, Messiaen's modes) a phrase is read in the
seven-note mode on the same tonic that shares most of its notes, preferring one whose third the scale has
(`phraseFrame`, `pitch.hpp`): major pentatonic in Ionian, minor pentatonic in Aeolian, whole tone in Lydian. Each
note then plays at the scale's nearest note. In a seven-note scale nothing changes.

The staff, MIDI export and the Harmonize chord names follow the same reading. A take from the keyboard in such a
scale comes back in seven degrees. Players that take their source's line as a motif
(Satie, Markov learning it, Pulse sounding it) get each of its notes as the degree of the scale it plays at, read
over the tonic chord, so they follow the melody's reading. Engine scenes, written in the scale's own degrees, are
not affected.

