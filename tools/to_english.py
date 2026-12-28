#!/usr/bin/env python3
"""Turns a tree whose phrases are written in Korean into one written in English.

usage: python3 tools/to_english.py [--table FILE]...

The pairs come from core/ui_words.c while it still holds the old {"한국어", "English"} table,
from every --table FILE with such lines (another branch's, say), and from core/ui_words.txt once
that exists. Only string literals are rewritten. It can be run again: what is English already
stays. Korean it has no words for is listed and left where it is, and the run fails.

It writes core/ui_words.txt and core/ui_words_packed.h. core/ui_words.c, the lookup, is written
by hand: a tree that still has the old one needs the new one brought over.
"""
import os
import re
import sys

import words

OLD = os.path.join(words.ROOT, "core", "ui_words.c")

# Korean that had no line at all and so showed as Korean in English too.
ADDED = {
    "허브에 연결하지 못했습니다. 주소와 네트워크를 확인해 주세요.": "Cannot reach the hub. Check its address and the network.",
    "허브가 이 기기를 거절했습니다. 허브에서 기기 상태를 확인해 주세요.": "The hub refused this device. Check its state on the hub.",
    "허브에 요청이 많습니다. 잠시 후 다시 시도해 주세요.": "The hub is busy. Try again in a moment.",
    "허브의 응답이 올바르지 않습니다. 주소를 확인해 주세요.": "The hub's answer is not right. Check the address.",
    "최저": "Low",
    "최고": "High",
}

# One English for two different Koreans, or an English that was wrong because a Korean phrase
# had two lines and only the first counted: what each Korean is in English from now on.
ENGLISH = {
    "불러오는 중": "Loading...",
    "알림 지우기": "Remove alert",
    "세기": "Tally",
    "조명": "Lamp",
    "손전등": "Flashlight",
    "시간 맞추기": "Sync time",
    "목록": "List",
    "목록 %d": "List %d",
    "새로 연결": "Pair anew",
    "계속하기": "Keep playing",
    "계속": "Resume",
    "초록": "Leaf",
    "분홍": "Rose",
    "끔": "No clock",
    "끄기": "Turn off",
    "다시 찾기": "Look again",
    "새로 고침": "Refresh",
    "다운로드 중": "Downloading",
    "받는 중": "Getting",
    "연결되었습니다": "Connected.",
    "연결하고 있습니다": "Connecting...",
    "상세": "Details",
    "정보": "Info",
    "듣기": "Listen",
    "추천 게임": "Top games",
}

# The same Korean meaning two things: the English it has in that one file.
IN_FILE = {
    ("ui_app_term.c", "연결"): "Connect",
    ("ui_app_calc.c", "기본"): "Basic",
    ("ui_play.c", "기본"): "Fit",
    ("ui_net.c", "주소 입력"): "Type address",
}

# Where the old table was wrong for every file: its first line won, this is the one meant.
FIRST = {"연결": "Network"}


def pairs_of_old(path):
    text = open(path, encoding="utf-8").read()
    return re.findall(r'\{"(%s)", "(%s)"\}' % (words.BODY, words.BODY), text)


def main():
    extra = [sys.argv[i + 1] for i, a in enumerate(sys.argv) if a == "--table"]
    english = {}
    old = [(ko, en) for path in [OLD] + extra if os.path.exists(path) for ko, en in pairs_of_old(path) if words.hangul(ko)]
    for ko, en in old:
        english.setdefault(ko, en)  # as ui_word() did: the first line of a key is the one that showed
    korean = {}
    table = os.path.join(words.ROOT, words.TABLE)
    if os.path.exists(table):
        for en, ko in words.table(table):
            korean[en] = ko
            english.setdefault(ko, en)
    english.update({**ADDED, **FIRST, **ENGLISH})

    def put(en, ko):
        if korean.setdefault(en, ko) != ko:
            clashes.add(f'"{en}": "{korean[en]}" and "{ko}"')

    clashes, unknown, changed = set(), [], 0
    for path, text in words.sources(words.CODE):
        name = os.path.basename(path)
        if path in words.TWO_LANGUAGES or path in (words.PACKED, os.path.join("core", "ui_words.c")):
            continue
        # Literals that stand next to each other are one string.
        runs = []
        for start, end, lit in words.literals(path, text):
            if runs and not text[runs[-1][1]:start].strip() and text[start] == '"':
                runs[-1][1] = end
                runs[-1][2] += lit
            else:
                runs.append([start, end, lit])
        out, at = [], 0
        for start, end, lit in runs:
            if not words.hangul(lit) or words.korean_only(name, lit):
                continue
            en = IN_FILE.get((name, lit), english.get(lit))
            if en is None:
                unknown.append(f'{path}:{text.count(chr(10), 0, start) + 1}: "{lit}"')
                continue
            put(en, lit)
            quote = text.index('"', start)
            out.append(text[at:quote] + f'"{en}"')
            at = end
            changed += 1
        if out:
            open(os.path.join(words.ROOT, path), "w", encoding="utf-8").write("".join(out) + text[at:])

    used = {lit for path, text in words.sources(words.CODE) if path not in (words.PACKED, os.path.join("core", "ui_words.c")) for _, _, lit in words.literals(path, text)}
    # A phrase of the old table that some file already says in English keeps its Korean.
    for ko, en in old:
        en = ENGLISH.get(ko, english.get(ko, en))
        if en in used and en not in korean:
            korean[en] = ko
    kept = [(en, ko) for en, ko in korean.items() if en in used]
    # In the old table's order, so that two branches' tables merge line by line.
    order = {}
    for i, (ko, _) in enumerate(old):
        order.setdefault(ko, i)
    if old:
        kept.sort(key=lambda p: order.get(p[1], len(old)))
    with open(table, "w", encoding="utf-8") as f:
        f.write('# The words on the glass: "English, as the code has it" "한국어". After a change: tools/words.py --pack\n')
        f.writelines(f'"{en}" "{ko}"\n' for en, ko in kept)
    with open(os.path.join(words.ROOT, words.PACKED), "w", encoding="utf-8") as f:
        f.write(words.header(kept))

    for line in sorted(clashes):
        print("one English for two Koreans, give one of them other words in ENGLISH:", line)
    for line in unknown:
        print("no words for", line)
    print(f"{changed} literals rewritten, {len(kept)} phrases in {words.TABLE}")
    sys.exit(1 if clashes or unknown else 0)


if __name__ == "__main__":
    main()
