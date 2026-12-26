/*
 * Types through the Hangul composer the way a finger would and compares the line after
 * every step. Build and run on a PC:
 *
 *   cc -Wall -Wextra -Icore tests/hangul_test.c core/hangul.c -o hangul_test && ./hangul_test
 */
#include <stdio.h>
#include <string.h>

#include "hangul.h"

static int checks, failures;

static void same(const char *what, const char *got, const char *want)
{
    checks++;
    if (strcmp(got, want) == 0) return;
    failures++;
    printf("FAIL %s: got \"%s\", wanted \"%s\"\n", what, got, want);
}

static void yes(const char *what, bool right)
{
    checks++;
    if (right) return;
    failures++;
    printf("FAIL %s\n", what);
}

/* True when every byte belongs to a well-formed character. */
static bool whole_utf8(const char *s)
{
    const unsigned char *b = (const unsigned char *) s;
    while (*b) {
        const int n = *b < 0x80 ? 1 : *b >> 5 == 6 ? 2 : *b >> 4 == 14 ? 3 : *b >> 3 == 30 ? 4 : 0;
        if (!n) return false;
        for (int i = 1; i < n; i++) {
            if (b[i] >> 6 != 2) return false;
        }
        b += n;
    }
    return true;
}

/* Types `keys` into a fresh line and expects `want`. */
static void types(const char *keys, const char *want)
{
    char line[64];
    hangul_t h;
    hangul_start(&h, line, sizeof line, NULL);
    hangul_type(&h, keys);
    same(keys, line, want);
}

/* Types `keys`, then presses backspace once for every line in `steps`. */
static void backs(const char *keys, const char *const *steps, int count)
{
    char line[64], what[96];
    hangul_t h;
    hangul_start(&h, line, sizeof line, NULL);
    hangul_type(&h, keys);
    for (int i = 0; i < count; i++) {
        snprintf(what, sizeof what, "%s, backspace %d", keys, i + 1);
        yes(what, hangul_back(&h));
        same(what, line, steps[i]);
    }
}

static void syllables(void)
{
    types("ㅎㅏㄴㄱㅡㄹ", "한글");
    types("ㄷㅏㄹㄱ", "닭");
    types("ㄷㅏㄹㄱㅇㅣ", "닭이");
    types("ㄷㅏㄹㄱㅣ", "달기");
    types("ㅇㅓㅂㅅㅇㅓ", "없어");
    types("ㅇㅓㅂㅅㅓ", "업서");
    types("ㅇㅗㅐ", "왜");
    types("ㅇㅡㅣ", "의");
    types("ㅇㅜㅔ", "웨");
    types("ㄱㅗㅏ", "과");
    types("ㅇㅗㅣ", "외");
    types("ㅇㅜㅓ", "워");
    types("ㅇㅜㅣ", "위");
    types("ㄲㅏㄲ", "깎");
    types("ㅇㅣㅆㄷㅏ", "있다");
    types("ㅆㅏㅇ", "쌍");
    types("ㄱㅏㅄ", "값");
    types("ㅇㅏㄴㅈㄷㅏ", "앉다");
    types("ㅇㅏㄴㅎㅇㅏ", "않아");
    types("ㅇㅏㄴㅎㅏ", "안하");
    types("ㅇㅣㄹㄱㅇㅓ", "읽어");
    types("ㅅㅏㄹㅁ", "삶");
    types("ㄴㅓㄹㅂㄷㅏ", "넓다");
    types("ㅎㅏㄹㅌㅏ", "할타");
    types("ㅇㅡㄹㅍㄷㅏ", "읊다");
    types("ㅇㅗㄹㅎㅇㅡㄴ", "옳은");
    types("ㅇㅗㅣㄱㅗㄹㅅ", "외곬");
}

