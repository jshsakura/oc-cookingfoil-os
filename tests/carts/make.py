#!/usr/bin/env python3
"""Writes the stripes.* cartridges here: our own, for the engines that had no small free one.

Each shows stripes in two colours that move and change with every frame, and with the buttons.
There is no assembler to install; the machine code is written out below.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))


class Code(bytearray):
    """Machine code with labels: branch(opcode, name) takes a signed byte counted from its end."""

    def __init__(self, at=0):
        super().__init__()
        self.at, self.names, self.branches = at, {}, []

    def do(self, *parts):
        for p in parts:
            self.extend(bytes.fromhex(p) if isinstance(p, str) else p)

    def here(self, name):
        self.names[name] = len(self)

    def branch(self, opcode, name):
        self.do(opcode, b"\0")
        self.branches.append((len(self), name))

    def address(self, name):
        return self.at + self.names[name]

    def done(self):
        for end, name in self.branches:
            self[end - 1] = (self.names[name] - end) & 0xFF
        return bytes(self)


def write(name, data):
    with open(os.path.join(HERE, name), "wb") as f:
        f.write(data)


def snes():
    c = Code(0x8000)
    c.do("78 18 FB C2 10 E2 20")  # sei; native mode; 16-bit X, 8-bit A
    c.do("A9 8F 8D 00 21")  # screen off
    c.do("9C 05 21 9C 07 21 A9 01 8D 0B 21 A9 80 8D 15 21")  # mode 0, map at 0, tiles at 1000
    c.do("A2 00 00 8E 16 21 A0 00 04")
    c.here("map")
    c.do("8A 29 01 8D 18 21 9C 19 21 E8 88")  # tile 0, 1, 0, 1 ...
    c.branch("D0", "map")
    c.do("A2 08 10 8E 16 21 A0 08 00")
    c.here("tile")
    c.do("A9 FF 8D 18 21 9C 19 21 88")
    c.branch("D0", "tile")
    c.do("64 10 A9 01 8D 2C 21 A9 0F 8D 00 21 A9 81 8D 00 42")  # screen, NMI and pads on
    c.here("frame")
    c.do("CB E6 10 9C 21 21 A5 10 8D 22 21 AD 19 42 29 7F 8D 22 21")  # colour 0: count, buttons
    c.do("A9 FF 8D 22 21 A9 7F 8D 22 21 A5 10 8D 0D 21 9C 0D 21")  # colour 1: white; scroll
    c.branch("80", "frame")
    c.here("nmi")
    c.do("40")
    rom = bytearray(0x8000)
    code = c.done()
    rom[: len(code)] = code
    nmi = c.address("nmi").to_bytes(2, "little")
    rom[0x7FC0:0x7FD5] = b"STRIPES".ljust(21)
    rom[0x7FD5:0x7FDC] = bytes([0x20, 0, 5, 0, 1, 0, 0])
    for vector in range(0x7FE4, 0x8000, 2):
        rom[vector : vector + 2] = nmi
    rom[0x7FFC:0x7FFE] = b"\x00\x80"
    rom[0x7FDC:0x7FE0] = b"\xff\xff\0\0"
    total = sum(rom) & 0xFFFF
    rom[0x7FDC:0x7FE0] = (total ^ 0xFFFF).to_bytes(2, "little") + total.to_bytes(2, "little")
    write("stripes.sfc", rom)


def sega8():
    c = Code()
    c.do("F3 31 F0 DF 21 80 00 01 BF 14 ED B3")  # registers from 0080 to the picture chip
    c.do("3E 20 D3 BF 3E 40 D3 BF 06 08")
    c.here("tile")
    c.do("3E FF D3 BE AF D3 BE 00 D3 BE 00 D3 BE")
    c.branch("10", "tile")
    c.do("AF D3 BF 3E 78 D3 BF 11 80 03")
    c.here("map")
    c.do("7B E6 01 D3 BE AF D3 BE 1B 7A B3")
    c.branch("20", "map")
    c.do("3E C0 D3 BF 3E 81 D3 BF 0E 00")
    c.here("frame")
    c.do("DB BF E6 80")
    c.branch("28", "frame")
    c.do("0C 79 D3 BF 3E 88 D3 BF AF D3 BF 3E C0 D3 BF")  # scroll; then colours
    c.do("DB DC A9 D3 BE 3E FF D3 BE 00 D3 BE 00 D3 BE")  # colour 0: count and buttons; 1: white
    c.branch("18", "frame")
    rom = bytearray(0x8000)
    code = c.done()
    assert len(code) <= 0x80
    rom[: len(code)] = code
    values = [0x04, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB, 0x00, 0x00, 0x00]
    rom[0x80:0x94] = bytes(b for r, v in enumerate(values) for b in (v, 0x80 | r))
    rom[0x7FF0:0x7FF8] = b"TMR SEGA"
    for name, region in (("stripes.sms", 0x4C), ("stripes.gg", 0x7C)):
        rom[0x7FFF] = region
        write(name, rom)


def pce():
    c = Code(0xE000)
    c.do("78 D4 D8 A2 FF 9A A9 FF 53 01 A9 F8 53 02 9C 01 0C A9 05 8D 02 14")  # the chips at 0000, memory at 2000
    for register, value in ((5, 0), (9, 0), (7, 0), (8, 0), (10, 0x0202), (11, 0x031F), (12, 0x0F02), (13, 0x00DF), (14, 3), (0, 0x1000)):
        c.do(bytes((0x03, register, 0x13, value & 0xFF, 0x23, value >> 8)))
    c.do("03 02 A2 08")
    c.here("tile")
    c.do("13 FF 23 00 CA")
    c.branch("D0", "tile")
    c.do("A2 18")
    c.here("rest")
    c.do("13 00 23 00 CA")
    c.branch("D0", "rest")
    c.do("03 00 13 00 23 00 03 02 A2 00 A0 04")
    c.here("map")
    c.do("8A 29 01 8D 02 00 A9 01 8D 03 00 CA")  # tile 100, 101, 100 ...
    c.branch("D0", "map")
    c.do("88")
    c.branch("D0", "map")
    c.do("9C 00 08 A9 FF 8D 01 08 9C 04 08 A2 20")  # a saw on the first voice
    c.here("wave")
    c.do("8A 8D 06 08 CA")
    c.branch("D0", "wave")
    c.do("9C 02 08 A9 02 8D 03 08 A9 FF 8D 05 08 A9 9F 8D 04 08")
    c.do("64 10 03 05 13 88 23 00 58")
    c.here("wait")
    c.do("A5 10 C5 11")
    c.branch("F0", "wait")
    c.do("85 11 03 07 8D 02 00 23 00 9C 02 04 9C 03 04")  # scroll by the count of frames
    c.do("A9 03 8D 00 10 9C 00 10 AD 00 10 45 11 8D 04 04 9C 05 04 A9 FF 8D 04 04 A9 01 8D 05 04")
    c.branch("80", "wait")
    c.here("frame")
    c.do("48 AD 00 00 E6 10 68 40")
    rom = bytearray(b"\xFF" * 0x2000)
    code = c.done()
    rom[: len(code)] = code
    frame, start = c.address("frame"), 0xE000
    rom[0x1FF6:] = b"".join(a.to_bytes(2, "little") for a in (frame, frame, frame, frame, start))
    write("stripes.pce", rom)


if __name__ == "__main__":
    snes()
    sega8()
    pce()
