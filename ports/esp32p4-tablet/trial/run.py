#!/usr/bin/env python3
"""Loads the trial into the tablet's memory and prints what it says: run.py PORT BIN [SECONDS]

Loading and listening share one connection, because opening the port restarts the board
into whatever its flash chip holds. Nothing is written to that chip.
"""
import sys
import time

from esptool.cmds import detect_chip, load_ram

esp = detect_chip(port=sys.argv[1], baud=115200)
esp.change_baud(460800)
load_ram(esp, sys.argv[2])
line = esp._port
line.baudrate = 115200
line.timeout = 0.2
said, until = b"", time.time() + float(sys.argv[3] if len(sys.argv) > 3 else 40)
while time.time() < until and b"TRIAL end" not in said:
    said += line.read(4096)
print("\n--- the board says")
print(said.replace(b"\0", b"").decode("utf-8", "replace"))
