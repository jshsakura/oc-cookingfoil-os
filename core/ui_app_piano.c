/* A piano for as many fingers as the glass tells apart. A finger that slides plays every key it comes over. Only on the tablet. */
#ifdef FOIL_TABLET

#include <string.h>

#include "chime.h"
#include "fingers.h"
#include "music.h"
#include "ui_kit.h"

/* The card of the page is its own: the keys lie on it, under its head. */
enum { SIDE = 34, TOP = UI_WIDE_TOP, FOOT = 28, AIR = 12, GAP = 6, MOST = 24 };
static const uint8_t WHITE[7] = {0, 2, 4, 5, 7, 9, 11};
/* Halves above C5 to hertz; the speaker is too small for much lower. */
static const uint16_t HERTZ[MOST] = {523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988,
                                     1047, 1109, 1175, 1245, 1319, 1397, 1480, 1568, 1661, 1760, 1865, 1976};
static const char *const NAMES[7] = {"Do", "Re", "Mi", "Fa", "Sol", "La", "Ti"};
static const uint32_t COLORS[7] = {0xe5484d, 0xff8a3d, 0xffc23d, 0x3bb273, 0x3b9eff, 0x5b6cf0, 0xb06cf6};

static struct {
    lv_obj_t *key[MOST];
    lv_area_t at[MOST];
    bool is_black[MOST], is_down[MOST];
    int8_t under[FOIL_FINGERS]; /* the key each finger is on, -1 for none */
    foil_hand_t hand;
    bool stands;
} p;

static int key_at(int x, int y)
{
    int found = -1;
    for (int i = 0; i < MOST; i++) {
        if (!p.key[i] || x < p.at[i].x1 || x > p.at[i].x2 || y < p.at[i].y1 || y > p.at[i].y2) continue;
        if (p.is_black[i]) return i; /* it lies on the others */
        found = i;
    }
    return found;
}

static uint32_t color_of(int i) { return p.is_black[i] ? 0x1c1c22 : 0xffffff; }

static uint32_t lit(int i)
{
    for (int k = 6; k >= 0; k--) if (i % 12 >= WHITE[k]) return COLORS[k];
    return COLORS[0];
}

static void tick(bool showing)
{
    port_point_t points[FOIL_FINGERS];
    bool down[MOST] = {false};
    int8_t under[FOIL_FINGERS];
    if (!showing || !p.stands) {
        p.hand.count = 0;
        p.stands = false;
        return;
    }
    foil_hand_see(&p.hand, points, port_touch(points, FOIL_FINGERS));
    if (p.hand.count) lv_display_trigger_activity(NULL);
    memset(under, -1, sizeof under);
    for (int i = 0; i < p.hand.count; i++) {
        const foil_finger_t *f = &p.hand.at[i];
        const int k = key_at(f->x, f->y);
        under[f->id] = (int8_t) k;
        if (k < 0) continue;
        down[k] = true;
        if (f->is_new || p.under[f->id] != k) foil_chime_note(HERTZ[k]);
    }
    memcpy(p.under, under, sizeof under);
    for (int i = 0; i < MOST; i++) {
        if (!p.key[i] || down[i] == p.is_down[i]) continue;
        p.is_down[i] = down[i];
        lv_obj_set_style_bg_color(p.key[i], C(down[i] ? lit(i) : color_of(i)), 0);
    }
}

static void lay(int i, int x, int y, int w, int h, bool is_black)
{
    p.is_black[i] = is_black;
    lv_obj_t *o = ui_box(ui.root, 0, 0, 1, 1, color_of(i), 0);
    lv_obj_set_style_radius(o, 12, 0);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
    p.key[i] = o;
    p.at[i] = (lv_area_t) {ui.page_x + x - (is_black ? 0 : GAP / 2), y, ui.page_x + x + w + (is_black ? 0 : GAP / 2) - 1, y + h - 1};
}

static void screen(void)
{
    /* Two octaves: side by side, or one over the other with the higher one above. */
    const int rows = ui_tall() ? 2 : 1, across = 14 / rows, high = (ui.page_h - TOP - FOOT - AIR * (rows - 1)) / rows;
    const int step = (ui.page_w - 2 * SIDE + GAP) / across;
    ui_head("Piano");
    memset(&p, 0, sizeof p);
    memset(p.under, -1, sizeof p.under);
    foil_music_quiet();
    /* What they lie on shows between them: white keys on a white card would be none. */
    ui_slab(ui.root, SIDE - GAP, TOP - GAP, across * step - GAP + 2 * GAP, ui.page_h - TOP - FOOT + 2 * GAP, ui.T->card, 16);
    for (int n = 0; n < 14; n++) {
        const int octave = n / 7, i = octave * 12 + WHITE[n % 7], y = rows == 2 ? TOP + (1 - octave) * (high + AIR) : TOP;
        lay(i, SIDE + n % across * step, y, step - GAP, high, false);
        lv_obj_t *dot = ui_box(p.key[i], 0, 0, 1, 1, COLORS[n % 7], R_PILL);
        lv_obj_set_size(dot, 16, 16);
        lv_obj_align(dot, LV_ALIGN_BOTTOM_MID, 0, -62);
        lv_obj_align(ui_text(p.key[i], NAMES[n % 7], &foil_text_20, INK), LV_ALIGN_BOTTOM_MID, 0, -22);
    }
    for (int n = 0; n < 14; n++) {
        if (n % 7 == 2 || n % 7 == 6) continue; /* none between Mi and Fa, Ti and Do */
        const int octave = n / 7, w = step * 6 / 10, y = rows == 2 ? TOP + (1 - octave) * (high + AIR) : TOP;
        lay(octave * 12 + WHITE[n % 7] + 1, SIDE + (n % across + 1) * step - GAP / 2 - w / 2, y, w, high * 56 / 100, true);
    }
    p.stands = true;
}

const ui_app_t ui_app_piano = {.image = &foil_icon_media, .name = "Piano", .screen = screen, .tick = tick};

#endif
