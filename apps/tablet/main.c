/* A stone from long ago: signs of light turn round a map. Tap the map to set a pin, tap a pin to take it away. */
#include "../kit.h"
static struct { int magic, count; short x[6], y[6]; } kept;
static float turn;
static int woke;
static const short SET[] = {587, 880}, TAKE[] = {880, 587};
static void init(void) { if (!foil_kept(&kept, sizeof kept) || kept.count < 0 || kept.count > 6) memset(&kept, 0, sizeof kept); kept.magic = 1; }
static void tick(void)
{
    turn += .25f;
    if (!tapped || !near(MID, MID, 150)) { if (tapped) woke = ms, foil_tone(294, 500, 30, TONE_SOFT); return; }
    woke = ms;
    for (int i = 0; i < kept.count; i++) if (near(kept.x[i], kept.y[i] - 12, 26)) {
        kept.count--, kept.x[i] = kept.x[kept.count], kept.y[i] = kept.y[kept.count];
        PLAY(TAKE, 80);
        foil_keep(&kept, sizeof kept);
        return;
    }
    if (kept.count == 6) return;
    kept.x[kept.count] = (short) fx, kept.y[kept.count++] = (short) fy;
    PLAY(SET, 80);
    foil_keep(&kept, sizeof kept);
}
/* One of our own signs, out of a few strokes chosen by the bits of `n`. */
static void sign(float deg, float r, int n, int color)
{
    const float a = rad(deg), s = sinf(a), c = cosf(a), x = MID + s * r, y = MID - c * r;
#define P(u, v) x + c * (u) + s * (v), y + s * (u) - c * (v)
    if (n & 1) bar(P(-9, 12), P(9, 12), 3, color);
    if (n & 2) bar(P(0, 12), P(0, -12), 3, color);
    if (n & 4) bar(P(-9, -12), P(9, -12), 3, color);
    if (n & 8) bar(P(-9, 0), P(9, 0), 3, color);
    if (n & 16) bar(P(-9, 12), P(-9, 0), 3, color);
    if (n & 32) bar(P(9, 0), P(9, -12), 3, color);
#undef P
}
static void paint(void)
{
    static const unsigned char SIGNS[] = {27, 46, 53, 14, 57, 39, 22, 43, 61, 30, 51, 15, 45, 23, 58, 29};
    const int back = RGB(14, 20, 30), rock = RGB(34, 42, 54), glow = RGB(80, 210, 255), lit = ms - woke < 1200 && woke ? 256 : 150 + (int) (60 * sinf((float) ms / 700));
    fill(back);
    disc(MID, MID, 228, rock, 255);
    ring(MID, MID, 226, 3, blend(rock, glow, 120));
    for (int i = 0; i < 16; i++) sign(turn + (float) i * 22.5f, 197, SIGNS[i], blend(rock, glow, clamp(lit - (i * 37 + ms / 9) % 90, 40, 256)));
    ring(MID, MID, 172, 3, blend(rock, glow, 160));
    disc(MID, MID, 160, RGB(20, 58, 72), 255);
    /* Hills, a lake and a road. */
    disc(180, 190, 74, RGB(30, 84, 84), 255), disc(180, 190, 50, RGB(44, 108, 96), 255), disc(180, 190, 26, RGB(66, 134, 108), 255);
    disc(300, 264, 58, RGB(30, 84, 84), 255), disc(300, 264, 34, RGB(44, 108, 96), 255);
    foil_box(176, 278, 96, 52, 26, RGB(60, 150, 200), 255), disc(192, 300, 30, RGB(60, 150, 200), 255);
    bar(110, 256, 220, 238, 5, RGB(200, 180, 130)), bar(220, 238, 262, 180, 5, RGB(200, 180, 130)), bar(262, 180, 330, 150, 5, RGB(200, 180, 130));
    ring(MID, MID, 162, 6, rock);
    const int wave = ms / 12 % 160;
    ring(MID, MID, clamp(wave, 8, 154), 2, blend(RGB(20, 58, 72), glow, 180 - wave));
    for (int i = 0; i < kept.count; i++) {
        const int x = kept.x[i], y = kept.y[i], c = i % 3 == 0 ? RGB(255, 90, 80) : i % 3 == 1 ? RGB(255, 210, 70) : RGB(130, 255, 150);
        foil_triangle(x - 10, y - 16, x + 10, y - 16, x, y + 2, c);
        disc(x, y - 20, 12, c, 255), disc(x, y - 20, 5, back, 255);
    }
    foil_triangle(MID, MID - 16, MID - 11, MID + 12, MID + 11, MID + 12, RGB(255, 240, 160));
    foil_box(183, 352, 100, 36, 18, back, 220);
    clock_at(small, MID, 354, glow);
}
/* The day, and which way the pins lie from the middle. */
static int look(int i)
{
    int sum = kept.count;
    for (int k = 0; k < kept.count; k++) sum = sum * 31 + kept.x[k] * 7 + kept.y[k];
    return i ? sum : hour * 60 + minute;
}
static void card(int i)
{
    static const char *const WEEK[] = {"일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"}, *const WAY[] = {"북", "북동", "동", "남동", "남", "남서", "서", "북서"};
    const int back = RGB(14, 20, 30), rock = RGB(34, 42, 54), glow = RGB(80, 210, 255), pale = RGB(220, 240, 250);
    char s[24];
    sheet(rock);
    foil_frame(0, 0, CARD, CARD, 28, 3, blend(rock, glow, 80));
    if (!i) {
        int month, day, week;
        today(&month, &day, &week);
        clock_at(big, CARD / 2, 40, glow);
        snprintf(s, sizeof s, "%d월 %d일", month, day), middle(big, s, CARD / 2, 118, pale);
        middle(small, WEEK[week], CARD / 2, 190, blend(rock, glow, 190));
        return;
    }
    if (!kept.count) { middle(small, "지도를 누르면", CARD / 2, 104, pale), middle(small, "표시가 생겨요", CARD / 2, 144, pale); return; }
    for (int k = 0; k < kept.count; k++) {
        const int y = 14 + k * 43, c = k % 3 == 0 ? RGB(255, 90, 80) : k % 3 == 1 ? RGB(255, 210, 70) : RGB(130, 255, 150);
        const int lx = kept.x[k] - MID, ly = kept.y[k] - MID;
        disc(38, y + 21, 11, c, 255), disc(38, y + 21, 4, back, 255);
        foil_text(small, WAY[(int) ((bearing(kept.x[k], kept.y[k]) + 22.5f) / 45) % 8], 64, y + 4, 1, pale);
        snprintf(s, sizeof s, "%dm", (int) sqrtf((float) (lx * lx + ly * ly)) * 2), foil_text(small, s, 256 - foil_letters_width(small, s, 1), y + 4, 1, blend(rock, glow, 200));
    }
}
