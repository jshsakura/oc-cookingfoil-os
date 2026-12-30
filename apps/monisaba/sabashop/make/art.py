#!/usr/bin/env python3
"""Makes the button and the icon of apps/monisaba/sabashop:  art.py <chromium headless shell>

  uv run --with playwright --with pillow apps/monisaba/sabashop/make/art.py ...

The cats come from apps/monisaba/monipath; all else is drawn by draw.py and cut out by counter.py.
"""
import sys
from pathlib import Path

from PIL import Image
from playwright.sync_api import sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "monipath/make"))
from art import INK, shot

OUT = Path(__file__).resolve().parents[1] / "art"


def svg(w, h, body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}"><g stroke="{INK}" stroke-width="6" stroke-linejoin="round" stroke-linecap="round">{body}</g></svg>'


OPEN = svg(190, 196, '<circle cx="95" cy="102" r="88" fill="#1c1a1c"/><circle cx="95" cy="93" r="88" fill="#8ed36f"/><path d="M44 74H94V42L150 93L94 144V112H44Z" fill="#fff"/>')


OUT.mkdir(exist_ok=True)
with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=sys.argv[1])
    shot(browser.new_page(), OPEN, 190, 196).save(OUT / "door.png")
    browser.close()
size = Image.open(OUT.parents[1] / "monipath/icon.webp").size
face = Image.new("RGBA", (256, 256), "#ffc93c")
for file, box, big, at in ((OUT / "g0.png", (0, 0, 300, 400), (240, 320), (78, 14)), (OUT.parents[1] / "monipath/art/saba.png", (0, 0, 184, 223), (221, 268), (-36, 66))):
    one = Image.open(file).convert("RGBA").crop(box).resize(big, Image.LANCZOS)
    face.paste(one, at, one)
face.resize(size, Image.LANCZOS).save(OUT.parent / "icon.webp", quality=90)
