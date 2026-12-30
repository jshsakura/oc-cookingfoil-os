#!/usr/bin/env python3
"""Makes the pictures that apps/monimix has of its own:  art.py <chromium headless shell>

The words are Noto Color Emoji (SIL Open Font License); the cats and the buttons come from the other two apps.
"""
import random, sys
from pathlib import Path

from PIL import Image
from playwright.sync_api import sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "monipath/make"))
from art import INK, emoji, shot
from words import WORDS

OUT = Path(__file__).resolve().parents[1] / "art"


def laboratory(w, h):
    random.seed(4)
    floor = h * .76
    s = f'<rect width="{w}" height="{h}" fill="#cfc4f5"/>'
    s += "".join(f'<circle cx="{x + (y // 60 % 2) * 30}" cy="{y}" r="5" fill="#c1b4ef"/>' for y in range(30, int(floor), 60) for x in range(20, w, 60))
    for _ in range(12):
        x, y, r = random.randint(20, w - 20), random.randint(20, int(floor) - 60), random.randint(5, 10)
        s += f'<path d="M{x} {y - r}L{x + r * .3} {y - r * .3}L{x + r} {y}L{x + r * .3} {y + r * .3}L{x} {y + r}L{x - r * .3} {y + r * .3}L{x - r} {y}L{x - r * .3} {y - r * .3}Z" fill="#fff6c9"/>'
    s += f'<rect y="{floor}" width="{w}" height="{h}" fill="#8f7fd0"/><rect y="{floor}" width="{w}" height="10" fill="#7464b8"/>'
    s += "".join(f'<path d="M{x} {floor + 10}L{x + (x - w / 2) * .5} {h}" stroke="#8272c4" stroke-width="4"/>' for x in range(-40, w + 60, 80))
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" style="display:block">{s}</svg>'


POT = (f'<svg xmlns="http://www.w3.org/2000/svg" width="360" height="360"><g stroke="{INK}" stroke-width="7"><rect x="4" y="150" width="46" height="60" rx="20" fill="#6b6b80"/><rect x="310" y="150" width="46" height="60" rx="20" fill="#6b6b80"/>'
       '<circle cx="180" cy="186" r="158" fill="#4a4a5c"/><circle cx="180" cy="180" r="156" fill="#84849a"/><circle cx="180" cy="180" r="134" fill="#b58cff"/></g></svg>')

OUT.mkdir(exist_ok=True)
with sync_playwright() as p:
    page = p.chromium.launch(executable_path=sys.argv[1]).new_page()
    for name, w, h in (("lying", 1024, 600), ("standing", 600, 1024)):
        shot(page, laboratory(w, h), w, h).save(OUT / f"{name}.png")
    shot(page, POT, 360, 360).save(OUT / "pot.png")
    emoji(page, "🚂", 160, 130, 4).save(OUT / "engine.png")
    small = Image.new("RGBA", (56 * len(WORDS), 56))
    for i, c in enumerate(WORDS.values()):
        big = emoji(page, c, 260, 230, 5)
        big.save(OUT / f"w{i}.png")
        small.paste(emoji(page, c, 70, 56, 2), (56 * i, 0))
    small.save(OUT / "small.png")
    moni = Image.open(OUT.parents[1] / "monipath/art/monibig.png").crop((0, 0, 174, 276))
    face = Image.new("RGBA", (256, 256), "#b58cff")
    cat = moni.resize((226, 358), Image.LANCZOS)
    face.paste(cat, (-20, 14), cat)
    tile = shot(page, f'<svg xmlns="http://www.w3.org/2000/svg" width="110" height="110"><rect x="5" y="5" width="100" height="100" rx="26" fill="#ffc93c" stroke="{INK}" stroke-width="7"/>'
                f'<text x="55" y="80" font-family="Pretendard,Noto Sans CJK KR,sans-serif" font-weight="800" font-size="68" text-anchor="middle" fill="{INK}">가</text></svg>', 110, 110)
    face.paste(tile, (138, 136), tile)
    face.resize(Image.open(OUT.parents[1] / "monipath/icon.webp").size, Image.LANCZOS).save(OUT.parent / "icon.webp", quality=90)
