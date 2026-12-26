/*
 * Feeds the terminal what a shell and its tools send and reads the grid back.
 * Build and run on a PC:
 *
 *   cc -Wall -Wextra -Icore tests/term_test.c core/term.c -o term_test && ./term_test
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "term.h"

static int checks, failures;
static term_t t;

static void yes(const char *what, bool right)
{
    checks++;
    if (right) return;
    failures++;
    printf("FAIL %s\n", what);
}

static void same(const char *what, const char *got, const char *want)
{
    checks++;
    if (strcmp(got, want) == 0) return;
    failures++;
    printf("FAIL %s: got \"%s\", wanted \"%s\"\n", what, got, want);
}

static void number(const char *what, long got, long want)
{
    checks++;
    if (got == want) return;
    failures++;
    printf("FAIL %s: got %ld, wanted %ld\n", what, got, want);
}

static void fresh(int cols, int rows)
{
    term_start(&t, cols, rows);
    term_take_dirty(&t);
}

static void feed(const char *text) { term_feed(&t, (const uint8_t *) text, (int) strlen(text)); }

/* One row as UTF-8 without the spaces at its end. */
static const char *row(int r)
{
    static char text[TERM_COLS_MAX * 4 + 1];
    const term_cell_t *cells = term_row(&t, r);
    int n = 0, end = 0;
    for (int col = 0; col < term_cols(&t); col++) {
        const uint32_t ch = cells[col].ch;
        if (cells[col].attr & TERM_WIDE_TAIL) continue;
        if (ch < 0x80) text[n++] = (char) ch;
        else if (ch < 0x800) text[n++] = (char) (0xc0 | ch >> 6), text[n++] = (char) (0x80 | (ch & 0x3f));
        else if (ch < 0x10000) {
            text[n++] = (char) (0xe0 | ch >> 12), text[n++] = (char) (0x80 | (ch >> 6 & 0x3f));
            text[n++] = (char) (0x80 | (ch & 0x3f));
        } else {
            text[n++] = (char) (0xf0 | ch >> 18), text[n++] = (char) (0x80 | (ch >> 12 & 0x3f));
            text[n++] = (char) (0x80 | (ch >> 6 & 0x3f)), text[n++] = (char) (0x80 | (ch & 0x3f));
        }
        if (ch != ' ') end = n;
    }
    text[end] = 0;
    return text;
}

static void at(const char *what, int want_col, int want_row)
{
    int col, r;
    term_cursor(&t, &col, &r);
    checks++;
    if (col == want_col && r == want_row) return;
    failures++;
    printf("FAIL %s: cursor at %d,%d, wanted %d,%d\n", what, col, r, want_col, want_row);
}

static void plain_text(void)
{
    fresh(20, 4);
    feed("hello\r\nworld");
    same("first line", row(0), "hello");
    same("second line", row(1), "world");
    at("after two lines", 5, 1);

    feed("\rab\bc\tx\a");
    same("return, backspace and tab", row(1), "acrld   x");
    yes("the bell rang", term_take_bell(&t));
    yes("the bell rings once", !term_take_bell(&t));

    /* A line feed alone keeps the column. */
    fresh(20, 4);
    feed("ab\ncd");
    same("line feed keeps the column", row(1), "  cd");
}

static void wrapping_and_scrolling(void)
{
    fresh(5, 3);
    feed("abcde");
    at("a full line waits on its last cell", 4, 0);
    feed("f");
    same("the sixth character wraps", row(1), "f");
    feed("\r\n2\r\n3\r\n4");
    same("the top line scrolled away", row(0), "2");
    same("the newest line is last", row(2), "4");

    fresh(5, 3);
    feed("\033[?7labcdefg");
    same("without wrapping the last cell is overwritten", row(0), "abcdg");
    same("and nothing reaches the next line", row(1), "");
}

