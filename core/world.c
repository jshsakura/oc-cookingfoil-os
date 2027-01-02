#include "world.h"

#include <stdlib.h>
#include <string.h>

#include "assets.h"
#include "port.h"

/* rust/inkpress */
typedef struct {
    int32_t width; /* 16ths of a dot */
    int32_t x, y, w, h;
} place_t;
size_t foil_outline_table(const uint8_t first[12]);
bool foil_outline_find(const uint8_t *table, size_t table_size, uint32_t letter, size_t *at, size_t *size);
bool foil_outline_measure(const uint8_t *table, size_t table_size, const uint8_t *ink, size_t ink_size, uint32_t letter, float dots, place_t *out);
bool foil_outline_draw(const uint8_t *table, size_t table_size, const uint8_t *ink, size_t ink_size, uint32_t letter, float dots, const place_t *place, uint8_t *out, size_t stride, float *sum);

/* What was measured and drawn lately. A page of a store shows some hundred letters. */
#define SLOTS 256
static FOIL_FAR struct {
    uint32_t letter;
    int32_t dots;
    place_t place;
    uint8_t *px; /* one byte a dot, w a row; NULL until it is drawn */
} lately[SLOTS];

#define INK "world.ink"
#define LETTER_MOST 1024

/* The typeface is 1.8 MB, and a letter of it under a kilobyte: what tells where each lies is kept, and the letter that
 * is wanted is fetched. */
static uint8_t *table;
static size_t table_size;
static struct {
    uint32_t letter;
    size_t size;
    uint8_t *ink;
} here;

static bool fetch(uint32_t letter)
{
    static bool looked;
    if (!looked) {
        uint8_t first[12];
        looked = true;
        table_size = port_asset_read(INK, 0, first, sizeof first) ? foil_outline_table(first) : 0;
        table = table_size ? foil_big_alloc(table_size) : NULL;
        here.ink = foil_big_alloc(LETTER_MOST);
        if (table && !port_asset_read(INK, 0, table, table_size)) foil_big_free(table), table = NULL;
    }
    if (!table || !here.ink) return false;
    if (here.size && here.letter == letter) return true;
    size_t at;
    here.size = 0;
    if (!foil_outline_find(table, table_size, letter, &at, &here.size)) return here.size = 0, false;
    here.letter = letter;
    if (here.size > LETTER_MOST || !port_asset_read(INK, at, here.ink, here.size)) here.size = 0;
    return here.size != 0;
}

static bool measured(const lv_font_t *font, uint32_t letter, int *slot)
{
    const int32_t dots = (int32_t) (intptr_t) font->user_data;
    *slot = (int) ((letter + (uint32_t) dots * 37) % SLOTS);
    if (lately[*slot].letter == letter && lately[*slot].dots == dots) return true;
    place_t place;
    if (!fetch(letter) || !foil_outline_measure(table, table_size, here.ink, here.size, letter, (float) dots, &place)) return false;
    free(lately[*slot].px);
    lately[*slot].px = NULL;
    lately[*slot].letter = letter;
    lately[*slot].dots = dots;
    lately[*slot].place = place;
    return true;
}

static bool glyph(const lv_font_t *font, lv_font_glyph_dsc_t *out, uint32_t letter, uint32_t next)
{
    (void) next;
    int slot;
    if (letter < 0x100 || !measured(font, letter, &slot)) return false;
    const place_t *p = &lately[slot].place;
    out->adv_w = (uint16_t) ((p->width + 8) >> 4);
    out->box_w = (uint16_t) p->w;
    out->box_h = (uint16_t) p->h;
    out->ofs_x = (int16_t) p->x;
    out->ofs_y = (int16_t) p->y;
    out->stride = 0;
    out->format = p->w ? LV_FONT_GLYPH_FORMAT_A8 : LV_FONT_GLYPH_FORMAT_NONE;
    out->is_placeholder = false;
    out->gid.index = letter;
    return true;
}

static const void *bitmap(lv_font_glyph_dsc_t *g, lv_draw_buf_t *out)
{
    int slot;
    if (!out || !measured(g->resolved_font, g->gid.index, &slot)) return NULL;
    const place_t *p = &lately[slot].place;
    if (p->w <= 0 || p->h <= 0) return NULL;
    if (!lately[slot].px) {
        uint8_t *px = malloc((size_t) (p->w * p->h));
        float *sum = malloc(sizeof *sum * (size_t) ((p->w + 2) * p->h + 1));
        const bool good = px && sum && fetch(g->gid.index) &&
                          foil_outline_draw(table, table_size, here.ink, here.size, g->gid.index, (float) lately[slot].dots, p, px, (size_t) p->w, sum);
        free(sum);
        if (!good) {
            free(px);
            return NULL;
        }
        lately[slot].px = px;
    }
    const uint32_t stride = lv_draw_buf_width_to_stride((uint32_t) p->w, LV_COLOR_FORMAT_A8);
    for (int y = 0; y < p->h; y++) memcpy(out->data + (uint32_t) y * stride, lately[slot].px + y * p->w, (size_t) p->w);
    lv_draw_buf_flush_cache(out, NULL);
    return out;
}

void foil_world_font(lv_font_t *font, int size)
{
    *font = (lv_font_t) {.get_glyph_dsc = glyph, .get_glyph_bitmap = bitmap, .line_height = size * 5 / 4, .base_line = size / 4,
                         .user_data = (void *) (intptr_t) size};
}
