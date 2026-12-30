#!/usr/bin/env python3
"""All words put together by themselves:  play_test.py <player> <folder for pictures> lying|standing [pictures of play] [every]

Fails when the program stops, when a word does not end, or when something is drawn where the engine was not told."""
import struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from pilot import run

code, said, data, count = run(Path(__file__).resolve().parents[1], sys.argv[1:])
magic, words, syllables = struct.unpack("<3i", data[:12]) if len(data) >= 36 else (0, 0, 0)
stickers = list(data[12:36])
print("words", words, "syllables", syllables, "stickers", stickers)
sys.exit(code or words < count // 2000 or sum(stickers) != words or syllables < words * 2 - words // 4 or (words >= 24 and not all(stickers)))
