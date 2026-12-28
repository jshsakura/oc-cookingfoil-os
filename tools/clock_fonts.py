#!/usr/bin/env python3
"""The digits of the tablet's clocks in other typefaces, all in one file:
uv run --with fonttools python tools/clock_fonts.py <folder with the typefaces of Google Fonts> ui/assets/faces.bin
u32 how many; for each u32 where it begins and u32 its size; then the typefaces. Their licences: ui/assets/OFL-clocks.txt.
rust/tablet/src/locks.rs has their names in the same order."""
import io, struct, sys
from pathlib import Path

from fontTools import subset, ttLib
from fontTools.varLib import instancer

FACES = [("BebasNeue-Regular", {}), ("Orbitron", {"wght": 700}), ("Fredoka", {"wght": 600, "wdth": 100}), ("DMSerifDisplay-Regular", {}),
         ("Pacifico-Regular", {}), ("GochiHand-Regular", {}), ("Righteous-Regular", {}), ("Monoton-Regular", {}), ("PressStart2P-Regular", {})]
made = []
for name, at in FACES:
    font = ttLib.TTFont(Path(sys.argv[1]) / f"{name}.ttf")
    if at:
        font = instancer.instantiateVariableFont(font, at)
    options = subset.Options(hinting=False, layout_features=[], name_IDs=[], notdef_outline=False, glyph_names=False, drop_tables=["GPOS", "GSUB", "GDEF", "kern", "DSIG", "STAT", "gasp", "prep", "fpgm", "cvt "])
    cut = subset.Subsetter(options)
    cut.populate(text="0123456789:-")
    cut.subset(font)
    out = io.BytesIO()
    font.save(out)
    made.append(out.getvalue() + bytes(-len(out.getvalue()) % 4))
at, table = 4 + 8 * len(made), b""
for one in made:
    table += struct.pack("<II", at, len(one))
    at += len(one)
Path(sys.argv[2]).write_bytes(struct.pack("<I", len(made)) + table + b"".join(made))
print([len(m) for m in made], at)
