#!/usr/bin/env python3
"""Measurements the Satie source pack asks for, from a genseq render log.

    python3 tools/satie/metrics.py presets/satie_gymnopedie.json renders/satie_gymnopedie.txt [--melody Melody] [--chords Accompaniment]

(The render logs are not kept in the repository: tools/render-all.sh, or genseq-render --log, makes them.)

Reports, per voice: notes per bar, register (low / median / high). For the melody voice: phrase
durations (notes separated by at least one beat of the voice's own silence), and the fraction of time
it rests while other voices sound (melodic-only rest). For the whole scene: the fraction of time nothing
sounds (ensemble rest). For a chordal voice: onsets per bar, chord changes per bar, common tones kept
between successive different sonorities, and the mean voice-leading distance (semitones per voice).
Times in the log are performed times (humanised); measurements use a 1/48-beat grid.
"""
import json, re, statistics, sys
from collections import defaultdict

NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
LINE = re.compile(r"^\s*(\d+):(\d+\.\d+)\s+(.+?)\s+ch(\d+)\s+(on|off)\s+([A-G]#?)(-?\d+)\s+(\d+)")


def midi(name, octave):
    return NAMES[name[0]] + (1 if name.endswith("#") else 0) + 12 * (int(octave) + 1)


def load_scene(path):
    text = re.sub(r"^\s*//.*$", "", open(path).read(), flags=re.M)
    return json.loads(text)


def parse(log, bpb):
    ev = []
    for l in open(log):
        m = LINE.match(l)
        if not m:
            continue
        bar, beat, voice, ch, kind, n, o, vel = m.groups()
        t = (int(bar) - 1) * bpb + float(beat) - 1
        ev.append((t, voice.strip(), kind == "on" and int(vel) > 0, midi(n, o), int(vel)))
    return ev


def notes_of(ev):
    """(voice, start, end, pitch, vel) from on/off pairs."""
    held, out = {}, []
    for t, v, on, p, vel in ev:
        k = (v, p)
        if on:
            if k in held:
                s, vv = held.pop(k); out.append((v, s, t, p, vv))
            held[k] = (t, vel)
        elif k in held:
            s, vv = held.pop(k); out.append((v, s, t, p, vv))
    end = max((e[0] for e in ev), default=0)
    for (v, p), (s, vv) in held.items():
        out.append((v, s, end, p, vv))
    return out, end


def name(m):
    return ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"][m % 12] + str(m // 12 - 1)


def main():
    args = sys.argv[1:]
    scene, log = load_scene(args[0]), args[1]
    opt = {args[i]: args[i + 1] for i in range(2, len(args) - 1, 2)}
    bpb = scene.get("beatsPerBar", 4)
    ev = parse(log, bpb)
    notes, end = notes_of(ev)
    bars = end / bpb
    voices = sorted({n[0] for n in notes}, key=lambda v: min(n[1] for n in notes if n[0] == v))
    print(f"{scene['name']}: {bars:.1f} bars of {bpb}/4 at {scene.get('tempo')} BPM")
    for v in voices:
        ps = [n[3] for n in notes if n[0] == v]
        onsets = sorted({round(n[1], 2) for n in notes if n[0] == v})
        vels = [n[4] for n in notes if n[0] == v]
        print(f"  {v:<22} notes/bar {len(ps) / bars:5.2f}  onsets/bar {len(onsets) / bars:5.2f}  register {name(min(ps))}–{name(int(statistics.median(ps)))}–{name(max(ps))}"
              f"  velocity {min(vels)}–{max(vels)} (sd {statistics.pstdev(vels):.1f})")
    # time grid: which voices sound in each cell
    step = 1 / 48
    cells = int(end / step) + 1
    sounding = [set() for _ in range(cells)]
    for v, s, e, p, vel in notes:
        for i in range(int(s / step), min(cells, int(e / step))):
            sounding[i].add(v)
    ensemble_rest = sum(1 for c in sounding if not c) / cells
    print(f"  ensemble rest fraction {ensemble_rest:.3f}")
    mel = opt.get("--melody")
    if mel:
        only = sum(1 for c in sounding if c and mel not in c) / cells
        ns = sorted((n for n in notes if n[0] == mel), key=lambda n: n[1])
        phrases, cur, last_end = [], [], None
        for n in ns:
            if cur and n[1] - last_end >= 1.0:
                phrases.append(cur); cur = []
            cur.append(n); last_end = max(last_end or 0, n[2]) if cur[:-1] else n[2]
        if cur:
            phrases.append(cur)
        durs = [p[-1][2] - p[0][1] for p in phrases]
        gaps = [phrases[i + 1][0][1] - phrases[i][-1][2] for i in range(len(phrases) - 1)]
        holds = [p[-1][2] - p[-1][1] for p in phrases]
        print(f"  melody '{mel}': melodic-only rest fraction {only:.3f}; {len(phrases)} phrases; length beats "
              f"min {min(durs):.1f} median {statistics.median(durs):.1f} max {max(durs):.1f}; rests between "
              f"median {statistics.median(gaps) if gaps else 0:.1f} beats; final-note hold median {statistics.median(holds):.1f} beats")
    chv = opt.get("--chords")
    if chv:
        # the chord sounding at each attack (a bass-only attack keeps the chord above it)
        mine = [(s, e, p) for v, s, e, p, vel in notes if v == chv]
        times = sorted({round(s * 4) / 4 for s, e, p in mine})
        sons = [tuple(sorted({p for s, e, p in mine if s - 0.125 <= t < e - 0.125})) for t in times]
        changes, kept, total, dist = 0, 0, 0, []
        prev = None
        for s in sons:
            if prev is not None and set(x % 12 for x in s) != set(x % 12 for x in prev) and len(s) > 1 and len(prev) > 1:
                changes += 1
                kept += len(set(s) & set(prev)); total += max(len(s), len(prev))
                k = min(len(s), len(prev))
                dist.append(sum(abs(a - b) for a, b in zip(sorted(s)[-k:], sorted(prev)[-k:])) / k)
            if len(s) > 1:
                prev = s
        if mel:
            # the melody against the chord sounding under it, by duration: outside the chord, and a semitone
            # (or major seventh) against a chord tone
            outside = clash = total_t = 0.0
            for v, s, e, p, vel in notes:
                if v != mel:
                    continue
                under = {q % 12 for vv, ss, ee, q, _ in notes if vv == chv and ss <= s + 0.125 and ee > s + 0.125}
                if not under:
                    continue
                d = e - s; total_t += d
                if p % 12 not in under:
                    outside += d
                    if any((p - q) % 12 in (1, 11) for q in under):
                        clash += d
            pcs = sorted({p % 12 for v, s, e, p, vel in notes if v == chv})
            print(f"  melody against '{chv}': outside the chord {outside / max(total_t, 1e-9):.2f}; semitone clash {clash / max(total_t, 1e-9):.2f}"
                  f" (of sounding time); chord pitch classes {' '.join(name(60 + x)[:-1] for x in pcs)}")
        print(f"  chords '{chv}': attacks/bar {len(times) / bars:.2f}; changes/bar {changes / bars:.2f}; "
              f"common tones kept {kept / max(1, total):.2f}; voice-leading {statistics.mean(dist) if dist else 0:.2f} semitones per voice")


if __name__ == "__main__":
    main()
