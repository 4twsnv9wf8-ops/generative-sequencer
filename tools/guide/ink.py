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
    s = Svg(420, 150)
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
    """The ways from one section into the next: cut, crossfade, dissolve, suspend."""
    s = Svg(560, 110)
    labels = ["Cut", "Crossfade", "Dissolve", "Suspend"]
    for i, n in enumerate(labels):
        x0 = 10 + i * 140
        s.text(x0, 100, n, size=11)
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


ART = {k[4:]: v for k, v in globals().items() if k.startswith("art_")}

if __name__ == "__main__":
    out = Path(sys.argv[1] if len(sys.argv) > 1 else "docs/guide/art")
    out.mkdir(parents=True, exist_ok=True)
    for name, f in ART.items():
        (out / f"{name}.svg").write_text(f().svg())
    print(f"{len(ART)} drawings in {out}")