static void utf8_and_wide(void)
{
    fresh(10, 3);
    feed("\xed\x95\x9c\xea\xb8\x80 ok");
    same("hangul is kept whole", row(0), "\xed\x95\x9c\xea\xb8\x80 ok");
    const term_cell_t *cells = term_row(&t, 0);
    number("a syllable", cells[0].ch, 0xd55c);
    yes("takes two cells", (cells[0].attr & TERM_WIDE) && (cells[1].attr & TERM_WIDE_TAIL) && cells[1].ch == 0);
    at("two syllables, a space and two letters", 7, 0);

    /* Writing over half of a wide character leaves no half behind. */
    feed("\rx");
    yes("the orphaned half is a space", term_row(&t, 0)[1].ch == ' ' && !(term_row(&t, 0)[1].attr & TERM_WIDE_TAIL));

    fresh(5, 3);
    feed("abcd\xed\x95\x9c");
    same("a wide character that does not fit starts the next line", row(1), "\xed\x95\x9c");
    same("and leaves the last cell empty", row(0), "abcd");

    fresh(10, 2);
    feed("\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80");
    number("two bytes", term_row(&t, 0)[0].ch, 0xe9);
    number("three bytes", term_row(&t, 0)[1].ch, 0x20ac);
    number("four bytes", term_row(&t, 0)[2].ch, 0x1f600);
    feed("\r\xed\x95" "A");
    number("a broken character shows the replacement mark", term_row(&t, 0)[0].ch, 0xfffd);
    number("and the next one is not lost", term_row(&t, 0)[1].ch, 'A');
}

static void cursor_moves(void)
{
    fresh(20, 6);
    feed("\033[3;5H");
    at("H", 4, 2);
    feed("\033[A");
    at("A", 4, 1);
    feed("\033[2B");
    at("B", 4, 3);
    feed("\033[3C");
    at("C", 7, 3);
    feed("\033[10D");
    at("D stops at the edge", 0, 3);
    feed("\033[9G");
    at("G", 8, 3);
    feed("\033[2d");
    at("d", 8, 1);
    feed("\033[5;2f");
    at("f", 1, 4);
    feed("\033[H");
    at("H alone is home", 0, 0);
    feed("\033[99;99H");
    at("H past the corner stays inside", 19, 5);

    feed("\033[2;3H\0337\033[5;5H\0338");
    at("ESC 7 and ESC 8", 2, 1);
    feed("\033[s\033[H\033[u");
    at("s and u", 2, 1);
}

static void erasing(void)
{
    fresh(10, 3);
    feed("0123456789\r\nabcdefghij\r\nABCDEFGHIJ");
    feed("\033[2;5H\033[K");
    same("K erases to the end", row(1), "abcd");
    feed("\033[1;5H\033[1K");
    same("1K erases from the start", row(0), "     56789");
    feed("\033[3;1H\033[2K");
    same("2K erases the line", row(2), "");

    fresh(10, 3);
    feed("0123456789\r\nabcdefghij\r\nABCDEFGHIJ\033[2;5H\033[J");
    same("J keeps what is above", row(0), "0123456789");
    same("J erases from the cursor", row(1), "abcd");
    same("J erases what is below", row(2), "");
    feed("\033[2;3H\033[1J");
    same("1J erases what is above", row(0), "");
    same("1J erases up to the cursor", row(1), "   d");
    feed("\033[2J");
    same("2J erases it all", row(1), "");

    /* Erased cells take the background in use. */
    fresh(10, 2);
    feed("\033[44m\033[K");
    number("an erased cell has the current background", term_row(&t, 0)[3].bg, 4);
}

