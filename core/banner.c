#include "banner.h"

#include "engine.h"
#include "src/misc/cache/instance/lv_image_cache.h"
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

/* Two sizes of each: while the card is made anew in another one, the glass may still show the one before. */
static struct { lv_image_dsc_t d; int side, x, y; unsigned used; } small[BANNER_GREET][2];

/* Between four dots, each weighed with how much of it is there. The dots of all parts lie on one grid, his, so that a
 * lid stays on its eye. */
static void shrink(const lv_image_dsc_t *from, const foil_part_t *p, int side, int x0, int y0, int w, int h, uint8_t *out)
{
    const int fw = p->w, fh = p->h;
    const uint16_t *px = (const uint16_t *) (const void *) from->data;
    const uint8_t *is = from->data + (size_t) fw * (size_t) fh * 2;
    uint16_t *to = (uint16_t *) (void *) out;
    uint8_t *much = out + (size_t) w * (size_t) h * 2;
    for (int y = 0; y < h; y++) {
        /* In 256ths of a dot of the part. */
        const int v = (int) (((int64_t) (2 * (y0 + y) + 1) * BANNER_SIDE * 128) / side) - 128 - p->y * 256, row = v >> 8, fv = v & 255;
        for (int x = 0; x < w; x++) {
            const int u = (int) (((int64_t) (2 * (x0 + x) + 1) * BANNER_SIDE * 128) / side) - 128 - p->x * 256, col = u >> 8, fu = u & 255;
            uint32_t r = 0, g = 0, b = 0, a = 0;
            for (int i = 0; i < 4; i++) {
                const int cx = col + (i & 1), cy = row + (i >> 1);
                if (cx < 0 || cy < 0 || cx >= fw || cy >= fh) continue;
                const uint32_t k = (uint32_t) ((i & 1 ? fu : 256 - fu) * (i >> 1 ? fv : 256 - fv)) * is[cy * fw + cx] >> 8;
                const uint16_t c = px[cy * fw + cx];
                r += k * (c >> 11), g += k * (c >> 5 & 63), b += k * (c & 31), a += k;
            }
            const uint32_t half = a / 2;
            *to++ = a ? (uint16_t) ((r + half) / a << 11 | (g + half) / a << 5 | (b + half) / a) : 0;
            *much++ = (uint8_t) ((a + 128) >> 8);
        }
    }
}

const lv_image_dsc_t *foil_banner_at(int part, int side, int *x, int *y)
{
    static unsigned uses;
    if (part < 0 || part >= BANNER_GREET || side <= 0) return NULL;
    const foil_part_t *p = &foil_banner_parts[part];
    if (side == BANNER_SIDE) return *x = p->x, *y = p->y, foil_banner(part);
    int at = small[part][0].used <= small[part][1].used ? 0 : 1;
    for (int i = 0; i < 2; i++) if (small[part][i].d.data && small[part][i].side == side) at = i;
    if (!small[part][at].d.data || small[part][at].side != side) {
        const lv_image_dsc_t *from = foil_banner(part);
        if (!from) return NULL;
        const int x0 = p->x * side / BANNER_SIDE, y0 = p->y * side / BANNER_SIDE;
        const int w = ((p->x + p->w) * side + BANNER_SIDE - 1) / BANNER_SIDE - x0, h = ((p->y + p->h) * side + BANNER_SIDE - 1) / BANNER_SIDE - y0;
        const size_t size = (size_t) w * (size_t) h * 3;
        uint8_t *out = foil_big_alloc(size);
        if (!out) return NULL;
        shrink(from, p, side, x0, y0, w, h, out);
        lv_image_cache_drop(&small[part][at].d);
        foil_big_free((void *) (uintptr_t) small[part][at].d.data);
        small[part][at].side = side, small[part][at].x = x0, small[part][at].y = y0;
        small[part][at].d = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .w = (uint32_t) w, .h = (uint32_t) h, .stride = (uint32_t) w * 2},
                                              .data_size = (uint32_t) size, .data = out};
    }
    small[part][at].used = ++uses;
    *x = small[part][at].x, *y = small[part][at].y;
    return &small[part][at].d;
}
