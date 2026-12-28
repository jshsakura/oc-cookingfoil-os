/* A tracking sight: drag to turn it, and when a runaway drone is in the cross, tap to send a net. A minute a round. */
#include "../kit.h"
static struct { int magic, best; } kept;
static struct { float x, y, vx, vy; int gone; } prey[4];
static float ax, ay;
static int score, ends, fired = -9999, hit = -9999, on = -1;
static const short CATCH[] = {784, 1175}, OVER[] = {784, 659, 523};
static void fresh(int i) { prey[i].x = (float) (rnd(900) - 450), prey[i].y = (float) (rnd(700) - 350), prey[i].vx = (float) (rnd(9) - 4) * .5f, prey[i].vy = (float) (rnd(7) - 3) * .4f, prey[i].gone = 0; }
static void init(void) { foil_kept(&kept, sizeof kept); for (int i = 0; i < 4; i++) fresh(i); }
static void tick(void)
{
    if (!ends) { if (tapped) ends = ms + 60000, score = 0, foil_tone(880, 90, 40, TONE_SOFT); return; }
    if (ms > ends) { ends = 0; if (score > kept.best) kept.best = score, foil_keep(&kept, sizeof kept); PLAY(OVER, 140); return; }
    ax -= (float) dx * 1.3f, ay -= (float) dy * 1.3f;
    on = -1;
    for (int i = 0; i < 4; i++) {
        prey[i].x += prey[i].vx, prey[i].y += prey[i].vy;
        if (fabsf(prey[i].x) > 480) prey[i].vx = -prey[i].vx;
        if (fabsf(prey[i].y) > 380) prey[i].vy = -prey[i].vy;
        const float x = prey[i].x - ax, y = prey[i].y - ay;
        if (x * x + y * y < 34 * 34) on = i;
    }
    if (ax < -480) ax = -480;
    if (ax > 480) ax = 480;
    if (ay < -380) ay = -380;
    if (ay > 380) ay = 380;
    if (lifted && (fx - from_x) * (fx - from_x) + (fy - from_y) * (fy - from_y) < 200 && ms - fired > 350) {
        fired = ms;
        if (on >= 0) hit = ms, score++, fresh(on), PLAY(CATCH, 80);
        else foil_tone(220, 90, 40, TONE_NOISE);
    }
}
static void paint(void)
{
    const int red = RGB(255, 60, 50), dim = RGB(110, 24, 24), green = RGB(90, 255, 140);
    fill(RGB(10, 8, 12));
    for (int i = -6; i <= 6; i++) {
        const int x = MID + i * 90 - (int) ax % 90, y = MID + i * 90 - (int) ay % 90;
        foil_box(x, 0, 1, SIDE, 0, RGB(44, 24, 30), 255);
        foil_box(0, y, SIDE, 1, 0, RGB(44, 24, 30), 255);
    }
    float close = 1e9f;
    for (int i = 0; ends && i < 4; i++) {
        const float rx = prey[i].x - ax, ry = prey[i].y - ay, d = sqrtf(rx * rx + ry * ry);
        if (d < close) close = d;
        if (d > 210) { const int x = MID + (int) (rx / d * 196), y = MID + (int) (ry / d * 196); disc(x, y, 7, RGB(255, 190, 60), 255); continue; }
        const int x = MID + (int) rx, y = MID + (int) ry, c = i == on ? green : RGB(230, 230, 240);
        foil_box(x - 14, y - 7, 28, 14, 7, c, 255);
        bar((float) x - 24, (float) y - 12, (float) x + 24, (float) y + 12, 3, c);
        bar((float) x - 24, (float) y + 12, (float) x + 24, (float) y - 12, 3, c);
        for (int k = 0; k < 4; k++) disc(x + (k & 1 ? 24 : -24), y + (k & 2 ? 12 : -12), 5 + ms / 60 % 2 * 2, c, 150);
        if (i == on) foil_frame(x - 38, y - 30, 76, 60, 8, 3, green);
    }
    const int cross = on >= 0 ? green : red;
    ring(MID, MID, 226, 5, dim);
    ring(MID, MID, 120, 2, cross);
    ring(MID, MID, 44, 2, cross);
    foil_box(MID - 1, 40, 2, 150, 0, cross, 255), foil_box(MID - 1, 276, 2, 150, 0, cross, 255);
    foil_box(40, MID - 1, 150, 2, 0, cross, 255), foil_box(276, MID - 1, 150, 2, 0, cross, 255);
    for (int i = 1; i < 8; i++) {
        foil_box(MID - 6, MID + 44 + i * 20, 12, 2, 0, cross, 255), foil_box(MID - 6, MID - 44 - i * 20, 12, 2, 0, cross, 255);
        foil_box(MID + 44 + i * 20, MID - 6, 2, 12, 0, cross, 255), foil_box(MID - 44 - i * 20, MID - 6, 2, 12, 0, cross, 255);
    }
    disc(MID, MID, 3, cross, 255);
    if (ms - fired < 260) ring(MID, MID, 20 + (ms - fired) / 3, 4, ms - hit < 260 ? green : RGB(120, 120, 130));
    char s[24];
    if (ends) {
        snprintf(s, sizeof s, "%dm", (int) close);
        foil_text(small, s, 290, 300, 1, cross);
        number(big, score, MID, 60, RGB(255, 255, 255));
        arc(0, (float) (ends - ms) * .006f, 226, 232, RGB(255, 190, 60));
    } else {
        foil_box(83, 168, 300, 130, 30, RGB(30, 12, 16), 245);
        foil_frame(83, 168, 300, 130, 30, 3, red);
        middle(big, score ? "끝!" : "누르면 시작", MID, 182, RGB(255, 255, 255));
        snprintf(s, sizeof s, "이번 %d  최고 %d", score, kept.best);
        middle(small, s, MID, 246, RGB(255, 190, 60));
    }
}
