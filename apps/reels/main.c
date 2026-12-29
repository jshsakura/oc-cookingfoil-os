/* A cassette and a record that play small tunes made up on the spot. Tap plays and stops, a swipe sideways is the next one, a swipe up turns tape into record. */
#include "../kit.h"
static int going = 1, side, track, beat, next_at;
static float turn;
static unsigned seed;
static const short SCALE[] = {262, 294, 330, 392, 440, 523, 587, 659, 784, 880};
static const int INK[] = {RGB(255, 120, 90), RGB(90, 190, 255), RGB(150, 220, 110), RGB(255, 200, 70), RGB(210, 150, 255)};
static void init(void) { seed = 7; }
static unsigned roll(unsigned n) { n ^= n << 13, n ^= n >> 17, n ^= n << 5; return n; }
static void tick(void)
{
    if (lifted) {
        const int mx = fx - from_x, my = fy - from_y;
        if (mx * mx + my * my < 400) going = !going, next_at = ms, foil_tone(160, 50, 50, TONE_NOISE);
        else if (my * my > mx * mx) side = !side;
        else track = (track + (mx < 0 ? 1 : 4)) % 5, beat = 0, next_at = ms + 300, foil_tone(330, 60, 30, TONE_NOISE);
    }
    if (card_hit == 0) for (int i = 0; i < 5; i++) if (in_box(14, 12 + i * 53, 256, 48)) track = i, beat = 0, going = 1, next_at = ms + 200, foil_tone(330, 60, 30, TONE_NOISE);
    if (card_hit == 1) { if (cy < 180) side = !side; else going = !going, next_at = ms; foil_tone(160, 50, 50, TONE_NOISE); }
    if (!going) return;
    turn += side ? 6.6f : 4;
    if (ms < next_at) return;
    next_at += 210 + track * 14;
    if (next_at < ms) next_at = ms;
    /* Four bars that come back, with the last one another way. */
    const int step = beat % 16, bar4 = beat / 16 % 4;
    seed = roll((unsigned) (track * 977 + (bar4 == 3 ? 50 : 0) + step * 31 + 5));
    if (step % 2 == 0 || seed % 3 == 0) foil_tone(SCALE[seed / 7 % 10], 260, 36, TONE_SOFT);
    if (step % 8 == 0) foil_tone(SCALE[(track + bar4 * 2) % 5] / 2, 700, 40, TONE_SOFT);
    if (step % 4 == 2) foil_tone(3000, 24, 14, TONE_NOISE);
    beat++;
}
static void reel(int x, int y, int r)
{
    disc(x, y, r, RGB(58, 40, 30), 255), disc(x, y, 42, RGB(236, 232, 220), 255);
    for (int i = 0; i < 6; i++) {
        const float a = rad(turn + (float) (i * 60));
        disc(x + (int) (sinf(a) * 27), y - (int) (cosf(a) * 27), 7, RGB(40, 40, 48), 255);
    }
    disc(x, y, 12, RGB(40, 40, 48), 255);
}
static void paint(void)
{
    char s[8];
    const int ink = INK[track];
    if (side) {
        fill(RGB(8, 8, 10));
        disc(MID, MID, 228, RGB(16, 16, 19), 255);
        for (int r = 92; r < 226; r += 7) ring(MID, MID, r, 2, r > 150 && r < 160 ? RGB(6, 6, 8) : RGB(30, 30, 35));
        for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) arc((float) (34 + k * 180 + i * 5), (float) (39 + k * 180 + i * 5), 92, 224, blend(RGB(16, 16, 19), RGB(255, 255, 255), i == 1 || i == 2 ? 44 : 22));
        disc(MID, MID, 82, ink, 255);
        arc(turn, turn + 180, 0, 82, blend(ink, 0, 50));
        disc(MID, MID, 60, blend(ink, RGB(255, 255, 255), 200), 255);
        snprintf(s, sizeof s, "A%d", track + 1);
        middle(big, s, MID, 206 - 26, RGB(40, 40, 48));
        disc(MID, MID + 24, 6, RGB(8, 8, 10), 255);
    } else {
        fill(blend(ink, 0, 150));
        foil_box(38, 96, 390, 268, 26, RGB(44, 44, 54), 255);
        foil_box(58, 114, 350, 176, 16, ink, 255);
        foil_box(76, 126, 314, 40, 8, RGB(246, 240, 224), 255);
        snprintf(s, sizeof s, "MIX %d", track + 1);
        middle(small, s, MID, 131, RGB(50, 50, 60));
        const int part = beat % 256;
        foil_box(96, 176, 274, 104, 52, RGB(30, 30, 38), 255);
        reel(150, 228, 48 - part / 40), reel(316, 228, 42 + part / 40);
        foil_triangle(120, 364, 150, 306, 316, 306, RGB(32, 32, 40)), foil_triangle(120, 364, 316, 306, 346, 364, RGB(32, 32, 40));
        disc(170, 340, 8, RGB(90, 90, 100), 255), disc(296, 340, 8, RGB(90, 90, 100), 255);
    }
    if (going) for (int i = 0; i < 9; i++) {
        const int h = 6 + (int) (roll((unsigned) (ms / 110 + i * 77 + 1)) % 26);
        foil_box(MID - 58 + i * 13, (side ? 400 : 420) - h, 8, h, 3, side ? ink : RGB(255, 255, 255), 255);
    } else foil_triangle(MID - 12, (side ? 366 : 384), MID - 12, (side ? 396 : 414), MID + 16, (side ? 381 : 399), RGB(255, 255, 255));
    clock_at(small, MID, side ? 34 : 46, RGB(255, 255, 255));
}
/* The tunes, and the other of the two with the key that stops it. */
static int look(int i) { return i ? side * 20 + track * 2 + going : track; }
static void card(int i)
{
    const int white = RGB(255, 255, 255), back = RGB(30, 30, 36);
    char s[16];
    sheet(back);
    if (!i) {
        for (int k = 0; k < 5; k++) {
            const int y = 12 + k * 53, on = k == track;
            foil_box(14, y, 256, 48, 14, on ? INK[k] : RGB(48, 48, 58), 255);
            disc(42, y + 24, 11, on ? white : INK[k], 255);
            snprintf(s, sizeof s, "MIX %d", k + 1), foil_text(small, s, 70, y + 7, 1, on ? RGB(40, 40, 48) : white);
        }
        return;
    }
    if (side) {
        foil_box(52, 36, 180, 122, 16, INK[track], 255), foil_box(70, 54, 144, 24, 6, RGB(246, 240, 224), 255), foil_box(74, 90, 136, 48, 24, back, 255);
        for (int k = 0; k < 2; k++) disc(102 + k * 80, 114, 17, RGB(236, 232, 220), 255), disc(102 + k * 80, 114, 7, back, 255);
    } else {
        disc(142, 98, 70, RGB(12, 12, 14), 255);
        for (int r = 34; r < 68; r += 8) ring(142, 98, r, 1, RGB(50, 50, 58));
        disc(142, 98, 26, INK[track], 255), disc(142, 98, 4, back, 255);
    }
    foil_box(62, 192, 160, 68, 34, white, 255);
    if (going) foil_box(124, 210, 12, 32, 3, back, 255), foil_box(148, 210, 12, 32, 3, back, 255); else foil_triangle(130, 208, 130, 244, 160, 226, back);
}
