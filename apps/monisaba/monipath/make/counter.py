#!/usr/bin/env python3
"""Cuts the places, the words and the fish of the letter road out of what apps/monisaba/paint.py drew:  counter.py <folder of the drawings>

  uv run --with pillow --with numpy --with scipy apps/monisaba/monipath/make/counter.py ...
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PIL import Image

from cut import few, fit, plain, things

SRC, OUT = Path(sys.argv[1]), Path(__file__).resolve().parents[1] / "art"
sheets = {n: things(Image.open(SRC / f"w{n}.png"), c) for n, c in (("a", 6), ("b", 6), ("c", 6), ("d", 6), ("h", 2))}
# In the order of the letters: 가방 나비 다람쥐 라디오 모자 바나나 사자 우유 자동차 치즈 코끼리 토끼 포도 하마 아이스크림 야구공 어묵 여우 오리 요요 우산 유니콘 음악 이빨
WORDS = "a0 a1 a2 a3 a4 a5 b0 b1 b2 b3 b4 b5 c0 c1 h0 c3 h1 c5 d0 d1 d2 d3 d4 d5".split()
for i, w in enumerate(WORDS):
    one = sheets[w[0]][int(w[1])]
    few(fit(one, 226, 226), 60).save(OUT / f"w{i}.png")
    few(fit(one, 380, 380), 60).save(OUT / f"x{i}.png")
for name in ("meadow", "river", "road", "stage"):
    plain(Image.open(SRC / f"{name}-wide.png").convert("RGB").crop((0, 4, 1024, 604))).save(OUT / f"{name}w.png")
    plain(Image.open(SRC / f"{name}-tall.png").convert("RGB").crop((4, 0, 604, 1024))).save(OUT / f"{name}t.png")
fish = things(Image.open(SRC / "fish.png"), 1)[0]
few(fit(fish, 48, 48), 40).save(OUT / "fish.png")
few(fit(fish, 108, 96), 60).save(OUT / "bigfish.png")
