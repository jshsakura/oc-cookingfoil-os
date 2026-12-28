#include "banner.h"

#include "engine.h"
#include "webp/decode.h"

static lv_image_dsc_t made[BANNER_PARTS];

/* RGB565 and a plane of alpha behind it. */
static bool colours(const foil_part_t *p, const uint8_t *rgba, uint8_t *out)
{
    const int all = p->w * p->h;
    uint16_t *px = (uint16_t *) (void *) out;
    for (int i = 0; i < all; i++, rgba += 4) {
        /* To the nearest colour the glass has, or the dark greys turn green. */
        px[i] = (uint16_t) ((rgba[0] * 31 + 127) / 255 << 11 | (rgba[1] * 63 + 127) / 255 << 5 | (rgba[2] * 31 + 127) / 255);
        out[all * 2 + i] = rgba[3];
    }
    return true;
}

const lv_image_dsc_t *foil_banner(int part)
{
    if (part < 0 || part >= BANNER_PARTS) return NULL;
    lv_image_dsc_t *d = &made[part];
    if (d->data) return d;
    const foil_part_t *p = &foil_banner_parts[part];
    const bool is_words = part >= BANNER_GREET;
    const size_t all = (size_t) p->w * (size_t) p->h, size = all * (is_words ? 1 : 3);
    uint8_t *rgba = foil_big_alloc(all * 4), *out = foil_big_alloc(size);
    bool good = rgba && out && WebPDecodeRGBAInto(p->webp, p->size, rgba, all * 4, p->w * 4);
    if (good && is_words) {
        for (size_t i = 0; i < all; i++) out[i] = rgba[i * 4];
    } else if (good) {
        good = colours(p, rgba, out);
    }
    foil_big_free(rgba);
    if (!good) return foil_big_free(out), NULL;
    *d = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = is_words ? LV_COLOR_FORMAT_A8 : LV_COLOR_FORMAT_RGB565A8,
                               .w = (uint32_t) p->w, .h = (uint32_t) p->h, .stride = (uint32_t) p->w * (is_words ? 1 : 2)},
                           .data_size = (uint32_t) size, .data = out};
    return d;
}
