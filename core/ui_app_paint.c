/* A sheet to paint on with all fingers at once. The picture stays for the next time. Only on the tablet. */
#ifdef FOIL_TABLET

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "fingers.h"
#include "ui_kit.h"

enum { AIR = 12, BAR = 72, DOT = 42, INKS = 8, RAINBOW = INKS, RUBBER, TOOLS };
enum { K_SIZE = 20, K_MIRROR, K_CLEAR };
#define PAPER 0xffffff
static const uint32_t INK_OF[INKS] = {0x1c1c22, 0xe5484d, 0xff8a3d, 0xffc23d, 0x3bb273, 0x3b9eff, 0x8b5cf6, 0xff7eb6};
static const uint8_t WIDTHS[3] = {5, 11, 22}; /* half of what is painted */

static struct {
    lv_obj_t *sheet, *ring, *mirror, *size;
    uint16_t *dots;
    int w, h, x, y; /* the sheet, and where on the glass it begins */
    int tool, wide;
    bool is_mirrored, is_new;
    float hue[FOIL_FINGERS];
    foil_hand_t hand;
} p = {.tool = RAINBOW, .wide = 1};

static uint16_t packed(uint32_t c) { return (uint16_t) ((c >> 19 & 31) << 11 | (c >> 10 & 63) << 5 | (c >> 3 & 31)); }

/* ---- kept as runs of one colour: a drawing is mostly empty paper */

static void file_name(char *out, size_t size) { snprintf(out, size, "%s/config/paint-%dx%d.run", port_home_dir(), p.w, p.h); }

static void keep(void)
{
    char path[200];
    const size_t all = (size_t) p.w * (size_t) p.h, most = 1024 * 1024;
    uint16_t *runs = p.is_new ? foil_big_alloc(most) : NULL;
    if (!runs) return;
    size_t n = 0, at = 0;
    while (at < all && n + 2 <= most / 2) {
        size_t run = 1;
        while (at + run < all && run < 65535 && p.dots[at + run] == p.dots[at]) run++;
        runs[n++] = (uint16_t) run;
        runs[n++] = p.dots[at];
        at += run;
    }
    file_name(path, sizeof path);
    if (at == all && foil_write_file(path, runs, n * 2)) p.is_new = false;
    foil_big_free(runs);
}

static void take_up(void)
{
    char path[200];
    size_t size = 0, at = 0;
    const size_t all = (size_t) p.w * (size_t) p.h;
    file_name(path, sizeof path);
    uint16_t *runs = (uint16_t *) foil_read_file(path, 1024 * 1024, &size);
    for (size_t i = 0; runs && i + 1 < size / 2; i += 2) {
        for (size_t k = 0; k < runs[i] && at < all; k++) p.dots[at++] = runs[i + 1];
    }
    foil_big_free(runs);
    while (at < all) p.dots[at++] = packed(PAPER);
}

static void sheet_gone(lv_event_t *e)
{
    uint16_t *dots = lv_event_get_user_data(e);
    if (dots == p.dots) {
        keep();
        p.dots = NULL;
        p.sheet = NULL;
    }
    foil_big_free(dots);
}

/* ---- painting */

static uint32_t rainbow(float hue)
{
    float c[3];
    for (int i = 0; i < 3; i++) {
        const float k = fmodf(hue + (float) (2 - i) * 4.0f, 6.0f), up = fabsf(k - 3.0f) - 1.0f;
        c[i] = 60.0f + 195.0f * (up < 0 ? 0 : up > 1 ? 1 : up);
    }
    return (uint32_t) c[2] << 16 | (uint32_t) c[1] << 8 | (uint32_t) c[0];
}

