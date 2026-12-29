#!/usr/bin/env python3
"""What each version brought: ports/web/notes.json, the one place it is written.

    tools/notes.py                                   checks the list, and that the version in core/app.h is in it
    tools/notes.py --manifest <file> round|tablet    the same check, then puts that device's versions into the
                                                     "changes" of a firmware's manifest on the hub

A version: {"version", "date", "on": round|tablet|both, "title", "ko": [...], "en": [...]}. A line is a text, or
{"on", "text"} for what only one of two devices got. "en" is what a device set to English shows; from 0.2.43 on it has to be there.
"""
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEVICES = ("round", "tablet", "both")
MOST, BYTES = 12, 690  # what core/changes.c keeps: so many versions, and so much of the words of each


def number(version):
    return tuple(map(int, version.split(".")))


def problems(notes, now):
    seen = [n.get("version", "") for n in notes]
    if not all(re.fullmatch(r"\d+\.\d+\.\d+", v) for v in seen):
        return ["a version is not three numbers"]
    out = []
    if now not in seen:
        out.append(f"{now} of core/app.h has no notes: add it at the top of ports/web/notes.json")
    if seen != sorted(set(seen), key=number, reverse=True):
        out.append("the versions do not go from the newest to the oldest, each once")
    for n in notes:
        v = n["version"]
        if n.get("on") not in DEVICES or not n.get("title") or not re.fullmatch(r"\d{4}-\d\d-\d\d", n.get("date", "")):
            out.append(f"{v}: on, title or date is missing")
        for lang in ("ko", "en"):
            lines = n.get(lang, [])
            if not lines and (lang == "ko" or number(v) >= (0, 2, 43)):
                out.append(f"{v}: nothing in {lang}")
            if any(not isinstance(t, str) and (t.get("on") not in DEVICES or not t.get("text")) for t in lines):
                out.append(f"{v}: a line in {lang} without its device or text")
            elif any(len(words(lines, d).encode()) > BYTES for d in DEVICES[:2]):
                out.append(f"{v}: more in {lang} than a device keeps")
    return out


def words(lines, device):
    return "\n".join(t if isinstance(t, str) else t["text"] for t in lines if isinstance(t, str) or t["on"] in (device, "both"))


def changes(notes, device):
    out = []
    for n in notes:
        said = {lang: words(n.get(lang, []), device) for lang in ("ko", "en")}
        if n["on"] in (device, "both") and all(said.values()):
            out.append({"version": n["version"], **said})
    return out[:MOST]


def main():
    notes = json.loads((ROOT / "ports/web/notes.json").read_text())
    now = re.search(r'define FOIL_VERSION "([^"]+)"', (ROOT / "core/app.h").read_text())[1]
    wrong = problems(notes, now)
    if wrong:
        sys.exit("\n".join(wrong))
    if len(sys.argv) == 1:
        return print(f"{len(notes)} versions, the newest {notes[0]['version']}")
    if len(sys.argv) != 4 or sys.argv[1] != "--manifest" or sys.argv[3] not in DEVICES[:2]:
        sys.exit(__doc__)
    path = pathlib.Path(sys.argv[2])
    manifest = json.loads(path.read_text())
    manifest["changes"] = changes(notes, sys.argv[3])
    path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
    print(f"{path}: {len(manifest['changes'])} versions")


if __name__ == "__main__":
    main()
