#!/usr/bin/env python3
"""Makes the cards of the games and the icon of the app from pictures that are there:  uv run --with pillow art.py"""
from pathlib import Path
from PIL import Image, ImageDraw

APP = Path(__file__).resolve().parents[1]
for i, game in enumerate(("monipath", "monimix", "sabashop")):
    im = Image.open(APP / game / "icon.webp").convert("RGBA")
    for side, tail in ((256, ""), (192, "s")):
        mask = Image.new("L", (side * 4, side * 4))
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, side * 4 - 1, side * 4 - 1), 26 * 4, 255)
        small = im.convert("RGB").resize((side, side), Image.LANCZOS)
        small.putalpha(mask.resize((side, side), Image.BOX))
        small.save(APP / f"art/g{i}{tail}.png")
icon = Image.new("RGBA", (256, 256), (255, 143, 180, 255))
art = APP / "monipath/art"
moni = Image.open(art / "monibig.png").convert("RGBA").crop((0, 0, 174, 276))
saba = Image.open(art / "saba.png").convert("RGBA").crop((0, 0, 184, 223))
for im, w, x, y in ((saba, 176, 96, 62), (moni, 164, -14, 28)):
    im = im.resize((w, im.height * w // im.width), Image.LANCZOS)
    layer = Image.new("RGBA", icon.size)
    layer.paste(im, (x, y))
    icon.alpha_composite(layer)
icon.putalpha(Image.open(APP / "monipath/icon.webp").convert("RGBA").getchannel("A"))
icon.save(APP / "icon.webp", quality=90)
