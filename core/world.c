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
bool foil_outline_measure(const uint8_t *data, size_t size, uint32_t letter, float dots, place_t *out);
bool foil_outline_draw(const uint8_t *data, size_t size, uint32_t letter, float dots, const place_t *place, uint8_t *out, size_t stride, float *sum);

/* What was measured and drawn lately. A page of a store shows some hundred letters. */
#define SLOTS 256
static FOIL_FAR struct {
    uint32_t letter;
    int32_t dots;
    place_t place;
    uint8_t *px; /* one byte a dot, w a row; NULL until it is drawn */
} lately[SLOTS];

/* Asked for at every letter, so it is kept from the first one on. */
static const uint8_t *ink(size_t *size)
{
    static const uint8_t *data;
    static size_t whole;
    if (!data) data = port_asset("world.ink", &whole);
    return *size = whole, data;
}

static bool measured(const lv_font_t *font, uint32_t letter, int *slot)
{
    const int32_t dots = (int32_t) (intptr_t) font->user_data;
    *slot = (int) ((letter + (uint32_t) dots * 37) % SLOTS);
    if (lately[*slot].letter == letter && lately[*slot].dots == dots) return true;
    size_t n = 0;
    const uint8_t *data = ink(&n);
    place_t place;
    if (!data || !foil_outline_measure(data, n, letter, (float) dots, &place)) return false;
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
        size_t n = 0;
        const uint8_t *data = ink(&n);
        uint8_t *px = malloc((size_t) (p->w * p->h));
        float *sum = malloc(sizeof *sum * (size_t) ((p->w + 2) * p->h + 1));
        const bool good = data && px && sum &&
                          foil_outline_draw(data, n, g->gid.index, (float) lately[slot].dots, p, px, (size_t) p->w, sum);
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
