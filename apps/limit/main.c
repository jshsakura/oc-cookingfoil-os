/* A countdown among hexagons. The sides take away and add a minute, the middle starts and stops. */
#include "../kit.h"
static struct { int magic, total; } kept;
static int left, going, last, whole = 1, rang, blink;
static const short END[] = {880, 0, 880, 0, 880, 0, 1175, 1175};

static void init(void)
{
    if (!foil_kept(&kept, sizeof kept) || kept.total < 60000 || kept.total > 5940000) kept.total = 300000;
    left = kept.total, last = foil_ms();
}
static void tick(void)
{
    const int by = ms - last;
    last = ms;
    if (going && left > 0) {
        const int was = left / 1000;
        left -= by;
        if (left / 1000 != was && left < 10000) foil_tone(1319, 60, 50, TONE_SQUARE);
        if (left <= 0) left = 0, going = 0, rang = ms;
    }
    if (rang && !tune.count) play(END, LEN(END), 110, TONE_SQUARE);
    if (!tapped) return;
    foil_tone(740, 40, 40, TONE_SQUARE);
    if (rang) { rang = 0, left = kept.total; return; }
    if (!going && (fx < 110 || fx > 356)) {
        kept.total = clamp(kept.total + (fx < 110 ? -60000 : 60000), 60000, 5940000), left = kept.total;
        foil_keep(&kept, sizeof kept);
    } else going = !going;
}
static void hex(int x, int y, int r, int color)
{
    const int h = r * 222 / 256;
    foil_box(x - r / 2, y - h, r / 2 * 2, h * 2, 0, color, 255);
    foil_triangle(x - r / 2, y - h, x - r / 2, y + h, x - r, y, color);
    foil_triangle(x + r / 2, y - h, x + r / 2, y + h, x + r, y, color);
}
static void paint(void)
{
    const int hot = left < 60000 || rang, tone = hot ? RGB(255, 50, 40) : RGB(255, 140, 20), dim = blend(0, tone, 60);
    static int was_hot = -1;
    if (whole || was_hot != hot) {
        whole = 0, was_hot = hot, blink = 0;
        foil_clip(0, 0, SIDE, SIDE);
        fill(0);
    }
    if (!blink || ms - blink > 240) {
        blink = ms;
        for (int row = 0; row < 11; row++) for (int col = 0; col < 8; col++) {
            const int x = 10 + col * 66, y = 8 + row * 46 + col % 2 * 23;
            if ((y > 140 && y < 332) || (x - MID) * (x - MID) + (y - MID) * (y - MID) > 235 * 235) continue;
            const int lit = rang ? (ms / 240 + row) % 2 : rnd(going ? 5 : 14) == 0;
            hex(x, y, 21, lit ? blend(0, tone, 190) : blend(0, tone, 34));
        }
    }
    foil_box(0, 150, SIDE, 166, 0, 0, 255);
    foil_box(0, 150, SIDE, 4, 0, tone, 255);
    foil_box(0, 312, SIDE, 4, 0, tone, 255);
    middle(small, rang ? "TIME OUT" : going ? "INTERNAL" : "STANDBY", MID, 162, tone);
    char s[16];
    snprintf(s, sizeof s, "%d:%02d", left / 60000, left / 1000 % 60);
    if (!rang || ms / 300 % 2) middle(huge, s, MID, 184, tone);
    if (going) { snprintf(s, sizeof s, ".%02d", left / 10 % 100); foil_text(small, s, 356, 246, 1, tone); }
    if (!going && !rang) {
        foil_box(34, 228, 40, 8, 4, tone, 255);
        foil_box(392, 228, 40, 8, 4, tone, 255);
        foil_box(408, 212, 8, 40, 4, tone, 255);
    }
    foil_box(93, 292, 280, 8, 4, dim, 255);
    foil_box(93, 292, (int) (280LL * left / kept.total), 8, 4, tone, 255);
}
