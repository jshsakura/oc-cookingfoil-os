#!/usr/bin/env python3
"""The whole app plays by itself, one game after the other:  play_test.py <player> <folder for pictures> lying|standing [pictures of play] [every]

Fails when it stops, or when a game was not played to some end, or when something is drawn where the engine was not told."""
import struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pilot import run

code, said, data, count = run(Path(__file__).resolve().parents[1], sys.argv[1:])
at, done = 4, []
for game in range(3) if len(data) >= 208 else ():
    size, magic, first, second = struct.unpack("<4i", data[at:at + 16])
    done.append((first, second))
    at += 68
print("letters, words, days:", done)
sys.exit(code or len(done) < 3 or (count >= 6500 and not all(d[0] for d in done)))
