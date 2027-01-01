#!/usr/bin/env python3
"""Makes a .foil file from a folder:  uv run --with pillow tools/foil/build.py <folder> <out.foil>

The folder holds foil.json:
  sources   C or C++ files of the program
  optimize  -O2 when it is not there; -Oz where a small file matters more than speed (optional)
  flags     extra flags for the compiler (optional)
  letters   {name: {size, text (more letters to bake), only (just these), font, fine}}   every letter in the sources is baked
            fine: smooth edges, for system 0.2.49 and later; tight: takes so many hundredths of the size off each step
  pictures  {name: {file, cell: [w, h], count, colors}}          a sheet cut left to right, top to bottom
  parts     {before: folder}   the pictures and pieces of other folders with a foil.json, each as "before:name"; their letters are
            not taken, but the letters of this one hold what stands in their sources
  pieces    {name: file}   as they are: a wave (16 kHz mono IMA ADPCM), a .tpr.z, any data
Paths are from the folder. ~ works.
What the system and the hub read goes into the pack as app.json: api id kind category version name summary views shapes
refresh_sec permissions allowed_hosts config_schema. Nothing else of foil.json does.

A pack:     "FOILAPP1", u16 pieces, u16 0, then per piece char name[20], u32 at, u32 packed, u32 size.
            packed == size is stored as it is, else zlib. Little endian.
Letters:    "TFN1", u16 letters, u16 line height, per letter u32 code, u32 at, u8 w, u8 h, i8 x, i8 y,
            u8 step, 3 x 0; then the shapes, two bits a pixel from the low end.
Pictures:   "TPR2", u16 frames, w, h, colours, i16 foot x, y, u32 bytes; per colour u16 RGB565, u8 alpha, 0;
            per frame u32 at, u16 x, y, w, h; at `at` h x u16 length of each row, then the rows:
            00nnnnnn skip n+1 | 01nnnnnn colour: n+1 times | 1nnnnnnn colours: n+1 as they are.
"""
import json, re, struct, subprocess, sys, tempfile, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
FONT = HERE.parents[1] / "ui/assets/foil_bold.otf"


def path(folder, name):
    p = Path(name).expanduser()
    return p if p.is_absolute() else folder / p


def program(folder, spec):
    sources = [path(folder, s) for s in spec["sources"]]
    plus = any(s.suffix in (".cpp", ".cc") for s in sources)
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "app.wasm"
        line = ["uvx", "--from", "ziglang", "python-zig", "c++" if plus else "cc", "-target", "wasm32-wasi", "-mexec-model=reactor", spec.get("optimize", "-O2"), "-s",
                f"-I{HERE}", "-Wl,-z,stack-size=32768", "-Wall", *(["-fno-exceptions", "-fno-rtti"] if plus else []), *spec.get("flags", []),
                "-o", str(out), *map(str, sources)]
        subprocess.run(line, check=True, cwd=folder)
        return out.read_bytes()


def baked(spec, sources):
    if "only" in spec:
        return sorted(map(ord, set(spec["only"])))
    words = spec.get("text", "") + "".join("".join(re.findall(r'"((?:[^"\\]|\\.)*)"', s)) for s in sources)
    return sorted({ord(c) for c in words if ord(c) > 126} | set(range(32, 127)))


