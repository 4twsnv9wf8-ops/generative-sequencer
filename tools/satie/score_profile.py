#!/usr/bin/env python3
"""Profile a score: the tendencies the Satie presets are tuned to, from a MIDI or MusicXML file.

    python3 tools/satie/score_profile.py score.mid [more files …] [--melody N] [--chords N] [--meter N] [--json]

Reads Standard MIDI files (.mid) and uncompressed MusicXML (.musicxml, .xml). Works the same on a genseq
render, so a score and a render can be compared side by side:

    python3 tools/satie/score_profile.py gymnopedie1.mid renders/satie_gymnopedie.mid

Reports six things:
  voicing          notes per attack, the span of each chord, the gap between bass and the next voice, register
  rhythmic spacing time between attacks (in beats), attacks per bar
  silence          time with nothing sounding; time the melody rests while others play; rests between phrases
  melodic contour  intervals (repeat, step, third, leap), rising against falling, phrase shapes
  harmonic vocab.  the chords sounding at each attack, by type (major, minor, maj7, m7, 7, ninth, quartal …)
  phrases          lengths in beats; statements repeated exactly, and immediately (A A)

Parts: the melody is the part with the highest median pitch, the chords the part with the most notes per
attack; --melody / --chords pick a part by number (as listed). A single part holding both (a piano left and
right hand in one track) is split: its highest note at each attack is the melody, the rest the chords.
No dependencies. Times are in beats (quarter notes unless the file says otherwise).
"""
import json, statistics, struct, sys, zipfile
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict

NAMES = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]


