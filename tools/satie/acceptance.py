#!/usr/bin/env python3
"""The Satie addendum's acceptance renders.

    python3 tools/satie/acceptance.py [build/genseq-render]

Writes renders/satie/: the Gnossienne scene with one seed under each chromatic mode (and with
ornaments off), and with strong and weak Gravity at a fixed chromaticism (a generated melody
over weighted harmony, since Gravity acts on choices). Each variant's scene
file is written next to its .mid and .txt, so any render can be reproduced or changed.
"""
import json, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RENDER = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "genseq-render")
OUT = os.path.join(ROOT, "renders", "satie")
BARS = "32"


def load(name):
    text = open(os.path.join(ROOT, "presets", name + ".json")).read()
    return json.loads(re.sub(r"^\s*//.*$", "", text, flags=re.M))


def melody(scene):
    return next(v for v in scene["voices"] if v["engine"] == "motif")


def write(name, scene, note):
    scene["name"] = f"Satie acceptance: {name}"
    path = os.path.join(OUT, name + ".json")
    with open(path, "w") as f:
        f.write("// " + note + "\n" + json.dumps(scene, indent=2, ensure_ascii=False) + "\n")
    subprocess.run([RENDER, path, "--bars", BARS, "-o", os.path.join(OUT, name + ".mid"),
                    "--log", os.path.join(OUT, name + ".txt")], check=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    # 1. one seed, chromaticism 0.6, every mode; and no ornaments
    for mode in ["off", "strict", "ornamental", "expressive", "modal", "ambiguous"]:
        s = load("satie_gnossienne")
        s["chromaticism"] = {"amount": 0.6}
        m = melody(s)
        if mode == "off":
            m.pop("ornament", None)
        else:
            m["ornament"] = {"mode": mode, "rate": 0.45, "length": "1/16", "resolution": "phrase" if mode == "ambiguous" else "immediate"}
        write(f"chromatic_{mode}", s, f"Gnossienne, seed {s['seed']}, chromaticism 0.6, ornaments: {mode}.")
    # 2. Gravity strong and weak, chromaticism fixed at 0.4 (ornamental). A motif voice offers
    #    Gravity only its transpositions, so this pair replaces the motif with a generated line that
    #    rewrites itself every cycle, and lets the harmony choose its chords: every choice is weighted.
    for name, g in [("strong", 0.9), ("weak", 0.1)]:
        s = load("satie_gnossienne")
        s["chromaticism"] = {"amount": 0.4}
        s["gravity"] = {"amount": g}
        s["harmony"] = {"mode": "weighted", "rhythm": ["2 bars", "1 bars"], "pedal": "I"}
        m = melody(s)
        for k in ("motif",):
            m.pop(k)
        m.update({"engine": "steps", "weights": "equal",
                  "steps": {"pitchLength": 7, "rhythmLength": 12, "density": 0.55},
                  "mutation": {"every": "cycle", "probability": 1.0, "count": 2},
                  "ornament": {"mode": "ornamental", "rate": 0.3, "length": "1/16"}})
        write(f"gravity_{name}", s, f"Gnossienne accompaniment, weighted harmony, a generated melody; seed {s['seed']}, Gravity {g}, chromaticism 0.4 (ornamental).")

if __name__ == "__main__":
    main()
