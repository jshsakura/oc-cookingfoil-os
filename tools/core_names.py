#!/usr/bin/env python3
"""Gives what a core shows the linker a prefix of its own.

    core_names.py <prefix> <header> <object>...          objects built with an empty header
    core_names.py --rest <prefix> <header> <object>...   objects built with the header just made

Writes a header that renames them for the linker only, which is then included before every file of
the core and of its engine. The source keeps its names. The compiler passes over what is defined
without having been declared before; --rest adds plain macros for those. C++ names that are not
extern "C" are left alone and listed.
"""
import re
import subprocess
import sys

args = sys.argv[1:]
rest = args[0] == "--rest"
prefix, header, objects = args[rest], args[rest + 1], args[rest + 2:]
names = set()
for line in subprocess.run(["nm", "-g", "--defined-only", *objects], capture_output=True, text=True, check=True).stdout.splitlines():
    part = line.split()
    if len(part) == 3 and part[1] in "TDBRCGSVW":
        names.add(part[2])
plain = sorted(n for n in names if re.fullmatch(r"[A-Za-z_]\w*", n) and not n.startswith(("_Z", "foil_", prefix)))
other = sorted(n for n in names if n.startswith("_Z"))
with open(header, "a" if rest else "w") as f:
    if rest:
        if plain:
            f.write("/* Defined without a declaration. */\n")
        f.writelines(f"#define {n} {prefix}{n}\n" for n in plain)
    else:
        f.write("/* Made by tools/core_names.py: this core's own names, so that no two cores share one. */\n#pragma once\n")
        f.writelines(f"#pragma redefine_extname {n} {prefix}{n}\n" for n in plain)
print(len(plain), "names;", "C++ names left alone:", " ".join(other))
