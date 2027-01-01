/* One to three dice. A press on them, or on the tab, throws. */
#include <stdio.h>

#include "ui_kit.h"

enum { MOST = 3, THROW = 10, PIPS = 7, THROW_MS = 600, TURN_MS = 70 };

static struct {
    int count, face[MOST];
    bool rolling;
    uint32_t since, turned;
    lv_obj_t *pip[MOST][PIPS], *sum;
} dice = {.count = 2, .face = {3, 4, 6}};

static int any_face(void)
{
    uint8_t r;
    do port_random(&r, 1);
    while (r >= 252); /* so that no face comes up more often than another */
    return r % 6 + 1;
}

/* The seven places a pip can be in, left column, middle, right column; which show on each face. */
static void show(void)
{
    static const uint8_t SEEN[7] = {0, 0x08, 0x41, 0x49, 0x55, 0x5d, 0x77};
    int sum = 0;
    for (int d = 0; d < dice.count; d++) {
        sum += dice.face[d];
        for (int i = 0; i < PIPS; i++) lv_obj_set_flag(dice.pip[d][i], LV_OBJ_FLAG_HIDDEN, !(SEEN[dice.face[d]] >> i & 1));
    }
    char words[16] = "";
    if (dice.count > 1 && !dice.rolling) snprintf(words, sizeof words, "%d", sum);
    lv_label_set_text(dice.sum, words);
}

static void dice_key(int key)
{
    if (key == THROW) {
        dice.rolling = true;
        dice.since = dice.turned = lv_tick_get();
        return;
    }
    dice.count = key;
    ui_again();
}

static void dice_screen(void)
{
    static const int SIDE[MOST] = {150, 128, 100}, GAP = 14;
    static const int8_t AT[PIPS][2] = {{-1, -1}, {-1, 0}, {-1, 1}, {0, 0}, {1, -1}, {1, 0}, {1, 1}};
    const int side = SIDE[dice.count - 1], left = (BASE - side * dice.count - GAP * (dice.count - 1)) / 2;
    ui_head("Dice");
    for (int d = 0; d < dice.count; d++) {
        lv_obj_t *o = ui_box(ui.root, left + d * (side + GAP), 176 - side / 2, side, side, ui.T->card, side / 5);
        ui_press(o, BUTTER, ACT(A_TOOL, THROW));
        for (int i = 0; i < PIPS; i++) {
            dice.pip[d][i] = ui_box(o, 0, 0, side / 6, side / 6, ui.T->ink, R_PILL);
            lv_obj_align(dice.pip[d][i], LV_ALIGN_CENTER, P(AT[i][0] * side * 27 / 100), P(AT[i][1] * side * 27 / 100));
        }
    }
    dice.sum = ui_line(270, 200, "", ui_font(76), ui.T->ink);
    show();
    /* How many: one choice of three, on the foot. */
    const int foot = ui_wide() ? 368 : 386;
    if (ui_wide()) lv_obj_set_style_radius(ui_box(ui.root, 139, foot - 6, 188, 64, ui.T->card, KEY_ROUND), 18, 0);
    else ui_foot(374);
    for (int n = 1; n <= MOST; n++) {
        char words[4];
        snprintf(words, sizeof words, "%d", n);
        const bool on = n == dice.count;
        lv_obj_t *b = ui_box(ui.root, 145 + (n - 1) * 62, foot, 52, 52, on ? BUTTER : ui_wide() ? ui.T->card : ui.T->paper, KEY_ROUND);
        ui_press(b, on ? BUTTER_DOWN : ui_wide() ? ui.T->line : ui.T->card, ACT(A_TOOL, n));
        lv_obj_center(ui_text(b, words, &foil_bold_25, on ? INK : ui.T->ink));
    }
    ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, THROW));
}

static void dice_tick(bool showing)
{
    if (!showing || !dice.rolling) return;
    if (lv_tick_elaps(dice.turned) < TURN_MS) return;
    dice.turned = lv_tick_get();
    dice.rolling = lv_tick_elaps(dice.since) < THROW_MS;
    for (int d = 0; d < MOST; d++) dice.face[d] = any_face();
    show();
}

const ui_app_t ui_app_dice = {&foil_icon_dice, "Dice", dice_screen, dice_key, dice_tick, NULL, NULL, NULL};