def name(m):
    return NAMES[m % 12] + str(m // 12 - 1)


# --- reading ------------------------------------------------------------------------------------------
def read_midi(path):
    """Notes (part, start, end, pitch, velocity) in beats; parts are track × channel. Also beats per bar."""
    data = open(path, "rb").read()
    if data[:4] != b"MThd":
        raise ValueError("not a MIDI file")
    _, ntrk, div = struct.unpack(">HHH", data[8:14])
    if div & 0x8000:
        raise ValueError("SMPTE time division is not supported")
    pos, notes, bpb, names = 14, [], 4, {}
    for ti in range(ntrk):
        if data[pos:pos + 4] != b"MTrk":
            break
        ln = struct.unpack(">I", data[pos + 4:pos + 8])[0]
        p, end, t, status, held = pos + 8, pos + 8 + ln, 0, 0, {}
        pos = end
        while p < end:
            d = 0
            while True:
                b = data[p]; p += 1; d = (d << 7) | (b & 0x7F)
                if not b & 0x80:
                    break
            t += d
            b = data[p]
            if b & 0x80:
                status = b; p += 1
            if status == 0xFF:
                kind = data[p]; p += 1
                n = 0
                while True:
                    b = data[p]; p += 1; n = (n << 7) | (b & 0x7F)
                    if not b & 0x80:
                        break
                body = data[p:p + n]; p += n
                if kind == 0x58 and n >= 2:
                    bpb = body[0] * 4 // (2 ** body[1]) or body[0]
                if kind == 0x03:
                    names[ti] = body.decode("latin-1", "replace").strip()
                continue
            if status in (0xF0, 0xF7):
                n = 0
                while True:
                    b = data[p]; p += 1; n = (n << 7) | (b & 0x7F)
                    if not b & 0x80:
                        break
                p += n
                continue
            hi, ch = status & 0xF0, status & 15
            size = 1 if hi in (0xC0, 0xD0) else 2
            a = data[p]; c = data[p + 1] if size == 2 else 0
            p += size
            key = (ch, a)
            if hi == 0x90 and c > 0:
                if key in held:
                    s, v = held.pop(key); notes.append(((ti, ch), s / div, t / div, a, v))
                held[key] = (t, c)
            elif hi == 0x80 or (hi == 0x90 and c == 0):
                if key in held:
                    s, v = held.pop(key); notes.append(((ti, ch), s / div, t / div, a, v))
        for (ch, a), (s, v) in held.items():
            notes.append(((ti, ch), s / div, t / div, a, v))
    label = {k: names.get(k[0], f"track {k[0]}") + (f" ch{k[1] + 1}" if len({n[0] for n in notes if n[0][0] == k[0]}) > 1 else "")
             for k in {n[0] for n in notes}}
    return [(label[n[0]],) + n[1:] for n in notes], bpb


def read_musicxml(path):
    if path.endswith(".mxl"):
        z = zipfile.ZipFile(path)
        inner = [n for n in z.namelist() if n.endswith(".xml") and not n.startswith("META-INF")][0]
        root = ET.fromstring(z.read(inner))
    else:
        root = ET.parse(path).getroot()
    steps = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
    notes, bpb = [], 4
    pnames = {sp.get("id"): (sp.findtext("part-name") or sp.get("id")) for sp in root.iter("score-part")}
    for part in root.iter("part"):
        pid = pnames.get(part.get("id"), part.get("id"))
        div, t, last_start = 1, 0.0, 0.0
        ties = {}
        for meas in part.iter("measure"):
            for el in meas:
                if el.tag == "attributes":
                    if el.findtext("divisions"):
                        div = int(el.findtext("divisions"))
                    ts = el.find("time")
                    if ts is not None and ts.findtext("beats"):
                        bpb = int(ts.findtext("beats")) * 4 // int(ts.findtext("beat-type") or 4)
                elif el.tag == "backup":
                    t -= int(el.findtext("duration")) / div
                elif el.tag == "forward":
                    t += int(el.findtext("duration")) / div
                elif el.tag == "note":
                    if el.find("grace") is not None:
                        continue
                    dur = int(el.findtext("duration") or 0) / div
                    start = last_start if el.find("chord") is not None else t
                    if el.find("chord") is None:
                        last_start = t; t += dur
                    pe = el.find("pitch")
                    if pe is None:
                        continue
                    m = steps[pe.findtext("step")] + int(float(pe.findtext("alter") or 0)) + 12 * (int(pe.findtext("octave")) + 1)
                    staff = el.findtext("staff")
                    who = pid + (f" staff {staff}" if staff else "")
                    tie = {x.get("type") for x in el.findall("tie")}
                    key = (who, m)
                    if "stop" in tie and key in ties:
                        i = ties.pop(key)
                        notes[i] = notes[i][:2] + (start + dur,) + notes[i][3:]
                        if "start" in tie:
                            ties[key] = i
                        continue
                    notes.append((who, start, start + dur, m, 64))
                    if "start" in tie:
                        ties[key] = len(notes) - 1
    return notes, bpb


def load(path):
    return read_musicxml(path) if path.endswith((".xml", ".musicxml", ".mxl")) else read_midi(path)


# --- measuring ----------------------------------------------------------------------------------------
CHORDS = [  # (name, intervals above the root)
    ("major", {0, 4, 7}), ("minor", {0, 3, 7}), ("diminished", {0, 3, 6}), ("augmented", {0, 4, 8}),
    ("maj7", {0, 4, 7, 11}), ("m7", {0, 3, 7, 10}), ("7", {0, 4, 7, 10}), ("m7b5", {0, 3, 6, 10}), ("mMaj7", {0, 3, 7, 11}),
    ("maj9", {0, 4, 7, 11, 2}), ("m9", {0, 3, 7, 10, 2}), ("9", {0, 4, 7, 10, 2}), ("add9", {0, 4, 7, 2}), ("m add9", {0, 3, 7, 2}),
    ("maj7 (no 5th)", {0, 4, 11}), ("m7 (no 5th)", {0, 3, 10}), ("7 (no 5th)", {0, 4, 10}),
    ("6", {0, 4, 7, 9}), ("m6", {0, 3, 7, 9}), ("sus4", {0, 5, 7}), ("sus2", {0, 2, 7}),
    ("quartal", {0, 5, 10}), ("quartal4", {0, 5, 10, 3}),
]


def chord_type(pcs, bass):
    """The best reading of a pitch-class set: rooted on the bass when it fits, else any root; ‘+’ marks extra tones."""
    pcs = set(pcs)
    if len(pcs) == 1:
        return "unison/octave"
    if len(pcs) == 2:
        iv = min((a - b) % 12 for a in pcs for b in pcs if a != b)
        return {1: "dyad m2", 2: "dyad M2", 3: "dyad m3", 4: "dyad M3", 5: "dyad 4th", 6: "dyad tritone"}.get(iv, "dyad")
    best = None
    for root in sorted(pcs, key=lambda r: r != bass):
        rel = {(p - root) % 12 for p in pcs}
        for nm, iv in CHORDS:
            if iv <= rel:
                score = (len(iv), root == bass)
                extra = len(rel - iv)
                cand = (score[0] - extra, score[1], nm + ("+" if extra else ""))
                if best is None or cand[:2] > best[:2]:
                    best = cand
    return best[2] if best else f"other ({len(pcs)} tones)"


def attacks(ns, grid=1 / 24):
    by = defaultdict(list)
    for n in ns:
        by[round(n[1] / grid)].append(n)
    return [sorted(by[k], key=lambda n: n[3]) for k in sorted(by)]


def phrases_of(line, gap):
    ph, cur, last_end = [], [], None
    for n in line:
        if cur and n[1] - last_end >= gap:
            ph.append(cur); cur = []
        cur.append(n); last_end = n[2] if last_end is None or not cur[:-1] else max(last_end, n[2])
    if cur:
        ph.append(cur)
    return ph


def pct(c, total):
    return ", ".join(f"{k} {100 * v / total:.0f}%" for k, v in c.most_common(8))


def profile(path, melody=None, chords=None, meter=None):
    notes, bpb = load(path)
    bpb = meter or bpb
    if not notes:
        return {"file": path, "error": "no notes"}
    end = max(n[2] for n in notes)
    parts = sorted({n[0] for n in notes}, key=lambda p: min(n[1] for n in notes if n[0] == p))
    of = {p: [n for n in notes if n[0] == p] for p in parts}
    per_attack = {p: statistics.mean(len(a) for a in attacks(of[p])) for p in parts}
    med = {p: statistics.median(n[3] for n in of[p]) for p in parts}
    mel_p = parts[melody - 1] if melody else max(parts, key=lambda p: med[p])
    ch_p = parts[chords - 1] if chords else max(parts, key=lambda p: per_attack[p])
    if mel_p == ch_p:   # one part holds both: split by the top note of each attack
        top, rest = [], []
        for a in attacks(of[mel_p]):
            top.append(a[-1]); rest.extend(a[:-1])
        mel, acc = top, rest
        split = True
    else:
        mel, acc, split = of[mel_p], of[ch_p], False
    out = {"file": path, "beatsPerBar": bpb, "bars": round(end / bpb, 1),
           "parts": [{"name": p, "notes": len(of[p]), "register": [name(min(n[3] for n in of[p])), name(int(med[p])), name(max(n[3] for n in of[p]))],
                      "notesPerAttack": round(per_attack[p], 2)} for p in parts],
           "melody": mel_p + (" (top line)" if split else ""), "chords": ch_p + (" (below the top line)" if split else "")}
    # voicing
    acc_att = [a for a in attacks(acc) if a]
    sizes = Counter(len(a) for a in acc_att)
    spans = [a[-1][3] - a[0][3] for a in acc_att if len(a) > 1]
    gaps = [a[1][3] - a[0][3] for a in acc_att if len(a) > 2]
    out["voicing"] = {"notesPerAttack": {str(k): round(v / len(acc_att), 2) for k, v in sorted(sizes.items())} if acc_att else {},
                      "spanMedian": statistics.median(spans) if spans else 0,
                      "bassGapMedian": statistics.median(gaps) if gaps else 0,
                      "chordRegister": [name(min(n[3] for n in acc)), name(max(n[3] for n in acc))] if acc else []}
    # rhythmic spacing
    def iois(ns):
        on = sorted({round(n[1] * 12) / 12 for n in ns})          # to the nearest 1/12 beat (humanised timing)
        return [round(b - a, 2) for a, b in zip(on, on[1:])]
    mi, ai = iois(mel), iois(acc)
    out["rhythm"] = {"melodyIOI": dict(Counter(mi).most_common(6)), "chordIOI": dict(Counter(ai).most_common(6)),
                     "melodyAttacksPerBar": round(len({round(n[1], 3) for n in mel}) / (end / bpb), 2),
                     "chordAttacksPerBar": round(len({round(n[1], 3) for n in acc}) / (end / bpb), 2) if acc else 0}
    # silence
    step = 1 / 24
    cells = int(end / step) + 1
    any_s, mel_s = [False] * cells, [False] * cells
    for n in notes:
        for i in range(int(n[1] / step), min(cells, int(n[2] / step))):
            any_s[i] = True
    for n in mel:
        for i in range(int(n[1] / step), min(cells, int(n[2] / step))):
            mel_s[i] = True
    first = int(min(n[1] for n in mel) / step)
    out["silence"] = {"ensembleRest": round(sum(1 for c in any_s if not c) / cells, 3),
                      "melodyRestWhileOthersPlay": round(sum(1 for i in range(first, cells) if any_s[i] and not mel_s[i]) / max(1, cells - first), 3),
                      "melodyEntersAtBeat": round(first * step, 2)}
    # melodic contour
    line = sorted(mel, key=lambda n: n[1])
    ivs = [b[3] - a[3] for a, b in zip(line, line[1:])]
    cls = Counter("repeat" if d == 0 else "step" if abs(d) <= 2 else "third" if abs(d) <= 4 else "leap" for d in ivs)
    ph = phrases_of(line, 1.0)
    shapes = Counter()
    for p in ph:
        if len(p) < 3:
            continue
        ps = [n[3] for n in p]
        hi = ps.index(max(ps))
        shapes["arch" if 0 < hi < len(ps) - 1 and ps[-1] < max(ps) and ps[0] < max(ps) else
               "falling" if ps[-1] < ps[0] else "rising" if ps[-1] > ps[0] else "level"] += 1
    out["contour"] = {"intervals": {k: round(v / max(1, len(ivs)), 2) for k, v in cls.items()},
                      "rising": round(sum(1 for d in ivs if d > 0) / max(1, len(ivs)), 2),
                      "falling": round(sum(1 for d in ivs if d < 0) / max(1, len(ivs)), 2),
                      "largestLeap": max((abs(d) for d in ivs), default=0),
                      "phraseShapes": dict(shapes)}
    # harmonic vocabulary: the accompaniment sounding in the middle of each beat, counted once per change
    # (a beat where only one pitch class sounds, a bass alone, is passed over). A part split into melody and
    # chords counts whole: its top line belongs to the chord.
    harm = of[ch_p]
    voc, prev = Counter(), None
    for b in range(int(end)):
        t = b + 0.5
        sounding = [n for n in harm if n[1] <= t < n[2]]
        pcs = frozenset(n[3] % 12 for n in sounding)
        if len(pcs) < 2 or pcs == prev:
            continue
        prev = pcs
        voc[chord_type(pcs, min(sounding, key=lambda n: n[3])[3] % 12)] += 1
    total = sum(voc.values())
    out["harmony"] = {k: round(v / total, 2) for k, v in voc.most_common(10)} if total else {}
    # phrases
    lens = [p[-1][2] - p[0][1] for p in ph]
    seqs = [tuple(n[3] - p[0][3] for n in p) for p in ph]
    rep = sum(1 for i, s in enumerate(seqs) if s in seqs[:i])
    imm = sum(1 for i in range(1, len(seqs)) if seqs[i] == seqs[i - 1])
    holds = [p[-1][2] - p[-1][1] for p in ph]
    out["phrases"] = {"count": len(ph), "lengthBeats": [round(min(lens), 1), round(statistics.median(lens), 1), round(max(lens), 1)] if lens else [],
                      "finalHoldMedian": round(statistics.median(holds), 2) if holds else 0,
                      "restatedExactly": round(rep / max(1, len(ph)), 2), "restatedAtOnce": round(imm / max(1, len(ph) - 1), 2)}
    return out


def show(p):
    if "error" in p:
        print(f"{p['file']}: {p['error']}"); return
    print(f"{p['file']}: {p['bars']} bars of {p['beatsPerBar']}")
    for i, x in enumerate(p["parts"], 1):
        print(f"  part {i}: {x['name']:<24} {x['notes']:5d} notes  {x['register'][0]}–{x['register'][1]}–{x['register'][2]}  notes/attack {x['notesPerAttack']}")
    print(f"  melody: {p['melody']}; chords: {p['chords']}")
    v = p["voicing"]
    print(f"  voicing   notes per attack {v['notesPerAttack']}; chord span median {v['spanMedian']} st; bass to next voice {v['bassGapMedian']} st; chords {'–'.join(v['chordRegister'])}")
    r = p["rhythm"]
    print(f"  rhythm    melody attacks/bar {r['melodyAttacksPerBar']}, IOIs {r['melodyIOI']}; chord attacks/bar {r['chordAttacksPerBar']}, IOIs {r['chordIOI']}")
    s = p["silence"]
    print(f"  silence   ensemble rest {s['ensembleRest']}; melody rests while others play {s['melodyRestWhileOthersPlay']}; melody enters at beat {s['melodyEntersAtBeat']}")
    c = p["contour"]
    print(f"  contour   intervals {c['intervals']}; rising {c['rising']} falling {c['falling']}; largest leap {c['largestLeap']} st; phrase shapes {c['phraseShapes']}")
    print(f"  harmony   {p['harmony']}")
    f = p["phrases"]
    print(f"  phrases   {f['count']}; length beats min/median/max {f['lengthBeats']}; final hold median {f['finalHoldMedian']} beats; "
          f"restated exactly {f['restatedExactly']}, at once {f['restatedAtOnce']}")


def main():
    args, files, opt = sys.argv[1:], [], {}
    i = 0
    while i < len(args):
        if args[i] in ("--melody", "--chords", "--meter"):
            opt[args[i][2:]] = int(args[i + 1]); i += 2
        elif args[i] == "--json":
            opt["json"] = True; i += 1
        else:
            files.append(args[i]); i += 1
    if not files:
        print(__doc__); sys.exit(1)
    res = [profile(f, opt.get("melody"), opt.get("chords"), opt.get("meter")) for f in files]
    if opt.get("json"):
        print(json.dumps(res, indent=2))
    else:
        for r in res:
            show(r); print()


if __name__ == "__main__":
    main()
