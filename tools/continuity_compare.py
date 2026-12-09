"""Compares two recordings of the same players (tools/check-continuity.sh): form.mid, played through sections that
change only their chords, and ref.mid, the first section played unbroken for as long. Voice by voice (a track each):
when each note starts, and which note it is. A voice that goes on through the sections starts its notes at the same
ticks in both; one whose line does not depend on the chords plays the same notes too.

usage: python3 -I continuity_compare.py DIR [--form F] [--ref F] [--pitch NAME ...] [--onsets NAME ...] [--enters NAME FROM TO ...]
  --form F, --ref F      the two recordings in DIR (form.mid, ref.mid)
  --pitch NAME           this voice must match note for note (its line is not the chords')
  --onsets NAME          this voice must start its notes at the same ticks (its pitches follow the chords)
  --enters NAME FROM TO  this voice must differ, first in a bar from FROM to TO (new material, come in on time)
Any other voice is listed, not judged. Prints "continuity: same" or what differs; exits 1 if anything judged differs.
"""
import struct
import sys
from pathlib import Path


def vlq(b, i):
    v = 0
    while True:
        c = b[i]
        i += 1
        v = (v << 7) | (c & 0x7F)
        if not c & 0x80:
            return v, i


def tracks(path):
    b = Path(path).read_bytes()
    assert b[:4] == b"MThd"
    _, ntr, ppq = struct.unpack(">HHH", b[8:14])
    i = 14
    out = {}
    for _ in range(ntr):
        assert b[i:i + 4] == b"MTrk"
        n = struct.unpack(">I", b[i + 4:i + 8])[0]
        j, end = i + 8, i + 8 + n
        t, run, name, notes = 0, 0, None, []
        while j < end:
            d, j = vlq(b, j)
            t += d
            s = b[j]
            if s == 0xFF:
                typ = b[j + 1]
                ln, j = vlq(b, j + 2)
                if typ == 0x03:
                    name = b[j:j + ln].decode("utf-8", "replace")
                j += ln
                continue
            if s & 0x80:
                run = s
                j += 1
            k = run & 0xF0
            if k in (0xC0, 0xD0):
                j += 1
                continue
            d1, d2 = b[j], b[j + 1]
            j += 2
            if k == 0x90 and d2 > 0:
                notes.append((t, d1))
        i = end
        if name is not None and notes:
            key = name
            n2 = 2
            while key in out:
                key = f"{name} ({n2})"
                n2 += 1
            out[key] = notes
    return ppq, out


def main():
    args = sys.argv[1:]
    d = Path(args[0])
    pitch, onsets, enters = set(), set(), {}
    fa, fb = "form.mid", "ref.mid"
    k = 1
    while k < len(args):
        o = args[k]
        if o == "--enters":
            enters[args[k + 1]] = (int(args[k + 2]), int(args[k + 3]))
            k += 4
            continue
        if o == "--form":
            fa = args[k + 1]
        elif o == "--ref":
            fb = args[k + 1]
        else:
            (pitch if o == "--pitch" else onsets).add(args[k + 1])
        k += 2
    ppq, form = tracks(d / fa)
    _, ref = tracks(d / fb)
    print(f"{fa} against {fb}")
    bar = ppq * 4
    arrivals = [int(x) for x in (d / "arrivals.txt").read_text().split()]
    last = min(max(t for t, _ in v) for v in list(form.values()) + list(ref.values()) if v) // bar   # both still playing
    upto = last * bar
    bad = 0
    print(f"sections arrive at bars {', '.join(str(a + 1) for a in arrivals)}; compared to bar {last}")
    for name in sorted(set(form) | set(ref)):
        a = [n for n in form.get(name, []) if n[0] < upto]
        r = [n for n in ref.get(name, []) if n[0] < upto]
        first_on = next((min(x[0], y[0]) for x, y in zip(a, r) if x[0] != y[0]), None)
        if first_on is None and len(a) != len(r):
            first_on = (a[len(r)][0] if len(a) > len(r) else r[len(a)][0])
        first_note = next((min(x[0], y[0]) for x, y in zip(a, r) if x != y), None)
        if first_note is None and len(a) != len(r):
            first_note = first_on
        if first_on is None and first_note is None:
            what = "same notes"
        elif first_on is None:
            what = f"same onsets; other pitches from bar {first_note // bar + 1}"
        else:
            what = f"differs from bar {first_on // bar + 1} (tick {first_on % bar} in it)"
        judged = "pitch" if name in pitch else "onsets" if name in onsets else "enters" if name in enters else ""
        fail = (judged == "pitch" and first_note is not None) or (judged == "onsets" and first_on is not None)
        if judged == "enters":
            lo, hi = enters[name]
            fail = first_note is None or not lo <= first_note // bar + 1 <= hi
        bad += fail
        print(f"  {'FAIL ' if fail else ''}{name}: {len(a)} notes / {len(r)}: {what}{'  [' + judged + ']' if judged else ''}")
    missing = [n for n in pitch | onsets | set(enters) if n not in form or n not in ref]
    for n in missing:
        print(f"  FAIL {n}: not recorded")
        bad += 1
    print("continuity: same" if bad == 0 else f"continuity: {bad} voice(s) differ")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
