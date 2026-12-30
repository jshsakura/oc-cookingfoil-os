#!/usr/bin/env python3
"""Puts what the three games kept when they were apps of their own into the record of the one app:
join_records.py <monipath.foil.disk> <monimix.foil.disk> <sabashop.foil.disk> <monisaba.foil.disk>"""
import struct, sys
from pathlib import Path

out = struct.pack("<i", 0x4D534131)
for file, magic, size in zip(sys.argv[1:4], (0x4D4F4E31, 0x4D495831, 0x53484F31), (36, 36, 24)):
    data = Path(file).read_bytes()
    if len(data) != size or struct.unpack("<i", data[:4])[0] != magic:
        sys.exit(f"{file}: not the record that was expected")
    out += struct.pack("<i", size) + data.ljust(64, b"\0")
Path(sys.argv[4]).write_bytes(out)
