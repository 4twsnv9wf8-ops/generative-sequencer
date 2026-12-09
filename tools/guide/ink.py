"""The guide's drawings (docs/guide/art/*.svg), in the app's one ink: Brush.swift's seeded noise, ported, so a mark
is the same every time it is drawn. Each drawing is a function below; `python3 -I tools/guide/ink.py` writes them all.

A stroke is a filled outline, its width breathing along its length (smooth noise), its ends tapered, as a pen's line
is; a dot is a slightly uneven disc. Ink is #141414 on the paper (#F8F7F2); vermilion (#A43D2A) marks only what is
"now" or a hand's intervention, as in the app.
"""
import math
import sys
from pathlib import Path

INK, QUIET, RULE, RED = "#141414", "#656460", "#CBC9C3", "#A43D2A"
M64 = (1 << 64) - 1


def noise(i, seed):
    h = ((i & M64) * 0x9E3779B97F4A7C15 & M64) ^ ((seed * 0xBF58476D1CE4E5B9) & M64)
    h ^= h >> 31
    h = (h * 0x94D049BB133111EB) & M64
    h ^= h >> 29
    return (h % 20001) / 10000 - 1


def smooth(t, seed, knots=5):
    x = t * knots
    i = math.floor(x)
    f = x - i
    a, b = noise(i, seed), noise(i + 1, seed)
    s = f * f * (3 - 2 * f)
    return a + (b - a) * s


def spline(p, per=12):
    """Catmull-Rom through the points, sampled (Brush.sampled)."""
    if len(p) < 3:
        if len(p) == 2:
            return [(p[0][0] + (p[1][0] - p[0][0]) * k / per, p[0][1] + (p[1][1] - p[0][1]) * k / per) for k in range(per + 1)]
        return p
    out = []
    for i in range(len(p) - 1):
        p0, p1, p2, p3 = p[max(0, i - 1)], p[i], p[i + 1], p[min(len(p) - 1, i + 2)]
        for k in range(per):
            t = k / per
            t2, t3 = t * t, t * t * t

            def f(a, b, c, d):
                return 0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3)
            out.append((f(p0[0], p1[0], p2[0], p3[0]), f(p0[1], p1[1], p2[1], p3[1])))
    out.append(p[-1])
    return out


def fmt(v):
    return f"{v:.2f}".rstrip("0").rstrip(".")