/* Everything nearer than `r` to the line from one point to the other, with a soft edge. */
static void stroke(float ax, float ay, float bx, float by, float r, uint32_t color)
{
    const int x1 = LV_MAX(0, (int) (fminf(ax, bx) - r - 1)), x2 = LV_MIN(p.w - 1, (int) (fmaxf(ax, bx) + r + 1));
    const int y1 = LV_MAX(0, (int) (fminf(ay, by) - r - 1)), y2 = LV_MIN(p.h - 1, (int) (fmaxf(ay, by) + r + 1));
    if (x1 > x2 || y1 > y2) return;
    const float dx = bx - ax, dy = by - ay, len = dx * dx + dy * dy, in = (r - 0.5f) * (r - 0.5f), out = (r + 0.5f) * (r + 0.5f);
    const uint16_t ink = packed(color);
    for (int y = y1; y <= y2; y++) {
        uint16_t *row = p.dots + y * p.w;
        for (int x = x1; x <= x2; x++) {
            const float px = (float) x - ax, py = (float) y - ay;
            float t = len > 0 ? (px * dx + py * dy) / len : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float ex = px - t * dx, ey = py - t * dy, far = ex * ex + ey * ey;
            if (far >= out) continue;
            if (far <= in) {
                row[x] = ink;
                continue;
            }
            const int k = (int) ((r + 0.5f - sqrtf(far)) * 32.0f), was = row[x];
            const int red = (was >> 11) + (((ink >> 11) - (was >> 11)) * k >> 5), green = (was >> 5 & 63) + (((ink >> 5 & 63) - (was >> 5 & 63)) * k >> 5),
                      blue = (was & 31) + (((ink & 31) - (was & 31)) * k >> 5);
            row[x] = (uint16_t) (red << 11 | green << 5 | blue);
        }
    }
    lv_area_t box = {p.x + x1, p.y + y1, p.x + x2, p.y + y2};
    lv_obj_invalidate_area(p.sheet, &box);
    p.is_new = true;
}

static bool is_on(int x, int y) { return x >= p.x && x < p.x + p.w && y >= p.y && y < p.y + p.h; }

static void tick(bool showing)
{
    port_point_t points[FOIL_FINGERS];
    if (!showing || !p.dots || !p.sheet) {
        p.hand.count = 0;
        return;
    }
    foil_hand_see(&p.hand, points, port_touch(points, FOIL_FINGERS));
    if (p.hand.count) lv_display_trigger_activity(NULL);
    for (int i = 0; i < p.hand.count; i++) {
        const foil_finger_t *f = &p.hand.at[i];
        if (!is_on(f->x, f->y) || !is_on(f->was_x, f->was_y)) continue;
        if (!f->is_new && f->x == f->was_x && f->y == f->was_y) continue;
        const float ax = (float) (f->was_x - p.x), ay = (float) (f->was_y - p.y), bx = (float) (f->x - p.x), by = (float) (f->y - p.y);
        if (f->is_new) p.hue[f->id] = (float) f->id * 1.2f;
        p.hue[f->id] = fmodf(p.hue[f->id] + hypotf(bx - ax, by - ay) * 0.006f, 6.0f);
        const uint32_t color = p.tool == RAINBOW ? rainbow(p.hue[f->id]) : p.tool == RUBBER ? PAPER : INK_OF[p.tool];
        const float r = (float) WIDTHS[p.wide] * (p.tool == RUBBER ? 1.8f : 1.0f);
        stroke(ax, ay, bx, by, r, color);
        if (p.is_mirrored) stroke((float) p.w - 1 - ax, ay, (float) p.w - 1 - bx, by, r, color);
    }
}

/* ---- the page */

static void marks(void)
{
    lv_obj_t *on = lv_obj_get_child(lv_obj_get_parent(p.ring), p.tool + 1);
    lv_obj_set_pos(p.ring, lv_obj_get_x_aligned(on) - 5, lv_obj_get_y_aligned(on) - 5);
    lv_obj_set_size(p.size, WIDTHS[p.wide] + 6, WIDTHS[p.wide] + 6);
    lv_obj_center(p.size);
    lv_obj_set_style_bg_color(p.mirror, C(p.is_mirrored ? ui_accent : ui.T->line), 0);
}

static void key(int n)
{
    if (n < TOOLS) p.tool = n;
    else if (n == K_SIZE) p.wide = (p.wide + 1) % 3;
    else if (n == K_MIRROR) p.is_mirrored = !p.is_mirrored;
    else if (n == K_CLEAR && p.dots) {
        for (int i = 0; i < p.w * p.h; i++) p.dots[i] = packed(PAPER);
        p.is_new = true;
        lv_obj_invalidate(p.sheet);
    }
    if (p.sheet) marks();
}