/* What a keyboard does with keys that make no syllable. */
static void loose(void)
{
    types("ㄱㄱ", "ㄱㄱ");
    types("ㅏㅏ", "ㅏㅏ");
    types("ㅗㅏ", "ㅘ");
    types("ㅏㄱ", "ㅏㄱ");
    types("ㄱㅏㅏ", "가ㅏ");
    types("ㄱㅗㅏㅣ", "과ㅣ");
    types("ㄱㅏㄱㄱ", "각ㄱ");
    types("ㄱㅏㅃ", "가ㅃ");
    types("ㄱㅏㄸㅏ", "가따");
    types("ㄱㅏㄹㄱㅅ", "갉ㅅ");
    types("ㄳㅏ", "ㄳㅏ");
    types("ㄱㅏㄳㅏ", "각사");
}

static void backspace(void)
{
    static const char *const VALUE[] = {"갑", "가", "ㄱ", ""};
    static const char *const WHY[] = {"오", "ㅇ", ""};
    static const char *const HEN[] = {"달", "다", "ㄷ", ""};
    static const char *const MOVED[] = {"달ㄱ", "달", "", ""};
    static const char *const TWICE[] = {"까", "ㄲ", ""};
    static const char *const ALONE[] = {"ㅗ", ""};
    static const char *const WORD[] = {"한그", "한ㄱ", "한", ""};
    backs("ㄱㅏㅂㅅ", VALUE, 4);
    backs("ㅇㅗㅐ", WHY, 3);
    backs("ㄷㅏㄹㄱ", HEN, 4);
    backs("ㄷㅏㄹㄱㅣ", MOVED, 3);
    backs("ㄲㅏㄲ", TWICE, 3);
    backs("ㅗㅏ", ALONE, 2);
    backs("ㅎㅏㄴㄱㅡㄹ", WORD, 4);

    char line[64];
    hangul_t h;
    hangul_start(&h, line, sizeof line, NULL);
    yes("backspace on an empty line", !hangul_back(&h));
    same("an empty line stays empty", line, "");

    /* After a commit the last syllable goes whole, and a jamo no longer joins it. */
    hangul_type(&h, "ㄱㅏㅂ");
    yes("composing while a syllable is open", hangul_composing(&h));
    hangul_commit(&h);
    yes("not composing after commit", !hangul_composing(&h));
    hangul_type(&h, "ㅅ");
    same("a jamo after commit starts anew", line, "갑ㅅ");
    hangul_back(&h);
    hangul_back(&h);
    same("a committed syllable goes whole", line, "");
}

static void mixed(void)
{
    types("abㄱㅏcㄴㅏ", "ab가c나");
    types("ㅎㅏㄴ ㄱㅡㄹ", "한 글");
    types("Mario ㅋㅏㅌㅡ 8", "Mario 카트 8");
    types("ㄱㅏㅂ1ㅅ", "갑1ㅅ");
    types("é가ㅇ", "é가ㅇ");

    static const char *const STEPS[] = {"Zelda 제", "Zelda ㅈ", "Zelda ", "Zelda", "Zeld"};
    backs("Zelda ㅈㅔㄹ", STEPS, 5);
    /* The syllable before the one in the making is settled, so it goes whole. */
    static const char *const SETTLED[] = {"Zelda 젤", "Zelda ", "Zelda"};
    backs("Zelda ㅈㅔㄹㄷ", SETTLED, 3);
    static const char *const WIDE[] = {"aé", "a", ""};
    backs("aé€", WIDE, 3);

    char line[64];
    hangul_t h;
    hangul_start(&h, line, sizeof line, "포켓 ");
    hangul_type(&h, "ㅁㅗㄴ");
    same("typing goes on after the text it starts with", line, "포켓 몬");
    hangul_start(&h, line, sizeof line, "포켓");
    hangul_type(&h, "ㅣ");
    same("the text it starts with is settled", line, "포켓ㅣ");
    hangul_start(&h, line, sizeof line, line);
    same("a line can be started again from itself", line, "포켓ㅣ");
}

