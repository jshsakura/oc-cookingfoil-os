#include "cat_picture.h"

#include "engine.h"
#include "webp/decode.h"

static uint16_t *pixels;
static lv_image_dsc_t picture = {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = CAT_SIDE, .h = CAT_SIDE, .stride = CAT_SIDE * 2},
                                 .data_size = CAT_SIDE * CAT_SIDE * 2};

const lv_image_dsc_t *foil_cat_picture_dsc(void)
{
    if (!pixels) pixels = foil_big_alloc(CAT_SIDE * CAT_SIDE * 2);
    picture.data = (const uint8_t *) pixels;
    return pixels ? &picture : NULL;
}

bool foil_cat_picture(const foil_part_t *part)
{
    const int all = part->w * part->h;
    uint8_t *rgb = pixels ? foil_big_alloc((size_t) all * 3) : NULL;
    const bool good = rgb && WebPDecodeRGBInto(part->webp, part->size, rgb, (size_t) all * 3, part->w * 3) != NULL;
    /* To the nearest colour the glass has, or the dark greys turn green. */
    for (int i = 0; good && i < all; i++) {
        const uint8_t *p = rgb + i * 3;
        pixels[(part->y + i / part->w) * CAT_SIDE + part->x + i % part->w] = (uint16_t) ((p[0] * 31 + 127) / 255 << 11 | (p[1] * 63 + 127) / 255 << 5 | (p[2] * 31 + 127) / 255);
    }
    foil_big_free(rgb);
    return good;
}

void foil_cat_picture_free(void)
{
    foil_big_free(pixels);
    pixels = NULL;
}