class Svg:
    def __init__(self, w, h):
        self.w, self.h, self.parts = w, h, []

    def add(self, s):
        self.parts.append(s)

    def stroke(self, pts, w=1.6, seed=1, color=INK, taper=0.18, wobble=0.0, closed=False, smooth_it=True, breathe=0.35):
        """A pen line through pts: width w, breathing ±breathe, tapered at the ends; wobble moves it off its path."""
        s = spline(pts) if smooth_it else pts
        if closed:
            s = s + [s[0]]
        n = len(s)
        if n < 2:
            return
        if wobble:
            s2 = []
            for k, (x, y) in enumerate(s):
                t = k / (n - 1)
                s2.append((x + wobble * smooth(t, seed + 11, 7), y + wobble * smooth(t, seed + 23, 7)))
            s = s2
        left, right = [], []
        for k in range(n):
            t = k / (n - 1)
            a = s[max(0, k - 1)]
            b = s[min(n - 1, k + 1)]
            dx, dy = b[0] - a[0], b[1] - a[1]
            L = math.hypot(dx, dy) or 1
            nx, ny = -dy / L, dx / L
            ww = w * (1 + breathe * smooth(t, seed, 6))
            if not closed and taper > 0:
                e = min(t, 1 - t) / taper
                ww *= 0.35 + 0.65 * min(1, e) ** 0.6
            h = ww / 2
            left.append((s[k][0] + nx * h, s[k][1] + ny * h))
            right.append((s[k][0] - nx * h, s[k][1] - ny * h))
        poly = left + right[::-1]
        d = "M" + " L".join(f"{fmt(x)} {fmt(y)}" for x, y in poly) + " Z"
        self.add(f'<path d="{d}" fill="{color}"/>')

    def line(self, a, b, w=1.2, seed=1, color=INK, **kw):
        self.stroke([a, ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2), b], w=w, seed=seed, color=color, **kw)

    def hair(self, a, b, color=RULE, w=0.8, dash=None):
        da = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<line x1="{fmt(a[0])}" y1="{fmt(a[1])}" x2="{fmt(b[0])}" y2="{fmt(b[1])}" stroke="{color}" stroke-width="{w}"{da}/>')

    def dot(self, x, y, r, seed=1, color=INK, hollow=False, sw=1.2):
        pts = []
        N = 18
        for k in range(N):
            a = 2 * math.pi * k / N
            rr = r * (1 + 0.07 * noise(k, seed))
            pts.append((x + rr * math.cos(a), y + rr * math.sin(a)))
        if hollow:
            self.stroke(pts, w=sw, seed=seed, color=color, closed=True, taper=0, breathe=0.25)
        else:
            s = spline(pts + pts[:3], per=4)
            d = "M" + " L".join(f"{fmt(px)} {fmt(py)}" for px, py in s) + " Z"
            self.add(f'<path d="{d}" fill="{color}"/>')

    def circle(self, cx, cy, r, w=1.2, seed=1, color=INK, wobble=0.6):
        N = 40
        pts = [(cx + (r + wobble * smooth(k / N, seed + 5, 8)) * math.cos(2 * math.pi * k / N - math.pi / 2),
                cy + (r + wobble * smooth(k / N, seed + 5, 8)) * math.sin(2 * math.pi * k / N - math.pi / 2)) for k in range(N)]
        self.stroke(pts, w=w, seed=seed, color=color, closed=True, taper=0)

    def text(self, x, y, s, size=11, color=INK, anchor="start", family="Helvetica Neue", style="", weight=""):
        st = f' font-style="{style}"' if style else ""
        wt = f' font-weight="{weight}"' if weight else ""
        self.add(f'<text x="{fmt(x)}" y="{fmt(y)}" font-family="{family}" font-size="{size}" fill="{color}" '
                 f'text-anchor="{anchor}"{st}{wt}>{s}</text>')

    def svg(self):
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.w} {self.h}" width="{self.w}" height="{self.h}">'
                + "".join(self.parts) + "</svg>\n")


# --- the drawings ------------------------------------------------------------------------------------------------

def ring(cx, cy, r, n, on, seed, s, big=4.2, small=1.6, start=-math.pi / 2):
    """A cycle as the app draws one: a ring, a dot where a note falls, a tick where none does."""
    s.circle(cx, cy, r, w=1.0, seed=seed)
    for k in range(n):
        a = start + 2 * math.pi * k / n
        x, y = cx + r * math.cos(a), cy + r * math.sin(a)
        if k in on:
            s.dot(x, y, big, seed=seed * 31 + k)
        else:
            s.line((cx + (r - 3) * math.cos(a), cy + (r - 3) * math.sin(a)), (cx + (r + 3) * math.cos(a), cy + (r + 3) * math.sin(a)),
                   w=0.7, seed=seed + k, color=QUIET)


def euclid(k, n):
    return [i for i in range(n) if (i * k) % n < k]


def phase(s, cx, cy, r, seed=3, hand=True):
    """Two copies of one figure on two rings, the inner a step ahead; the vermilion hand: now."""
    fig = [0, 2, 3, 5, 7, 8, 10, 13]
    n = 16
    s.circle(cx, cy, r, w=1.1, seed=seed)
    s.circle(cx, cy, r * 0.68, w=0.8, seed=seed + 1, color=QUIET)
    for i in fig:
        a = -math.pi / 2 + 2 * math.pi * i / n
        s.dot(cx + r * math.cos(a), cy + r * math.sin(a), r * 0.055, seed=seed + i)
        b = a + 2 * math.pi * 0.6 / n
        s.dot(cx + r * 0.68 * math.cos(b), cy + r * 0.68 * math.sin(b), r * 0.04, seed=seed + 40 + i, color=QUIET)
        s.line((cx + r * 0.68 * math.cos(b), cy + r * 0.68 * math.sin(b)), (cx + r * math.cos(a), cy + r * math.sin(a)),
               w=0.6, seed=seed + 80 + i, color=QUIET, taper=0.3)
    for k in range(64):
        a = -math.pi / 2 + 2 * math.pi * k / 64
        l = 5 if k % 4 == 0 else 2.5
        s.line((cx + (r + 4) * math.cos(a), cy + (r + 4) * math.sin(a)), (cx + (r + 4 + l) * math.cos(a), cy + (r + 4 + l) * math.sin(a)),
               w=0.5, seed=seed + 200 + k, color=QUIET, taper=0)
    if hand:
        s.line((cx, cy), (cx, cy - r * 0.95), w=1.4, seed=seed + 300, color=RED, taper=0.05)
        s.dot(cx, cy, 2, seed=seed + 301)


