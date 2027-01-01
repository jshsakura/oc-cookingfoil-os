/* The calculator: standard + scientific modes on round keys, with '=' on the right rim. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_kit.h"

enum {
    K_DOT = 10, K_CLEAR, K_ADD, K_SUB, K_MUL, K_DIV, K_POW, K_EQUALS,
    K_SIN, K_COS, K_TAN, K_PI, K_SQRT, K_SQ, K_INV, K_LN, K_LOG, K_E, K_SIGN, K_PCT, K_FACT,
    K_MODE, K_RAD,
};

static struct {
    char entry[24]; /* what the display shows */
    double held;    /* the left side, while an operator waits */
    int op;         /* K_ADD..K_POW, or 0 */
    bool fresh;     /* the next digit starts a new number */
    bool broken;    /* math error (div by 0, domain error, overflow) */
    bool sci;       /* scientific keypad active */
    bool rad;       /* radians (false = degrees) */
    lv_obj_t *show, *note;
} calc = {.entry = "0", .fresh = true};

static const char *op_mark(int op)
{
    return op == K_ADD ? "+" : op == K_SUB ? "-" : op == K_MUL ? "×" : op == K_DIV ? "÷" : op == K_POW ? "^" : "";
}

static void number_words(double v, char *out, size_t size)
{
    if (!isfinite(v)) {
        calc.broken = true;
        snprintf(out, size, "Error");
        return;
    }
    if (fabs(v) < 1e-12) v = 0;
    snprintf(out, size, "%.10g", v);
    if (strlen(out) > 13) snprintf(out, size, "%.6e", v);
}

static void calc_show(void)
{
    char note[48] = "";
    if (calc.broken) {
        snprintf(note, sizeof note, "%s", ui_word("Math error"));
    } else if (calc.op) {
        char held[24];
        number_words(calc.held, held, sizeof held);
        snprintf(note, sizeof note, "%s %s", held, op_mark(calc.op));
    } else if (calc.sci) {
        snprintf(note, sizeof note, "%s", calc.rad ? "RAD" : "DEG");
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
        calc.held = calc.op == K_ADD ? calc.held + v
                  : calc.op == K_SUB ? calc.held - v
                  : calc.op == K_MUL ? calc.held * v
                  : calc.op == K_DIV ? calc.held / v
                  : calc.op == K_POW ? pow(calc.held, v)
                                     : v;
    }
    number_words(calc.held, calc.entry, sizeof calc.entry);
}

static double factorial(double x)
{
    if (x < 0 || x > 170 || floor(x) != x) return NAN;
    double r = 1;
    for (int i = 2; i <= (int) x; i++) r *= i;
    return r;
}

