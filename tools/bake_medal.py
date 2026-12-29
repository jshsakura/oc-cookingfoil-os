#!/usr/bin/env python3
"""Draws the lid of a silver watch for the lock screen and packs it:  uv run --with resvg-py --with pillow tools/bake_medal.py [look.png]
The round glass is the lid itself. Between the ends of the laurel there is room for the time."""
import io, math, os, sys
import resvg_py
from PIL import Image

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../ui/assets")
INK = "#23252b"


def heart(x, y, turn, s):
    return (f'<path transform="translate({x:.1f} {y:.1f}) rotate({turn:.1f}) scale({s})" d="M0,46 C-14,22 -42,8 -42,-18 C-42,-44 -10,-46 0,-22 C10,-46 42,-44 42,-18 C42,8 14,22 0,46 Z" '
            f'fill="url(#leaf)" stroke="{INK}" stroke-width="6"/>')


def rod(d, wide=21):
    return f'<path d="{d}" fill="none" stroke="{INK}" stroke-width="{wide + 9}" stroke-linejoin="round" stroke-linecap="round"/><path d="{d}" fill="none" stroke="url(#rod)" stroke-width="{wide}" stroke-linejoin="round" stroke-linecap="round"/>'


BODY = ("M585,182 Q640,222 692,390 Q694,440 645,520 Q640,575 700,620 Q745,690 690,745 Q600,802 460,795 Q370,770 370,690 Q375,590 425,540 Q470,500 500,440 "
        "Q512,408 512,392 Q470,408 432,408 Q418,396 425,380 Q470,366 498,350 Q508,315 480,305 Q440,316 395,348 Q380,330 363,307 Q360,288 428,245 Q406,215 412,170 L468,212 Q530,180 585,182 Z")
TAIL = "M600,625 Q700,605 762,650 Q832,712 806,802 Q770,922 650,916 Q586,908 576,874 Q640,886 690,858 Q738,822 720,772 Q700,732 630,742 Z"
WING = "M718,266 L780,266 Q798,214 822,206 Q884,262 902,420 Q906,562 800,622 Q746,638 684,618 Q676,600 716,588 Q800,560 816,500 Q822,392 740,302 Q722,286 718,266 Z"
ARM = "M572,458 Q500,500 432,480 Q380,440 332,437 Q312,404 252,400 Q248,414 286,438 Q240,448 230,482 L264,478 Q244,506 262,528 Q282,496 332,481 Q380,500 424,540 Q504,548 568,482 Z"
LEG = "M410,556 Q352,572 326,604 Q290,584 256,592 Q250,606 286,626 Q250,634 243,658 L276,653 Q278,690 296,700 Q332,680 342,636 Q366,618 384,630 Z"


def lid():
    leaves = ""
    for side in (-1, 1):
        for i in range(8):
            a = 47 + i * 9.6  # degrees up from the foot
            x, y = 545 + side * math.sin(math.radians(a)) * 436, 548 + math.cos(math.radians(a)) * 436
            leaves += heart(x, y, side * (90 - a), .70 + i * .03)
    spikes = "".join(f'<path d="{d}" fill="#5b616b" stroke="{INK}" stroke-width="7" stroke-linejoin="round"/>' for d in
                     ("M590,186 L630,170 L626,222 Z", "M622,224 L660,220 L650,268 Z", "M644,268 L692,268 L670,314 Z", "M664,314 L710,320 L686,362 Z"))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="466" height="466" viewBox="6 6 1078 1078"><defs>
