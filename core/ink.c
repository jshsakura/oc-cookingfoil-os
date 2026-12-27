#include "ink.h"

#include <string.h>

#include "port.h"
#include "src/font/fmt_txt/lv_font_fmt_txt_private.h"

/* rust/inkpress */
bool inkpress_unpack(const uint8_t *model, size_t model_size, const uint8_t *data, size_t size, uint32_t w, uint32_t h, uint8_t *out, size_t out_size);

/* The letters drawn lately, unpacked, two pixels a byte: a screen shows the same few again and
 * again. A letter of the larger size takes some 260 bytes. */
#define SLOTS 256
#define ROOM 344
static FOIL_FAR struct {
    const void *font;
    uint32_t letter;
    uint8_t px[ROOM];
} lately[SLOTS];

const void *foil_ink_bitmap(lv_font_glyph_dsc_t *g, lv_draw_buf_t *out)
{
    const lv_font_fmt_txt_dsc_t *font = g->resolved_font->dsc;
    const uint32_t letter = g->gid.index;
    if (!letter || !out) return NULL;
    const lv_font_fmt_txt_glyph_dsc_t *shape = &font->glyph_dsc[letter];
    const uint32_t w = shape->box_w, h = shape->box_h;
    if (!w || !h || (w * h + 1) / 2 > ROOM) return NULL;
    /* Neighbours in the alphabet get slots of their own; two fonts lie apart. */
    const uint32_t slot = (letter + (uint32_t) ((uintptr_t) font >> 4)) % SLOTS;
    if (lately[slot].font != font || lately[slot].letter != letter) {
        uint32_t head[2]; /* bytes in all, bytes of the model */
        memcpy(head, font->glyph_bitmap, sizeof head);
        lately[slot].font = NULL;
        if (!inkpress_unpack(font->glyph_bitmap + 8, head[1], font->glyph_bitmap + shape->bitmap_index, head[0] - shape->bitmap_index, w, h, lately[slot].px, ROOM)) return NULL;
        lately[slot].font = font;
        lately[slot].letter = letter;
    }
    const uint8_t *px = lately[slot].px;
    const uint32_t stride = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_A8);
    for (uint32_t y = 0, i = 0; y < h; y++) {
        uint8_t *to = out->data + y * stride;
        for (uint32_t x = 0; x < w; x++, i++) to[x] = (uint8_t) ((i & 1 ? px[i >> 1] & 15 : px[i >> 1] >> 4) * 17);
    }
    lv_draw_buf_flush_cache(out, NULL);
    return out;
}
