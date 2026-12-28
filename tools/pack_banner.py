#!/usr/bin/env python3
"""Packs the banner of the tablet's home into ui/assets/banner.c: Moni, the boxes of him that change when he
blinks and speaks, and what he says in his own hand. All of it WebP.

  pack_banner.py <Moni's hand, a font file> > ui/assets/banner.c

The font belongs to somebody else and is not in this repository, so only pictures of these lines are.
Needs Pillow, fonttools and brotli.
"""
import io
import pathlib
import sys

from fontTools.ttLib import TTFont
from PIL import Image, ImageChops, ImageDraw, ImageFont

SIDE, WIDE = 460, 394
HERE = pathlib.Path(__file__).resolve().parent.parent
# The order is that of banner.h. Large ones greet, the others tell something.
GREETS = ['아직 안 주무십니까?', '좋은 아침입니다', '좋은 오후입니다', '좋은 저녁입니다', '오늘도 수고하셨습니다', '반갑습니다']
LINES = ['할 일이 남아 있습니다. 오늘 안에 끝내시겠습니까?', '앱 스토어에 새 게임이 들어왔습니다.', '밖이 춥습니다. 따뜻하게 입으십시오.',
         '비가 올 수 있습니다. 우산을 챙기십시오.', '많이 덥습니다. 물을 자주 드십시오.', '궁금한 것은 오른쪽 아래에서 물어보시면 됩니다.',
         '화면을 길게 누르면 위젯을 옮길 수 있습니다.', '인터넷이 없어도 앱과 음악은 그대로 쓸 수 있습니다.']


def webp(picture, **how):
    out = io.BytesIO()
    picture.save(out, 'WEBP', method=6, **how)
    return out.getvalue()


def moni(name):
    return Image.open(HERE / f'ports/web/tablet/moni-{name}.webp').convert('RGBA').resize((SIDE, SIDE), Image.LANCZOS)


def differs(one, other, top, foot):
    """Only between these rows: the rest of him moves by less than one sees, from one picture to the next."""
    change = ImageChops.difference(one.convert('RGB'), other.convert('RGB')).convert('L').point(lambda v: 255 if v > 60 else 0)
    box = change.crop((0, top, SIDE, foot)).getbbox()
    return (box[0] - 3, box[1] + top - 3, box[2] + 3, box[3] + top + 3)


def wrapped(words, font):
    rows = ['']
    for word in words.split():
        longer = f'{rows[-1]} {word}'.strip()
        if font.getlength(longer) <= WIDE:
            rows[-1] = longer
        else:
            rows.append(word)
    return rows


def written(words, font, pitch):
    rows = wrapped(words, font)
    picture = Image.new('L', (WIDE, pitch * len(rows) + 10))
    for i, row in enumerate(rows):
        ImageDraw.Draw(picture).text((0, i * pitch), row, font=font, fill=255)
    return picture.crop((0, 0, WIDE, picture.getbbox()[3]))


def main():
    face = TTFont(sys.argv[1])
    face.flavor = None
    plain = io.BytesIO()
    face.save(plain)
    hand = lambda size: ImageFont.truetype(io.BytesIO(plain.getvalue()), size)
    is_open, shut, talk = moni('open'), moni('shut'), moni('talk')
    eyes, mouth = differs(is_open, shut, 225, 275), differs(is_open, talk, 275, 320)
    parts = [(is_open, (0, 0)), (shut.crop(eyes), eyes[:2]), (talk.crop(mouth), mouth[:2])]
    parts = [(webp(p, quality=88), at, p.size) for p, at in parts]
    # White on black: how bright a dot is, is how much ink there is.
    said = [written(w, hand(41), 44) for w in GREETS] + [written(w, hand(25), 30) for w in LINES]
    parts += [(webp(p.convert('RGB'), lossless=True), (0, 0), p.size) for p in said]
    print('/* Made by tools/pack_banner.py. */\n#include "banner.h"\n')
    for i, (data, _, _) in enumerate(parts):
        rows = '\n'.join('    ' + ''.join(f'{b},' for b in data[k:k + 32]) for k in range(0, len(data), 32))
        print(f'static const uint8_t part_{i}[] = {{\n{rows}\n}};')
    print('const foil_part_t foil_banner_parts[BANNER_PARTS] = {')
    for i, (_, at, size) in enumerate(parts):
        print(f'    {{part_{i}, sizeof part_{i}, {at[0]}, {at[1]}, {size[0]}, {size[1]}}},')
    print('};')
    print(sum(len(p[0]) for p in parts), 'bytes', len(parts), 'parts; eyes', eyes, 'mouth', mouth, file=sys.stderr)


main()
