/* A courier's round map: hold a finger where you want to drive, and bring every parcel to its flag before the ring runs out. */
#include "../kit.h"
static struct { int magic, best; } kept;
static float x = 60, y = 60, heading;
static int gx, gy, loaded, score, ends, health = 100, bump;
#define BLOCK 120
#define ROAD 34
static const short GET[] = {659, 880}, GIVE[] = {784, 988, 1319}, OVER[] = {523, 440, 349};
static int road(int wx, int wy) { const int a = ((wx % BLOCK) + BLOCK) % BLOCK, b = ((wy % BLOCK) + BLOCK) % BLOCK; return a < ROAD || b < ROAD; }
static void aim(void) { gx = ((int) x / BLOCK + rnd(7) - 3) * BLOCK + ROAD / 2, gy = ((int) y / BLOCK + (rnd(2) ? 2 : -2) + rnd(2)) * BLOCK + ROAD / 2; }
static void init(void) { foil_kept(&kept, sizeof kept); x = y = ROAD / 2; }
static void tick(void)
{
    if (!ends) { if (tapped) ends = ms + 40000, score = loaded = 0, health = 100, aim(), foil_tone(440, 120, 40, TONE_SOFT); return; }
    if (ms > ends || health <= 0) { ends = 0; if (score > kept.best) kept.best = score, foil_keep(&kept, sizeof kept); PLAY(OVER, 150); return; }
    if (down && !near(MID, MID, 20)) {
        heading = bearing(fx, fy);
        const float nx = x + sinf(rad(heading)) * 4.2f, ny = y - cosf(rad(heading)) * 4.2f;
        /* Along a wall it slides on. */
        if (road((int) nx, (int) ny)) x = nx, y = ny;
        else if (road((int) nx, (int) y)) x = nx;
        else if (road((int) x, (int) ny)) y = ny;
        else if (ms - bump > 500) bump = ms, health -= 4, foil_tone(110, 90, 50, TONE_NOISE);
    }
    const float ax = (float) gx - x, ay = (float) gy - y;
    if (ax * ax + ay * ay < 26 * 26) {
        loaded = !loaded;
        if (!loaded) score++, ends += 9000, PLAY(GIVE, 80); else PLAY(GET, 80);
        aim();
    }
}
static void paint(void)
{
    const int land = RGB(62, 68, 78), street = RGB(150, 156, 166);
    fill(land);
    const int left = (int) x - MID, top = (int) y - MID;
    for (int i = 0; i < 6; i++) for (int j = 0; j < 6; j++) {
        const int bx = (left / BLOCK + i - 1) * BLOCK, by = (top / BLOCK + j - 1) * BLOCK, kind = (unsigned) (bx / BLOCK * 7 + by / BLOCK * 13) % 9;
        const int c = kind == 0 ? RGB(70, 120, 76) : kind == 1 ? RGB(60, 110, 150) : kind == 2 ? RGB(92, 84, 78) : land;
        if (c != land) foil_box(bx + ROAD - left, by + ROAD - top, BLOCK - ROAD, BLOCK - ROAD, 10, c, 255);
    }
    for (int i = -1; i < 6; i++) {
        foil_box((left / BLOCK + i) * BLOCK - left, 0, ROAD, SIDE, 0, street, 255);
        foil_box(0, (top / BLOCK + i) * BLOCK - top, SIDE, ROAD, 0, street, 255);
    }
    if (ends) {
        float rx = (float) gx - x, ry = (float) gy - y;
        const float d = sqrtf(rx * rx + ry * ry);
        if (d > 176) rx *= 176 / d, ry *= 176 / d;
        const int c = loaded ? RGB(90, 220, 120) : RGB(255, 200, 40), cx = MID + (int) rx, cy = MID + (int) ry;
        disc(cx, cy, 20 + ms / 300 % 2 * 3, 0, 120), disc(cx, cy, 15, c, 255);
        if (loaded) foil_box(cx - 5, cy - 9, 3, 18, 0, 0, 255), foil_triangle(cx - 2, cy - 9, cx + 9, cy - 4, cx - 2, cy + 1, 0);
        else foil_box(cx - 7, cy - 6, 14, 13, 2, RGB(110, 70, 20), 255);
    }
    for (int k = 0; k < 2; k++) {
        const float r = k ? 15 : 20;
        foil_triangle(px(heading, r), py(heading, r), px(heading + 140, r), py(heading + 140, r), px(heading + 180, r / 3), py(heading + 180, r / 3), k ? RGB(255, 255, 255) : 0);
        foil_triangle(px(heading, r), py(heading, r), px(heading - 140, r), py(heading - 140, r), px(heading + 180, r / 3), py(heading + 180, r / 3), k ? RGB(255, 255, 255) : 0);
    }
    ring(MID, MID, 234, 24, RGB(16, 18, 22));
    arc(184, 356, 214, 226, RGB(30, 60, 36)), arc(184, 184 + (float) health * 1.72f, 214, 226, RGB(90, 210, 100));
    arc(4, 176, 214, 226, RGB(24, 48, 80));
    if (ends) arc(4, 4 + (float) clamp(ends - ms, 0, 40000) * .0043f, 214, 226, RGB(80, 160, 250));
    middle(small, "N", MID, 4, RGB(255, 255, 255));
    if (ends) number(big, score, MID, 340, RGB(255, 255, 255));
    else {
        char s[24];
        foil_box(83, 158, 300, 150, 30, RGB(20, 24, 30), 235);
        middle(big, score ? "배달 끝!" : "누르면 출발", MID, 176, RGB(255, 255, 255));
        snprintf(s, sizeof s, "이번 %d  최고 %d", score, kept.best);
        middle(small, s, MID, 246, RGB(255, 200, 40));
    }
}