def art_phase():
    s = Svg(240, 240)
    phase(s, 120, 120, 92)
    return s


def art_ostinato():
    s = Svg(240, 240)
    ring(120, 120, 88, 12, euclid(5, 12), 7, s, big=6)
    ring(120, 120, 56, 8, euclid(3, 8), 9, s, big=4.6)
    s.line((120, 120), (120 + 88 * math.cos(-math.pi / 2 + 2 * math.pi * 5 / 12), 120 + 88 * math.sin(-math.pi / 2 + 2 * math.pi * 5 / 12)),
           w=1.2, seed=12, color=RED, taper=0.05)
    s.dot(120, 120, 2.2, seed=13)
    return s


def art_pulse():
    s = Svg(240, 240)
    for j, (r, k, n) in enumerate([(96, 3, 8), (74, 5, 12), (52, 4, 9), (30, 2, 5)]):
        ring(120, 120, r, n, euclid(k, n), 20 + j, s, big=5.2 - j * 0.6)
    return s


def staff(s, x0, x1, y0, gap=7, seed=50, color=QUIET):
    for i in range(5):
        y = y0 + i * gap
        s.stroke([(x0, y), ((x0 + x1) / 2, y + 0.3 * noise(i, seed)), (x1, y)], w=0.55, seed=seed + i, color=color, taper=0.02, breathe=0.5)


def art_line(w=640, h=96):
    """A contour over a staff: the line, as Line shows it."""
    s = Svg(w, h)
    staff(s, 6, w - 6, 26, gap=8)
    xs = [14 + (w - 28) * k / 12 for k in range(13)]
    ys = [78, 56, 62, 34, 44, 22, 50, 40, 66, 48, 30, 52, 70]
    pts = list(zip(xs, ys))
    s.stroke(pts, w=2.6, seed=61, wobble=0.6)
    for i, p in enumerate(pts[1:-1]):
        s.dot(p[0], p[1], 3.8, seed=70 + i)
    return s


def art_line_small():
    return art_line(320, 96)


def art_ensemble():
    """Players as dots: playing, waiting (open), holding (‖)."""
    s = Svg(320, 120)
    names = [("Melody", "ch 01", "on"), ("Chords", "ch 02", "on"), ("Ostinato", "ch 03", "wait"), ("Pulse", "ch 15", "hold")]
    for i, (n, ch, st) in enumerate(names):
        x = 16 + i * 76
        s.dot(x, 44, 4.2, seed=90 + i, hollow=(st == "wait"))
        s.text(x + 12, 49, n, size=13)
        s.text(x + 12, 67, ch + ("  ‖ holding" if st == "hold" else ""), size=9.5, color=QUIET)
    return s


def art_form():
    """Sections as inked lengths: A 8, B 4, C 6, A 8; ways between them."""
    s = Svg(560, 120)
    secs = [("A", 8), ("B", 4), ("C", 6), ("A 2", 8)]
    x = 10
    unit = 19.5
    for i, (n, b) in enumerate(secs):
        w = b * unit
        s.stroke([(x, 60), (x + w / 2, 60 + 0.6 * noise(i, 9)), (x + w - 6, 60)], w=9, seed=100 + i, breathe=0.12, taper=0.04)
        for k in range(b + 1):
            s.hair((x + k * unit, 72), (x + k * unit, 76), color=QUIET, w=0.6)
        s.text(x, 44, n, size=15)
        s.text(x, 92, f"{b} bars", size=9.5, color=QUIET)
        x += w + 8
    s.dot(10 + 8 * unit * 0.62, 60, 0, seed=1)
    s.line((10 + 8 * unit * 0.62, 30), (10 + 8 * unit * 0.62, 84), w=1.3, seed=130, color=RED, taper=0.05)
    return s


