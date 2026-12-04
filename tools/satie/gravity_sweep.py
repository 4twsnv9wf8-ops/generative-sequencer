#!/usr/bin/env python3
"""Gravity sweep (source reference pack, check 3).

    python3 tools/satie/gravity_sweep.py [--seeds N] [--bars B] [build/genseq-render]

Renders one scene at Gravity 0, 0.25, 0.5, 0.75 and 1.0 on the same seeds and reports, for the
melody, how often it sits on the tonic (tonic occupancy, by note count and by sounding time) and its
mean global instability, 1 − level/4, where level is Lerdahl's basic space for the key less one:
tonic 4, fifth 3, the tonic triad's third 2, other scale tones 1, chromatic tones 0. Also reports
how often a phrase (a run of notes ended by a rest of a beat or more) ends on the tonic.

The scene is C major over a held tonic chord, so the only thing pulling the line home is Gravity:
a generated melody (steps engine) that rewrites two of its seven pitches every cycle, with no
ornaments. Writes renders/satie/gravity_sweep/ (scene, one MIDI file per amount for the first
seed) and prints a table that docs/SATIE_CALIBRATION.md quotes.
"""
import argparse, json, os, re, statistics, subprocess, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "renders", "satie", "gravity_sweep")
LEVELS = [0.0, 0.25, 0.5, 0.75, 1.0]
LINE = re.compile(r"^\s*(\d+):(\d+\.\d+)\s+(.+?)\s+ch(\d+)\s+(on|off)\s+([A-G]#?)(-?\d+)\s+(\d+)")
PC = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}
LEVEL = {0: 4, 7: 3, 4: 2, 2: 1, 5: 1, 9: 1, 11: 1}          # C major: Lerdahl's basic space − 1


def scene(g, seed):
    return {
        "name": f"Gravity sweep {g}", "seed": seed, "bpm": 72, "meter": "4/4", "key": "C", "scale": "major",
        "gravity": {"amount": g},
        "voices": [
            {"id": "pad", "name": "Pad", "engine": "steps", "channel": 1, "step": "1/1", "register": "C3",
             "pattern": {"pitch": [[0, 2, 4]], "rhythm": "x"}, "velocity": [50, 50]},
            {"id": "mel", "name": "Melody", "engine": "steps", "channel": 2, "step": "1/8", "register": "C5",
             "range": ["G4", "C6"], "weights": "equal",
             "steps": {"pitchLength": 7, "rhythmLength": 12, "density": 0.6},
             "mutation": {"every": "cycle", "probability": 1.0, "count": 2}},
        ],
    }


def analyse(log, bar_beats=4):
    ons, held = [], {}
    for l in open(log):
        m = LINE.match(l)
        if not m or m.group(3) != "Melody":
            continue
        t = (int(m.group(1)) - 1) * bar_beats + float(m.group(2)) - 1
        pc = PC[m.group(6)]
        if m.group(5) == "on" and int(m.group(8)) > 0:
            held[(pc, m.group(7))] = len(ons); ons.append([t, pc, None])
        elif (pc, m.group(7)) in held:
            ons[held.pop((pc, m.group(7)))][2] = t
    ons = [o for o in ons if o[2] is not None]
    if not ons:
        return None
    tonic_n = sum(o[1] == 0 for o in ons) / len(ons)
    dur = sum(o[2] - o[0] for o in ons)
    tonic_t = sum(o[2] - o[0] for o in ons if o[1] == 0) / dur
    inst = statistics.mean(1 - LEVEL.get(o[1], 0) / 4 for o in ons)
    ends, tonic_ends = 0, 0
    for a, b in zip(ons, ons[1:] + [None]):
        if b is None or b[0] - a[2] >= 1.0:
            ends += 1; tonic_ends += a[1] == 0
    return tonic_n, tonic_t, inst, tonic_ends / max(1, ends)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("render", nargs="?", default=os.path.join(ROOT, "build", "genseq-render"))
    ap.add_argument("--seeds", type=int, default=40)
    ap.add_argument("--bars", type=int, default=32)
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        for g in LEVELS:
            res = []
            for seed in range(1, a.seeds + 1):
                path = os.path.join(tmp, "s.json"); log = os.path.join(tmp, "s.txt")
                json.dump(scene(g, seed), open(path, "w"))
                args = [a.render, path, "--bars", str(a.bars), "--log", log]
                if seed == 1:
                    keep = os.path.join(OUT, f"gravity_{g:.2f}")
                    json.dump(scene(g, seed), open(keep + ".json", "w"), indent=2)
                    args += ["-o", keep + ".mid"]
                subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
                r = analyse(log)
                if r: res.append(r)
            cols = list(zip(*res))
            rows.append((g, len(res), *[(statistics.mean(c), statistics.pstdev(c)) for c in cols]))
    print(f"Gravity sweep: {a.seeds} seeds × {a.bars} bars, C major over a held tonic chord, generated melody")
    print("  G     seeds  tonic (notes)    tonic (time)     instability      phrase ends on tonic")
    for g, n, tn, tt, ins, pe in rows:
        print(f"  {g:<5} {n:>5}  {tn[0]:.3f} ± {tn[1]:.3f}    {tt[0]:.3f} ± {tt[1]:.3f}    {ins[0]:.3f} ± {ins[1]:.3f}    {pe[0]:.3f} ± {pe[1]:.3f}")


if __name__ == "__main__":
    main()
