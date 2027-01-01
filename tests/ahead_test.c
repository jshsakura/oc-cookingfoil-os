/* Erasing ahead, under the FatFs the devices have. Files are written, changed and taken away while free room is being
 * erased between any two writes, and the power goes at any moment. What had been closed must still be there. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diskio.h"
#include "ff.h"
#include "flash_guard.h"

enum { SIZE = FOIL_GUARD_SECTOR, MOST = 5600, NAMES = 24 };
static uint8_t volume[MOST][SIZE], pages[FOIL_GUARD_PAGES][SIZE], old[SIZE];
static uint32_t sectors;
static int left = -1, erased, stepped;
static bool ahead, stepping, idle = true; /* idle: there is time to step between two writes */
static int blocks, shift; /* erased at once; where a block begins */
static jmp_buf off;
static FATFS *fs;
static foil_guard_t g;

static int roll(int n) { return rand() % n; }
static void fill(uint8_t *to, const uint8_t *from, size_t size)
{
    const bool cut = left >= 0 && left-- == 0;
    for (size_t i = 0; i < (cut ? size / 3 : size); i++) to[i] &= from[i];
    if (cut) longjmp(off, 1);
}
static void clear(uint8_t *page)
{
    if (left >= 0 && left-- == 0) {
        for (int i = 0; i < SIZE; i++) page[i] |= rand();
        longjmp(off, 1);
    }
    memset(page, 0xff, SIZE);
    if (stepping) stepped++;
    else erased++;
}
static bool v_read(uint32_t s, void *to) { return memcpy(to, volume[s], SIZE); }
static bool v_erase(uint32_t s) { return clear(volume[s]), true; }
static bool v_fill(uint32_t s, const void *from) { return fill(volume[s], from, SIZE), true; }
static bool v_write(uint32_t s, const void *from) { return v_erase(s) && v_fill(s, from); }
static bool l_read(uint32_t at, void *to, size_t size) { return memcpy(to, pages[0] + at, size); }
static bool l_write(uint32_t at, const void *from, size_t size) { return fill(pages[0] + at, from, size), true; }
static bool l_erase(uint32_t page) { return clear(pages[page]), true; }
static bool v_erase_block(uint32_t s)
{
    if ((s + (uint32_t) shift) % FOIL_GUARD_BLOCK) return false;
    /* Cut, it leaves any of them in any state. */
    const bool cut = left >= 0 && left-- == 0;
    for (uint32_t i = 0; i < FOIL_GUARD_BLOCK; i++) {
        if (cut) for (int k = 0; k < SIZE; k++) volume[s + i][k] |= rand();
        else memset(volume[s + i], 0xff, SIZE);
    }
    if (cut) longjmp(off, 1);
    blocks++;
    return true;
}
static const foil_guard_flash_t FLASH = {v_read, v_write, l_read, l_write, l_erase, v_erase, v_fill, v_erase_block};

static bool step(void)
{
    stepping = true;
    const bool more = foil_guard_step(&g);
    stepping = false;
    return more;
}

DSTATUS ff_disk_initialize(BYTE d) { return (void) d, 0; }
DSTATUS ff_disk_status(BYTE d) { return (void) d, 0; }
DRESULT ff_disk_read(BYTE d, BYTE *to, LBA_t s, UINT n)
{
    (void) d;
    for (; n--; s++, to += SIZE) v_read(s, to);
    return RES_OK;
}
DRESULT ff_disk_write(BYTE d, const BYTE *from, LBA_t s, UINT n)
{
    (void) d;
    for (; n--; s++, from += SIZE) {
        for (int i = ahead && idle ? roll(6) : 0; i--;) step();
        if (g.flash ? !foil_guard_write(&g, s, from) : !v_write(s, from)) return RES_ERROR;
        for (int i = ahead && idle ? roll(6) : 0; i--;) step();
    }
    return RES_OK;
}
DRESULT ff_disk_ioctl(BYTE d, BYTE what, void *to)
{
    (void) d;
    if (what == GET_SECTOR_COUNT) *(LBA_t *) to = sectors;
    else if (what == GET_SECTOR_SIZE) *(WORD *) to = SIZE;
    else if (what == GET_BLOCK_SIZE) *(DWORD *) to = 1;
    return RES_OK;
}
DWORD get_fattime(void) { return 0x5c21; }
void *ff_memalloc(UINT n) { return malloc(n); }
void ff_memfree(void *p) { free(p); }
int ff_mutex_create(int v) { return (void) v, 1; }
void ff_mutex_delete(int v) { (void) v; }
int ff_mutex_take(int v) { return (void) v, 1; }
void ff_mutex_give(int v) { (void) v; }
PARTITION VolToPart[2] = {{0, 0}, {1, 0}};

