/* The power goes at every moment there is while a folder is written, and nothing in it may be lost. Then a volume
 * that was cut before there was a guard is mended. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flash_guard.h"

enum { SIZE = FOIL_GUARD_SECTOR, CLUSTERS = 4200, SMALL = 2550, FAT = 3, ROOT = 1 + 2 * FAT, DATA = ROOT + 4, ALL = DATA + CLUSTERS };
static bool is_small; /* FAT12, as on the round console with 10 MB */
static uint8_t volume[ALL][SIZE], pages[FOIL_GUARD_PAGES][SIZE], old[SIZE];
static jmp_buf off;
static int left = -1, failed;

#define CHECK(what, ok) do { const bool good = (ok); printf("%-64s %s\n", what, good ? "ok" : "FAILED"); failed += !good; } while (0)

static void fill(uint8_t *to, const void *from, size_t size)
{
    const bool is_cut = left >= 0 && left-- == 0;
    for (size_t i = 0; i < (is_cut ? size / 3 : size); i++) to[i] &= ((const uint8_t *) from)[i];
    if (is_cut) longjmp(off, 1);
}
static void clear(uint8_t *page)
{
    memset(page, 0xff, SIZE);
    if (left >= 0 && left-- == 0) longjmp(off, 1);
}
static bool v_read(uint32_t s, void *to) { return memcpy(to, volume[s], SIZE); }
static bool v_write(uint32_t s, const void *from) { return clear(volume[s]), fill(volume[s], from, SIZE), true; }
static bool l_read(uint32_t at, void *to, size_t size) { return memcpy(to, pages[0] + at, size); }
static bool l_write(uint32_t at, const void *from, size_t size) { return fill(pages[0] + at, from, size), true; }
static bool l_erase(uint32_t page) { return clear(pages[page]), true; }
static const foil_guard_flash_t FLASH = {v_read, v_write, l_read, l_write, l_erase, NULL, NULL, NULL};

static void half(uint8_t *p, unsigned v) { p[0] = v, p[1] = v >> 8; }
static void link_to(int cluster, unsigned next)
{
    for (int n = 0; n < 2; n++) {
        uint8_t *p = volume[1 + n * FAT] + (is_small ? cluster * 3 / 2 : cluster * 2);
        if (!is_small) half(p, next);
        else if (cluster & 1) p[0] = (p[0] & 0x0f) | next << 4, p[1] = next >> 4;
        else p[0] = next, p[1] = (p[1] & 0xf0) | (next >> 8 & 0x0f);
    }
}
static unsigned linked(int cluster)
{
    const uint8_t *p = volume[1] + (is_small ? cluster * 3 / 2 : cluster * 2);
    const unsigned two = p[0] | p[1] << 8, next = !is_small ? two : cluster & 1 ? two >> 4 : two & 0xfff;
    return is_small && next >= 0xff7 ? next | 0xf000 : next;
}
static void entry(uint8_t *e, const char *name, int kind, int cluster, int size)
{
    memset(e, 0, 32);
    memcpy(e, name, 11);
    e[11] = kind;
    half(e + 26, cluster), half(e + 28, size);
}

/* CONFIG is a folder of clusters 2 and 3 and holds the file of 4 and 5; nobody owns 6 and 7. */
static void make(void)
{
    memset(volume, 0, sizeof volume);
    memset(pages, 0xff, sizeof pages);
    uint8_t *b = volume[0];
    half(b + 11, SIZE), b[13] = 1, half(b + 14, 1), b[16] = 2, half(b + 17, 512), half(b + 19, is_small ? DATA + SMALL : ALL), half(b + 22, FAT);
    b[510] = 0x55, b[511] = 0xaa;
    entry(volume[ROOT], "CONFIG     ", 16, 2, 0);
    link_to(2, 3), link_to(3, 0xffff), link_to(4, 5), link_to(5, 0xffff), link_to(6, 7), link_to(7, 0xffff);
    memset(volume[DATA], 0xff, SIZE);
    entry(volume[DATA], ".          ", 16, 2, 0);
    entry(volume[DATA + 1], "NET     CON", 32, 4, 5000);
}

