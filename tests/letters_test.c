/* Every letter the interface may have to write is drawn, by every font it writes with: all
 * 11,172 syllables, the single letters, ASCII and the Latin of the languages nearby. */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "ui_kit.h"

static bool drawn(const lv_font_t *font, uint32_t letter, lv_draw_buf_t *room)
{
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(font, &g, letter, 0) || g.is_placeholder || !g.adv_w) return false;
    if (letter == ' ' || letter == 0xa0 || letter == 0xad || letter == 0x3164) return true;
    if (!g.box_w || !g.box_h || g.box_w > room->header.w || g.box_h > room->header.h) return false;
    lv_draw_buf_reshape(room, LV_COLOR_FORMAT_A8, g.box_w, g.box_h, 0);
    const lv_draw_buf_t *px = lv_font_get_glyph_bitmap(&g, room);
    int ink = 0;
    for (uint32_t y = 0; px && y < g.box_h; y++) for (uint32_t x = 0; x < g.box_w; x++) ink += px->data[y * px->header.stride + x] > 60;
    lv_font_glyph_release_draw_data(&g);
    lv_draw_buf_reshape(room, LV_COLOR_FORMAT_A8, 128, 128, 0);
    return ink > 0;
}

static int range(const char *name, const lv_font_t *font, uint32_t from, uint32_t to, lv_draw_buf_t *room, const char *what)
{
    int lost = 0;
    uint32_t first = 0;
    for (uint32_t c = from; c <= to; c++) if (!drawn(font, c, room) && !lost++) first = c;
    if (lost) printf("%-8s %-10s %d missing, the first U+%04X\n", name, what, lost, (unsigned) first);
    return lost;
}

int foil_letters_test(void)
{
    lv_draw_buf_t *room = lv_draw_buf_create(128, 128, LV_COLOR_FORMAT_A8, 0);
    static const int SIZES[] = {0, 1, 11, 12, 15, 16, 17, 22, 28, 29, 42};
    int bad = 0;
    for (size_t i = 0; i < sizeof SIZES / sizeof *SIZES; i++) {
        char name[12];
        const lv_font_t *font = SIZES[i] == 0 ? &foil_text_20 : SIZES[i] == 1 ? &foil_bold_25 : ui_font(SIZES[i]);
        snprintf(name, sizeof name, SIZES[i] == 0 ? "text 20" : SIZES[i] == 1 ? "bold 25" : "size %d", SIZES[i]);
        bad += range(name, font, 0x20, 0x7e, room, "ascii");
        bad += range(name, font, 0xa1, 0x17f, room, "latin");
        bad += range(name, font, 0x3131, 0x3163, room, "letters");
        bad += range(name, font, 0xac00, 0xd7a3, room, "syllables");
        for (const uint16_t *p = (const uint16_t[]) {0xb7, 0x2013, 0x2018, 0x2019, 0x201c, 0x201d, 0x2026, 0}; *p; p++) bad += range(name, font, *p, *p, room, "marks");
        /* A title in any language: kana, every Chinese character, Greek, Cyrillic, Vietnamese, signs. */
        static const uint32_t WORLD[][2] = {{0x391, 0x3a1}, {0x3b1, 0x3c9}, {0x400, 0x45f}, {0x1ea0, 0x1ef9}, {0x2190, 0x2193}, {0x2460, 0x2473},
                                            {0x25a0, 0x25a1}, {0x2605, 0x2606}, {0x2660, 0x2667}, {0x3001, 0x3003}, {0x3008, 0x3011}, {0x3041, 0x3096}, {0x30a1, 0x30ff},
                                            {0xff01, 0xff5e}};
        for (size_t k = 0; k < sizeof WORLD / sizeof *WORLD; k++) bad += range(name, font, WORLD[k][0], WORLD[k][1], room, "world");
        bad += range(name, font, 0x4e00, i < 2 ? 0x9fef : 0x50ff, room, "chinese");
    }
    printf("letters %s\n", bad ? "WRONG" : "ok");
    return bad;
}
