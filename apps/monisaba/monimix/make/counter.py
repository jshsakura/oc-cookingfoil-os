#!/usr/bin/env python3
"""Cuts the places, the words, the pot and the train out of what apps/monisaba/paint.py drew:  counter.py <folder of the drawings>

  uv run --with pillow --with numpy --with scipy apps/monisaba/monimix/make/counter.py ...
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PIL import Image

from cut import few, fit, plain, things

SRC, OUT = Path(sys.argv[1]), Path(__file__).resolve().parents[1] / "art"
sheets = {n: things(Image.open(SRC / f"w{n}.png"), 6) for n in "abcdefg"}
# In the order of words.py: 나비 모자 사자 우유 포도 오리 기차 나무 하마 여우 치즈 피자 바나나 버스 거미 구두 소라 오이 파도 커피 라디오 토마토 가지 피아노
WORDS = "a1 a4 b0 b1 c0 d0 e0 e1 c1 c5 b3 e2 a5 e3 e4 e5 f0 f1 f2 f3 a3 f4 f5 g0".split()
small = Image.new("RGBA", (56 * len(WORDS), 56))
for i, w in enumerate(WORDS):
    one = sheets[w[0]][int(w[1])]
    few(fit(one, 226, 226), 60).save(OUT / f"w{i}.png")
    small.paste(fit(one, 54, 54), (56 * i + 1, 1))
few(small, 160).save(OUT / "small.png")
for name in ("lab", "station"):
    plain(Image.open(SRC / f"{name}-wide.png").convert("RGB").crop((0, 4, 1024, 604))).save(OUT / f"{name}w.png")
    plain(Image.open(SRC / f"{name}-tall.png").convert("RGB").crop((4, 0, 604, 1024))).save(OUT / f"{name}t.png")
few(fit(things(Image.open(SRC / "pot.png"), 1)[0], 440, 340), 60).save(OUT / "pot.png")
spoon, engine, wagon = things(Image.open(SRC / "train.png"), 3)
few(fit(engine, 206, 138, 1), 60).save(OUT / "engine.png")
few(fit(wagon, 138, 78, 1), 40).save(OUT / "wagon.png")
few(fit(spoon.transpose(Image.Transpose.FLIP_TOP_BOTTOM), 60, 230), 24).save(OUT / "spoon.png")