static lv_obj_t *round_key(lv_obj_t *bar, int i, int step, uint32_t color, int code)
{
    lv_obj_t *o = ui_box(bar, 0, 0, 1, 1, color, R_PILL);
    lv_obj_set_size(o, DOT, DOT);
    lv_obj_set_pos(o, (step - DOT) / 2 + i * step, (BAR - DOT) / 2);
    ui_press(o, ui_shade(color, 80), ACT(A_TOOL, code));
    lv_obj_set_ext_click_area(o, 4);
    return o;
}

static void screen(void)
{
    enum { KEYS = TOOLS + 3 };
    const int w = ui.page_w - 2 * AIR, h = ui.page_h - 3 * AIR - BAR;
    if (p.dots) keep(); /* the page is made anew while the old one still stands */
    uint16_t *dots = foil_big_alloc((size_t) w * (size_t) h * 2);
    if (!dots) {
        p.dots = NULL, p.sheet = NULL;
        return ui_app_empty(&foil_icon_paint, "No room left", NULL);
    }
    p.dots = dots, p.w = w, p.h = h, p.x = ui.page_x + AIR, p.y = AIR, p.is_new = false;
    take_up();
    p.sheet = ui_canvas(ui.root, dots, w, h);
    lv_obj_set_pos(p.sheet, AIR, AIR);
    lv_obj_set_style_radius(p.sheet, 18, 0);
    lv_obj_set_style_clip_corner(p.sheet, true, 0);
    /* A drag here is a stroke, never a step back. */
    lv_obj_add_flag(p.sheet, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(p.sheet, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(p.sheet, sheet_gone, LV_EVENT_DELETE, dots);

    lv_obj_t *bar = ui_box(ui.root, 0, 0, 1, 1, ui.T->card, 0);
    lv_obj_set_style_radius(bar, 18, 0);
    lv_obj_set_size(bar, w, BAR);
    lv_obj_set_pos(bar, AIR, 2 * AIR + h);
    const int step = w / KEYS;
    p.ring = ui_box(bar, 0, 0, 1, 1, ui.T->card, R_PILL);
    lv_obj_set_size(p.ring, DOT + 10, DOT + 10);
    lv_obj_set_style_bg_opa(p.ring, 0, 0);
    lv_obj_set_style_border_color(p.ring, C(ui.T->ink), 0);
    lv_obj_set_style_border_width(p.ring, 3, 0);
    for (int i = 0; i < INKS; i++) {
        /* Black on a dark bar would not be seen. */
        lv_obj_t *dot = round_key(bar, i, step, INK_OF[i], i);
        lv_obj_set_style_border_color(dot, C(ui.T->line), 0);
        lv_obj_set_style_border_width(dot, i ? 0 : 2, 0);
    }
    lv_obj_t *o = round_key(bar, RAINBOW, step, 0xffffff, RAINBOW);
    for (int i = 0; i < 6; i++) ui_tab_piece(o, DOT, DOT / 2, i * 60, i * 60 + 60, rainbow((float) i));
    lv_obj_center(ui_icon(round_key(bar, RUBBER, step, PAPER, RUBBER), &foil_icon_stop, 0x8d95a5));
    p.size = ui_box(round_key(bar, TOOLS, step, ui.T->line, K_SIZE), 0, 0, 1, 1, ui.T->ink, R_PILL);
    p.mirror = round_key(bar, TOOLS + 1, step, ui.T->line, K_MIRROR);
    lv_obj_center(ui_text(p.mirror, "<|>", &foil_text_20, ui.T->ink));
    lv_obj_center(ui_icon(round_key(bar, TOOLS + 2, step, ui.T->line, K_CLEAR), &foil_icon_trash, ALERT));
    marks();
}

const ui_app_t ui_app_paint = {.image = &foil_icon_paint, .name = "Paint", .screen = screen, .key = key, .tick = tick};

#endif
