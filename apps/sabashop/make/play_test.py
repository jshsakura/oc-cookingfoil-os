#!/usr/bin/env python3
"""The shop played by itself for some days:  play_test.py <player> <folder for pictures> lying|standing [pictures of play] [every]

Fails when the program stops, when a day does not end, or when something is drawn where the engine was not told."""
import struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from pilot import run

code, said, data, count = run(Path(__file__).resolve().parents[1], sys.argv[1:])
magic, days, coins = struct.unpack("<3i", data[:12]) if len(data) >= 24 else (0, 0, 0)
presents = list(data[12:24])
print("days", days, "guests", coins, "presents", presents)
sys.exit(code or days < count // 6000 or not days * 5 <= coins <= days * 5 + 5 or sum(presents) != days or "no throw" in said)
