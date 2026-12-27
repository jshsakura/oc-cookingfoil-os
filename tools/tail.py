#!/usr/bin/env python3
"""Puts the fonts and icons behind a firmware image: tail.py <image.bin> <file>...
The program is copied to memory when it starts and these need not be, so they lie behind the end
of the image, in the same partition and the same file. Doing it again replaces what was there.
At the next 4 KB: "FOILTAIL", u32 files, u32 size of it all; per file 24 bytes of name, u32 where
it begins (from the F), u32 size; then the files, each on 16 bytes. ports/idf/foil/assets_idf.c reads it."""
import struct, sys
from pathlib import Path


def image_end(d):
    """The header says how many pieces follow; then a checksum to 16 bytes, and a hash of 32."""
    assert d[0] == 0xE9, "not a firmware image"
    at = 24
    for _ in range(d[1]):
        at += 8 + struct.unpack_from("<I", d, at + 4)[0]
    at = (at // 16 + 1) * 16
    return at + 32 * d[23]


image, files = Path(sys.argv[1]), [Path(p) for p in sys.argv[2:]]
data = image.read_bytes()
data = data[:image_end(data)]
data += b"\xff" * (-len(data) % 4096)
at = 16 + 32 * len(files)
table, body = b"", b""
for f in files:
    one = f.read_bytes()
    table += struct.pack("<24sII", f.name.encode(), at + len(body), len(one))
    body += one + bytes(-len(one) % 16)
image.write_bytes(data + struct.pack("<8sII", b"FOILTAIL", len(files), at + len(body)) + table + body)
print(f"{image.name}: {len(data)} + {at + len(body)} behind it")
