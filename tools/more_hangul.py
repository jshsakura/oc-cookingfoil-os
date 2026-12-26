#!/usr/bin/env python3
"""Makes the Hangul syllables the typeface lacks, out of the ones it has.

usage: uv run --with fonttools python tools/more_hangul.py <CookingFoilSans-Bold.otf> <NotoSansKR.ttf> ui/assets/foil_more.ttf

The typeface draws the 2,350 syllables of KS X 1001. While a word is being typed, the last
syllable passes through others (kho+p on the way to khopi), so those have to be drawable too.
Each missing one is put together from two parts cut out of its relatives: the initial and
the vowel as they stand above a final, and that final. The parts are glyphs of their own
and a syllable only names two of them, so nearly nine thousand cost a few hundred KB.
An open syllable it lacks comes whole from Noto Sans KR (OFL), which it was drawn from.
"""
import sys
from collections import defaultdict

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.pens.boundsPen import BoundsPen
from fontTools.ttLib import TTFont

src, noto, out = sys.argv[1:4]
font, spare = TTFont(src), TTFont(noto)
cmap, glyphs = font.getBestCmap(), font.getGlyphSet()
spare_map, spare_glyphs = spare.getBestCmap(), spare.getGlyphSet(location={"wght": 700})
SCALE = font["head"].unitsPerEm / spare["head"].unitsPerEm
UPRIGHT, FLAT = {0, 1, 2, 3, 4, 5, 6, 7, 20}, {8, 12, 13, 17, 18}  # vowels beside, below; the rest do both


def kind(v):
    return 0 if v in UPRIGHT else 1 if v in FLAT else 2


def contours(code):
    pen = DecomposingRecordingPen(glyphs if code in cmap else spare_glyphs)
    if code in cmap:
        glyphs[cmap[code]].draw(pen)
    else:
        spare_glyphs[spare_map[code]].draw(TransformPen(pen, (SCALE, 0, 0, SCALE, 0, 0)))
    parts, now = [], []
    for op in pen.value:
        now.append(op)
        if op[0] in ("closePath", "endPath"):
            parts.append(now)
            now = []
    return parts


def box(ops):
    pen = BoundsPen(None)
    for name, args in ops:
        getattr(pen, name)(*args)
    return pen.bounds


def split(code):
    """(above, below) at the clear gap nearest to where a final begins, or None."""
    parts = [(box(c), c) for c in contours(code)]
    low, high = min(b[1] for b, _ in parts), max(b[3] for b, _ in parts)
    want, best = low + (high - low) * 0.40, None
    for cut in {b[3] for b, _ in parts}:
        under = [p for p in parts if p[0][3] <= cut]
        over = [p for p in parts if p[0][3] > cut]
        if not over or min(p[0][1] for p in over) < cut - 2:
            continue
        if best is None or abs(cut - want) < abs(best[0] - want):
            best = (cut, over, under)
    if not best or abs(best[0] - want) > (high - low) * 0.17:
        return None
    return [c for _, c in best[1]], [c for _, c in best[2]]


have = {c for c in range(0xAC00, 0xD7A4) if c in cmap}
above, below = defaultdict(dict), defaultdict(dict)
for code in have:
    s = code - 0xAC00
    lead, vowel, tail = s // 588, s // 28 % 21, s % 28
    if tail and (cutup := split(code)):
        above[lead, vowel][tail] = cutup[0]
        below[tail][lead, vowel] = cutup[1]

made, order, cmap_out, width = {}, [".notdef"], {}, {}
made[".notdef"] = TTGlyphPen(None).glyph()
advance = font["hmtx"][cmap[0xAC00]][0]
# How tall a final stands: a top is best borrowed from a syllable whose final is as tall.
HEIGHT = {t: sum(max(box(c)[3] for c in p) for p in below[t].values()) / len(below[t]) for t in below}


def part(name, ops_list, squeeze=None, turn=True):
    if name in made:
        return name
    tt = TTGlyphPen(None)
    pen = Cu2QuPen(tt, 1.5, reverse_direction=turn)
    for ops in ops_list:
        for op, args in ops:
            if squeeze:
                args = [(x, squeeze[0] + (y - squeeze[1]) * squeeze[2]) for x, y in args]
            getattr(pen, op)(*args)
    made[name] = tt.glyph()
    order.append(name)
    return name


for code in range(0xAC00, 0xD7A4):
    if code in have:
        continue
    s = code - 0xAC00
    lead, vowel, tail = s // 588, s // 28 % 21, s % 28
    whole = 0xAC00 + (lead * 21 + vowel) * 28
    if not tail:
        cmap_out[code] = part(f"s{lead}_{vowel}_open", contours(code), turn=False)
        continue
    donors = below[tail]
    under = min(donors, key=lambda d: (kind(d[1]) != kind(vowel), d[1] != vowel, d[0] != lead, d))
    foot = part(f"b{tail}_{under[0]}_{under[1]}", donors[under])
    if above[lead, vowel]:
        near = min(above[lead, vowel], key=lambda t: (abs(HEIGHT.get(t, 0) - HEIGHT[tail]), t))
        top = part(f"a{lead}_{vowel}_{near}", above[lead, vowel][near])
    else:
        ops = contours(whole)
        low, high = min(box(c)[1] for c in ops), max(box(c)[3] for c in ops)
        floor = HEIGHT[tail] + 40
        top = part(f"s{lead}_{vowel}", ops, (floor, low, (high - floor) / (high - low)), turn=whole in have)
    pen = TTGlyphPen(dict.fromkeys(made))
    pen.addComponent(top, (1, 0, 0, 1, 0, 0))
    pen.addComponent(foot, (1, 0, 0, 1, 0, 0))
    name = f"u{code:04X}"
    made[name] = pen.glyph()
    order.append(name)
    cmap_out[code] = name

fb = FontBuilder(font["head"].unitsPerEm, isTTF=True)
fb.setupGlyphOrder(order)
fb.setupCharacterMap(cmap_out)
fb.setupGlyf(made)
fb.setupHorizontalMetrics({g: (advance, 0) for g in order})
fb.setupHorizontalHeader(ascent=font["hhea"].ascent, descent=font["hhea"].descent)
fb.setupOS2()
fb.setupPost(keepGlyphNames=False)
fb.font["hhea"].lineGap = font["hhea"].lineGap
# The left side bearings were left at 0 above; stb_truetype places by the outline, so they only have to be true.
for g in order:
    glyph = fb.font["glyf"][g]
    fb.font["hmtx"][g] = (advance, getattr(glyph, "xMin", 0) or 0)
fb.save(out)
print(f"{len(cmap_out)} syllables from {len(order) - 1 - len(cmap_out)} parts")
