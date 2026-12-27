/* The calculator: four sums on round keys, with the answer asked for on the right rim. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_kit.h"

enum { K_DOT = 10, K_CLEAR, K_ADD, K_SUB, K_MUL, K_DIV, K_EQUALS };

static struct {
    char entry[20]; /* what the display shows */
    double held;    /* the left side, while an operator waits */
    int op;         /* K_ADD..K_DIV, or 0 */
    bool fresh;     /* the next digit starts a new number */
    bool broken;    /* divided by zero */
    lv_obj_t *show, *note;
} calc = {.entry = "0", .fresh = true};

static const char *op_mark(int op) { return op == K_ADD ? "+" : op == K_SUB ? "-" : op == K_MUL ? "×" : op == K_DIV ? "÷" : ""; }

static void number_words(double v, char *out, size_t size)
{
    snprintf(out, size, "%.10g", v);
    if (strlen(out) > 13) snprintf(out, size, "%.6e", v);
}

static void calc_show(void)
{
    char note[40] = "";
    if (calc.broken) {
        snprintf(note, sizeof note, "%s", ui_word("0으로는 나눌 수 없습니다"));
    } else if (calc.op) {
        char held[20];
        number_words(calc.held, held, sizeof held);
        snprintf(note, sizeof note, "%s %s", held, op_mark(calc.op));
    }
    lv_label_set_text(calc.show, calc.entry);
    lv_label_set_text(calc.note, note);
}

/* Works out what waits and leaves the answer both held and on the display. */
static void calc_apply(void)
{
    const double v = atof(calc.entry);
    if (calc.op == K_DIV && v == 0) {
        calc.broken = true;
        calc.held = 0;
    } else {
        calc.held = calc.op == K_ADD ? calc.held + v : calc.op == K_SUB ? calc.held - v : calc.op == K_MUL ? calc.held * v
                    : calc.op == K_DIV ? calc.held / v : v;
    }
    number_words(calc.held, calc.entry, sizeof calc.entry);
}

static void calc_key(int key)
{
    if (calc.broken || key == K_CLEAR) {
        snprintf(calc.entry, sizeof calc.entry, "0");
        calc.held = 0;
        calc.op = 0;
        calc.fresh = true;
        calc.broken = false;
        if (key == K_CLEAR) return calc_show();
    }
    if (key <= K_DOT) {
        if (calc.fresh) calc.entry[0] = 0;
        calc.fresh = false;
        const size_t n = strlen(calc.entry);
        if (key == K_DOT) {
            if (!strchr(calc.entry, '.') && n < 11) strcat(calc.entry, n ? "." : "0.");
        } else if (n == 1 && calc.entry[0] == '0') {
            calc.entry[0] = (char) ('0' + key);
        } else if (n < 12) {
            calc.entry[n] = (char) ('0' + key);
            calc.entry[n + 1] = 0;
        }
    } else {
        /* A second operator in a row only changes which one waits. */
        if (!calc.fresh || !calc.op) calc_apply();
        calc.op = key == K_EQUALS || calc.broken ? 0 : key;
        calc.fresh = true;
    }
    calc_show();
}

static void calc_screen(void)
{
    static const struct {
        const char *mark;
        int key;
    } KEYS[4][4] = {{{"7", 7}, {"8", 8}, {"9", 9}, {"÷", K_DIV}},
                    {{"4", 4}, {"5", 5}, {"6", 6}, {"×", K_MUL}},
                    {{"1", 1}, {"2", 2}, {"3", 3}, {"-", K_SUB}},
                    {{"C", K_CLEAR}, {"0", 0}, {".", K_DOT}, {"+", K_ADD}}};
    const bool dark = (ui.T->paper >> 8 & 255) < 128;
    ui_head("계산기");
    /* On the tablet the answer is a key of the pad, as tall as the pad is. */
    const int left = ui_wide() ? 82 : 113;
    calc.show = ui_line(74, 330, "", ui_font(42), ui.T->ink);
    calc.note = ui_line(126, 300, "", &foil_text_20, ui.T->quiet);
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            const int key = KEYS[row][col].key;
            const bool sign = key >= K_ADD, clear = key == K_CLEAR;
            const uint32_t ground = sign ? (dark ? ui.T->line : ui.T->pill) : ui.T->card;
            const uint32_t ink = clear ? ALERT : sign && !dark ? ui.T->pill_text : ui.T->ink;
            lv_obj_t *k = ui_box(ui.root, left + col * 62, 156 + row * 62, 54, 54, ground, R_PILL);
            ui_press(k, sign && !dark ? ui_shade(ground, 80) + 0x141418 : ui.T->line, ACT(A_TOOL, key));
            lv_obj_center(ui_text(k, KEYS[row][col].mark, ui_font(28), ink));
        }
    }
    if (ui_wide()) {
        lv_obj_t *equals = ui_box(ui.root, left + 4 * 62, 156, 54, 3 * 62 + 54, BUTTER, R_PILL);
        ui_press(equals, BUTTER_DOWN, ACT(A_TOOL, K_EQUALS));
        lv_obj_center(ui_text(equals, "=", ui_font(28), INK));
        calc_show();
        return;
    }
    /* The answer is asked for on the right rim, across from the way back. */
    lv_obj_t *equals = ui_box(ui.root, BASE - 50, 191, 84, 84, BUTTER, R_PILL);
    ui_press(equals, BUTTER_DOWN, ACT(A_TOOL, K_EQUALS));
    lv_obj_set_ext_click_area(equals, P(12));
    lv_obj_align(ui_text(equals, "=", ui_font(28), INK), LV_ALIGN_LEFT_MID, P(16), 0);
    calc_show();
}


const ui_app_t ui_app_calc = {&foil_icon_calc, "계산기", calc_screen, calc_key, NULL, NULL, NULL, NULL};
