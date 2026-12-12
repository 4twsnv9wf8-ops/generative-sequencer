"""The manual's technique drawings (ink.py, art_i_*) for the app: each as its filled paths and signs, with a colour
role in place of a colour, so the app draws them in its own palette (Paper or Studio). Writes
apple/App/Numerus/techniques.json, which the app bundles.

usage: python3 -I tools/guide/app_art.py
"""
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ink  # noqa: E402

ROOT = HERE.parent.parent
OUT = ROOT / "apple/App/Numerus/techniques.json"
# the app's Technique, in order, and the drawing for each
NAMES = ["melody", "tvoice", "counter", "canon", "phase", "harmonize", "process", "second", "ostinato",
         "coincidence", "satie", "markov", "pulse", "chords", "drift"]
ROLES = {"#141414": "ink", "#656460": "quiet", "#A43D2A": "accent"}


def role(fill):
    if fill.upper() not in {k.upper() for k in ROLES}:
        raise SystemExit(f"a colour the app has no role for: {fill}")
    return next(v for k, v in ROLES.items() if k.upper() == fill.upper())


def drawing(name):
    svg = ink.ART[f"i_{name}"]().svg()
    vb = re.search(r'viewBox="0 0 ([\d.]+) ([\d.]+)"', svg)
    out = {"w": float(vb.group(1)), "h": float(vb.group(2)), "paths": [], "signs": []}
    for m in re.finditer(r'<path d="([^"]+)" fill="([^"]+)"', svg):
        pts = []
        for sub in re.findall(r"M[^MZ]*Z?", m.group(1)):
            nums = [float(x) for x in re.findall(r"-?[\d.]+", sub)]
            pts.append([round(v, 2) for v in nums])
        out["paths"].append({"role": role(m.group(2)), "shapes": pts})
    for m in re.finditer(r'<text x="([\d.]+)" y="([\d.]+)"[^>]*font-size="([\d.]+)" fill="([^"]+)"[^>]*>([^<]*)</text>', svg):
        out["signs"].append({"x": float(m.group(1)), "y": float(m.group(2)), "size": float(m.group(3)),
                             "role": role(m.group(4)), "text": m.group(5)})
    return out


def main():
    art = [drawing(n) for n in NAMES]
    OUT.write_text(json.dumps(art, separators=(",", ":"), ensure_ascii=False))
    print(f"{OUT.relative_to(ROOT)}  {OUT.stat().st_size // 1024} KB, {len(art)} drawings")


if __name__ == "__main__":
    main()