/* What each file should hold: made again from its seed. */
typedef struct { unsigned seed; int size; bool is, unsure; } model_t;
static model_t files[NAMES];
static uint8_t piece[400000];
static uint8_t byte_of(unsigned seed, int i) { return seed % 5 == 0 ? 0xff : seed % 5 == 1 ? 0 : (uint8_t) ((seed * 2654435761u + i * 40503u) >> 13); }
static void name_of(char *to, int i) { sprintf(to, "0:/%s/a long name %d.sav", i & 1 ? "saves" : "config", i); }

static bool whole(int i)
{
    char name[60];
    FIL f = {0};
    UINT n = 0;
    name_of(name, i);
    const FRESULT r = f_open(&f, name, FA_READ);
    if (!files[i].is) {
        if (r == FR_OK) f_close(&f);
        return r != FR_OK;
    }
    if (r != FR_OK) return false;
    bool good = f_size(&f) == (FSIZE_t) files[i].size && f_read(&f, piece, sizeof piece, &n) == FR_OK && (int) n == files[i].size;
    for (int k = 0; good && k < files[i].size; k++) good = piece[k] == byte_of(files[i].seed, k);
    f_close(&f);
    return good;
}
static int broken(void)
{
    int bad = 0;
    for (int i = 0; i < NAMES; i++) bad += !files[i].unsure && !whole(i);
    return bad;
}

