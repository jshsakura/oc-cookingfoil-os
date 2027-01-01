#include "flash_guard.h"
#include <stdlib.h>
#include <string.h>

enum { SIZE = FOIL_GUARD_SECTOR, ENTRY = 32, FOLDERS_MOST = 256 };
#define MAGIC 0x31475246u /* FRG1 */
#define UNDONE 0xffffffffu

typedef struct {
    uint32_t magic, seq, sector, sum, check, done, pad[2];
} row_t;
_Static_assert(sizeof(row_t) == 32, "rows fill a page");
enum { ROWS = SIZE / sizeof(row_t) };

static uint32_t sum_of(const void *data, size_t size)
{
    const uint8_t *p = data;
    uint32_t sum = 2166136261u;
    while (size--) sum = (sum ^ *p++) * 16777619u;
    return sum;
}

static unsigned half(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t word(const uint8_t *p) { return half(p) | (uint32_t) half(p + 2) << 16; }

static bool is_all(const uint8_t *p, uint8_t what, size_t size)
{
    while (size--) if (*p++ != what) return false;
    return true;
}

static uint32_t copy_at(uint32_t seq) { return (FOIL_GUARD_HEADS + seq % FOIL_GUARD_COPIES) * SIZE; }
static uint32_t row_at(uint32_t page, uint32_t row) { return page * SIZE + row * sizeof(row_t); }

static bool is_row(const row_t *r) { return r->magic == MAGIC && r->check == sum_of(r, offsetof(row_t, check)); }

/* The folder is read by these rules, and by the same a sector on its way to flash is known for one. */
static bool is_entry(const foil_guard_t *g, const uint8_t *e)
{
    if (e[0] == 0xe5) return true;
    if (e[11] == 0x0f) return !e[12] && !half(e + 26);
    if (e[11] & 0xc0 || e[0] == ' ') return false;
    for (int i = 0; i < 11; i++) if (e[i] < ' ' && !(i == 0 && e[0] == 5)) return false;
    const unsigned first = half(e + 26);
    return first != 1 && first < g->clusters + 2 && word(e + 28) <= g->clusters * (uint32_t) SIZE;
}

static bool is_folder(const foil_guard_t *g, const uint8_t *sector)
{
    for (int i = 0; i < SIZE; i += ENTRY) {
        if (!sector[i]) return is_all(sector + i, 0, ENTRY);
        if (!is_entry(g, sector + i)) return false;
    }
    return true;
}

static void read_shape(foil_guard_t *g)
{
    const uint8_t *b = g->old;
    g->is_fat = false;
    if (!g->flash->read(0, g->old) || b[510] != 0x55 || b[511] != 0xaa || half(b + 11) != SIZE || b[13] != 1) return;
    const uint32_t all = half(b + 19) ? half(b + 19) : word(b + 32);
    g->fat_from = half(b + 14);
    g->fats = b[16];
    g->fat_size = half(b + 22);
    g->root_from = g->fat_from + g->fats * g->fat_size;
    g->data_from = g->root_from + (half(b + 17) * ENTRY + SIZE - 1) / SIZE;
    if (!g->fat_from || !g->fats || g->fats > 2 || !g->fat_size || all <= g->data_from) return;
    g->clusters = all - g->data_from;
    /* Fewer are FAT12, as on 10 MB, and more would be FAT32. */
    g->is_small = g->clusters < 4085;
    g->is_fat = g->clusters < 65525 && (g->is_small ? ((g->clusters + 2) * 3 + 1) / 2 : (g->clusters + 2) * 2) <= g->fat_size * SIZE;
}

static bool mark_done(foil_guard_t *g, uint32_t page, uint32_t row)
{
    const uint32_t none = 0;
    return g->flash->log_write(row_at(page, row) + offsetof(row_t, done), &none, sizeof none);
}

static unsigned link_in(const foil_guard_t *g, const uint8_t *table, unsigned cluster)
{
    if (!g->is_small) return half(table + cluster * 2);
    const unsigned two = half(table + cluster * 3 / 2), next = cluster & 1 ? two >> 4 : two & 0xfff;
    return next >= 0xff7 ? next | 0xf000 : next;
}

static bool bit(const uint8_t *map, unsigned c) { return map[c / 8] >> c % 8 & 1; }
static void set(uint8_t *map, unsigned c, bool on)
{
    if (on) map[c / 8] |= 1 << c % 8;
    else map[c / 8] &= ~(1 << c % 8);
}

/* The last entry is the only one that can be unfinished. */
static bool read_log(foil_guard_t *g, foil_guard_mended_t *mended)
{
    row_t last = {0};
    uint32_t last_page = 0, last_row = 0, used[FOIL_GUARD_HEADS] = {0};
    for (uint32_t page = 0; page < FOIL_GUARD_HEADS; page++) {
        for (uint32_t row = 0; row < ROWS; row++) {
            row_t r;
            if (!g->flash->log_read(row_at(page, row), &r, sizeof r)) return false;
            if (!is_all((const uint8_t *) &r, 0xff, sizeof r)) used[page] = row + 1;
            if (is_row(&r) && r.seq > last.seq) last = r, last_page = page, last_row = row;
        }
    }
    g->seq = last.seq;
    g->page = last_page;
    g->row = used[last_page];
    if (!last.seq || last.done != UNDONE) return true;
    if (!g->flash->log_read(copy_at(last.seq), g->old, SIZE)) return false;
    if (sum_of(g->old, SIZE) == last.sum) {
        if (!g->flash->write(last.sector, g->old)) return false;
        mended->finished++;
    }
    return mark_done(g, last_page, last_row);
}

bool foil_guard_start(foil_guard_t *g, const foil_guard_flash_t *flash, void *old, foil_guard_mended_t *mended)
{
    *g = (foil_guard_t) {.flash = flash, .old = old};
    g->has_log = read_log(g, mended);
    read_shape(g);
    return g->has_log && g->is_fat;
}

/* `old` is only looked at before this, so it can be used here. */
static bool is_page_blank(foil_guard_t *g, uint32_t page)
{
    return g->flash->log_read(page * SIZE, g->old, SIZE) && is_all(g->old, 0xff, SIZE);
}

static bool write_logged(foil_guard_t *g, uint32_t sector, const void *from)
{
    const foil_guard_flash_t *f = g->flash;
    if (f->read(sector, g->old) && !memcmp(g->old, from, SIZE)) return true;
    if (!g->has_log) return f->write(sector, from);
    if (g->row >= ROWS) {
        const uint32_t next = (g->page + 1) % FOIL_GUARD_HEADS;
        if (!f->log_erase(next)) return f->write(sector, from);
        g->page = next;
        g->row = 0;
    }
    row_t r = {.magic = MAGIC, .seq = g->seq + 1, .sector = sector, .sum = sum_of(from, SIZE), .done = UNDONE, .pad = {UNDONE, UNDONE}};
    r.check = sum_of(&r, offsetof(row_t, check));
    const uint32_t at = copy_at(r.seq), row = g->row;
    if (!(is_page_blank(g, at / SIZE) || f->log_erase(at / SIZE)) || !f->log_write(at, from, SIZE)) return f->write(sector, from);
    g->row++;
    g->seq = r.seq;
    const bool is_kept = f->log_write(row_at(g->page, row), &r, sizeof r);
    const bool good = f->write(sector, from);
    /* An entry left open would be written again over what comes after it. */
    if ((good || !is_kept) && !mark_done(g, g->page, row)) g->has_log = false;
    return good;
}

/* The table on flash is FatFs's own word at the moment it writes it: it keeps one sector of it in memory and gives a
 * cluster to a file there before it writes into the cluster. */
static void hear_table(foil_guard_t *g, uint32_t s, const uint8_t *from)
{
    memcpy(g->table + s * SIZE, from, SIZE);
    const uint32_t at = s * SIZE;
    unsigned c = g->is_small ? (at * 2 + 2) / 3 : at / 2;
    for (; c < g->clusters + 2 && (g->is_small ? c * 3 / 2 : c * 2) + 1 < at + SIZE; c++) set(g->held, c, false);
    g->next = 2;
    g->is_late = true;
    g->late = 0;
}

static bool write_ready(foil_guard_t *g, uint32_t sector, const void *from)
{
    const foil_guard_flash_t *f = g->flash;
    if (!f->read(sector, g->old) || !is_all(g->old, 0xff, SIZE)) return false;
    /* A cell that was erased only half can read as blank. */
    return f->fill(sector, from) && f->read(sector, g->old) && !memcmp(g->old, from, SIZE);
}

/* `c` is about to be written in a long row of them. Those behind it are free, so the whole block is erased with it. */
static bool erase_block(foil_guard_t *g, unsigned c)
{
    if (!g->flash->erase_block || c + FOIL_GUARD_BLOCK > g->clusters + 2) return false;
    for (unsigned i = c + 1; i < c + FOIL_GUARD_BLOCK; i++) if (link_in(g, g->table, i) || bit(g->held, i) || bit(g->blank, i)) return false;
    if (!g->flash->erase_block(g->data_from + c - 2)) return false;
    for (unsigned i = c + 1; i < c + FOIL_GUARD_BLOCK; i++) set(g->blank, i, true);
    return true;
}

bool foil_guard_write(foil_guard_t *g, uint32_t sector, const void *from)
{
    if (g->is_fat && sector >= g->data_from && g->table) {
        const unsigned c = sector - g->data_from + 2;
        if (c < g->clusters + 2) {
            bool was_blank = bit(g->blank, c);
            g->run = c == g->last + 1 ? g->run + 1 : 0;
            g->last = c;
            enum { ROW = 4 }; /* a save is shorter, and would erase a block for nothing */
            if (!was_blank && g->run >= ROW && !is_folder(g, from)) was_blank = erase_block(g, c);
            set(g->held, c, true);
            set(g->blank, c, false);
            /* A folder whose place was blank loses nothing when it is cut: it is not named anywhere yet. */
            if (was_blank && write_ready(g, sector, from)) return true;
        }
    }
    if (g->is_fat && (sector < g->data_from || is_folder(g, from))) {
        const uint32_t s = sector - g->fat_from;
        if (g->table && sector >= g->fat_from && s < g->fats * g->fat_size) {
            if (s >= g->fat_size) return g->is_late = true, g->late = 0, true;
            hear_table(g, s, from);
        }
        return write_logged(g, sector, from);
    }
    return g->flash->write(sector, from);
}

bool foil_guard_prepare(foil_guard_t *g)
{
    if (!g->is_fat || !g->has_log || !g->flash->erase || !g->flash->fill) return false;
    const size_t map = (g->clusters + 2) / 8 + 1;
    uint8_t *table = malloc(g->fat_size * SIZE), *maps = calloc(2, map);
    bool good = table && maps;
    for (uint32_t s = 0; good && s < g->fat_size; s++) good = g->flash->read(g->fat_from + s, table + s * SIZE);
    if (!good) return free(table), free(maps), false;
    g->table = table, g->held = maps, g->blank = maps + map;
    g->next = 2;
    g->is_late = g->fats > 1;
    g->late = 0;
    return true;
}

bool foil_guard_step(foil_guard_t *g)
{
    const foil_guard_flash_t *f = g->flash;
    if (!g->table || !g->has_log) return false;
    /* The copy of the last entry stays; those before it have been done with. */
    for (uint32_t i = 1; i < FOIL_GUARD_COPIES; i++) {
        const uint32_t page = copy_at(g->seq + i) / SIZE;
        if (!is_page_blank(g, page)) return f->log_erase(page);
    }
    enum { LOOK = 16 };
    for (int looked = 0; g->next < g->clusters + 2; g->next++) {
        const unsigned c = g->next;
        const uint32_t sector = g->data_from + c - 2;
        if (link_in(g, g->table, c) || bit(g->held, c) || bit(g->blank, c)) continue;
        if (looked++ == LOOK) return true;
        if (!f->read(sector, g->old)) return false;
        const bool was_blank = is_all(g->old, 0xff, SIZE);
        if (!was_blank && !erase_block(g, c) && !f->erase(sector)) return false;
        set(g->blank, c, true);
        if (!was_blank) return true;
    }
    if (g->is_late && g->fats > 1) {
        for (; g->late < g->fat_size; g->late++) {
            const uint32_t sector = g->fat_from + g->fat_size + g->late;
            const uint8_t *now = g->table + g->late * SIZE;
            if (!f->read(sector, g->old)) return false;
            if (memcmp(g->old, now, SIZE)) return f->write(sector, now);
        }
    }
    g->is_late = false;
    return false;
}

typedef struct {
    foil_guard_t *g;
    foil_guard_mended_t *mended;
    uint8_t *table, *sector, *owned;
    uint16_t folders[FOLDERS_MOST];
    int waiting;
    bool is_sure; /* every file was seen, so what none of them owns is free */
} walk_t;

static unsigned next_of(const walk_t *w, unsigned cluster) { return link_in(w->g, w->table, cluster); }
/* The sectors of the table it was in are put down in `changed`. */
static void set_free(walk_t *w, unsigned cluster, uint8_t *changed)
{
    const uint32_t at = w->g->is_small ? cluster * 3 / 2 : cluster * 2;
    uint8_t *e = w->table + at;
    if (!w->g->is_small) e[0] = e[1] = 0;
    else if (cluster & 1) e[0] &= 0x0f, e[1] = 0;
    else e[0] = 0, e[1] &= 0xf0;
    changed[at / SIZE] = changed[(at + 1) / SIZE] = 1;
}
static bool is_owned(const walk_t *w, unsigned c) { return bit(w->owned, c); }
static bool is_cluster(const walk_t *w, unsigned c) { return c >= 2 && c < w->g->clusters + 2; }

static void own(walk_t *w, unsigned c) { set(w->owned, c, true); }

/* How much of the file is left when its chain ends before it does, or its size. A piece of the table left empty reads as
 * if every file in it ended at once. What followed lies anywhere on the flash, and a guess would pass for the file. */
static uint32_t own_file(walk_t *w, unsigned c, uint32_t size)
{
    uint32_t has = 0;
    for (; is_cluster(w, c) && !is_owned(w, c); c = next_of(w, c), has += SIZE) own(w, c);
    return c >= 0xfff8 && has < size ? has : size;
}

/* False at the end of the folder. */
static bool mend_folder(walk_t *w, uint32_t sector, bool *good)
{
    int out = 0, cut = 0;
    bool goes_on = true;
    if (!w->g->flash->read(sector, w->sector)) return *good = false;
    for (int i = 0; i < SIZE; i += ENTRY) {
        uint8_t *e = w->sector + i;
        if (!e[0]) {
            goes_on = false;
            break;
        }
        if (!is_entry(w->g, e)) {
            e[0] = 0xe5;
            out++;
            continue;
        }
        if (e[0] == 0xe5 || e[0] == '.' || e[11] == 0x0f || e[11] & 8) continue;
        const unsigned first = half(e + 26);
        if (!(e[11] & 16)) {
            const uint32_t size = word(e + 28), has = first ? own_file(w, first, size) : size;
            if (has == size) continue;
            e[28] = has, e[29] = has >> 8, e[30] = has >> 16, e[31] = has >> 24;
            cut++;
        }
        else if (!is_cluster(w, first)) continue;
        else if (w->waiting < FOLDERS_MOST) w->folders[w->waiting++] = first;
        else w->is_sure = false;
    }
    if ((out || cut) && !write_logged(w->g, sector, w->sector)) *good = false;
    w->mended->entries += out;
    w->mended->cut += cut;
    return goes_on;
}

static bool give_back(walk_t *w)
{
    foil_guard_t *g = w->g;
    bool good = true;
    uint8_t *changed = calloc(1, g->fat_size);
    if (!changed) return false;
    for (unsigned c = 2; is_cluster(w, c); c++) {
        if (is_owned(w, c) || !next_of(w, c) || next_of(w, c) == 0xfff7) continue;
        set_free(w, c, changed);
        w->mended->freed++;
    }
    for (uint32_t s = 0; s < g->fat_size; s++)
        for (uint32_t n = 0; changed[s] && n < g->fats; n++)
            good = write_logged(g, g->fat_from + n * g->fat_size + s, w->table + s * SIZE) && good;
    free(changed);
    return good;
}

bool foil_guard_mend(foil_guard_t *g, foil_guard_mended_t *mended)
{
    if (!g->is_fat) return false;
    walk_t *w = calloc(1, sizeof *w);
    bool good = w != NULL;
    if (w) {
        *w = (walk_t) {.g = g, .mended = mended, .is_sure = true};
        w->table = malloc(g->fat_size * SIZE);
        w->sector = malloc(SIZE);
        w->owned = calloc(1, (g->clusters + 2) / 8 + 1);
        good = w->table && w->sector && w->owned;
    }
    for (uint32_t s = 0; good && s < g->fat_size; s++) good = g->flash->read(g->fat_from + s, w->table + s * SIZE);
    for (uint32_t s = g->root_from; good && s < g->data_from && mend_folder(w, s, &good);) s++;
    while (good && w->waiting) {
        unsigned c = w->folders[--w->waiting];
        for (bool goes_on = true; good && is_cluster(w, c); c = next_of(w, c)) {
            if (is_owned(w, c)) {
                w->is_sure = false; /* two folders in one place: nothing here is certain */
                break;
            }
            own(w, c);
            if (goes_on) goes_on = mend_folder(w, g->data_from + c - 2, &good);
        }
    }
    if (good && w->is_sure) good = give_back(w);
    if (w) free(w->table), free(w->sector), free(w->owned);
    free(w);
    return good;
}
