/*
 * Matching fingers to the glass. Five rings come up one after another and each is pressed
 * in its middle; from where the chip said the finger was, one stretch and one shift per
 * direction are worked out and kept with the settings.
 */
#include <string.h>

#include "ui_kit.h"

#define SPOTS 5
#define REACH 150   /* how far from the middle the outer rings sit */
#define FAR 70      /* a press further than this from its ring was not meant for it */
#define STRETCH_LOW 850
#define STRETCH_HIGH 1180
#define SHIFT_MOST 50

static const int16_t SPOT[SPOTS][2] = {{BASE / 2, BASE / 2}, {BASE / 2 - REACH, BASE / 2}, {BASE / 2 + REACH, BASE / 2},
                                       {BASE / 2, BASE / 2 - REACH}, {BASE / 2, BASE / 2 + REACH}};
static const int PLAIN[4] = {1000, 0, 1000, 0};

static struct {
    int step;
    bool done, failed;
    int16_t got[SPOTS][2];
} fit;

void ui_touch_begin(void)
{
    memset(&fit, 0, sizeof fit);
    port_touch_trim(PLAIN);
}

void ui_touch_leave(void) { port_touch_trim(foil_settings.touch); }

/* The straight line through the presses that lands nearest the rings, for one direction. */
static bool line(int axis, int *stretch, int *shift)
{
    int64_t sr = 0, st = 0, srr = 0, srt = 0;
    for (int i = 0; i < SPOTS; i++) {
        const int64_t r = fit.got[i][axis], t = (axis ? ui.y : ui.x) + P(SPOT[i][axis]);
        if (r - t > P(FAR) || t - r > P(FAR)) return false;
        sr += r, st += t, srr += r * r, srt += r * t;
    }
    const int64_t under = SPOTS * srr - sr * sr;
    if (under <= 0) return false;
    *stretch = (int) ((SPOTS * srt - sr * st) * 1000 / under);
    *shift = (int) ((st - (int64_t) *stretch * sr / 1000) / SPOTS);
    return *stretch >= STRETCH_LOW && *stretch <= STRETCH_HIGH && *shift >= -P(SHIFT_MOST) && *shift <= P(SHIFT_MOST);
}

void ui_touch_press(void)
{
    lv_point_t p;
    if (fit.done || fit.failed || fit.step >= SPOTS) return;
    lv_indev_get_point(lv_indev_active(), &p);
    fit.got[fit.step][0] = (int16_t) p.x;
    fit.got[fit.step][1] = (int16_t) p.y;
    if (++fit.step < SPOTS) return;
    int found[4];
    if (line(0, &found[0], &found[1]) && line(1, &found[2], &found[3])) {
        memcpy(foil_settings.touch, found, sizeof found);
        foil_settings_save();
        port_touch_trim(foil_settings.touch);
        fit.done = true;
    } else {
        fit.failed = true;
    }
}

static void close_in(void *o, int32_t v)
{
    lv_obj_set_style_transform_width(o, v, 0);
    lv_obj_set_style_transform_height(o, v, 0);
}

void ui_touch_screen(void)
{
    if (fit.done || fit.failed) {
        lv_obj_t *badge = ui_box(ui.root, BASE / 2 - 32, 70, 64, 64, fit.done ? BUTTER : ui.T->card, R_PILL);
        lv_obj_center(ui_icon(badge, fit.done ? &foil_icon_check : &foil_icon_aim, INK));
        lv_obj_align(ui_text(ui.root, fit.done ? "Calibration done" : "Calibration failed", ui_font(31), ui.T->ink),
                     LV_ALIGN_TOP_MID, 0, ui.y + P(150));
        ui_words(206, 320, fit.done ? "Presses now land where you press" : "Press the middle of each circle and try again", ui.T->quiet);
        ui_lead(fit.done ? &foil_icon_check : &foil_icon_again);
        if (fit.done) ui_button(138, 300, 190, 60, "OK", ACT(A_GO, S_SET));
        else ui_button(128, 300, 210, 60, "Do it again", ACT(A_GO, S_TOUCH));
        return;
    }
    const int x = SPOT[fit.step][0], y = SPOT[fit.step][1], ring = 68, dot = 12;
    ui_words(fit.step ? 196 : 316, 300, "Press the middle\nof the circle", ui.T->quiet);
    lv_obj_t *marks = ui_group(ui.root, 8);
    for (int i = 0; i < SPOTS; i++) ui_box(marks, 0, 0, 10, 10, i < fit.step ? BUTTER : ui.T->line, R_PILL);
    lv_obj_align(marks, LV_ALIGN_TOP_MID, 0, ui.y + P(fit.step == 3 ? 400 : 56));

    lv_obj_t *o = ui_box(ui.root, x - ring / 2, y - ring / 2, ring, ring, ui.T->card, R_PILL);
    lv_obj_set_style_border_color(o, C(BUTTER), 0);
    lv_obj_set_style_border_width(o, P(5), 0);
    ui_box(ui.root, x - dot / 2, y - dot / 2, dot, dot, ui.T->ink, R_PILL);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, close_in);
    lv_anim_set_values(&a, P(40), 0);
    lv_anim_set_duration(&a, 320);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_start(&a);

    lv_obj_t *all = ui_box(ui.root, 0, 0, BASE, BASE, 0, 0);
    lv_obj_set_style_bg_opa(all, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(all, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(all, ui_on_action, LV_EVENT_PRESSED, ACT(A_TRIM, 0));
}