def letters(folder, spec, sources):
    from PIL import Image, ImageDraw, ImageFont
    if spec.get("fine"):
        return fine_letters(folder, spec, sources)
    font = ImageFont.truetype(str(path(folder, spec["font"]) if "font" in spec else FONT), spec["size"])
    codes = baked(spec, sources)
    up, down = font.getmetrics()
    table, shapes, at = b"", b"", 8 + 16 * len(codes)
    for code in codes:
        c = chr(code)
        x0, y0, x1, y1 = font.getbbox(c)
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        bits = bytearray((w * h + 3) // 4)
        if bits:
            im = Image.new("L", (w, h))
            ImageDraw.Draw(im).text((-x0, -y0), c, 255, font=font)
            for i, v in enumerate(im.tobytes()):
                bits[i >> 2] |= ((v + 42) // 85) << ((i & 3) * 2)
        table += struct.pack("<IIBBbbB3x", code, at, w, h, x0, y0, round(font.getlength(c)))
        shapes += bits
        at += len(bits)
    return struct.pack("<4sHH", b"TFN1", len(codes), up + down) + table + shapes


def fine_letters(folder, spec, sources):
    """Drawn eight times as large and brought down, so no stroke is pushed onto the dots, in sixteen steps of ink."""
    from PIL import Image, ImageDraw, ImageFont
    big, size = 8, spec["size"]
    font = ImageFont.truetype(str(path(folder, spec["font"]) if "font" in spec else FONT), size * big)
    codes = baked(spec, sources)
    table, shapes, at = b"", b"", 8 + 16 * len(codes)
    for code in codes:
        c = chr(code)
        x0, y0, x1, y1 = font.getbbox(c)
        x0, y0, x1, y1 = x0 // big, y0 // big, -(-x1 // big), -(-y1 // big)
        w, h = (x1 - x0, y1 - y0) if c.strip() else (0, 0)
        bits = bytearray((w * h + 1) // 2)
        if bits:
            im = Image.new("L", (w * big, h * big))
            ImageDraw.Draw(im).text((-x0 * big, -y0 * big), c, 255, font=font)
            for i, v in enumerate(im.resize((w, h), Image.BOX).tobytes()):
                bits[i >> 1] |= ((v + 8) // 17) << ((i & 1) * 4)
        step = round(font.getlength(c) / big - size * spec.get("tight", 0) / 100)
        table += struct.pack("<IIBBbbB3x", code, at, w, h, x0, y0, step)
        shapes += bits
        at += len(bits)
    return struct.pack("<4sHH", b"TFN2", len(codes), round(sum(font.getmetrics()) / big)) + table + shapes


def row(r):
    out, lit, i = bytearray(), bytearray(), 0
    def flush():
        while lit:
            out.append(127 + min(128, len(lit)))
            out.extend(lit[:128])
            del lit[:128]
    while i < len(r):
        j = i
        while j < len(r) and r[j] == r[i] and j - i < 64:
            j += 1
        if r[i] == 0:
            flush()
            if any(r[j:]):
                out.append(j - i - 1)
        elif j - i >= 3:
            flush()
            out += bytes((63 + j - i, r[i]))
        else:
            lit += r[i:j]
        i = j
    flush()
    return bytes(out)


def pictures(folder, spec):
    from PIL import Image
    im = Image.open(path(folder, spec["file"])).convert("RGBA")
    w, h = spec.get("cell", im.size)
    across = im.width // w
    count = spec.get("count", across * (im.height // h))
    strip = Image.new("RGBA", (w, h * count))
    for i in range(count):
        x, y = i % across * w, i // across * h
        strip.paste(im.crop((x, y, x + w, y + h)), (0, i * h))
    own = strip.getcolors(255)
    if own:
        # Few enough as they are: every colour stays what it was made.
        inks = sorted(k for _, k in own)
        at = {k: i for i, k in enumerate(inks)}
        seen = strip.tobytes()
        q = bytes(at[tuple(seen[i:i + 4])] for i in range(0, len(seen), 4))
    else:
        im = strip.quantize(spec.get("colors", 63), method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
        raw = im.getpalette("RGBA")
        inks = [tuple(raw[i:i + 4]) for i in range(0, len(raw), 4)]
        q = im.tobytes()
    clear = {i for i, k in enumerate(inks) if k[3] < 8}
    solid = [i for i in range(len(inks)) if i not in clear]
    swap = bytes(solid.index(i) + 1 if i in solid else 0 for i in range(len(inks))) + bytes(256 - len(inks))
    px = q.translate(swap)
    head = struct.pack("<HBB", 0, 0, 0) + b"".join(struct.pack("<HBB", inks[i][0] >> 3 << 11 | inks[i][1] >> 2 << 5 | inks[i][2] >> 3, inks[i][3], 0) for i in solid)
    at, table, body = 20 + len(head) + 12 * count, b"", b""
    for f in range(count):
        rows = [px[(f * h + y) * w:(f * h + y + 1) * w] for y in range(h)]
        ys = [y for y, r in enumerate(rows) if any(r)] or [0]
        y0, y1 = ys[0], ys[-1] + 1
        x0 = min((len(r) - len(r.lstrip(b"\0")) for r in rows[y0:y1] if any(r)), default=0)
        x1 = max((len(r.rstrip(b"\0")) for r in rows[y0:y1]), default=1) or 1
        packed = [row(r[x0:x1]) for r in rows[y0:y1]]
        b = struct.pack(f"<{len(packed)}H", *map(len, packed)) + b"".join(packed)
        b += bytes(-len(b) % 4)
        table += struct.pack("<I4H", at + len(body), x0, y0, x1 - x0, y1 - y0)
        body += b
    foot = spec.get("foot", [w // 2, h])
    return struct.pack("<4s4H2hI", b"TPR2", count, w, h, len(solid) + 1, *foot, at + len(body)) + head + table + body


ABOUT = ("api", "id", "kind", "category", "version", "name", "summary", "views", "shapes", "refresh_sec", "permissions", "allowed_hosts", "config_schema")
ABOUT_MAX = 16 * 1024
API = 5


def about(spec):
    """What of foil.json the system reads, or None for a game that says nothing."""
    said = {k: spec[k] for k in ABOUT if k in spec}
    if not said:
        return None
    if said.get("api", 1) not in range(1, API + 1):
        sys.exit(f"api {said['api']}: this builder knows up to {API}")
    if said.get("api", 1) < 2 and {"views", "shapes", "refresh_sec"} & said.keys():
        sys.exit('views, shapes and refresh_sec need "api": 2')
    if said.get("api", 1) < 3 and "net.stream" in said.get("permissions", []):
        sys.exit('net.stream needs "api": 3')
    if "category" in said and said["category"] not in ("learn", "pet", "explore", "media", "life"):
        sys.exit("category: only learn, pet, explore, media, life")
    for key, known in (("views", {"compact", "full"}), ("shapes", {"round", "rect"})):
        if not set(said.get(key, [])) <= known:
            sys.exit(f"{key}: only {', '.join(sorted(known))}")
    data = json.dumps(said, ensure_ascii=False, separators=(",", ":")).encode()
    if len(data) > ABOUT_MAX:
        sys.exit(f"app.json would be {len(data)} bytes; at most {ABOUT_MAX}")
    return data


def main(folder, out):
    folder = Path(folder).resolve()
    spec = json.loads((folder / "foil.json").read_text())
    sources = [path(folder, s).read_text() for s in spec["sources"]]
    parts = {k: (path(folder, p), json.loads((path(folder, p) / "foil.json").read_text())) for k, p in spec.get("parts", {}).items()}
    sources += [path(f, s).read_text() for f, p in parts.values() for s in p["sources"]]
    # First, where the system looks for it without reading through a large pack.
    pieces = {"app.json": data} if (data := about(spec)) else {}
    pieces["app.wasm"] = program(folder, spec)
    for name, s in spec.get("letters", {}).items():
        pieces[name] = letters(folder, s, sources)
    for before, (at, one) in {"": (folder, spec), **{f"{k}:": v for k, v in parts.items()}}.items():
        for name, s in one.get("pictures", {}).items():
            pieces[before + name] = pictures(at, s)
        for name, s in one.get("pieces", {}).items():
            if before and name == "icon":
                continue
            data = path(at, s).read_bytes()
            pieces[before + name] = zlib.decompress(data) if s.endswith(".z") else data
    if len(pieces) > 16384:
        sys.exit(f"{len(pieces)} pieces; the device takes at most 16384")
    at, table, body, there = 12 + 32 * len(pieces), b"", b"", {}
    for name, data in pieces.items():
        if len(name.encode()) > 19 or not data:
            sys.exit(f"{name}: an empty piece, or a name longer than 19 bytes")
        packed = zlib.compress(data, 9)
        # A recording is read as it plays, so it stays as it is; so does what does not shrink.
        if data[:4] == b"RIFF" or len(packed) >= len(data):
            packed = data
        elif len(data) > 2 << 20:
            sys.exit(f"{name}: {len(data)} bytes; the device unpacks at most 2 MB at once")
        # What is the same under two names lies in the pack once.
        if packed not in there:
            there[packed] = at + len(body)
            body += packed
        table += struct.pack("<20sIII", name.encode(), there[packed], len(packed), len(data))
        print(f"{name:20} {len(data):8} {len(packed):8}")
    Path(out).write_bytes(b"FOILAPP1" + struct.pack("<HH", len(pieces), 0) + table + body)
    print(f"{out}: {at + len(body)} bytes")


main(*sys.argv[1:])
