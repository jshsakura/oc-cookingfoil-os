"""Draws the link preview picture and the tab icon for the browser build from real screens.

usage: tools/og.py <wordmark font> <text font> <out dir> <hero.raw> <five more .raw, clockwise from the top left>
A .raw is what the PC build's "save" command writes: width, height, then RGB565.
"""
import math
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

NIGHT, CASE, RIM, BUTTER, PAPER, QUIET = (22, 22, 26), (12, 12, 16), (48, 48, 55), (255, 194, 61), (242, 241, 238), (169, 168, 163)
UP = 3  # drawn large and shrunk, so the edges come out smooth


def screen(path, size):
    raw = open(path, "rb").read()
    w, h = struct.unpack("<HH", raw[:4])
    im = Image.new("RGB", (w, h))
    im.putdata([((p >> 11) * 255 // 31, ((p >> 5) & 63) * 255 // 63, (p & 31) * 255 // 31)
                for p in struct.unpack(f"<{w * h}H", raw[4:])])
    return im.resize((size, size), Image.LANCZOS)


def device(sheet, path, cx, cy, size, buttons=False):
    """One device: a dark case with a lit edge, a soft shadow under it, the screen inside."""
    r = size * 56 // 100
    shadow = Image.new("RGBA", sheet.size, (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse((cx - r, cy - r + r // 6, cx + r, cy + r + r // 6), fill=(0, 0, 0, 170))
    sheet.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(r // 5)))
    d = ImageDraw.Draw(sheet)
    if buttons:  # the two keys on the right side of the case
        for a in (-26, 26):
            bx, by = cx + int((r + 6 * UP) * math.cos(math.radians(a))), cy + int((r + 6 * UP) * math.sin(math.radians(a)))
            d.ellipse((bx - 13 * UP, by - 26 * UP, bx + 13 * UP, by + 26 * UP), fill=(70, 70, 80))
    d.ellipse((cx - r - 4 * UP, cy - r - 4 * UP, cx + r + 4 * UP, cy + r + 4 * UP), fill=(74, 74, 84))
    d.ellipse((cx - r - UP, cy - r - UP, cx + r + UP, cy + r + UP), fill=RIM)
    d.ellipse((cx - r + 2 * UP, cy - r + 2 * UP, cx + r - 2 * UP, cy + r - 2 * UP), fill=CASE)
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, size - 1, size - 1), fill=255)
    sheet.paste(screen(path, size), (cx - size // 2, cy - size // 2), mask)


def chip(d, x, y, text, font, fill, ink):
    w = int(d.textlength(text, font=font)) + 36 * UP
    d.rounded_rectangle((x, y, x + w, y + 46 * UP), 23 * UP, fill=fill)
    d.text((x + 18 * UP, y + 6 * UP), text, font=font, fill=ink)
    return x + w + 10 * UP


def og(word_font, text_font, hero, around):
    w, h = 1200 * UP, 630 * UP
    sheet = Image.new("RGBA", (w, h), NIGHT + (255,))
    # A warm light behind the devices and rings that echo the round glass.
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    hx, hy = 890 * UP, 315 * UP
    g.ellipse((hx - 430 * UP, hy - 430 * UP, hx + 430 * UP, hy + 430 * UP), fill=BUTTER + (46,))
    sheet.alpha_composite(glow.filter(ImageFilter.GaussianBlur(150 * UP)))
    d = ImageDraw.Draw(sheet)
    for i, r in enumerate((292, 380, 470, 560)):
        d.ellipse((hx - r * UP, hy - r * UP, hx + r * UP, hy + r * UP), outline=(255, 255, 255, 16 - i * 3), width=2 * UP)
    d.arc((hx - 292 * UP, hy - 292 * UP, hx + 292 * UP, hy + 292 * UP), 150, 210, fill=BUTTER, width=5 * UP)
    # The small ones sit on a ring round the big one, like the apps round the dial.
    places = [(-125, 292, 138), (-55, 292, 138), (0, 300, 150), (55, 292, 138), (125, 292, 138)]
    for path, (angle, reach, size) in zip(around, places):
        a = math.radians(angle)
        device(sheet, path, hx + int(reach * UP * math.cos(a)), hy + int(reach * UP * math.sin(a)), size * UP)
    device(sheet, hero, hx, hy, 320 * UP, buttons=True)
    # The words stand on a shade so that a device behind them never fights them.
    shade = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(shade).rectangle((0, 0, 500 * UP, h), fill=NIGHT + (235,))
    sheet.alpha_composite(shade.filter(ImageFilter.GaussianBlur(60 * UP)))
    d = ImageDraw.Draw(sheet)
    word = ImageFont.truetype(word_font, 76 * UP)
    x, y = 64 * UP, 150 * UP
    d.rounded_rectangle((x, y + 32 * UP, x + 78 * UP, y + 82 * UP), 15 * UP, fill=BUTTER, outline=(26, 26, 30), width=5 * UP)
    x += 96 * UP
    d.text((x, y), "cookingfoil", font=word, fill=PAPER)
    d.text((x + d.textlength("cookingfoil", font=word) - 4 * UP, y), ".", font=word, fill=BUTTER)
    small = ImageFont.truetype(text_font, 26 * UP)
    chip(d, x + int(d.textlength("cookingfoil.", font=word)) + 14 * UP, y + 34 * UP, "OS", small, BUTTER, (26, 26, 30))
    d.text((64 * UP, 276 * UP), "A small round", font=ImageFont.truetype(text_font, 50 * UP), fill=PAPER)
    d.text((64 * UP, 336 * UP), "game console.", font=ImageFont.truetype(text_font, 50 * UP), fill=BUTTER)
    d.text((64 * UP, 412 * UP), "Runs on an ESP32. Try it in the browser.", font=ImageFont.truetype(text_font, 25 * UP), fill=QUIET)
    cx = 64 * UP
    for text in ("Game Boy", "NES", "Store", "Apps", "SSH"):
        cx = chip(d, cx, 478 * UP, text, small, (44, 44, 52), PAPER)
    return sheet.convert("RGB").resize((1200, 630), Image.LANCZOS)


def icon(size):
    """The resting clock in small: a dark face, the butter ring part of the way round, two hands."""
    s = size * 8
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse((0, 0, s - 1, s - 1), fill=CASE)
    edge, thick = s * 9 // 100, s * 11 // 100
    d.arc((edge, edge, s - edge, s - edge), -90, 150, fill=BUTTER, width=thick)
    d.arc((edge, edge, s - edge, s - edge), 150, 270, fill=RIM, width=thick)
    c = s // 2
    d.line((c, c, c, s * 29 // 100), fill=PAPER, width=s * 9 // 100)
    d.line((c, c, s * 66 // 100, s * 58 // 100), fill=BUTTER, width=s * 9 // 100)
    d.ellipse((c - s * 6 // 100, c - s * 6 // 100, c + s * 6 // 100, c + s * 6 // 100), fill=PAPER)
    return im.resize((size, size), Image.LANCZOS)


if __name__ == "__main__":
    word_font, text_font, out, hero = sys.argv[1:5]
    og(word_font, text_font, hero, sys.argv[5:10]).save(f"{out}/og.png", optimize=True)
    icon(192).save(f"{out}/favicon.png", optimize=True)
