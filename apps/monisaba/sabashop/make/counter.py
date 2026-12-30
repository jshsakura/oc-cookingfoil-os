#!/usr/bin/env python3
"""Cuts the shop, the guests, the snacks and the plate for the counter out of what apps/monisaba/paint.py drew:  counter.py <folder of the drawings>

  uv run --with pillow --with numpy --with scipy apps/monisaba/sabashop/make/counter.py ...
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from cut import INK, cloth, cut, few, fit, plain
from cut import things as parts

SRC, OUT = Path(sys.argv[1]), Path(__file__).resolve().parents[1] / "art"
GUESTS = ["bunny", "bear", "fox", "penguin", "dino", "unicorn"]
W, H, SCALE = 300, 400, .56
BIG = 2  # everything is turned and squeezed at twice the size


def guest(name):
    pose = {p: cut(Image.open(SRC / f"{name}{t}.png")) for p, t in (("rest", "1"), ("blink", "-blink"), ("open", "-open"), ("chew", "-chew"), ("joy", "-joy"), ("wave", "-shy"))}
    frames = ([("rest", 1, 0), ("rest", .992, 0), ("rest", .983, 0), ("rest", .976, 0), ("blink", .985, 0), ("wave", 1, -3), ("wave", .99, 0), ("wave", 1, 3), ("open", 1, 0), ("open", 1.02, 0),
               ("chew", 1, 0), ("chew", .975, -1.5), ("chew", .955, 0), ("chew", .975, 1.5), ("joy", .92, 0), ("joy", 1.03, -2.5), ("joy", 1.03, 2.5),
               ("rest", 1, -4), ("rest", .98, 0), ("rest", 1, 4), ("rest", .98, 0)])
    feet = pose["rest"].getbbox()[3] + 2                      # and the others stand as it does
    sheet = Image.new("RGBA", (W * len(frames), H))
    for i, (p, tall, lean) in enumerate(frames):
        im = pose[p]
        k = SCALE * BIG
        im = im.resize((round(im.width * k / tall ** .7), round(im.height * k * tall)), Image.LANCZOS)
        cell = Image.new("RGBA", (W * BIG, H * BIG))
        cell.paste(im, (W * BIG // 2 - im.width // 2, H * BIG - round(feet * k * tall)))
        if lean:
            cell = cell.rotate(lean, Image.BICUBIC, center=(W * BIG // 2, H * BIG))
        sheet.paste(cell.resize((W, H), Image.LANCZOS), (W * i, 0))
    return few(sheet, 60)


def wood(w, h):
    """The top of the counter, two planks seen at an angle."""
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
    return im.resize((w, h), Image.LANCZOS)


def things(file, count):
    return parts(Image.open(SRC / file), count)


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
        plain(im).save(OUT / f"{name}.png")
    cloth(450, 176).save(OUT / "clothw.png"), cloth(564, 212).save(OUT / "clotht.png")
    for name in ("yard", "pond", "kitchen", "front", "party"):
        plain(Image.open(SRC / f"{name}-wide.png").convert("RGB").crop((0, 4, 1024, 604))).save(OUT / f"{name}w.png")
        plain(Image.open(SRC / f"{name}-tall.png").convert("RGB").crop((4, 0, 604, 1024))).save(OUT / f"{name}t.png")


def dish(w=372, h=172, k=4):
    im = Image.new("RGBA", (w * k, h * k))
    d = ImageDraw.Draw(im)
    for x0, y0, x1, y1, c in ((0, 14, 0, 0, INK), (5, 19, 5, 5, "#e58aa6"), (0, 0, 0, 14, INK), (5, 5, 5, 19, "#ff9dba"), (18, 13, 18, 28, "#fffdf8"), (54, 30, 54, 44, "#e9dfe2"), (58, 36, 58, 45, "#f8f2f0")):
        d.ellipse((x0 * k, y0 * k, (w - x1) * k - 1, (h - y1) * k - 1), fill=c)
    return few(im.resize((w, h), Image.LANCZOS), 40)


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


def sheet(cells, name, n):
    im = Image.new("RGBA", (sum(c.width for c in cells), cells[0].height))
    x = 0
    for c in cells:
        im.paste(c, (x, 0))
        x += c.width
    few(im, n).save(OUT / f"{name}.png")


a = things("gifts1.png", 6)
gifts = [a[i] for i in (0, 1, 2, 4, 3, 5)] + things("gifts2.png", 6)
sheet([fit(g, 60, 58, 1) for g in gifts], "present", 200)
for i, g in enumerate(gifts):
    few(fit(g, 230, 224), 90).save(OUT / f"z{i}.png")
sheet([fit(b, 190, 188, 1) for b in things("boxes.png", 3)], "box", 60)
fork, crate, stone, lily = things("tools.png", 4)
few(fit(fork, 130, 190, 1), 60).save(OUT / "fork.png")
few(crate.resize((170, 112), Image.LANCZOS), 60).save(OUT / "crate.png")
grey = fit(stone, 128, 100)
gold = np.asarray(grey).astype(float)
light = gold[..., :3].mean(axis=2, keepdims=True) / 128
gold[..., :3] = np.where(light > .5, np.clip(np.array([255, 206, 70]) * np.clip(light, .8, 1.15), 0, 255), gold[..., :3])
sheet([fit(lily, 128, 100), grey, Image.fromarray(gold.astype("uint8"), "RGBA")], "stone", 60)
for i, g in enumerate(GUESTS):
    if (SRC / f"{g}-shy.png").exists() and (not sys.argv[2:] or g in sys.argv[2:]):
        guest(g).save(OUT / f"g{i}.png")
        print(g)
