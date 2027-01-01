"""Package a locally built editor with the matching binary program digest."""
import hashlib
import io
import json
from pathlib import Path
import struct
import sys
import zipfile
import zlib


def piece(data, name):
    assert data[:8] == b"FOILAPP1"
    for i in range(struct.unpack_from("<H", data, 8)[0]):
        key, pos, packed, size = struct.unpack_from("<20sIII", data, 12 + 32*i)
        if key.rstrip(b"\x00") == name:
            blob = data[pos:pos+packed]
            blob = blob if packed == size else zlib.decompress(blob)
            if len(blob) != size:
                raise ValueError("truncated piece")
            return blob
    raise ValueError("missing piece")


data = Path(sys.argv[1]).read_bytes()
if json.loads(piece(data, b"app.json"))["id"] != "pad-profiles":
    raise ValueError("expected Pad Profiles")
program = piece(data, b"app.wasm")
out = io.BytesIO()
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as package:
    package.writestr("cookingfoil/games/PadProfiles.foil", data)
    package.writestr("cookingfoil/config/pad-manager.sha", hashlib.sha256(program).digest())
Path(sys.argv[2]).write_bytes(out.getvalue())