static void write_one(int i, int size, unsigned seed)
{
    char name[60];
    FIL f = {0};
    UINT n;
    name_of(name, i);
    files[i].unsure = true; /* until it is closed */
    if (f_open(&f, name, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return;
    bool good = true;
    for (int at = 0; at < size && good;) {
        int k = 1 + roll(9000);
        if (k > size - at) k = size - at;
        for (int b = 0; b < k; b++) piece[b] = byte_of(seed, at + b);
        good = f_write(&f, piece, k, &n) == FR_OK && (int) n == k;
        at += k;
    }
    if (f_close(&f) != FR_OK || !good) {
        f_unlink(name);
        files[i] = (model_t) {0};
        return;
    }
    files[i] = (model_t) {seed, size, true, false};
}
static void some_work(void)
{
    const int i = roll(NAMES), what = roll(10);
    char name[60], to[60];
    name_of(name, i);
    if (what < 6) {
        write_one(i, roll(4) ? roll(3000) : roll(4) ? roll(65000) : roll(350000), rand());
    } else if (what < 8) {
        files[i].unsure = true;
        f_unlink(name);
        files[i] = (model_t) {0};
    } else {
        const int k = (i + 2) % NAMES;
        if (!files[i].is || files[i].unsure) return;
        name_of(to, k);
        const model_t was = files[i];
        files[i].unsure = files[k].unsure = true;
        f_unlink(to);
        const bool good = f_rename(name, to) == FR_OK;
        files[k] = good ? was : (model_t) {0};
        files[i] = good ? (model_t) {0} : was;
    }
}

static bool start(void)
{
    foil_guard_mended_t m = {0};
    free(g.table), free(g.held);
    memset(&g, 0, sizeof g);
    if (!foil_guard_start(&g, &FLASH, old, &m) || !foil_guard_mend(&g, &m)) return false;
    f_mount(NULL, "0:", 0);
    free(fs);
    fs = calloc(1, sizeof *fs);
    if (f_mount(fs, "0:", 1) != FR_OK || !foil_guard_start(&g, &FLASH, old, &m)) return false;
    return !ahead || foil_guard_prepare(&g);
}
static bool make(uint32_t size, bool is_ahead)
{
    static uint8_t work[SIZE * 4];
    const MKFS_PARM how = {FM_ANY | FM_SFD, 2, 0, 512, SIZE};
    sectors = size;
    ahead = false;
    left = -1;
    free(g.table), free(g.held);
    memset(&g, 0, sizeof g);
    memset(files, 0, sizeof files);
    for (uint32_t s = 0; s < size; s++) memset(volume[s], 0x5a, SIZE); /* full of what was there once */
    memset(pages, 0xff, sizeof pages);
    if (f_mkfs("0:", &how, work, sizeof work) != FR_OK) return false;
    ahead = is_ahead;
    return start() && f_mkdir("0:/config") == FR_OK && f_mkdir("0:/saves") == FR_OK;
}

static int failed;
#define CHECK(what, ok) do { const bool good_ = (ok); printf("%-66s %s\n", what, good_ ? "ok" : "FAILED"); failed += !good_; } while (0)

static void try_size(uint32_t size)
{
    printf("%u sectors\n", (unsigned) size);
    srand(7);
    CHECK("a volume is made", make(size, true));
    int bad = 0;
    for (int i = 0; i < 3000 && !bad; i++) {
        some_work();
        if (i % 50 == 0) bad += broken();
    }
    CHECK("erasing ahead takes nothing that belongs to a file", !bad && !broken());
    while (step()) {}
    CHECK("both tables say the same once there was time", !memcmp(volume[g.fat_from], volume[g.fat_from + g.fat_size], g.fat_size * SIZE));

    volatile int lost = 0, dead = 0, cuts = 0;
    for (volatile int i = 0; i < 1500 && !dead; i++) {
        left = roll(400);
        if (!setjmp(off)) {
            while (left >= 0) some_work();
        } else {
            cuts++;
        }
        left = -1, stepping = false;
        ahead = i % 8 != 0; /* now and then a start of the system before this one */
        idle = i % 3 == 0, shift = roll(FOIL_GUARD_BLOCK);
        if (!start()) dead++;
        else lost += broken();
        for (int k = 0; k < NAMES; k++) {
            if (!files[k].unsure) continue;
            char name[60];
            name_of(name, k);
            f_unlink(name);
            files[k] = (model_t) {0};
        }
    }
    idle = true;
    CHECK("the power goes at any moment and no closed file is lost", cuts > 1000 && !dead && !lost);
    CHECK("and whole blocks were erased meanwhile", blocks > 300);
    if (lost || dead) printf("  cuts=%d lost=%d dead=%d\n", cuts, lost, dead);

    int cost[2], small[2];
    for (int way = 0; way < 2; way++) {
        make(size, way);
        ahead = false; /* only when nobody writes */
        while (way && step()) {}
        erased = 0;
        for (int i = 0; i < 20; i++) write_one(i, 60000, 1234 + i * 5);
        cost[way] = erased;
        while (way && step()) {}
        erased = 0;
        for (int i = 0; i < 10; i++) {
            write_one(i, 300, 77 + i * 5);
            while (way && step()) {}
        }
        small[way] = erased;
    }
    idle = false; /* before it is made: what was erased while nobody wrote is not erased again */
    make(size, true);
    erased = blocks = 0;
    write_one(0, 350000, 5), write_one(1, 350000, 6), write_one(2, 350000, 7);
    CHECK("long files are written a block at a time", blocks >= 8 && erased < 220 && !broken());
    printf("1 MB: %d blocks and %d single ones\n", blocks, erased);
    idle = true;
    printf("erases waited for: 1.2 MB %d -> %d, ten small files %d -> %d\n", cost[0], cost[1], small[0], small[1]);
    CHECK("what is written waits for few of them", cost[1] * 3 < cost[0] && small[1] < small[0]);
}

int main(void)
{
    try_size(2540); /* FAT12, 10 MB */
    try_size(5560); /* FAT16, 22 MB */
    printf("%d failed\n", failed);
    return failed != 0;
}