static void full(void)
{
    char line[8];
    hangul_t h;
    /* Room for two syllables and one more byte. */
    hangul_start(&h, line, sizeof line, NULL);
    yes("two syllables fit", hangul_type(&h, "ㄱㅏㄴㅏ") == 4);
    same("two syllables", line, "가나");
    yes("a third is refused", !hangul_feed(&h, 0x314f));
    same("a refused key changes nothing", line, "가나");
    yes("the open syllable still takes a final", hangul_feed(&h, 0x3131));
    same("a final needs no room", line, "가낙");
    yes("a vowel that would move the final is refused", !hangul_feed(&h, 0x314f));
    same("the syllable is put back whole", line, "가낙");
    yes("one byte still fits", hangul_feed(&h, 'a'));
    yes("and then nothing does", !hangul_feed(&h, 'b'));
    same("a full line", line, "가낙a");
    yes("a full line is whole UTF-8", whole_utf8(line) && strlen(line) == sizeof line - 1);
    yes("a full line can be taken back", hangul_back(&h) && hangul_back(&h));
    same("backspace on a full line", line, "가");

    /* A compound final that has to split, with no room for the second half. */
    hangul_start(&h, line, sizeof line, "a");
    hangul_type(&h, "ㄷㅏㄹㄱ");
    same("a syllable after one byte", line, "a닭");
    hangul_type(&h, "ㅣ");
    same("a split that fits", line, "a달기");
    yes("no fourth character", !hangul_feed(&h, 0x3131 + 3) || strlen(line) < sizeof line);
    yes("still whole UTF-8", whole_utf8(line));

    /* Text to start with is cut at a whole character. */
    hangul_start(&h, line, sizeof line, "가나다라");
    same("a long start is cut at a character", line, "가나");
    hangul_start(&h, line, 6, "ab가나");
    same("and never in the middle of one", line, "ab가");
    hangul_start(&h, line, sizeof line, "a\xea\xb0");
    same("a broken start stops where it breaks", line, "a");
    hangul_start(&h, line, 1, "abc");
    same("a buffer of one byte holds nothing", line, "");
    yes("and takes nothing", !hangul_feed(&h, 'a') && !hangul_feed(&h, 0x3131) && !hangul_back(&h));

    /* Any run of keys leaves a whole line inside the buffer. */
    char small[11], guard[4] = "end";
    unsigned seed = 12345;
    bool whole = true;
    hangul_start(&h, small, sizeof small, NULL);
    for (int i = 0; i < 200000 && whole; i++) {
        seed = seed * 1103515245u + 12345u;
        const unsigned roll = seed >> 16 & 1023;
        if (roll < 520) hangul_feed(&h, 0x3131 + roll % 51);
        else if (roll < 600) hangul_feed(&h, 'a' + roll % 26);
        else if (roll < 620) hangul_feed(&h, 0x20ac);
        else if (roll < 630) hangul_feed(&h, 0x1f600);
        else if (roll < 650) hangul_commit(&h);
        else hangul_back(&h);
        whole = strlen(small) < sizeof small && whole_utf8(small);
    }
    yes("200000 random keys keep the line whole", whole);
    same("nothing was written past the buffer", guard, "end");
}

static void refused(void)
{
    char line[16];
    hangul_t h;
    hangul_start(&h, line, sizeof line, NULL);
    yes("zero is not a character", !hangul_feed(&h, 0));
    yes("half of a pair is not a character", !hangul_feed(&h, 0xd800));
    yes("nor is anything past the last one", !hangul_feed(&h, 0x110000));
    yes("typing stops at broken bytes", hangul_type(&h, "a\xff" "b") == 1);
    same("only what came before them is kept", line, "a");
    yes("four bytes are taken whole", hangul_feed(&h, 0x1f600) && strlen(line) == 5 && whole_utf8(line));
    yes("and go whole", hangul_back(&h));
    same("after the four bytes went", line, "a");
}

int main(void)
{
    syllables();
    loose();
    backspace();
    mixed();
    full();
    refused();
    printf("hangul: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