static void colours(void)
{
    fresh(20, 2);
    feed("\033[1;31mR\033[0mn\033[32;44mG\033[7mr\033[27;39;49md\033[94mB\033[103mY");
    const term_cell_t *c = term_row(&t, 0);
    yes("bold red", c[0].fg == 1 && (c[0].attr & TERM_BOLD));
    yes("0 puts everything back", c[1].fg == TERM_DEFAULT && c[1].bg == TERM_DEFAULT && c[1].attr == 0);
    yes("green on blue", c[2].fg == 2 && c[2].bg == 4);
    yes("reverse", c[3].attr & TERM_REVERSE);
    yes("defaults one by one", c[4].fg == TERM_DEFAULT && c[4].bg == TERM_DEFAULT && !(c[4].attr & TERM_REVERSE));
    yes("bright blue", c[5].fg == 12);
    yes("bright yellow behind", c[6].bg == 11);

    fresh(20, 2);
    feed("\033[38;5;196ma\033[48;5;21mb\033[0m\033[38;2;10;250;10mc\033[38;5;244md\033[0m");
    feed("\033[38:2::250:250:10me\033[0m\033[38:5:9mf\033[0;38;5;3;1mg");
    c = term_row(&t, 0);
    same("long colours print nothing but their text", row(0), "abcdefg");
    number("256 colours: bright red", c[0].fg, 9);
    number("256 colours: blue behind", c[1].bg, 4);
    number("true colour: green", c[2].fg, 10);
    number("256 colours: grey", c[3].fg, 8);
    number("true colour with colons", c[4].fg, 11);
    number("256 colours with colons", c[5].fg, 9);
    yes("what follows a long colour still counts", c[6].fg == 3 && (c[6].attr & TERM_BOLD));

    /* A private sequence that ends in m is not a colour. */
    fresh(20, 2);
    feed("\033[>4;2mx");
    yes("xterm key settings do not colour the text", term_row(&t, 0)[0].fg == TERM_DEFAULT && term_row(&t, 0)[0].attr == 0);
}

static void regions(void)
{
    fresh(10, 5);
    feed("1\r\n2\r\n3\r\n4\r\n5\033[2;4r");
    at("setting a region homes the cursor", 0, 0);
    feed("\033[4;1H\n");
    same("above the region stays", row(0), "1");
    same("the region scrolls", row(1), "3");
    same("its last line is new", row(3), "");
    same("below the region stays", row(4), "5");
    feed("\033[2;1H\033M");
    same("reverse line feed scrolls it back", row(2), "3");
    same("and opens its first line", row(1), "");
    feed("\033[r\033[5;1H\n");
    same("without a region the whole screen scrolls", row(0), "");
    same("to the top", row(1), "3");
}

static void inserting_and_deleting(void)
{
    fresh(10, 4);
    feed("a\r\nb\r\nc\r\nd\033[2;1H\033[L");
    same("L opens a line", row(1), "");
    same("L pushes the rest down", row(2), "b");
    same("L drops the last", row(3), "c");
    feed("\033[M");
    same("M closes it again", row(1), "b");
    same("M leaves the bottom empty", row(3), "");

    fresh(10, 2);
    feed("abcdef\033[1;3H\033[2@");
    same("@ opens cells", row(0), "ab  cdef");
    feed("\033[3P");
    same("P closes them", row(0), "abdef");
    feed("\033[2X");
    same("X blanks without moving the rest", row(0), "ab  f");
    feed("\033[1;1H\033[4hXY\033[4l");
    same("insert mode pushes text along", row(0), "XYab  f");
    feed("Z");
    same("and off again it overwrites", row(0), "XYZb  f");
    feed("\033[1;1Hq\033[3b");
    same("b repeats the last character", row(0), "qqqq  f");
}

static void second_screen(void)
{
    fresh(10, 3);
    feed("shell$ \033[?1049h");
    same("the second screen starts empty", row(0), "");
    feed("\033[2;2Heditor");
    feed("\033[?1049l");
    same("the first screen comes back", row(0), "shell$");
    same("with nothing of the second", row(1), "");
    at("and its cursor", 7, 0);

    feed("\033[?47hx\033[?47l");
    same("47 switches too", row(0), "shell$");
}

