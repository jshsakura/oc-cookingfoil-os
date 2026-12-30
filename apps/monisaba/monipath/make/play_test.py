#!/usr/bin/env python3
"""The letter road walked by itself:  play_test.py <player> <folder for pictures> lying|standing [pictures of play] [every]

Fails when the program stops, or when too few letters come to their end."""
import struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from pilot import run

code, said, data, count = run(Path(__file__).resolve().parents[1], sys.argv[1:])
magic, fish, last = struct.unpack("<3i", data[:12]) if len(data) >= 36 else (0, 0, 0)
walked = list(data[12:36])
print("fish", fish, "letters", sum(v > 0 for v in walked), walked)
sys.exit(code or sum(v > 0 for v in walked) < min(24, count // 1000) or not sum(walked) <= fish <= sum(walked) + 1)
