#!/usr/bin/env python3
"""Makes the pictures that apps/sabashop has of its own:  art.py <chromium headless shell>

  uv run --with playwright --with pillow apps/sabashop/make/art.py ...

The cats come from apps/monipath. Guests, snacks and presents are Noto Color Emoji (SIL Open Font License).
"""
import sys
from pathlib import Path

from PIL import Image
from playwright.sync_api import sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "monipath/make"))
from art import INK, emoji, shot

OUT = Path(__file__).resolve().parents[1] / "art"
GUESTS, FOODS, PRESENTS = "🐰🐻🦊🐧🦖🦄", "🥕🍪🍓🐟🍎🧁", "🧸🎀👑🎈🚀🌈💎🎠🪄🍭🪩🦋"


def shop(w, h):
    floor, step = h * .74, w / 12
    s = f'<rect width="{w}" height="{h}" fill="#ffe9c4"/>'
    s += "".join(f'<rect x="{x}" width="22" height="{h}" fill="#ffe2b0"/>' for x in range(30, w, 72))
    s += f'<rect y="{floor}" width="{w}" height="{h}" fill="#d99a5e"/><rect y="{floor}" width="{w}" height="12" fill="#b87840"/>'
    s += "".join(f'<path d="M0 {y}H{w}" stroke="#c68649" stroke-width="4"/>' for y in range(int(floor) + 52, h, 44))
    s += f'<path d="M0 0H{w}V44H0Z" fill="{INK}"/>'
    for i in range(12):
        s += f'<path d="M{i * step} 0h{step}v46a{step / 2} 24 0 0 1 -{step} 0Z" fill="{"#ff8fb4" if i % 2 else "#fff8ec"}" stroke="{INK}" stroke-width="5"/>'
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" style="display:block">{s}</svg>'


def svg(w, h, body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}"><g stroke="{INK}" stroke-width="6" stroke-linejoin="round" stroke-linecap="round">{body}</g></svg>'


def box(color, ribbon):
    return svg(150, 160, f'<path d="M16 66H134V152H16Z" fill="{color}"/><path d="M62 66H88V152H62Z" fill="{ribbon}"/><path d="M8 42H142V70H8Z" fill="{color}"/><path d="M60 42H90V70H60Z" fill="{ribbon}"/>'
               f'<path d="M75 40C60 6 26 6 30 26C32 38 56 42 75 40C94 42 118 38 120 26C124 6 90 6 75 40Z" fill="{ribbon}"/>')


BELL = svg(130, 120, '<path d="M10 96H120V112H10Z" fill="#8a5a34"/><path d="M20 94C20 20 110 20 110 94Z" fill="#ffc93c"/><path d="M56 30V18H74V30" fill="#ffc93c"/><path d="M38 80C40 58 50 50 60 48" stroke="#fff3c4" stroke-width="8" fill="none"/>')
OPEN = svg(190, 196, '<circle cx="95" cy="102" r="88" fill="#1c1a1c"/><circle cx="95" cy="93" r="88" fill="#8ed36f"/><path d="M44 74H94V42L150 93L94 144V112H44Z" fill="#fff"/>')


def row(pictures, name):
    w, h = pictures[0].size
    sheet = Image.new("RGBA", (w * len(pictures), h))
    for i, p in enumerate(pictures):
        sheet.paste(p, (w * i, 0))
    sheet.save(OUT / f"{name}.png")


OUT.mkdir(exist_ok=True)
with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=sys.argv[1])
    page = browser.new_page()
    for name, w, h in (("lying", 1024, 600), ("standing", 600, 1024)):
        shot(page, shop(w, h), w, h).save(OUT / f"{name}.png")
    row([emoji(page, c, 200, 170, 4) for c in GUESTS], "guest")
    row([emoji(page, c, 90, 72, 3) for c in FOODS], "food")
    row([emoji(page, c, 90, 70, 3) for c in PRESENTS], "present")
    for i, c in enumerate(PRESENTS):
        emoji(page, c, 260, 230, 5).save(OUT / f"z{i}.png")
    row([shot(page, box(*c), 150, 160) for c in (("#ff8fb4", "#fff"), ("#7cc4f0", "#ffc93c"), ("#c49bff", "#8ed36f"))], "box")
    shot(page, BELL, 130, 120).save(OUT / "bell.png")
    shot(page, OPEN, 190, 196).save(OUT / "door.png")
    cat = Image.open(OUT.parents[1] / "monipath/art/saba.png").crop((0, 0, 184, 223))
    fish = emoji(page, "🐟", 130, 110, 4)
    browser.close()
size = Image.open(OUT.parents[1] / "monipath/icon.webp").size
face = Image.new("RGBA", (256, 256), "#ffc93c")
big = cat.resize((276, 334), Image.LANCZOS)
face.paste(big, (-10, 12), big)
face.paste(fish, (140, 142), fish)
face.resize(size, Image.LANCZOS).save(OUT.parent / "icon.webp", quality=90)
