#!/usr/bin/env python3
"""Packs what bake_moni.py took into ui/assets/moni.c: his face the size of the glass, and beside it only
the boxes that change when he blinks or yawns. All of it WebP, on black.

  pack_moni.py <folder of the pictures> > ui/assets/moni.c
"""
import io
import pathlib
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIDE = 466
DARK = 90
EYES = (230, 630, 1160, 790)
# The nose and mouth, in the pictures, and how far down they are moved: right under the eyes they look cramped.
SNOUT, LOWER = (520, 735, 880, 1120), int(sys.argv[2]) if len(sys.argv) > 2 else 126


def glass(name):
    picture = Image.open(pathlib.Path(sys.argv[1]) / f'{name}.png').convert('RGBA')
    # His fur is all but black and the line round his chin and neck is dark grey. On this glass both are
    # quite black, dots that are switched off, and he has no outline.
    red, green, blue, alpha = picture.split()
    lit = ImageChops.lighter(ImageChops.lighter(red, green), blue).point(lambda v: 255 if v > DARK else 0)
    picture = Image.composite(picture, Image.new('RGBA', picture.size, '#000'), ImageChops.multiply(lit, alpha))
    snout = picture.crop(SNOUT)
    picture.paste('#000', SNOUT)
    picture.paste(snout, (SNOUT[0], SNOUT[1] + LOWER))
    if name == 'open':
        # Open, his eyes are two thick bars, and at this size their sides are to be straight.
        bars = picture.crop(EYES).convert('L').filter(ImageFilter.GaussianBlur(16)).point(lambda v: max(0, min(255, (v - 112) * 8)))
        picture.paste(Image.merge('RGBA', (bars, bars, bars, Image.new('L', bars.size, 255))), EYES)
    # The steps the drawing has in its edges, four dots high at this size, are evened out; its shape is not touched.
    picture = picture.filter(ImageFilter.MedianFilter(13)).resize((SIDE, SIDE), Image.LANCZOS)
    ground = Image.new('RGBA', picture.size, '#000')
    ground.alpha_composite(picture)
    flat = ground.convert('RGB').point(lambda v: 0 if v < 12 else v)
    disc = Image.new('L', (SIDE * 2, SIDE * 2))
    ImageDraw.Draw(disc).ellipse((0, 0, SIDE * 2 - 1, SIDE * 2 - 1), fill=255)
    return Image.composite(flat, Image.new('RGB', flat.size), disc.resize(flat.size, Image.LANCZOS))


def changed(one, other):
    return ImageChops.difference(one, other).convert('L').point(lambda v: 255 if v > 8 else 0).getbbox()


def webp(picture):
    out = io.BytesIO()
    picture.save(out, 'WEBP', quality=92, method=6)
    return out.getvalue()


opened, half, shut, yawning, yawn = (glass(n) for n in ('open', 'half', 'shut', 'yawn_half', 'yawn'))
if len(sys.argv) > 3:
    for name, picture in (('open', opened), ('yawn', yawn)):
        picture.save(f'{sys.argv[3]}{name}.png')
eyes, mouth = changed(opened, shut), changed(shut, yawn)
assert eyes[3] <= mouth[1], 'the eyes and the mouth share a line'
PARTS = [('face', opened, (0, 0, SIDE, SIDE)), ('eyes_open', opened, eyes), ('eyes_half', half, eyes), ('eyes_shut', shut, eyes),
         ('mouth_shut', opened, mouth), ('mouth_half', yawning, mouth), ('mouth_open', yawn, mouth)]
print('/* Moni, as the sheepcat terminal draws him: taken by tools/bake_moni.py, packed by tools/pack_moni.py. */\n#include "moni.h"\n')
total, table = 0, []
for name, picture, box in PARTS:
    data = webp(picture.crop(box))
    total += len(data)
    rows = '\n'.join('    ' + ''.join(f'{b},' for b in data[i:i + 32]) for i in range(0, len(data), 32))
    print(f'static const uint8_t {name}[] = {{\n{rows}\n}};')
    table.append(f'    {{{name}, sizeof {name}, {box[0]}, {box[1]}, {box[2] - box[0]}, {box[3] - box[1]}}},')
print('const foil_part_t foil_moni[MONI_PARTS] = {\n' + '\n'.join(table) + '\n};')
print(total, 'bytes, eyes', eyes, 'mouth', mouth, file=sys.stderr)
