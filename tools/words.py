"""Checks the words on the glass, and packs their Korean for the firmware.

usage: python3 tools/words.py          fails when something is amiss (from anywhere)
       python3 tools/words.py --pack   writes core/ui_words_packed.h from core/ui_words.txt, then checks

The code is written in English. core/ui_words.txt has the Korean, a pair a line:
"English" "한국어", each written as the C literal it is in the code. It fails when
  - a phrase handed to the interface has no Korean,
  - a line of the table is used nowhere (the English in the code was changed without it),
  - a Korean literal is left in the code,
  - the %-fields of a pair differ, or an English phrase has two lines,
  - core/ui_words_packed.h does not hold what the table says.
"""
import glob
import os
import re
import sys
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
TABLE = os.path.join("core", "ui_words.txt")
PACKED = os.path.join("core", "ui_words_packed.h")
BODY = r'(?:[^"\\\n]|\\.)*'
# A comment, a character or a string: whichever starts first, so that none is read inside another.
TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|\'(?:\\[^\n\']+|[^\\\'\n])\'|c?"' + BODY + '"', re.S)
# Korean that stays in the code: it is written for that language only.
KOREAN_ONLY = {
    None: {"%d월 %d일 %s요일", "%d년 %d월", "한국어"},  # the date is put together per language, and a language names itself
    "locks.rs": {" 분", " 시", "구", "낮", "네", "다섯", "두", "밤", "사", "삼", "새벽", "세", "십", "아침", "아홉", "여덟", "여섯", "열", "열두", "열한", "오", "육", "이", "일", "일곱", "저녁", "정각", "칠", "팔", "한"},  # the time as it is said
    "widgets.rs": {"일 ", "월 ", "일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"},  # the Korean date in full
}
# Said only by the cores of third_party/private, which is not in this repository.
ELSEWHERE = {"The chip in this cartridge cannot be run yet"}
# Pages that carry both languages side by side.
TWO_LANGUAGES = {os.path.join("ports", "esp32s3-round", "main", "net.c")}
# What takes a phrase for the glass. Literals among their arguments need Korean.
C_TAKES = ("ui_word ui_text ui_line ui_words ui_head ui_list ui_button ui_button_in ui_quiet_button ui_link ui_row ui_row_switch ui_row_level "
           "ui_row_mark ui_section ui_app_empty ui_fail ui_keys_begin ui_keys_begin_long ui_keys_begin_latin ui_lens ui_chip ui_wifi_screen "
           "ui_tab_server ui_tab_version foil_engine_fail fail say hub_fails finish empty title waiting done blue_offer small_button "
           "field lens ftp_note").split()
# Calls inside those whose literals are not phrases.
C_OWN = {"strcmp", "strncmp", "strcasecmp", "strstr", "strchr", "strlen", "foil_asset", "sizeof"}
# Said the same in every language.
SAME = {"English", "WASM-4", "HA", "Home Assistant", "cookingfoil", "CookingFoil", "CookingFoil OS", "Open-Meteo", "AM", "PM", "USB", "FTP", "SSH", "RSS", "abc", "EN", "km/h", "kHz", "MP3", "exFAT", "FAT32", "hiphop"}


def hangul(s):
    return any("가" <= c <= "힣" or "ㄱ" <= c <= "ㆎ" for c in s)


def korean_only(name, text):
    """Korean that the code keeps: the lists above, and the letters of the keyboard."""
    letters = [c for c in text if ord(c) > 127]
    return text in KOREAN_ONLY[None] or text in KOREAN_ONLY.get(name, ()) or (bool(letters) and all("ㄱ" <= c <= "ㆎ" for c in letters))


def sources(patterns):
    for pattern in patterns:
        for path in sorted(glob.glob(os.path.join(ROOT, pattern))):
            yield os.path.relpath(path, ROOT), open(path, encoding="utf-8").read()


CODE = ("core/*.[ch]", "core/engines/*.[ch]", "third_party/private/*.c", "rust/tablet/src/*.rs", "rust/inkpress/src/*.rs", "ports/*/main/*.[ch]", "ports/host/*.[ch]", "ports/web/*.c", "ports/*.[ch]")


def own_tests(path, text):
    """Where a Rust file's own tests begin."""
    at = text.find("\nmod tests {") if path.endswith(".rs") else -1
    return len(text) if at < 0 else at


def literals(path, text):
    """Every string literal of a source file, outside comments: (start, end, what is between the quotes)."""
    end = own_tests(path, text)
    for m in TOKEN.finditer(text):
        t = m.group()
        if m.start() >= end:
            return
        if t.endswith('"') and t[0] in 'c"':
            yield m.start(), m.end(), t[t.index('"') + 1:-1]


def table(path=None):
    """The pairs of core/ui_words.txt, in its order."""
    out = []
    for n, line in enumerate(open(path or os.path.join(ROOT, TABLE), encoding="utf-8"), 1):
        if not line.strip() or line.startswith("#"):
            continue
        m = re.fullmatch(f'"({BODY})" "({BODY})"\n?', line)
        if not m:
            raise SystemExit(f"{TABLE}:{n}: not a pair")
        out.append((m.group(1), m.group(2)))
    return out


