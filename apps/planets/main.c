/* The sun and its eight, going round. Tap one: it comes near and says who it is. */
#include "../kit.h"
static const struct { const char *name, *voice, *fact; int r, size, ink; float speed, start; } P[] = {
    {"태양", "p0", "스스로 빛나는 별", 0, 25, RGB(255, 196, 50), 0, 0},
    {"수성", "p1", "가장 작은 행성", 46, 6, RGB(180, 170, 160), 1.6f, 40}, {"금성", "p2", "가장 뜨거운 행성", 67, 9, RGB(240, 200, 120), 1.2f, 160},
    {"지구", "p3", "우리가 사는 곳", 91, 11, RGB(70, 150, 240), .9f, 280}, {"화성", "p4", "붉은 행성", 114, 8, RGB(226, 96, 60), .7f, 80},
    {"목성", "p5", "가장 큰 행성", 143, 19, RGB(224, 176, 130), .4f, 210}, {"토성", "p6", "고리가 멋진 행성", 174, 15, RGB(236, 210, 150), .3f, 330},
    {"천왕성", "p7", "누워서 도는 행성", 200, 11, RGB(150, 224, 230), .2f, 120}, {"해왕성", "p8", "가장 먼 행성", 221, 11, RGB(70, 100, 230), .15f, 20},
};
/* A year of each, and how wide it is beside the earth. */
static const char *const YEAR[] = {"", "88일", "225일", "365일", "687일", "12년", "29년", "84년", "165년"}, *const WIDTH[] = {"109배", "0.4배", "0.9배", "1배", "0.5배", "11배", "9배", "4배", "4배"};
static float angle[9];
static int who = -1, since;
static void init(void) { for (int i = 0; i < 9; i++) angle[i] = P[i].start; say("hello", 0, 0); }
static void tick(void)
{
    talk();
    if (who < 0) for (int i = 1; i < 9; i++) angle[i] = fmodf(angle[i] + P[i].speed, 360);
    if (card_hit == 0) {
        const int i = clamp((cy - 10) / 88, 0, 2) * 3 + clamp((cx - 10) / 88, 0, 2);
        who = i, since = ms;
        foil_tone(300 + who * 70, 160, 40, TONE_SOFT), say(P[who].voice, 0, 0);
    }
    if (!tapped) return;
    if (who >= 0) { if (ms - since > 500) who = -1, foil_tone(400, 80, 30, TONE_SOFT); return; }
    int best = 40 * 40;
    for (int i = 0; i < 9; i++) {
        const int x = px(angle[i], (float) P[i].r) - fx, y = py(angle[i], (float) P[i].r) - fy, d = x * x + y * y;
        if (d < best) best = d, who = i;
    }
    if (who < 0) return;
    since = ms;
    foil_tone(300 + who * 70, 160, 40, TONE_SOFT);
    say(P[who].voice, 0, 0);
}
static void ball(int i, int x, int y, int r)
{
    const int c = P[i].ink, light = blend(c, RGB(255, 255, 255), 90), dark = blend(c, 0, 90);
    if (r < 26) {
        if (i == 6) foil_box(x - r * 2, y - 2, r * 4, 5, 2, RGB(200, 170, 110), 255);
        disc(x, y, r, c, 255);
        if (i == 3) disc(x - 3, y - 2, 4, RGB(90, 190, 90), 255);
        if (i == 5) foil_box(x - r + 1, y - 3, r * 2 - 2, 4, 1, dark, 255);
        return;
    }
    if (i == 0) for (int k = 0; k < 12; k++) {
        const float a = rad((float) (k * 30 + ms / 40)), c1 = sinf(a - .13f), s1 = cosf(a - .13f), c2 = sinf(a + .13f), s2 = cosf(a + .13f), in = (float) r - 4, out = (float) r + 26;
        foil_triangle(x + (int) (c1 * in), y - (int) (s1 * in), x + (int) (c2 * in), y - (int) (s2 * in), x + (int) (sinf(a) * out), y - (int) (cosf(a) * out), RGB(255, 170, 40));
    }
    if (i == 6) for (int k = 0; k < 2; k++) foil_frame(x - r * 7 / 4 + k * 14, y - r / 3 + k * 5, r * 7 / 2 - k * 28, r * 2 / 3 - k * 10, r / 3, 8, k ? RGB(170, 140, 96) : RGB(214, 186, 130));
    disc(x, y, r, dark, 255), disc(x - 4, y - 4, r - 6, c, 255);
    if (i == 5 || i == 2) for (int k = -2; k <= 2; k++) { const int w = (int) sqrtf((float) (r * r - k * k * 900)) - 14; foil_box(x - w, y + k * 30 - 5, w * 2, 11, 5, k & 1 ? light : dark, 130); }
    if (i == 5) foil_box(x + 14, y + 22, 40, 24, 12, RGB(214, 96, 70), 255);
    if (i == 3) disc(x - 34, y - 26, 30, RGB(90, 190, 90), 255), disc(x - 14, y - 8, 22, RGB(90, 190, 90), 255), disc(x + 34, y + 26, 26, RGB(90, 190, 90), 255), foil_box(x - 30, y - r + 6, 60, 14, 7, RGB(250, 250, 255), 255);
    if (i == 1 || i == 4) for (int k = 0; k < 6; k++) disc(x + (k * 47 % 120) - 60, y + (k * 71 % 110) - 55, 7 + k * 5 % 11, dark, 150);
    if (i == 6) foil_box(x - r * 7 / 4 + 20, y + r / 3 - 12, r * 7 / 2 - 40, 9, 4, RGB(214, 186, 130), 255);
    disc(x - r / 2, y - r / 2, r / 8, light, 255);
    /* Eyes, so that a small one knows it for a friend. */
    const int shut = ms % 3200 < 140;
    for (int k = -1; k <= 1; k += 2) shut ? foil_box(x + k * 26 - 9, y + 4, 18, 4, 2, RGB(30, 26, 40), 255) : disc(x + k * 26, y + 4, 9, RGB(30, 26, 40), 255);
    if (!shut) for (int k = -1; k <= 1; k += 2) disc(x + k * 26 - 3, y + 1, 3, RGB(255, 255, 255), 255);
    foil_box(x - 9, y + 24, 18, 7, 3, RGB(30, 26, 40), 255);
}
static void paint(void)
{
    fill(RGB(8, 8, 26));
    for (int i = 0; i < 46; i++) { const int x = i * 191 % 466, y = i * 283 % 461; foil_box(x, y, 2 + i % 2, 2 + i % 2, 0, blend(RGB(8, 8, 26), RGB(255, 255, 255), 90 + (i * 37 + ms / 14) % 150), 255); }
    if (who >= 0) {
        const int r = clamp(30 + (ms - since) / 3, 30, who == 5 ? 116 : who == 1 || who == 4 ? 84 : 98);
        ball(who, MID, 176, r);
        middle(huge, P[who].name, MID, 298, RGB(255, 255, 255));
        middle(small, P[who].fact, MID, 398, RGB(255, 220, 130));
        return;
    }
    for (int i = 1; i < 9; i++) ring(MID, MID, P[i].r, 1, RGB(50, 54, 92));
    disc(MID, MID, 33 + ms / 200 % 2 * 2, RGB(255, 150, 30), 90);
    for (int i = 0; i < 9; i++) ball(i, px(angle[i], (float) P[i].r), py(angle[i], (float) P[i].r), P[i].size);
}
/* All nine to choose from, and some numbers of the one that came near. */
static int look(int i) { (void) i; return who; }
static void card(int i)
{
    const int pale = RGB(230, 234, 255), quiet = RGB(140, 146, 196);
    sheet(RGB(20, 22, 52));
    if (!i) {
        for (int k = 0; k < 9; k++) {
            const int x = 54 + k % 3 * 88, y = 40 + k / 3 * 88;
            if (k == who) foil_box(x - 42, y - 34, 84, 86, 18, RGB(56, 60, 116), 255);
            ball(k, x, y, k == 0 ? 25 : 10 + P[k].size * 3 / 5);
            middle(small, P[k].name, x, y + 21, k == who ? RGB(255, 255, 255) : quiet);
        }
        return;
    }
    if (who < 0) { middle(small, "별을 눌러 보세요", CARD / 2, 126, quiet); return; }
    middle(small, "지구와 견준 너비", CARD / 2, 30, quiet), middle(big, WIDTH[who], CARD / 2, 64, RGB(255, 220, 130));
    if (who) middle(small, "해를 한 바퀴", CARD / 2, 156, quiet), middle(big, YEAR[who], CARD / 2, 190, pale);
    else middle(small, "모두가 이 둘레를", CARD / 2, 162, pale), middle(small, "돌고 있어요", CARD / 2, 200, pale);
}
