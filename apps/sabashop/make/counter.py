#!/usr/bin/env python3
"""Cuts the shop, the guests, the snacks and the plate for the counter out of what apps/paint.py drew:  counter.py <folder of the drawings>

  uv run --with pillow --with numpy --with scipy apps/sabashop/make/counter.py ...
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage

SRC, OUT = Path(sys.argv[1]), Path(__file__).resolve().parents[1] / "art"
INK = (28, 26, 28)
GUESTS = ["bunny", "bear", "fox", "penguin", "dino", "unicorn"]
W, H, SCALE, FEET = 300, 400, .56, 704
BIG = 2  # everything is turned and squeezed at twice the size


def cut(im, far=95):
    """Without its plain ground; the rim that is mixed with the ground becomes ink, as the outline is."""
    a = np.asarray(im.convert("RGB")).astype(int)
    ground = np.median(np.concatenate([a[:8].reshape(-1, 3), a[-8:].reshape(-1, 3)]), axis=0)
    off = np.abs(a - ground).sum(axis=2) > far
    parts, n = ndimage.label(off)
    size = ndimage.sum(off, parts, range(1, n + 1))
    keep = np.isin(parts, [i + 1 for i, s in enumerate(size) if s > 400])
    # Mixed with the ground: near it, and of its hue rather than dark or light.
    rim = keep & ndimage.binary_dilation(~keep, iterations=4)
    lean = (a - a.mean(axis=2, keepdims=True)) @ (ground - ground.mean()) / (np.linalg.norm(ground - ground.mean()) + 1)
    b = a.copy()
    b[rim & (lean > 12)] = INK
    return Image.fromarray(np.dstack([b, keep * 255]).astype("uint8"), "RGBA")


def few(im, n):
    """At most n colours, chosen by a better hand than the packer's, and a rim of ink in five steps."""
    a = im.getchannel("A").point(lambda v: min(255, round(v / 51) * 51))
    q = im.convert("RGB").quantize(n, method=Image.Quantize.MEDIANCUT, kmeans=2, dither=Image.Dither.NONE).convert("RGB")
    ink = Image.new("RGB", im.size, INK)
    q = Image.composite(q, ink, a.point(lambda v: 255 if v == 255 else 0))
    q.putalpha(a)
    clear = Image.new("RGBA", im.size, (0, 0, 0, 0))
    return Image.composite(q, clear, a.point(lambda v: 255 if v else 0))