def unescaped(s):
    """The bytes a C literal stands for."""
    return s.encode().decode("unicode_escape").encode("latin-1")


def blob(pairs):
    """What the firmware unpacks: English, NUL, Korean, NUL, ..., in the order of the English bytes."""
    return b"".join(e + b"\0" + k + b"\0" for e, k in sorted((unescaped(e), unescaped(k)) for e, k in pairs))


def header(pairs):
    data = blob(pairs)
    packed = zlib.compress(data, 9)
    rows = "".join("    " + " ".join(f"0x{b:02x}," for b in packed[i:i + 20]) + "\n" for i in range(0, len(packed), 20))
    return ("/* Made by tools/words.py --pack from core/ui_words.txt. */\n#pragma once\n\n#include <stdint.h>\n\n"
            f"#define WORDS_COUNT {len(pairs)}\n#define WORDS_SIZE {len(data)}\n\n"
            f"static const uint8_t WORDS_PACKED[{len(packed)}] = {{\n{rows}}};\n")


def held(path):
    text = open(path, encoding="utf-8").read()
    packed = bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2}),", text))
    sizes = dict(re.findall(r"#define (WORDS_\w+) (\d+)", text))
    return zlib.decompress(packed), sizes


def handed_over(path, text):
    """The literals a C file gives to the interface, with their line."""
    clean = TOKEN.sub(lambda m: m.group() if m.group()[0] in "\"c'" else re.sub(r"[^\n]", " ", m.group()), text)
    stack, word = [], ""
    for m in re.finditer(r'"' + BODY + r'"|\'(?:\\.|[^\\\'])+\'|[A-Za-z_]\w*|\S', clean):
        t = m.group()
        if t == "(":
            stack.append(True if word in C_TAKES else False if word in C_OWN or word.endswith("printf") and word else (stack[-1] if stack else False))
        elif t == ")" and stack:
            stack.pop()
        elif t[0] == '"' and stack and stack[-1]:
            yield clean.count("\n", 0, m.start()) + 1, t[1:-1]
        word = t if t[0].isalpha() or t[0] == "_" else ""


def phrase(s):
    """Whether it reads as words: two letters together once the %-fields and escapes are out."""
    return s not in SAME and re.search(r"[A-Za-z]{2}", re.sub(r"%[-+ 0-9.*l]*[a-zA-Z%]|\\x[0-9a-fA-F]{2}|\\.", " ", s)) is not None


def check():
    problems = []
    pairs = table()
    known = {e for e, _ in pairs}
    seen = set()
    for en, ko in pairs:
        if en in seen:
            problems.append(f'{TABLE}: two lines for "{en}"')
        seen.add(en)
        if re.findall(r"%[sd]", en) != re.findall(r"%[sd]", ko):
            problems.append(f'{TABLE}: %-fields differ in "{en}"')
        if hangul(en) or not hangul(ko):
            problems.append(f'{TABLE}: "{en}" "{ko}" is not English then Korean')
    used = set()
    for path, text in sources(CODE):
        name = os.path.basename(path)
        for start, _, lit in literals(path, text):
            used.add(lit)
            line = text.count("\n", 0, start) + 1
            if hangul(lit) and not korean_only(name, lit) and path not in TWO_LANGUAGES and path != PACKED:
                problems.append(f'{path}:{line}: Korean in the code: "{lit}"')
            # On the tablet's side a c"..." is what the glass shows.
            if path.startswith("rust/tablet/") and text[start] == "c" and phrase(lit) and lit not in known and not re.fullmatch(r"a\.\w+|[a-z0-9]+", lit):
                problems.append(f'{path}:{line}: no Korean for "{lit}"')
        if path.endswith(".c") and (path.startswith(("core/", "third_party/private/"))):
            for line, lit in handed_over(path, text):
                if phrase(lit) and lit not in known and not korean_only(name, lit):
                    problems.append(f'{path}:{line}: no Korean for "{lit}"')
    for en, _ in pairs:
        if en not in used | ELSEWHERE:
            problems.append(f'{TABLE}: "{en}" is used nowhere')
    want = blob(pairs)
    try:
        data, sizes = held(os.path.join(ROOT, PACKED))
        if data != want or sizes != {"WORDS_COUNT": str(len(pairs)), "WORDS_SIZE": str(len(want))}:
            problems.append(f"{PACKED} is not what {TABLE} says: run tools/words.py --pack")
    except (OSError, zlib.error):
        problems.append(f"{PACKED} is missing or broken: run tools/words.py --pack")
    for p in problems:
        print(p)
    print(f"{len(pairs)} phrases, {len(want)} bytes, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    if "--pack" in sys.argv[1:]:
        with open(os.path.join(ROOT, PACKED), "w", encoding="utf-8") as f:
            f.write(header(table()))
    sys.exit(check())