def art_direction():
    s = Svg(460, 150)
    rows = [("Activity", "restrained", "intense", 0.62), ("Independence", "together", "apart", 0.35),
            ("Stability", "wandering", "resolving", 0.5), ("Pace", "slow", "quick", 0.74)]
    for i, (n, lo, hi, v) in enumerate(rows):
        y = 22 + i * 34
        s.text(0, y + 4, n, size=12)
        s.text(150, y + 4, lo, size=9.5, color=QUIET, anchor="end")
        s.stroke([(160, y), (270, y + 0.4 * noise(i, 3)), (380, y)], w=0.7, seed=140 + i, color=QUIET, taper=0.02)
        s.text(388, y + 4, hi, size=9.5, color=QUIET)
        s.dot(160 + 220 * v, y, 5, seed=150 + i)
    return s


def art_ways():
    """The ways from one section into the next: a cut, then the four ways over bars."""
    s = Svg(640, 110)
    labels = ["Cut", "Crossfade", "Accumulate", "Dissolve", "Suspend"]
    for i, n in enumerate(labels):
        x0 = 6 + i * 128
        s.text(x0, 100, n, size=13)
        if n == "Accumulate":
            s.stroke([(x0, 50), (x0 + 40, 50)], w=6, seed=165, taper=0.03)
            for k in range(3):
                s.stroke([(x0 + 46 + k * 18, 34 + k * 8), (x0 + 110, 34 + k * 8)], w=1.4, seed=166 + k, taper=0.02, color=QUIET)
            s.stroke([(x0 + 46, 58), (x0 + 110, 58)], w=6, seed=169, taper=0.03, color=QUIET)
            continue
        if n == "Cut":
            s.stroke([(x0, 50), (x0 + 50, 50)], w=6, seed=160, taper=0.03)
            s.stroke([(x0 + 54, 50), (x0 + 110, 50)], w=6, seed=161, taper=0.03, color=QUIET)
            s.line((x0 + 52, 30), (x0 + 52, 70), w=1.1, seed=162, color=RED, taper=0)
        elif n == "Crossfade":
            s.add(f'<path d="M{x0} 44 L{x0+70} 44 L{x0+110} 50 L{x0+70} 56 L{x0} 56 Z" fill="{INK}"/>')
            s.add(f'<path d="M{x0} 50 L{x0+40} 44 L{x0+110} 44 L{x0+110} 56 L{x0+40} 56 Z" fill="{QUIET}" opacity="0.55"/>')
        elif n == "Dissolve":
            s.stroke([(x0, 50), (x0 + 40, 50)], w=6, seed=170, taper=0.03)
            for k in range(9):
                s.dot(x0 + 46 + k * 6.5, 50 + 5 * noise(k, 4), 2.6 - k * 0.2, seed=171 + k)
            s.stroke([(x0 + 70, 50), (x0 + 110, 50)], w=6, seed=180, taper=0.03, color=QUIET)
        else:
            s.stroke([(x0, 50), (x0 + 40, 50)], w=6, seed=190, taper=0.03)
            s.stroke([(x0 + 44, 50), (x0 + 74, 50)], w=1.4, seed=191, taper=0.02)
            s.text(x0 + 59, 42, "", size=22, family="Bravura", anchor="middle")
            s.stroke([(x0 + 78, 50), (x0 + 110, 50)], w=6, seed=192, taper=0.03, color=QUIET)
    return s


def art_going_on():
    """A line through a section's arrival: it goes on (now), it does not begin again (before)."""
    s = Svg(560, 150)
    for row, (label, restart) in enumerate([("before 1.0", True), ("1.0", False)]):
        y = 40 + row * 62
        s.text(0, y - 16, label, size=9.5, color=QUIET)
        pos = 0
        for b in range(10):
            x = 70 + b * 48
            if restart and b == 6:
                pos = 0
            k = pos % 4
            s.text(x + 20, y + 5, str(k + 1), size=13 if not (restart and b == 6) else 14, color=RED if (restart and b == 6) else INK,
                   anchor="middle")
            s.hair((x, y - 12), (x, y + 12), color=RULE)
            pos += 1
        s.hair((70 + 480, y - 12), (70 + 480, y + 12), color=RULE)
        s.line((70 + 5 * 48, y - 20), (70 + 5 * 48, y + 20), w=1.4, seed=200 + row, taper=0)
    s.text(70 + 5 * 48 + 6, 16, "section B arrives", size=9.5, color=QUIET)
    return s


