#!/usr/bin/env python3
"""Packs a file the firmware carries, for rust/inkpress/src/lzma.rs: pack_asset.py <out folder> <file>...
Every <file> becomes <out folder>/<name>.lz: the property byte, the size as u32, raw LZMA1."""
import lzma, struct, sys
from pathlib import Path


def packed(data):
    best = None
    for lc, lp, pb in ((3, 0, 0), (4, 0, 0), (3, 0, 2), (0, 0, 0), (0, 2, 2), (1, 1, 1), (2, 0, 0)):
        how = [{"id": lzma.FILTER_LZMA1, "preset": 9 | lzma.PRESET_EXTREME, "lc": lc, "lp": lp, "pb": pb, "dict_size": 1 << 23}]
        body = lzma.compress(data, format=lzma.FORMAT_RAW, filters=how)
        assert lzma.decompress(body, format=lzma.FORMAT_RAW, filters=how) == data
        if best is None or len(body) < len(best) - 5:
            best = struct.pack("<BI", (pb * 5 + lp) * 9 + lc, len(data)) + body
    return best


if __name__ == "__main__":
    for name in sys.argv[2:]:
        data = Path(name).read_bytes()
        out = packed(data)
        Path(sys.argv[1], Path(name).name + ".lz").write_bytes(out)
        print(Path(name).name, len(data), "->", len(out))
