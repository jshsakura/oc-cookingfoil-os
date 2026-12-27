#!/usr/bin/env python3
"""Sends games to a board over its cable:  put.py <port> <file>...   Needs pyserial."""
import sys, time, zlib
from pathlib import Path
import serial

line = serial.Serial(sys.argv[1], 115200, timeout=6)
for name in map(Path, sys.argv[2:]):
    data = name.read_bytes()
    line.reset_input_buffer()
    line.write(f"put {len(data)} {zlib.crc32(data):x} {name.name}\n".encode())
    began, sent = time.time(), 0
    while True:
        said = line.readline().decode(errors="replace").strip()
        if not said:
            sys.exit(f"{name.name}: the board stopped answering at {sent}")
        if said == "PUT done":
            break
        if said.startswith("PUT ") and not said[4:].isdigit():
            sys.exit(f"{name.name}: {said[4:]}")
        if said.startswith("PUT "):
            sent = int(said[4:])
            line.write(data[sent:sent + 512])
    print(f"{name.name}: {len(data)} bytes in {time.time() - began:.1f} s")