def art_ensemble_small():
    """Players as dots in a loose cluster: playing, waiting (open), one holding (‖)."""
    s = Svg(320, 96)
    spots = [(40, 30, "on"), (96, 58, "on"), (150, 26, "wait"), (206, 62, "on"), (262, 34, "hold")]
    for a, b in [(0, 1), (1, 3), (0, 2)]:
        pa, pb = spots[a], spots[b]
        s.stroke([(pa[0], pa[1]), ((pa[0] + pb[0]) / 2, (pa[1] + pb[1]) / 2 + 6), (pb[0], pb[1])], w=0.7, seed=320 + a + b, color=QUIET)
    for i, (x, y, st) in enumerate(spots):
        s.dot(x, y, 9, seed=300 + i, hollow=(st == "wait"), sw=2)
        if st == "hold":
            s.line((x + 18, y - 8), (x + 18, y + 8), w=1.8, seed=310, taper=0)
            s.line((x + 24, y - 8), (x + 24, y + 8), w=1.8, seed=311, taper=0)
    return s


def art_form_small():
    """Sections as inked lengths with their letters, a vermilion now."""
    s = Svg(320, 96)
    x, unit = 8, 9.2
    for i, (n, b) in enumerate([("A", 8), ("B", 5), ("C", 7), ("A", 8)]):
        w = b * unit
        s.stroke([(x, 56), (x + w / 2, 56 + 0.6 * noise(i, 9)), (x + w - 4, 56)], w=10, seed=330 + i, breathe=0.12, taper=0.04)
        s.text(x, 36, n, size=20, weight="300")
        x += w + 6
    s.line((8 + 8 * unit * 0.55, 24), (8 + 8 * unit * 0.55, 74), w=1.6, seed=340, color=RED, taper=0.05)
    return s


def art_direction_small():
    """Four axes, each a line with its dot."""
    s = Svg(320, 96)
    for i, v in enumerate([0.62, 0.3, 0.5, 0.78]):
        y = 14 + i * 22
        s.stroke([(8, y), (160, y + 0.4 * noise(i, 3)), (312, y)], w=0.9, seed=350 + i, color=QUIET, taper=0.02)
        s.dot(8 + 304 * v, y, 6.5, seed=360 + i)
    return s


def art_cover():
    """The cover: a large phase ring, and a line drawn through it."""
    s = Svg(520, 520)
    phase(s, 260, 260, 210, seed=17)
    return s


def art_lands():
    """When a change lands: the bar line."""
    s = Svg(320, 80)
    staff(s, 6, 314, 26, gap=6)
    for k, x in enumerate([6, 110, 214, 314]):
        s.stroke([(x, 26), (x, 50)], w=0.9, seed=230 + k, taper=0, color=INK)
    s.line((110, 14), (110, 62), w=1.6, seed=240, color=RED, taper=0.05)
    s.text(40, 74, "you ask", size=9.5, color=QUIET)
    s.text(110, 74, "it lands", size=9.5, color=RED, anchor="middle")
    s.dot(52, 38, 3.2, seed=241)
    return s


# --- the manual: one small sign for each technique, 80 × 56 ---------------------------------------------------------

def icon():
    return Svg(80, 56)


def art_i_melody():
    s = icon()
    pts = [(6, 40), (18, 26), (30, 32), (44, 14), (58, 24), (74, 18)]
    s.stroke(pts, w=1.8, seed=401)
    for k, p in enumerate(pts[1:-1]):
        s.dot(p[0], p[1], 2.6, seed=402 + k)
    return s


def art_i_chords():
    s = icon()
    for j, x in enumerate([14, 40, 66]):
        for k, y in enumerate([[40, 30, 20], [38, 28, 16], [42, 32, 22]][j]):
            s.dot(x, y, 3, seed=410 + j * 3 + k)
        s.line((x, 12), (x, 48), w=0.5, seed=420 + j, color=QUIET, taper=0)
    return s


def art_i_ostinato():
    s = icon()
    ring(40, 28, 20, 8, euclid(3, 8), 430, s, big=3.2)
    return s


