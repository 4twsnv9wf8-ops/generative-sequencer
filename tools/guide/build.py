"""Builds the guide (docs/guide): the drawings are made again (ink.py), set into each page where it says
{{art:name}} (inline, so they use the page's fonts: Bravura for the musical signs), and the pages printed to PDF by
headless Chrome. The PDFs (docs/guide/*.pdf) are what to read; the .html files are their source.

usage: python3 -I tools/guide/build.py [quickstart|manual ...] [--png]   (--png also writes page images, to check)
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GUIDE = ROOT / "docs" / "guide"
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
sys.path.insert(0, str(Path(__file__).parent))
import ink  # noqa: E402


def build(name, png=False):
    src = (GUIDE / f"{name}.html").read_text()
    css = (GUIDE / "guide.css").read_text().replace("BRAVURA_URL", (ROOT / "apple/App/Numerus/Bravura.otf").as_uri())

    def art(m):
        key, _, cls = m.group(1).partition(" ")
        svg = ink.ART[key]().svg()
        return f'<figure class="art {key} {cls}">{svg}</figure>'
    html = re.sub(r"\{\{art:([^}]+)\}\}", art, src).replace("<!--CSS-->", f"<style>{css}</style>")
    tmp = Path(tempfile.gettempdir()) / f"numerus-guide-{name}.html"
    tmp.write_text(html)
    pdf = GUIDE / f"{name}.pdf"
    subprocess.run([CHROME, "--headless", "--disable-gpu", "--no-pdf-header-footer", "--allow-file-access-from-files",
                    f"--print-to-pdf={pdf}", tmp.as_uri()], check=True, capture_output=True)
    print(f"{pdf.relative_to(ROOT)}  {pdf.stat().st_size // 1024} KB")
    if png:
        out = Path(tempfile.gettempdir()) / f"numerus-guide-{name}"
        for f in out.glob("*.png") if out.exists() else []:
            f.unlink()
        r = subprocess.run(["swift", str(Path(__file__).parent / "pages.swift"), str(pdf), str(out), "1.4"], capture_output=True, text=True)
        print(r.stdout.strip() or r.stderr.strip()[-400:])

if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    for n in args or ["quickstart", "manual"]:
        build(n, png="--png" in sys.argv)