<radialGradient id="plate" cx=".34" cy=".26" r=".86"><stop offset="0" stop-color="#f4f7fa"/><stop offset=".34" stop-color="#ccd2d8"/><stop offset=".68" stop-color="#868d97"/><stop offset="1" stop-color="#434954"/></radialGradient>
<linearGradient id="rim" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#eef1f4"/><stop offset=".45" stop-color="#a9b0b8"/><stop offset=".75" stop-color="#7a818b"/><stop offset="1" stop-color="#b9c0c7"/></linearGradient>
<linearGradient id="skin" x1="0" y1="0" x2="1" y2=".7"><stop offset="0" stop-color="#eef1f4"/><stop offset=".55" stop-color="#c3c9d0"/><stop offset="1" stop-color="#8b929c"/></linearGradient>
<linearGradient id="leaf" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#dfe3e8"/><stop offset="1" stop-color="#8f969f"/></linearGradient>
<linearGradient id="rod" gradientUnits="userSpaceOnUse" x1="150" y1="100" x2="900" y2="950"><stop offset="0" stop-color="#fafcfd"/><stop offset="1" stop-color="#a2a9b2"/></linearGradient>
<clipPath id="b"><path d="{BODY}"/></clipPath><clipPath id="t"><path d="{TAIL}"/></clipPath><clipPath id="w"><path d="{WING}"/></clipPath></defs>
<circle cx="545" cy="545" r="537" fill="{INK}"/><circle cx="545" cy="545" r="530" fill="url(#rim)"/><circle cx="545" cy="545" r="488" fill="{INK}"/><circle cx="545" cy="547" r="481" fill="url(#plate)"/>
<path d="M88,520 A460,460 0 0 1 500,92" fill="none" stroke="#fff" stroke-opacity=".5" stroke-width="16" stroke-linecap="round"/>
{leaves}<g transform="translate(87.2 5.2) scale(.84)">
<g transform="translate(12 14)" opacity=".28"><path d="{WING} {TAIL} {BODY} {ARM} {LEG}" fill="#14161c"/></g>
{rod("M470,240 L522,122 Q540,92 560,122 L760,552 L545,940 L312,548 L412,366")}
{rod("M785,372 L640,372")}{rod("M902,520 L918,574 L806,702")}
<path d="{WING}" fill="url(#skin)" stroke="{INK}" stroke-width="9" stroke-linejoin="round"/><g clip-path="url(#w)"><path d="M822,190 Q905,300 912,440 Q900,570 780,640 L700,640 Q840,560 850,470 Q856,340 790,250 Z" fill="#6b727d" opacity=".75"/></g>
<path d="{TAIL}" fill="url(#skin)" stroke="{INK}" stroke-width="9" stroke-linejoin="round"/><g clip-path="url(#t)"><path d="M700,600 Q850,660 830,810 Q780,930 640,930 L600,905 Q740,910 770,800 Q790,700 690,640 Z" fill="#6b727d" opacity=".75"/></g>
{spikes}<path d="{LEG}" fill="url(#skin)" stroke="{INK}" stroke-width="9" stroke-linejoin="round"/>
<path d="{BODY}" fill="url(#skin)" stroke="{INK}" stroke-width="10" stroke-linejoin="round"/>
<g clip-path="url(#b)"><path d="M590,175 Q560,250 640,400 Q640,440 588,520 Q572,590 632,640 Q670,700 600,760 L760,800 L760,400 Z" fill="#6b727d" opacity=".78"/><path d="M365,690 Q372,590 420,545 L470,540 Q398,610 398,700 Q400,765 480,800 L365,800 Z" fill="#7d848e" opacity=".6"/></g>
<path d="M424,352 Q450,330 482,322 Q492,336 484,350 Q450,362 424,372 Z" fill="#5a616b"/>
<path d="{ARM}" fill="url(#skin)" stroke="{INK}" stroke-width="9" stroke-linejoin="round"/>
<circle cx="468" cy="258" r="13" fill="#f6f8fa" stroke="{INK}" stroke-width="7"/>
{rod("M446,374 L282,368 L172,555 L300,736 L712,739")}{rod("M690,402 L760,552 L664,726")}
</g></svg>'''


def raster(svg):
    return Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=svg)))).convert("RGBA")


def packed(im, quality):
    b = io.BytesIO(); im.convert("RGB").save(b, "WEBP", quality=quality, method=6); return b.getvalue()


def rows(name, data):
    return f"static const uint8_t {name}[] = {{\n" + "\n".join("    " + ",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)) + "\n};\n"


l = raster(lid())
flat = Image.new("RGBA", l.size, INK)
flat.alpha_composite(l)
if len(sys.argv) > 1:
    flat.convert("RGB").save(sys.argv[1])
b = packed(flat, 88)
with open(os.path.join(OUT, "medal.c"), "w") as f:
    f.write("/* The lid of a silver watch, drawn and packed by tools/bake_medal.py. */\n#include \"medal.h\"\n\n" + rows("lid", b) + "\nconst uint8_t *const foil_medal = lid;\nconst size_t foil_medal_size = sizeof lid;\n")
with open(os.path.join(OUT, "medal.h"), "w") as f:
    f.write("/* The lid of a silver watch: WebP, 466 dots square. Written by tools/bake_medal.py. */\n#pragma once\n\n#include <stddef.h>\n#include <stdint.h>\n\nextern const uint8_t *const foil_medal;\nextern const size_t foil_medal_size;\n")
print("lid", len(b), "bytes")
