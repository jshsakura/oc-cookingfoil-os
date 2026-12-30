#!/usr/bin/env python3
"""Makes the icon of apps/monisaba/monimix:  art.py <chromium headless shell>"""
import sys
from pathlib import Path

from PIL import Image
from playwright.sync_api import sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "monipath/make"))
from art import INK, shot

APP = Path(__file__).resolve().parents[1]
with sync_playwright() as p:
    page = p.chromium.launch(executable_path=sys.argv[1]).new_page()
    moni = Image.open(APP.parent / "monipath/art/monibig.png").crop((0, 0, 174, 276))
    face = Image.new("RGBA", (256, 256), "#b58cff")
    cat = moni.resize((226, 358), Image.LANCZOS)
    face.paste(cat, (-20, 14), cat)
    tile = shot(page, f'<svg xmlns="http://www.w3.org/2000/svg" width="110" height="110"><rect x="5" y="5" width="100" height="100" rx="26" fill="#ffc93c" stroke="{INK}" stroke-width="7"/>'
                f'<text x="55" y="80" font-family="Pretendard,Noto Sans CJK KR,sans-serif" font-weight="800" font-size="68" text-anchor="middle" fill="{INK}">가</text></svg>', 110, 110)
    face.paste(tile, (138, 136), tile)
    face.resize(Image.open(APP.parent / "monipath/icon.webp").size, Image.LANCZOS).save(APP / "icon.webp", quality=90)