static void try_all(void)
{
    foil_guard_t g;
    foil_guard_mended_t m = {0};
    make();
    CHECK("the volume is known", foil_guard_start(&g, &FLASH, old, &m));
    CHECK("it is mended", foil_guard_mend(&g, &m));
    CHECK("what names nothing is out of the folder", m.entries == 127 && volume[DATA][32] == 0xe5);
    CHECK("the file after it is still there", !memcmp(volume[DATA + 1], "NET     CON", 11));
    CHECK("its room is still its own", linked(4) == 5 && linked(5) == 0xffff);
    CHECK("the room of nobody is free, in both tables", m.freed == 2 && !linked(6) && !linked(7) && !memcmp(volume[1], volume[1 + FAT], SIZE));
    m = (foil_guard_mended_t) {0};
    CHECK("a whole volume is left alone", foil_guard_mend(&g, &m) && !m.entries && !m.freed);

    int torn = 0, finished = 0;
    uint8_t before[SIZE], after[SIZE];
    for (volatile int round = 0; round < 3000; round++) { /* more than the log has rows, so its pages turn */
        memcpy(before, volume[DATA + 1], SIZE);
        memcpy(after, before, SIZE);
        entry(after + 32, "A       NEW", 32, 0, round + 1);
        left = round % 11;
        if (!setjmp(off)) foil_guard_write(&g, DATA + 1, after);
        left = -1;
        m = (foil_guard_mended_t) {0};
        if (!foil_guard_start(&g, &FLASH, old, &m)) torn++;
        finished += m.finished;
        torn += memcmp(volume[DATA + 1], before, SIZE) && memcmp(volume[DATA + 1], after, SIZE);
    }
    CHECK("cut anywhere, a folder is the old one or the new one", !torn);
    CHECK("what was begun is finished at the start", finished > 0);

    memset(after, 'x', SIZE);
    memcpy(before, pages[0], SIZE);
    foil_guard_write(&g, DATA + 9, after);
    CHECK("what a file holds is written straight", !memcmp(volume[DATA + 9], after, SIZE) && !memcmp(before, pages[0], SIZE));

    make();
    link_to(4, 0xffff);
    m = (foil_guard_mended_t) {0};
    foil_guard_start(&g, &FLASH, old, &m), foil_guard_mend(&g, &m);
    CHECK("a file cut off in the table is as long as what is left", m.cut == 1 && !memcmp(volume[DATA + 1] + 28, "\0\x10\0\0", 4));
    CHECK("and the rest of it is free", linked(4) == 0xffff && !linked(5));

    volume[DATA][32 + 11] = 16, memcpy(volume[DATA] + 32, "LOOP       ", 11), half(volume[DATA] + 32 + 26, 2), half(volume[DATA] + 32 + 28, 0), half(volume[DATA] + 32 + 30, 0);
    link_to(10, 0xffff);
    CHECK("a chain over two sectors of the table reads as it was written", (link_to(2730, 0xabc), linked(2730) == 0xabc) && (link_to(2730, 0), !linked(2730)));
    m = (foil_guard_mended_t) {0};
    foil_guard_mend(&g, &m);
    CHECK("where two folders share a place nothing is given back", !m.freed && linked(10) == 0xffff);

    volume[0][13] = 8;
    CHECK("another kind of volume is not touched", !foil_guard_start(&g, &FLASH, old, &m) && !foil_guard_mend(&g, &m));
}

/* In FAT12 two of them share a byte: the one beside what is freed keeps its own. */
static void try_beside(void)
{
    foil_guard_t g;
    foil_guard_mended_t m = {0};
    make();
    entry(volume[ROOT] + 32, "KEPT    BIN", 32, 1364, 4096), link_to(1364, 0xffff);
    entry(volume[ROOT] + 64, "KEPT2   BIN", 32, 1366, 4096), link_to(1366, 0xffff);
    link_to(1365, 0xffff);
    foil_guard_start(&g, &FLASH, old, &m), foil_guard_mend(&g, &m);
    CHECK("what lies beside a freed one in the table stays", !linked(1365) && linked(1364) == 0xffff && linked(1366) == 0xffff && m.freed == 3 && !memcmp(volume[1], volume[1 + FAT], FAT * SIZE));
}

int main(void)
{
    puts("FAT16");
    try_all(), try_beside();
    puts("FAT12");
    is_small = true;
    try_all(), try_beside();
    printf("%d failed\n", failed);
    return failed != 0;
}
