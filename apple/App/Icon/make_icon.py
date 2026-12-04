"""The app icon: two copies of one descending line, the vermilion one drifting a step further behind
the graphite one at each bar (phasing). Writes the asset catalog's PNGs and an SVG of each.
Run from apple/App:  python3 Icon/make_icon.py"""
from PIL import Image, ImageDraw

IVORY, GRAPHITE, VERMILION = (0xE7, 0xE1, 0xD4), (0x38, 0x3B, 0x34), (0xA4, 0x4F, 0x38)
N, STEP, W, DRIFT, DY, H, SIZE = 5, 160, 56, 24, 80, 400, 1024

def rects():
    spanx = (N - 1) * STEP + W + (N - 1) * DRIFT
    spany = (N - 1) * DY + H
    x0, y0 = (SIZE - spanx) // 2, (SIZE - spany) // 2
    behind = [(x0 + i * (STEP + DRIFT), y0 + i * DY) for i in range(N)]
    front = [(x0 + i * STEP, y0 + i * DY) for i in range(N)]
    return behind, front

def draw(ground, line, drift, name):
    behind, front = rects()
    img = Image.new("RGB", (SIZE, SIZE), ground)
    d = ImageDraw.Draw(img)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {SIZE} {SIZE}"><rect width="{SIZE}" height="{SIZE}" fill="#%02X%02X%02X"/>' % ground]
    for (x, y), col in [(p, drift) for p in behind] + [(p, line) for p in front]:
        d.rectangle([x, y, x + W - 1, y + H - 1], fill=col)
        svg.append(f'<rect x="{x}" y="{y}" width="{W}" height="{H}" fill="#%02X%02X%02X"/>' % col)
    img.save(f"Numerus/Assets.xcassets/AppIcon.appiconset/{name}.png")
    open(f"Icon/{name}.svg", "w").write("".join(svg) + "</svg>\n")

draw(IVORY, GRAPHITE, VERMILION, "icon-light")
draw(GRAPHITE, IVORY, VERMILION, "icon-dark")
draw((0, 0, 0), (255, 255, 255), (150, 150, 150), "icon-tinted")   # the system tints by brightness
