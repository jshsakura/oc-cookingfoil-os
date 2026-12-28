/* Two tools with one thing on the glass each: a counter to press, and a light. */
#include <stdio.h>

#include "ui_kit.h"

/* ------------------------------------------------------------------ the counter */

enum { C_MORE, C_LESS, C_CLEAR };
#define COUNT_MOST 9999

static struct {
    int n;
    lv_obj_t *show;
} count;

static void count_show(void)
{
    char words[8];
    snprintf(words, sizeof words, "%d", count.n);
    lv_label_set_text(count.show, words);
}

/* Counting only changes the number, so the disc under the finger finishes its bounce. */
static void count_key(int key)
{
    const int was = count.n;
    if (key == C_MORE && count.n < COUNT_MOST) count.n++;
    if (key == C_LESS && count.n > 0) count.n--;
    if (key == C_CLEAR) count.n = 0;
    if ((was == 0) != (count.n == 0)) return ui_again();
    count_show();
}

static void count_screen(void)
{
    ui_head("Counter");
    lv_obj_t *disc = ui_box(ui.root, 133, 86, 200, 200, ui.T->card, R_PILL);
    ui_press(disc, ui.T->line, ACT(A_TOOL, C_MORE));
    count.show = ui_text(disc, "", ui_font(84), ui.T->ink);
    lv_obj_center(count.show);
    count_show();
    lv_obj_align_to(ui_icon(disc, &foil_icon_tap, ui.T->quiet), disc, LV_ALIGN_BOTTOM_MID, 0, -P(14));
    ui_app_modes();
    if (!count.n) return;
    lv_obj_t *less = ui_box(ui.root, 183, 302, 100, 52, ui.T->card, KEY_ROUND);
    ui_press(less, ui.T->line, ACT(A_TOOL, C_LESS));
    lv_obj_center(ui_text(less, "-1", ui_font(28), ui.T->ink));
    ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, C_CLEAR));
}

const ui_app_t ui_app_count = {&foil_icon_count, "Counter", count_screen, count_key, NULL, NULL, NULL, NULL};

/* ------------------------------------------------------------------ the light */

/* White to see by, a warm one for a room at night, and red that leaves the eyes used to the dark. */
static const uint32_t GLOW[3] = {0xffffff, 0xffc98a, 0xff2a1a};

static struct {
    int which;
    bool on;
} light;

static void light_key(int key)
{
    (void) key;
    light.which = (light.which + 1) % 3;
    ui_again();
}

static void light_screen(void)
{
    const uint32_t glow = GLOW[light.which];
    lv_obj_t *all = ui_box(ui.root, 0, 0, BASE, BASE, glow, 0);
    ui_press(all, ui_shade(glow, 86), ACT(A_TOOL, 0));
    lv_obj_t *row = ui_group(all, 10);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *bead = lv_obj_create(row);
        lv_obj_remove_style_all(bead);
        lv_obj_set_size(bead, P(14), P(14));
        lv_obj_set_style_radius(bead, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(bead, C(INK), 0);
        lv_obj_set_style_bg_opa(bead, i == light.which ? LV_OPA_70 : LV_OPA_20, 0);
    }
    lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -P(54));
    lv_obj_align(ui_icon(all, &foil_icon_tap, INK), LV_ALIGN_CENTER, 0, 0);
    light.on = true;
    port_brightness(100);
}

/* The light is as bright as the glass goes and stays awake; leaving it puts the glass back. */
static void light_tick(bool showing)
{
    if (showing) {
        lv_display_trigger_activity(NULL);
    } else if (light.on) {
        light.on = false;
        port_brightness(ui_lit());
    }
}

const ui_app_t ui_app_light = {&foil_icon_light, "Flashlight", light_screen, light_key, light_tick, NULL, NULL, NULL};

/* ------------------------------------------------------------------- utilities folder */

static const ui_app_t *const UTILS[] = {&ui_app_dice, &ui_app_light};

static void utils_screen(void)
{
    lv_obj_t *l = ui_list("Utilities");
    for (int i = 0; i < (int) (sizeof UTILS / sizeof *UTILS); i++) {
        ui_lead(UTILS[i]->image);
        ui_row(l, UTILS[i]->name, "", ACT(A_TOOL, i));
    }
}

static void utils_key(int key)
{
    if (key >= 0 && key < (int) (sizeof UTILS / sizeof *UTILS)) ui_app_show(UTILS[key]);
}

const ui_app_t ui_app_utils = {&foil_icon_dice, "Utilities", utils_screen, utils_key, NULL, NULL, NULL, NULL};
