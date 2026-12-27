#!/usr/bin/env python3
"""Leaves only what draws letters in a typeface, no pairs, names or features: bare_font.py <in.otf> <out.otf>"""
import sys
from fontTools import subset
from fontTools.ttLib import TTFont

font = TTFont(sys.argv[1])
how = subset.Options(layout_features=[], name_IDs=[], glyph_names=False, notdef_outline=True)
how.drop_tables += ["GPOS", "GSUB", "GDEF", "name", "BASE", "VORG"]
cut = subset.Subsetter(how)
cut.populate(unicodes=list(font.getBestCmap()))
cut.subset(font)
font.save(sys.argv[2])