static void calc_key(int key)
{
    if (key == K_MODE) {
        calc.sci = !calc.sci;
        ui_again();
        return;
    }
    if (key == K_RAD) {
        calc.rad = !calc.rad;
        ui_again();
        return;
    }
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
    } else if (key == K_PI || key == K_E) {
        number_words(key == K_PI ? 3.141592653589793 : 2.718281828459045, calc.entry, sizeof calc.entry);
        calc.fresh = false;
    } else if (key >= K_SIN && key <= K_FACT) {
        const double v = atof(calc.entry);
        const double ang = calc.rad ? v : v * (3.141592653589793 / 180.0);
        double r = v;
        switch (key) {
        case K_SIN: r = sin(ang); break;
        case K_COS: r = cos(ang); break;
        case K_TAN: r = tan(ang); break;
        case K_SQRT: r = v < 0 ? NAN : sqrt(v); break;
        case K_SQ: r = v * v; break;
        case K_INV: r = v == 0 ? NAN : 1.0 / v; break;
        case K_LN: r = v <= 0 ? NAN : log(v); break;
        case K_LOG: r = v <= 0 ? NAN : log10(v); break;
        case K_SIGN: r = -v; break;
        case K_PCT: r = v / 100.0; break;
        case K_FACT: r = factorial(v); break;
        default: break;
        }
        number_words(r, calc.entry, sizeof calc.entry);
        calc.fresh = true;
    } else {
        /* Binary operator or '='. */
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
    } STD[4][4] = {{{"7", 7}, {"8", 8}, {"9", 9}, {"÷", K_DIV}},
                   {{"4", 4}, {"5", 5}, {"6", 6}, {"×", K_MUL}},
                   {{"1", 1}, {"2", 2}, {"3", 3}, {"-", K_SUB}},
                   {{"C", K_CLEAR}, {"0", 0}, {".", K_DOT}, {"+", K_ADD}}},
      SCI[4][4] = {{{"sin", K_SIN}, {"cos", K_COS}, {"tan", K_TAN}, {"pi", K_PI}},
                   {{"sqrt", K_SQRT}, {"x^2", K_SQ}, {"x^y", K_POW}, {"1/x", K_INV}},
                   {{"ln", K_LN}, {"log", K_LOG}, {"e", K_E}, {"+/-", K_SIGN}},
                   {{"DEG", K_RAD}, {"%", K_PCT}, {"n!", K_FACT}, {"C", K_CLEAR}}};

    const bool dark = (ui.T->paper >> 8 & 255) < 128;
    ui_head("Calculator");
    if (ui_wide()) {
        /* Both pads at once, filling the page: beside each other, or one over the other on a glass that stands. */
        enum { X = 34, Y = UI_WIDE_TOP, FOOT = 34, GAP = 10 };
        const bool tall = ui_tall();
        const int across = tall ? 4 : 9, down = tall ? 9 : 4, show = tall ? 170 : 116;
        const int w = (ui.page_w - 2 * X - (across - 1) * GAP) / across, all = across * w + (across - 1) * GAP;
        const int x0 = (ui.page_w - all) / 2, y0 = Y + show + GAP + 4;
        const int h = (ui.page_h - FOOT - y0 - (down - 1) * GAP) / down;
        lv_obj_t *glass = ui_slab(ui.root, x0, Y, all, show, ui.T->card, 16);
        calc.note = ui_text(glass, "", &foil_text_20, ui.T->quiet);
        lv_obj_align(calc.note, LV_ALIGN_TOP_RIGHT, -20, 14);
        calc.show = ui_text(glass, "", ui_font(48), ui.T->ink);
        lv_obj_align(calc.show, LV_ALIGN_BOTTOM_RIGHT, -20, -10);
        for (int at = 0; at < 32; at++) {
            const int row = at / 8, col = at % 8;
            const bool sci = col < 4, wide = sci && row == 3 && col == 2;
            if (sci && row == 3 && col == 3) continue; /* the other pad has a C */
            const int key = sci ? SCI[row][col].key : STD[row][col - 4].key;
            const char *mark = !sci ? STD[row][col - 4].mark : key == K_RAD && calc.rad ? "RAD" : SCI[row][col].mark;
            const bool sign = !sci && key >= K_ADD, on = key == K_RAD && calc.rad;
            const uint32_t ground = on ? BUTTER : sign ? ui.T->line : ui.T->card;
            const int x = tall ? col % 4 : col, y = tall && !sci ? row + 4 : row;
            lv_obj_t *k = ui_slab(ui.root, x0 + x * (w + GAP), y0 + y * (h + GAP), wide ? 2 * w + GAP : w, h, ground, 16);
            ui_press(k, ui.T->quiet, ACT(A_TOOL, key));
            lv_obj_center(ui_text(k, mark, sci ? &foil_text_20 : ui_font(26), on ? INK : key == K_CLEAR ? ALERT : ui.T->ink));
        }
        lv_obj_t *equals = tall ? ui_slab(ui.root, x0, y0 + 8 * (h + GAP), all, h, BUTTER, 16)
                                : ui_slab(ui.root, x0 + 8 * (w + GAP), y0, w, 4 * h + 3 * GAP, BUTTER, 16);
        ui_press(equals, BUTTER_DOWN, ACT(A_TOOL, K_EQUALS));
        lv_obj_center(ui_text(equals, "=", ui_font(28), INK));
        calc_show();
        return;
    }
    const int left = 113;
    calc.show = ui_line(70, 330, "", ui_font(40), ui.T->ink);
    calc.note = ui_line(118, 300, "", &foil_text_20, ui.T->quiet);
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            const int key = calc.sci ? SCI[row][col].key : STD[row][col].key;
            const char *mark = calc.sci ? (key == K_RAD && calc.rad ? "RAD" : SCI[row][col].mark) : STD[row][col].mark;
            const bool sign = (!calc.sci && key >= K_ADD) || key == K_POW || key == K_RAD;
            const bool clear = key == K_CLEAR;
            const uint32_t ground = key == K_RAD && calc.rad ? BUTTER : sign ? (dark ? ui.T->line : ui.T->pill) : ui.T->card;
            const uint32_t ink = key == K_RAD && calc.rad ? INK : clear ? ALERT : sign && !dark ? ui.T->pill_text : ui.T->ink;
            lv_obj_t *k = ui_box(ui.root, left + col * 62, 146 + row * 60, 54, 52, ground, R_PILL);
            ui_press(k, sign && !dark ? ui_shade(ground, 80) + 0x141418 : ui.T->line, ACT(A_TOOL, key));
            lv_obj_center(ui_text(k, mark, strlen(mark) > 2 ? &foil_text_20 : ui_font(26), ink));
        }
    }
    /* Mode switch pill at the bottom: standard <-> scientific. */
    lv_obj_t *mode = ui_box(ui.root, BASE / 2 - 64, 396, 128, 36, calc.sci ? BUTTER : ui.T->card, R_PILL);
    ui_press(mode, calc.sci ? BUTTER_DOWN : ui.T->line, ACT(A_TOOL, K_MODE));
    lv_obj_center(ui_text(mode, calc.sci ? "Basic" : "Scientific", &foil_text_20, calc.sci ? INK : ui.T->ink));

    /* The answer is asked for on the right rim, across from the way back. */
    lv_obj_t *equals = ui_box(ui.root, BASE - 50, 191, 84, 84, BUTTER, R_PILL);
    ui_press(equals, BUTTER_DOWN, ACT(A_TOOL, K_EQUALS));
    lv_obj_set_ext_click_area(equals, P(12));
    lv_obj_align(ui_text(equals, "=", ui_font(28), INK), LV_ALIGN_LEFT_MID, P(16), 0);
    calc_show();
}

const ui_app_t ui_app_calc = {&foil_icon_calc, "Calculator", calc_screen, calc_key, NULL, NULL, NULL, NULL};
