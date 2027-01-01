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

/* The library writes three bytes a dot, which for the whole glass is 650 KB in one piece. Where that is not to be had
 * the picture comes in bands: each is unpacked from the top again, so it takes longer, but it comes. */
enum { BANDS_MOST = 16 };

static bool band(WebPDecoderConfig *config, const uint8_t *webp, size_t size, int w, int y, int h, uint8_t *rgb, uint16_t *to, int stride)
{
    config->options.use_cropping = 1;
    config->options.crop_left = 0, config->options.crop_top = y, config->options.crop_width = w, config->options.crop_height = h;
    config->output.colorspace = MODE_RGB;
    config->output.is_external_memory = 1;
    config->output.u.RGBA = (WebPRGBABuffer) {.rgba = rgb, .stride = w * 3, .size = (size_t) w * (size_t) h * 3};
    if (WebPDecode(webp, size, config) != VP8_STATUS_OK) return false;
    /* To the nearest colour the glass has, or the dark greys turn green. */
    for (int i = 0; i < w * h; i++) {
        const uint8_t *p = rgb + i * 3;
        to[(y + i / w) * stride + i % w] = (uint16_t) ((p[0] * 31 + 127) / 255 << 11 | (p[1] * 63 + 127) / 255 << 5 | (p[2] * 31 + 127) / 255);
    }
    return true;
}

bool foil_webp_dots(const uint8_t *webp, size_t size, int w, int h, uint16_t *to, int stride)
{
    for (int bands = 1; bands <= BANDS_MOST; bands *= 2) {
        const int high = ((h + bands - 1) / bands + 1) & ~1; /* the library begins a band on an even row */
        uint8_t *rgb = foil_big_alloc((size_t) w * (size_t) high * 3);
        bool good = rgb != NULL;
        for (int y = 0; good && y < h; y += high) {
            WebPDecoderConfig config;
            good = WebPInitDecoderConfig(&config) && band(&config, webp, size, w, y, h - y < high ? h - y : high, rgb, to, stride);
        }
        foil_big_free(rgb);
        if (good) return true;
    }
    return false;
}

bool foil_cat_picture(const foil_part_t *part)
{
    return pixels && foil_webp_dots(part->webp, part->size, part->w, part->h, pixels + part->y * CAT_SIDE + part->x, CAT_SIDE);
}

void foil_cat_picture_free(void)
{
    foil_big_free(pixels);
    pixels = NULL;
}