def art_i_drift():
    s = icon()
    # three orbits, each with its sounding arc heavy at its own place, and a body on it
    for j, (r, a0, a1) in enumerate([(23, -0.15, 0.08), (16, 0.35, 0.52), (9, 0.62, 0.9)]):
        s.circle(40, 28, r, w=0.5, seed=470 + j, color=QUIET, wobble=0.3)
        pts = [(40 + r * math.cos(2 * math.pi * (a0 + (a1 - a0) * t / 12) - math.pi / 2),
                28 + r * math.sin(2 * math.pi * (a0 + (a1 - a0) * t / 12) - math.pi / 2)) for t in range(13)]
        s.stroke(pts, w=2.2, seed=474 + j, taper=0.1)
        b = a0 + (a1 - a0) * (0.4 + 0.2 * j)
        s.dot(40 + r * math.cos(2 * math.pi * b - math.pi / 2), 28 + r * math.sin(2 * math.pi * b - math.pi / 2), 2.4, seed=478 + j)
    return s


def art_i_pulse():
    s = icon()
    for j, (r, k, n) in enumerate([(22, 3, 8), (14, 2, 5)]):
        ring(40, 28, r, n, euclid(k, n), 440 + j, s, big=2.8 - j * 0.4)
    return s


def art_i_tvoice():
    s = icon()
    xs = [10, 24, 38, 52, 66]
    ys = [30, 24, 28, 20, 26]
    s.stroke(list(zip(xs, ys)), w=1.4, seed=450)
    for k, (x, y) in enumerate(zip(xs, ys)):
        s.dot(x, y, 2.4, seed=451 + k)
        s.dot(x + 3, y + (12 if k % 2 == 0 else -12), 2, seed=460 + k, color=QUIET)
    return s


def art_i_counter():
    s = icon()
    s.stroke([(6, 34), (22, 22), (40, 26), (58, 14), (74, 20)], w=1.6, seed=470)
    s.stroke([(6, 22), (22, 36), (40, 32), (58, 44), (74, 38)], w=1.2, seed=471, color=QUIET)
    return s


def art_i_canon():
    s = icon()
    p = [(0, 22), (10, 14), (20, 18), (30, 8), (40, 14)]
    s.stroke([(x + 4, y + 4) for x, y in p], w=1.6, seed=480)
    s.stroke([(x + 30, y + 26) for x, y in p], w=1.2, seed=481, color=QUIET)
    return s


def art_i_phase():
    s = icon()
    s.circle(40, 28, 22, w=0.9, seed=490)
    s.circle(40, 28, 14, w=0.7, seed=491, color=QUIET)
    for i in [0, 3, 5, 8, 11]:
        a = -math.pi / 2 + 2 * math.pi * i / 12
        s.dot(40 + 22 * math.cos(a), 28 + 22 * math.sin(a), 2.4, seed=492 + i)
        b = a + 0.35
        s.dot(40 + 14 * math.cos(b), 28 + 14 * math.sin(b), 1.8, seed=505 + i, color=QUIET)
    return s


def art_i_harmonize():
    s = icon()
    for j, (x, y) in enumerate([(12, 12), (32, 8), (52, 14), (70, 10)]):
        s.dot(x, y, 2.6, seed=520 + j)
        for k in range(3):
            s.dot(x, y + 14 + k * 9 + (j % 2) * 2, 1.9, seed=530 + j * 3 + k, color=QUIET)
    return s


def art_i_process():
    s = icon()
    for r, n in enumerate([1, 2, 3, 4]):
        for k in range(n):
            s.stroke([(8 + k * 17, 12 + r * 11), (20 + k * 17, 12 + r * 11)], w=4.2, seed=540 + r * 5 + k, taper=0.04, breathe=0.1)
    return s


def art_i_second():
    s = icon()
    s.stroke([(6, 18), (24, 10), (42, 16), (60, 8), (74, 12)], w=1.6, seed=560)
    s.stroke([(6, 44), (20, 38), (36, 46), (54, 36), (74, 42)], w=1.6, seed=561)
    return s


def art_i_coincidence():
    s = icon()
    a = [0, 3, 6, 9, 12]
    b = [0, 4, 8, 12]
    for k in range(13):
        x = 8 + k * 5.3
        if k in a:
            s.dot(x, 16, 2.2, seed=570 + k)
        if k in b:
            s.dot(x, 40, 2.2, seed=590 + k, color=QUIET)
        if k in a and k in b:
            s.line((x, 20), (x, 36), w=1.4, seed=610 + k, color=RED, taper=0)
    return s


