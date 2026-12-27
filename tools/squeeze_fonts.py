#!/usr/bin/env python3
"""Packs the shapes in fonts written by lv_font_conv (4 bits, not compressed), in place:
  squeeze_fonts.py <inkpress> <font.c>...
The array becomes u32 bytes in all, u32 model size, the model, the shapes; core/ink.c draws them."""
import re, struct, subprocess, sys, tempfile
from pathlib import Path


def squeeze(tool, name):
    text = Path(name).read_text()
    if "foil_ink_bitmap" in text:
        return print(name, "is packed already")
    start = text.index("glyph_bitmap[] = {") + len("glyph_bitmap[] = {")
    end = text.index("};", start)
    bits = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]+)", re.sub(r"/\*.*?\*/", "", text[start:end])))
    glyph = re.compile(r"\.bitmap_index = (\d+)(, \.adv_w = \d+, \.box_w = (\d+), \.box_h = (\d+))")
    glyphs = [(int(m[1]), int(m[3]), int(m[4])) for m in glyph.finditer(text)]
    raw = struct.pack("<I", len(glyphs))
    for at, w, h in glyphs:
        raw += struct.pack("<HH", w, h) + bytes(bits[at + (i >> 1)] >> (0 if i & 1 else 4) & 15 for i in range(w * h))
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "in").write_bytes(raw)
        subprocess.run([tool, f"{tmp}/in", f"{tmp}/out"], check=True)
        packed = (Path(tmp) / "out").read_bytes()
    size, = struct.unpack_from("<I", packed)
    at = struct.unpack_from(f"<{len(glyphs) + 1}I", packed, 4 + size)
    first = 8 + size
    data = struct.pack("<II", first + at[-1], size) + packed[4:4 + size] + packed[-at[-1]:]
    assert len(data) == first + at[-1] < 1 << 20
    rows = "".join("\n    " + "".join(f"{b}," for b in data[i:i + 32]) for i in range(0, len(data), 32))
    places = iter(at)
    text = text[:start] + rows + "\n" + glyph.sub(lambda m: f".bitmap_index = {first + next(places)}{m[2]}", text[end:])
    text = text.replace(".get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,", ".get_glyph_bitmap = foil_ink_bitmap,")
    text = text.replace("/*-----------------\n *    BITMAPS", "#include \"../../core/ink.h\"\n\n/*-----------------\n *    BITMAPS", 1)
    Path(name).write_text(text)
    print(name, len(bits), "->", len(data))


for font in sys.argv[2:]:
    squeeze(sys.argv[1], font)
