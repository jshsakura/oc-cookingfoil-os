"""Fails when a Korean phrase in core/ or rust/tablet/ has no translation, or one changes its %-fields.

usage: python3 tools/words.py   (from anywhere)
"""
import glob
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
TABLE = os.path.join(ROOT, "core", "ui_words.c")
# Written for one language only: the date is put together per language in the code, and a language names itself.
OWN = {'"%d월 %d일 %s요일"', '"%d년 %d월"', '"한국어"'}
LITERAL = re.compile(r'"(?:[^"\\]|\\.)*"')


def hangul(s):
    return any("가" <= c <= "힣" for c in s)


pairs = dict(re.findall(r'\{("(?:[^"\\]|\\.)*"), ("(?:[^"\\]|\\.)*")\}', open(TABLE, encoding="utf-8").read()))
bad = 0
for path in sorted(glob.glob(os.path.join(ROOT, "core", "*.c")) + glob.glob(os.path.join(ROOT, "rust", "tablet", "src", "*.rs"))):
    if path.endswith("ui_words.c"):
        continue
    for n, line in enumerate(open(path, encoding="utf-8"), 1):
        code = line.split("/*")[0].split("//")[0]
        if path.endswith(".rs") and "mod tests" in code:  # its own tests, to the end of the file
            break
        if path.endswith(".rs") and "as_bytes()" in code:
            continue
        for lit in LITERAL.findall(code):
            if hangul(lit) and lit not in pairs and lit not in OWN:
                print(f"{os.path.relpath(path, ROOT)}:{n}: no translation for {lit}")
                bad += 1
for ko, en in pairs.items():
    if re.findall(r"%[sd]", ko) != re.findall(r"%[sd]", en):
        print(f"core/ui_words.c: %-fields differ in {ko}")
        bad += 1
    if hangul(en):
        print(f"core/ui_words.c: {ko} is not translated")
        bad += 1
print(f"{len(pairs)} phrases, {bad} problems")
sys.exit(1 if bad else 0)