def art_i_satie():
    s = icon()
    s.stroke([(6, 30), (14, 22), (22, 26)], w=1.6, seed=620)
    s.stroke([(46, 30), (54, 20), (62, 26)], w=1.6, seed=621)
    s.text(34, 34, "", size=18, family="Bravura", anchor="middle", color=QUIET)
    s.text(72, 34, "", size=18, family="Bravura", anchor="middle", color=QUIET)
    return s


def art_i_markov():
    s = icon()
    spots = [(14, 34), (32, 16), (50, 36), (68, 18)]
    for k in range(3):
        a, b = spots[k], spots[k + 1]
        s.stroke([a, ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2 - 8), b], w=0.8, seed=630 + k, color=QUIET)
    s.stroke([spots[2], (40, 50), (16, 44), spots[0]], w=0.6, seed=634, color=QUIET)
    for k, (x, y) in enumerate(spots):
        s.dot(x, y, 3, seed=640 + k)
    return s


# --- the manual: larger figures ---------------------------------------------------------------------------------

def art_territory():
    """Home at the centre, four terraces out; Harmony up, Rhythm right, Material down, Time left; a place, in vermilion."""
    s = Svg(300, 300)
    c = 150
    for k in range(4, 0, -1):
        r = 26 * k
        pts = [(c, c - r), (c + r, c), (c, c + r), (c - r, c)]
        s.stroke(pts, w=0.8 if k < 4 else 1.1, seed=700 + k, color=QUIET if k < 4 else INK, closed=True, smooth_it=False, taper=0)
    s.hair((c, c - 118), (c, c + 118), color=RULE, w=0.6, dash="2 3")
    s.hair((c - 118, c), (c + 118, c), color=RULE, w=0.6, dash="2 3")
    s.dot(c, c, 4, seed=710)
    s.text(c, 18, "Harmony", size=11, anchor="middle")
    s.text(c, 292, "Material", size=11, anchor="middle")
    s.text(296, c + 4, "Rhythm", size=11, anchor="end")
    s.text(4, c + 4, "Time", size=11)
    s.text(c, c + 13, "Home", size=7.5, color=QUIET, anchor="middle")
    x, y = c + 26, c - 52
    s.dot(x, y, 5, seed=711, color=RED)
    s.add(f'<rect x="{fmt(x + 9)}" y="{fmt(y - 10)}" width="38" height="13" fill="#F8F7F2"/>')
    s.text(x + 11, y, "H2 · R1", size=9.5, color=RED)
    return s


def art_voicelead():
    """Four voices led through four chords: each moves as little as it can."""
    s = Svg(640, 120)
    chords = [[57, 60, 64, 69], [57, 60, 65, 69], [57, 62, 65, 69], [55, 62, 65, 71]]
    names = ["i", "♭VI", "iv", "V⁷"]
    xs = [60, 220, 380, 540]
    def y(p):
        return 112 - (p - 52) * 4.6
    for v in range(4):
        pts = []
        for k, x in enumerate(xs):
            pts += [(x - 50, y(chords[k][v])), (x + 50, y(chords[k][v]))]
        s.stroke(pts, w=1.1 if v else 1.5, seed=900 + v, color=INK if v in (0, 3) else QUIET, taper=0.02, breathe=0.25)
    for k, x in enumerate(xs):
        for v in range(4):
            s.dot(x, y(chords[k][v]), 3.6, seed=920 + k * 4 + v)
        s.text(x, 14, names[k], size=17, family="Bodoni 72 Oldstyle", anchor="middle")
    return s


def art_fifths():
    """The keys round the circle of fifths; the key now in vermilion, Up a fifth one step on."""
    s = Svg(240, 240)
    names = ["C", "G", "D", "A", "E", "B", "F♯", "D♭", "A♭", "E♭", "B♭", "F"]
    c, r = 120, 84
    s.circle(c, c, r, w=0.8, seed=940, color=QUIET)
    for k, n in enumerate(names):
        a = -math.pi / 2 + 2 * math.pi * k / 12
        x, y = c + r * math.cos(a), c + r * math.sin(a)
        now = n == "A"
        s.dot(x, y, 5 if now else 3, seed=950 + k, color=RED if now else INK)
        s.text(c + (r + 18) * math.cos(a), c + (r + 18) * math.sin(a) + 4, n, size=12, anchor="middle",
               family="Bodoni 72 Oldstyle", color=RED if now else INK)
    a0, a1 = -math.pi / 2 + 2 * math.pi * 3 / 12, -math.pi / 2 + 2 * math.pi * 4 / 12
    arc = [(c + (r - 14) * math.cos(a0 + (a1 - a0) * t / 8), c + (r - 14) * math.sin(a0 + (a1 - a0) * t / 8)) for t in range(9)]
    s.stroke(arc, w=1.1, seed=970, color=QUIET, taper=0.1)
    s.text(c, c - 4, "Up a fifth", size=9.5, color=QUIET, anchor="middle")
    s.text(c, c + 12, "Down a fifth", size=9.5, color=QUIET, anchor="middle")
    return s