def guest(name):
    pose = {p: cut(Image.open(SRC / f"{name}{t}.png")) for p, t in (("rest", "1"), ("blink", "-blink"), ("open", "-open"), ("chew", "-chew"), ("joy", "-joy"), ("wave", "-shy"))}
    frames = ([("rest", 1, 0), ("rest", .992, 0), ("rest", .983, 0), ("rest", .976, 0), ("blink", .985, 0), ("wave", 1, -3), ("wave", .99, 0), ("wave", 1, 3), ("open", 1, 0), ("open", 1.02, 0),
               ("chew", 1, 0), ("chew", .975, -1.5), ("chew", .955, 0), ("chew", .975, 1.5), ("joy", .92, 0), ("joy", 1.03, -2.5), ("joy", 1.03, 2.5),
               ("rest", 1, -4), ("rest", .98, 0), ("rest", 1, 4), ("rest", .98, 0)])
    sheet = Image.new("RGBA", (W * len(frames), H))
    for i, (p, tall, lean) in enumerate(frames):
        im = pose[p]
        k = SCALE * BIG
        im = im.resize((round(im.width * k / tall ** .7), round(im.height * k * tall)), Image.LANCZOS)
        cell = Image.new("RGBA", (W * BIG, H * BIG))
        cell.paste(im, (W * BIG // 2 - im.width // 2, H * BIG - round(FEET * k * tall)))
        if lean:
            cell = cell.rotate(lean, Image.BICUBIC, center=(W * BIG // 2, H * BIG))
        sheet.paste(cell.resize((W, H), Image.LANCZOS), (W * i, 0))
    return few(sheet, 60)


def wood(w, h):
    """The top of the counter, two planks seen at an angle, and a cloth where the snacks lie."""
    k = 3
    im = Image.new("RGB", (w * k, h * k), "#eeb877")
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, w * k, 9 * k), fill="#f9d49c")
    for i, y in enumerate((.36, .74)):
        d.line((0, h * k * y, w * k, h * k * y), fill="#d99c58", width=4 * k)
    for i in range(13):
        x, y = (i * 271 % w) * k, (24 + i * 97 % (h - 40)) * k
        d.line((x, y, x + (60 + i * 37 % 90) * k, y), fill="#e2a763", width=3 * k)
    d.rectangle((0, 0, w * k, 5 * k), fill=INK)
    x0, y0, x1, y1 = ((10, 18, 460, 194) if h < 300 else (18, 282, 582, 494))
    x0, y0, x1, y1 = x0 * k, y0 * k, x1 * k, y1 * k
    d.rounded_rectangle((x0, y0 + 6 * k, x1, y1 + 6 * k), 22 * k, fill="#d99c58")
    d.rounded_rectangle((x0, y0, x1, y1), 22 * k, fill=INK)
    m = Image.new("L", im.size)
    ImageDraw.Draw(m).rounded_rectangle((x0 + 4 * k, y0 + 4 * k, x1 - 4 * k, y1 - 4 * k), 18 * k, fill=255)
    cloth = Image.new("RGB", im.size, "#fff6e6")
    c = ImageDraw.Draw(cloth)
    s = 24 * k
    for i in range(im.width // s + 1):
        for j in range(im.height // s + 1):
            if i % 2 or j % 2:
                c.rectangle((i * s, j * s, i * s + s - 1, j * s + s - 1), fill="#ffb3c8" if i % 2 and j % 2 else "#ffdbe4")
    im.paste(cloth, (0, 0), m)
    return im.resize((w, h), Image.LANCZOS)


def grounds():
    shop = Image.open(SRC / "ly3.png").convert("RGB")
    edge = 397                                                # of the drawing
    shop = shop.crop((0, 0, 1024, edge)).filter(ImageFilter.MedianFilter(3))
    for name, w, h, at in (("wide", 1024, 600, 400), ("tall", 600, 1024, 520)):
        k = at / edge
        wall = shop.resize((round(1024 * k), at), Image.LANCZOS)
        middle = round(506 * k)                               # the window, in the middle of both
        x = max(0, min(wall.width - w, middle - w // 2))
        im = Image.new("RGB", (w, h))
        im.paste(wall.crop((x, 0, x + w, at)), (0, 0)), im.paste(wood(w, h - at), (0, at))
        im.quantize(250, method=Image.Quantize.MEDIANCUT, kmeans=2, dither=Image.Dither.NONE).convert("RGB").save(OUT / f"{name}.png")


def things(file, count):
    """The separate things on a sheet, from left to right, row by row."""
    im = cut(Image.open(SRC / file))
    solid = ndimage.binary_dilation(np.asarray(im)[..., 3] > 0, iterations=6)
    parts, n = ndimage.label(solid)
    boxes = sorted(ndimage.find_objects(parts), key=lambda b: -(b[0].stop - b[0].start) * (b[1].stop - b[1].start))[:count]
    boxes.sort(key=lambda b: (round((b[0].start + b[0].stop) / 2 / im.height * 2 - .5), b[1].start))
    return [im.crop((b[1].start + 5, b[0].start + 5, b[1].stop - 5, b[0].stop - 5)) for b in boxes]


def dish(w=372, h=172, k=4):
    im = Image.new("RGBA", (w * k, h * k))
    d = ImageDraw.Draw(im)
    for x0, y0, x1, y1, c in ((0, 14, 0, 0, INK), (5, 19, 5, 5, "#e58aa6"), (0, 0, 0, 14, INK), (5, 5, 5, 19, "#ff9dba"), (18, 13, 18, 28, "#fffdf8"), (54, 30, 54, 44, "#e9dfe2"), (58, 36, 58, 45, "#f8f2f0")):
        d.ellipse((x0 * k, y0 * k, (w - x1) * k - 1, (h - y1) * k - 1), fill=c)
    return few(im.resize((w, h), Image.LANCZOS), 40)


def fit(im, w, h, n=None):
    im = im.copy()
    k = min(w / im.width, h / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    cell = Image.new("RGBA", (w, h))
    cell.paste(im, ((w - im.width) // 2, h - im.height if n else (h - im.height) // 2))
    return cell


if not sys.argv[2:] or "grounds" in sys.argv:
    grounds()
if "grounds" in sys.argv:
    sys.exit()
foods = [fit(f, 70, 70) for f in things("food1.png", 6)]
if (SRC / "fish.png").exists():
    foods[3] = fit(things("fish.png", 1)[0], 70, 70)
row = Image.new("RGBA", (72 * 6, 72))
for i, f in enumerate(foods):
    row.paste(f, (72 * i + 1, 1))
few(row, 120).save(OUT / "food.png")
_, bell, _ = things("props.png", 3)
dish().save(OUT / "plate.png")
few(fit(bell, 132, 124), 60).save(OUT / "bell.png")
for i, g in enumerate(GUESTS):
    if (SRC / f"{g}-shy.png").exists() and (not sys.argv[2:] or g in sys.argv[2:]):
        guest(g).save(OUT / f"g{i}.png")
        print(g)
