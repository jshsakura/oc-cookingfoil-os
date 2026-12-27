#!/usr/bin/env python3
"""Gathers the outlines of every letter outside Korean and English, for `inkpress outlines`:
  uv run --with fonttools python tools/world_font.py <out> <font>[:number]...
A letter comes from the first font that has it. Points lie on a grid of GRID steps to the em,
finer than any size it is drawn at.
  out: u32 letters, then per letter u32 code, u16 advance, u16 contours, then per contour
       i16 x, y where it begins and u16 pieces, and per piece u8 1 (line) or 3 (curve) and as
       many points of i16 x, y. Little endian."""
import struct, sys
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont

GRID = 1000
BLOCKS = [(0x149, 0x149), (0x180, 0x24F), (0x2B0, 0x2FF), (0x300, 0x36F), (0x370, 0x3FF), (0x400, 0x52F), (0x1E00, 0x1EFF), (0x2000, 0x27BF),
          (0x2900, 0x297F), (0x2B00, 0x2BFF), (0x3000, 0x312F), (0x3190, 0x33FF), (0x4E00, 0x9FFF), (0xF900, 0xFAFF), (0xFE30, 0xFE4F),
          (0xFF00, 0xFFEF)]


class Points(BasePen):
    def __init__(self, glyphs, scale):
        super().__init__(glyphs)
        self.scale, self.contours = scale, []

    def at(self, p):
        return round(p[0] * self.scale), round(p[1] * self.scale)

    def _moveTo(self, p):
        self.contours.append([self.at(p), []])

    def _lineTo(self, p):
        self.contours[-1][1].append([self.at(p)])

    def _curveToOne(self, a, b, c):
        self.contours[-1][1].append([self.at(a), self.at(b), self.at(c)])


def tidy(start, pieces):
    """Drops what the grid made nothing of, and the line back to the start, which goes without saying."""
    out, now = [], start
    for p in pieces:
        if all(q == now for q in p):
            continue
        a = now
        if len(p) == 3 and (cross(a, p[0], p[2]) == 0 and cross(a, p[1], p[2]) == 0):
            p = [p[2]]
            if p[0] == now:
                continue
        # Two lines the same way are one.
        if len(p) == 1 and out and len(out[-1]) == 1:
            before = out[-2][-1] if len(out) > 1 else start
            v, w = (now[0] - before[0], now[1] - before[1]), (p[0][0] - now[0], p[0][1] - now[1])
            if v[0] * w[1] == v[1] * w[0] and v[0] * w[0] + v[1] * w[1] > 0:
                out[-1] = p
                now = p[0]
                continue
        out.append(p)
        now = p[-1]
    if out and len(out[-1]) == 1 and out[-1][0] == start:
        out.pop()
    return out


def cross(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def main():
    fonts = []
    for name in sys.argv[2:]:
        path, _, number = name.partition(":")
        fonts.append(TTFont(path, fontNumber=int(number or 0), lazy=True))
    maps = [f.getBestCmap() for f in fonts]
    sets = [f.getGlyphSet() for f in fonts]
    records, counts = [], [0] * len(fonts)
    for first, last in BLOCKS:
        for code in range(first, last + 1):
            k = next((i for i, m in enumerate(maps) if code in m), None)
            if k is None:
                continue
            glyph, scale = maps[k][code], GRID / fonts[k]["head"].unitsPerEm
            pen = Points(sets[k], scale)
            sets[k][glyph].draw(pen)
            contours = [(s, tidy(s, p)) for s, p in pen.contours]
            contours = [(s, p) for s, p in contours if len(p) > 1 or (p and len(p[0]) == 3)]
            data = struct.pack("<IHH", code, round(sets[k][glyph].width * scale), len(contours))
            for s, pieces in contours:
                data += struct.pack("<hhH", *s, len(pieces))
                for p in pieces:
                    data += struct.pack("<B", len(p)) + b"".join(struct.pack("<hh", *q) for q in p)
            records.append(data)
            counts[k] += 1
    with open(sys.argv[1], "wb") as f:
        f.write(struct.pack("<I", len(records)) + b"".join(records))
    print(len(records), "letters", counts, sum(map(len, records)), "bytes")


main()
