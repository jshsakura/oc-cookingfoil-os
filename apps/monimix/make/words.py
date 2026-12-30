"""The words of apps/monimix: every syllable is one of 14 consonants with one of 10 vowels, and nothing below."""
CONSONANTS, VOWELS = "ㄱㄴㄷㄹㅁㅂㅅㅇㅈㅊㅋㅌㅍㅎ", "ㅏㅑㅓㅕㅗㅛㅜㅠㅡㅣ"
LEAD, MIDDLE = (0, 2, 3, 5, 6, 7, 9, 11, 12, 14, 15, 16, 17, 18), (0, 2, 4, 6, 8, 12, 13, 17, 18, 20)
WORDS = dict(zip("나비 모자 사자 우유 포도 오리 기차 나무 하마 여우 치즈 피자 바나나 버스 거미 구두 소라 오이 파도 커피 라디오 토마토 가지 피아노".split(),
                 "🦋 🧢 🦁 🥛 🍇 🦆 🚂 🌳 🦛 🦊 🧀 🍕 🍌 🚌 🕷️ 👞 🐚 🥒 🌊 ☕ 📻 🍅 🍆 🎹".split(), strict=True))


def syllable(n):
    return chr(0xAC00 + LEAD[n // 10] * 588 + MIDDLE[n % 10] * 28)


ALL = [syllable(n) for n in range(140)]
if __name__ == "__main__":                                    # the table in main.c
    for w in WORDS:
        print("{%d, {%s}}," % (len(w), ", ".join(str(ALL.index(c)) for c in w)), end=" ")