static void hidden_things(void)
{
    int col, r;
    fresh(20, 3);
    yes("the cursor shows at first", term_cursor(&t, &col, &r));
    feed("\033[?25l");
    yes("25l hides it", !term_cursor(&t, &col, &r));
    feed("\033[?25h");
    yes("25h shows it", term_cursor(&t, &col, &r));

    feed("\033]0;user@host: ~\007a\033]2;title\033\\b\033P1$r0m\033\\c\033[?2004h\033[?1000l\033=\033>d");
    same("titles, strings and unknown modes print nothing", row(0), "abcd");

    feed("\033[?1h");
    yes("application cursor keys on", term_app_cursor(&t));
    feed("\033[?1l");
    yes("and off", !term_app_cursor(&t));

    /* A sequence cut in two by the network still reads as one. */
    fresh(20, 3);
    feed("\033[3");
    feed("1mr");
    number("a sequence may arrive in pieces", term_row(&t, 0)[0].fg, 1);

    fresh(20, 3);
    feed("\033(0lqk\033(Bq");
    number("line drawing: corner", term_row(&t, 0)[0].ch, 0x250c);
    number("line drawing: line", term_row(&t, 0)[1].ch, 0x2500);
    number("back to letters", term_row(&t, 0)[3].ch, 'q');
}

static void answers(void)
{
    uint8_t out[48];
    fresh(20, 5);
    feed("\033[3;7H\033[6n");
    int n = term_take_answer(&t, out, sizeof out - 1);
    out[n] = 0;
    same("the cursor report", (const char *) out, "\033[3;7R");
    number("an answer is given once", term_take_answer(&t, out, sizeof out), 0);
    feed("\033[5n\033[c");
    n = term_take_answer(&t, out, sizeof out - 1);
    out[n] = 0;
    same("status and identity", (const char *) out, "\033[0n\033[?1;2c");
}

static void dirty_rows(void)
{
    fresh(10, 4);
    number("nothing changed yet", term_take_dirty(&t), 0);
    feed("a");
    number("writing marks its row", term_take_dirty(&t), 1);
    number("and only once", term_take_dirty(&t), 0);
    feed("\033[3;1H");
    number("a move marks the row left and the row reached", term_take_dirty(&t), 1 | 4);
    feed("\033[2J");
    number("erasing the screen marks every row", term_take_dirty(&t), 15);
    feed("\033[1;1Hx\033[4;1H\n");
    number("scrolling marks every row that moved", term_take_dirty(&t), 15);
}

/* Random bytes must never write outside the grid; the sanitizer build is the judge. */
static void garbage(void)
{
    srand(7);
    for (int round = 0; round < 200; round++) {
        fresh(2 + rand() % 70, 1 + rand() % 30);
        uint8_t noise[512];
        for (size_t i = 0; i < sizeof noise; i++) {
            const int pick = rand() % 10;
            noise[i] = pick < 2 ? 27 : pick < 4 ? (uint8_t) "[;?0123456789HJKLMPXr@hlmABCDSTb"[rand() % 32] : (uint8_t) rand();
        }
        term_feed(&t, noise, sizeof noise);
        int col, r;
        term_cursor(&t, &col, &r);
        if (col < 0 || col >= term_cols(&t) || r < 0 || r >= term_rows(&t)) {
            yes("the cursor stays on the screen", false);
            return;
        }
    }
    yes("random input is survived", true);
    number("the size is cut down to the largest", term_cols(&t) <= TERM_COLS_MAX && term_rows(&t) <= TERM_ROWS_MAX, 1);
}

int main(void)
{
    plain_text();
    wrapping_and_scrolling();
    utf8_and_wide();
    cursor_moves();
    erasing();
    colours();
    regions();
    inserting_and_deleting();
    second_screen();
    hidden_things();
    answers();
    dirty_rows();
    garbage();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
