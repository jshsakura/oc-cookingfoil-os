#!/usr/bin/env python3
"""Makes a console that the system reads from a file (core/core_file.h).

core_file.py <out.core> --chip esp32p4 --cc <gcc> [--kind engine|core] --names foil_engine_sms,foil_engine_gg
             [--flags "..."] <libraries and objects>...

It is linked twice, at two addresses. What differs is what holds an address, so nothing has to be known
about the chip's own ways of writing one. What it calls of the system goes through a table the system fills."""
import argparse, binascii, re, struct, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from pack_asset import packed  # noqa: E402

CHIPS = {"esp32p4": 18, "esp32s3": 9}
BASES = {"esp32p4": (0x48000000, 0x49230000), "esp32s3": (0x3C000000, 0x3D230000)}
# The S3 runs the same memory at another address than it reads it at, always this much further. Its code can only be
# read there in whole words, so what the code reads lies with the rest.
RUNS_AT = {"esp32p4": 0, "esp32s3": 0x06000000}
SCRIPT = """
ENTRY(foil_list)
SECTIONS {
  .code %(code)s : AT(%(base)s) { *(.literal .text .literal.* .text.*) . = ALIGN(16); }
  .image %(base)s + SIZEOF(.code) : AT(%(base)s + SIZEOF(.code)) {
    KEEP(*(.foil.list)) KEEP(*(.foil.slots)) . = ALIGN(16);
    *(.rodata .rodata.* .srodata .srodata.*) . = ALIGN(16);
    *(.data .data.* .sdata .sdata.* .got .got.*) . = ALIGN(16);
  }
  .bss (NOLOAD) : ALIGN(16) { *(.sbss .sbss.* .bss .bss.* COMMON) . = ALIGN(16); foil_end = .; }
  .begin : { *(.init_array .init_array.* .ctors .preinit_array .tdata .tdata.* .tbss .tbss.*) }
  /DISCARD/ : { *(.comment .note .note.* .eh_frame .eh_frame_hdr .riscv.attributes .xtensa.info .xt.* .gcc_except_table*) }
}
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--chip", required=True, choices=CHIPS)
    ap.add_argument("--cc", required=True)
    ap.add_argument("--kind", default="engine", choices=["engine", "core"])
    ap.add_argument("--names", required=True)
    ap.add_argument("--flags", default="")
    ap.add_argument("files", nargs="+")
    o = ap.parse_args()
    names, flags = o.names.split(","), o.flags.split()
    text = (HERE / "../core/core_host.h").read_text()
    host = int(re.search(r"#define FOIL_HOST (\d+)", text)[1])
    slots = re.findall(r"^ +X\((\w+)\)", text, re.M)
    tools = o.cc[: -len("gcc")]
    bases = BASES[o.chip]

    def run(*what):
        r = subprocess.run([str(x) for x in what], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"{Path(o.out).name}: {r.stderr[-3000:]}")
        return r.stdout

    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        asm = '.section .foil.list,"a"\n.globl foil_list\n.balign 4\nfoil_list:\n' + "".join(f".word {n}\n" for n in names)
        asm += f'.section .foil.slots,"aw"\n.balign 4\n.globl foil_slots\nfoil_slots: .fill {len(slots)}, 4, 0\n'
        for i, n in enumerate(slots):
            asm += f'.section .text.host.{n},"ax"\n.balign 4\n.globl {n}\n.type {n},@function\n'
            if o.chip == "esp32s3":  # a9 is where what is called puts its stack, so nobody keeps anything in it
                asm += f".literal .at_{n}, foil_slots+{4 * i}\n{n}: l32r a9, .at_{n}\n l32i a9, a9, 0\n jx a9\n"
            else:
                asm += f"{n}: lw t1, foil_slots+{4 * i}\n jr t1\n"
        (d / "host.S").write_text(asm)
        run(o.cc, *flags, "-c", d / "host.S", "-o", d / "host.o")
        images = []
        for i, base in enumerate(bases):
            (d / "core.ld").write_text(SCRIPT % {"base": hex(base), "code": hex(base + RUNS_AT[o.chip])})
            elf = d / f"{i}.elf"
            run(o.cc, *flags, "-nostdlib", "-nostartfiles", "-static", "-Wl,--gc-sections", "-Wl,--no-warn-rwx-segments",
                "-Wl,-T," + str(d / "core.ld"), d / "host.o", *o.files, "-lgcc", "-o", elf)
            run(tools + "objcopy", "-O", "binary", "-j", ".code", "-j", ".image", elf, d / "bin")
            images.append((d / "bin").read_bytes())
        at = {n: int(a, 16) for a, _, n in (x.split() for x in run(tools + "nm", d / "0.elf").splitlines() if len(x.split()) == 3)}
        sizes = run(tools + "size", "-A", d / "0.elf")
        begin = re.search(r"^\.begin\s+(\d+)", sizes, re.M)
        if begin and int(begin[1]):
            sys.exit(f"{o.out}: something wants to run before it is opened, or memory of its own thread")
        # What the system must know before it runs: read out of the finished image.
        one, two = images
        assert len(one) == len(two) and not len(one) % 4, "the two differ in length"
        # The program always begins at 64 KB, so only the upper half of an address changes, in data and code alike.
        delta = (bases[1] - bases[0]) >> 16
        fixes, image = [], bytearray(one)
        for p in range(0, len(one), 2):
            a, b = struct.unpack_from("<H", one, p)[0], struct.unpack_from("<H", two, p)[0]
            if a == b:
                continue
            if (b - a) & 0xFFFF != delta:
                near = max((v, n) for n, v in at.items() if v <= bases[0] + p)[1]
                sys.exit(f"{o.out}: the code at {p:#x}, in {near}, depends on where it lies: {a:#06x} {b:#06x}")
            struct.pack_into("<H", image, p, (a - (bases[0] >> 16)) & 0xFFFF)
            fixes.append(p)
        abouts = b""

        def word(p):
            return struct.unpack_from("<I", image, p)[0]

        def words(p):
            return bytes(image[p : image.index(0, p)])

        for i in range(len(names)):
            s = word(at["foil_list"] - bases[0] + 4 * i)
            if o.kind == "engine":  # foil_engine_t
                ident, label, ext, w, h, us = (word(s + 4 * k) for k in range(6))
                keys = struct.unpack_from("<H", image, s + 26)[0]
                if word(s + 28):
                    sys.exit("an engine that fits any glass cannot be a file yet")
            else:  # foil_core_t
                ident, label, ext = (word(s + 8 + 4 * k) for k in range(3))
                w, h, keys = struct.unpack_from("<3H", image, s + 20)
                us = word(s + 28)
            abouts += struct.pack("<8s24s32s4HI12x", words(ident), words(label), words(ext), w, h, keys, 0, us)
        room = at["foil_end"] - bases[0]
        steps = [b - a for a, b in zip([0, *fixes], fixes)]
        rest = bytes(image) + struct.pack(f"<{len(steps)}I", *steps)
        body = packed(rest)
        head = struct.pack("<8sHH9I2H", b"FOILCORE", 1, CHIPS[o.chip], host, len(image), room, len(fixes), len(slots),
                           at["foil_slots"] - bases[0], at["foil_list"] - bases[0], binascii.crc32(rest), len(body),
                           ("engine", "core").index(o.kind), len(names))
        assert len(head) == 52 and len(abouts) == 88 * len(names), (len(head), len(abouts))
        Path(o.out).write_bytes(head + abouts + body)
        print(f"{Path(o.out).name}: {len(head + abouts + body)} bytes; in memory {len(image)} + {room - len(image)} of zeros, {len(fixes)} addresses")


main()
