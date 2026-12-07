#!/usr/bin/env python3
"""Describes a recorded example over its whole length, in the wear test's terms (docs/UNIFIED.md, "Over 64 bars").

    python3 tools/listening/profile.py listening/1-drift.mid --bpm 108 --beats 4

For each MIDI channel, bar by bar: a repetition (the same notes as a bar at most 16 before, at that period), a
recurrence (the same as an earlier bar further back), a transformation (the same rhythm, or at least half the same
notes, as an earlier bar), new, or silence. Then the runs, and every minute: notes and pitches sounding. It
describes; it does not judge. The bar grid comes from --bpm and --beats: a section with its own tempo moves the
grid, so read a long run of "new" after a tempo change with that in mind.
"""
import argparse, os, sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "render-audio"))
from render_audio import parse_midi  # noqa: E402

KINDS = {"n": "new", "t": "transformed", "c": "recurs", "r": "repeats", "s": "silent"}


def bars(notes, ch, bar_s, count):
    out = [frozenset() for _ in range(count)]
    tmp = [set() for _ in range(count)]
    for c, pitch, _vel, on, _off in notes:
        if c != ch:
            continue
        b = int(on // bar_s)
        if 0 <= b < count:
            tmp[b].add((round((on - b * bar_s) / bar_s * 96), pitch))
    for i, s in enumerate(tmp):
        out[i] = frozenset(s)
    return out


def derived(a, b):
    if not a or not b:
        return False
    if {t for t, _ in a} == {t for t, _ in b}:
        return True
    return len(a & b) / len(a | b) >= 0.5


def classify(hs, window=16):
    kinds = []
    for i, h in enumerate(hs):
        if not h:
            kinds.append(("s", 0)); continue
        p = next((p for p in range(1, min(window, i) + 1) if hs[i - p] == h), 0)
        if p:
            kinds.append(("r", p)); continue
        if any(hs[j] == h for j in range(i)):
            kinds.append(("c", 0)); continue
        if any(derived(h, hs[j]) for j in range(i)):
            kinds.append(("t", 0)); continue
        kinds.append(("n", 0))
    return kinds


def runs(kinds):
    out, i = [], 0
    while i < len(kinds):
        j = i
        while j + 1 < len(kinds) and kinds[j + 1] == kinds[i]:
            j += 1
        out.append((i, j, *kinds[i]))
        i = j + 1
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mid")
    ap.add_argument("--bpm", type=float, required=True)
    ap.add_argument("--beats", type=int, default=4)
    a = ap.parse_args()
    notes = parse_midi(a.mid)
    if not notes:
        sys.exit("no notes")
    bar_s = a.beats * 60 / a.bpm
    end = max(n[4] for n in notes)
    count = int(end // bar_s) + 1
    chans = sorted({n[0] for n in notes})
    print(f"{os.path.basename(a.mid)}: {len(notes)} notes, {end / 60:.1f} min, {count} bars of {a.beats}/4 at {a.bpm:g}")
    total = {"n": 0, "t": 0, "c": 0, "r": 0, "s": 0}
    for ch in chans:
        ks = classify(bars(notes, ch, bar_s, count))
        for k, _ in ks:
            total[k] += 1
        n = sum(1 for x in notes if x[0] == ch)
        lo = min(x[1] for x in notes if x[0] == ch); hi = max(x[1] for x in notes if x[0] == ch)
        parts = []
        for f, t, k, p in runs(ks):
            span = f"{f + 1}" if f == t else f"{f + 1}–{t + 1}"
            parts.append(f"{span} {KINDS[k]}" + (f" every {p}" if k == "r" and p > 1 else ""))
        print(f"\nchannel {ch + 1}: {n} notes, {lo}–{hi}")
        line = ""
        for s in parts:
            if len(line) + len(s) > 110:
                print("  " + line.rstrip(" ·")); line = ""
            line += s + " · "
        if line:
            print("  " + line.rstrip(" ·"))
    sounding = sum(total.values()) - total["s"]
    if sounding:
        print("\nAll channels, bars sounding: " + ", ".join(f"{KINDS[k]} {100 * total[k] / sounding:.0f}%" for k in "rctn"))
    print("\nBy minute: notes, distinct pitches, channels sounding")
    for m in range(int(end // 60) + 1):
        w = [x for x in notes if m * 60 <= x[3] < (m + 1) * 60]
        print(f"  {m}:00  {len(w):4d} notes  {len({x[1] for x in w}):3d} pitches  {len({x[0] for x in w})} channels")


if __name__ == "__main__":
    main()