def art_grow():
    """Grow cells and Build up: the two processes, stage by stage."""
    s = Svg(560, 130)
    s.text(0, 14, "Grow cells", size=17)
    for r in range(4):
        y = 30 + r * 24
        for k in range(r + 1):
            s.stroke([(4 + k * 30, y), (28 + k * 30, y)], w=5, seed=720 + r * 5 + k, taper=0.04, breathe=0.1)
    s.text(300, 14, "Build up", size=17)
    pat = [1, 0, 1, 1, 0, 1, 0, 1]
    order = [1, 4, 6]
    for r in range(4):
        y = 30 + r * 24
        filled = set(order[:r])
        for k in range(8):
            x = 304 + k * 30
            if pat[k] or k in filled:
                s.dot(x + 6, y, 4.2, seed=740 + r * 8 + k, color=RED if (k in filled and k == (order[r - 1] if r else -1)) else INK)
            else:
                s.dot(x + 6, y, 3.6, seed=780 + r * 8 + k, hollow=True, color=QUIET, sw=0.8)
    return s


def art_over64():
    """The strip Over 64 bars draws: each bar new, transformed, a return, a repeat, or silent."""
    s = Svg(640, 70)
    kinds = "NNNNRRTTNRRRTTSSRRNNTTRRRRSSNTTTRRNNRRTTRRSRRTTNNRRRRTTSSRRTTRRRR"
    for k, ch in enumerate(kinds[:64]):
        x = 4 + k * 9.9
        if ch == "N":
            s.add(f'<rect x="{fmt(x)}" y="18" width="7.6" height="26" fill="{INK}"/>')
        elif ch == "T":
            s.add(f'<rect x="{fmt(x)}" y="18" width="7.6" height="26" fill="{QUIET}"/>')
        elif ch == "R":
            s.add(f'<rect x="{fmt(x)}" y="18" width="7.6" height="26" fill="none" stroke="{INK}" stroke-width="0.8"/>')
        else:
            s.hair((x, 31), (x + 7.6, 31), color=RULE, w=0.8)
        if k % 8 == 0:
            s.text(x, 60, str(k + 1), size=8.5, color=QUIET, family="Bodoni 72 Oldstyle", style="italic")
    return s


def art_listens():
    """One player listens to another: makes room, or swells."""
    s = Svg(320, 90)
    s.dot(24, 30, 6, seed=800)
    s.text(36, 34, "Ostinato", size=11)
    s.dot(220, 30, 6, seed=801)
    s.text(232, 34, "Melody", size=11)
    s.stroke([(100, 30), (150, 24), (206, 30)], w=1.1, seed=802, color=QUIET)
    s.stroke([(198, 25), (206, 30), (198, 35)], w=1.1, seed=803, color=QUIET, smooth_it=False, taper=0)
    s.text(150, 16, "makes room", size=9.5, color=QUIET, anchor="middle")
    for k in range(7):
        h = [10, 10, 4, 3, 4, 10, 10][k]
        s.add(f'<rect x="{fmt(20 + k * 12)}" y="{fmt(70 - h)}" width="7" height="{fmt(h)}" fill="{INK}"/>')
    for k in range(7):
        h = [0, 0, 12, 14, 12, 0, 0][k]
        if h:
            s.add(f'<rect x="{fmt(216 + k * 12)}" y="{fmt(70 - h)}" width="7" height="{fmt(h)}" fill="{QUIET}"/>')
    return s


ART = {k[4:]: v for k, v in globals().items() if k.startswith("art_")}

if __name__ == "__main__":
    out = Path(sys.argv[1] if len(sys.argv) > 1 else "docs/guide/art")
    out.mkdir(parents=True, exist_ok=True)
    for name, f in ART.items():
        (out / f"{name}.svg").write_text(f().svg())
    print(f"{len(ART)} drawings in {out}")
