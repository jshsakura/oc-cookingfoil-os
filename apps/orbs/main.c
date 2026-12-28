/* A pocket radar for seven lost orbs: drag to walk, tap an orb when it is at the arrow, the key on top changes the scale. */
#include "../kit.h"
static struct { int magic, rounds; } kept;
static struct { float x, y; int found; } orb[7];
static float mx, my, heading;
static int zoom, found, flash, beep;
static const float SCALE[] = {1, .5f, .25f};
static const short GOT[] = {988, 1319}, ALL[] = {523, 659, 784, 1047, 784, 1047, 1319};

static void scatter(void)
{
    found = 0, mx = my = 0;
    for (int i = 0; i < 7; i++) {
        const float a = rad((float) (i * 51 + rnd(50))), r = (float) (180 + rnd(620));
        orb[i].x = sinf(a) * r, orb[i].y = cosf(a) * r, orb[i].found = 0;
    }
}
static void init(void) { foil_kept(&kept, sizeof kept); scatter(); }
static void tick(void)
{
    if (tapped && fy < 74 && fx > 180 && fx < 286) { zoom = (zoom + 1) % 3; foil_tone(660, 50, 40, TONE_SQUARE); return; }
    if (down) {
        mx -= (float) dx / SCALE[zoom], my -= (float) dy / SCALE[zoom];
        if (dx * dx + dy * dy > 4) heading = atan2f((float) -dx, (float) dy) * 57.29578f;
    }
    float best = 1e9f;
    int at = -1;
    for (int i = 0; i < 7; i++) {
        if (orb[i].found) continue;
        const float x = orb[i].x - mx, y = orb[i].y - my, d = sqrtf(x * x + y * y);
        if (d < best) best = d, at = i;
    }
    if (at < 0) { if (tapped && ms - flash > 1500) scatter(); return; }
    if (best < 24) {
        orb[at].found = 1, found++, flash = ms;
        if (found == 7) { PLAY(ALL, 130); kept.rounds++; foil_keep(&kept, sizeof kept); } else PLAY(GOT, 90);
    } else if (ms - beep > clamp((int) best * 3, 260, 1800)) { beep = ms; foil_tone(best < 120 ? 1568 : 1175, 45, 30, TONE_SOFT); }
}
static void paint(void)
{
    const int back = RGB(40, 84, 46), line = RGB(132, 172, 122), amber = RGB(255, 140, 30);
    const float k = SCALE[zoom];
    fill(back);
    const int step = 36, ox = (int) (-mx * k) % step, oy = (int) (-my * k) % step;
    for (int i = -7; i <= 7; i++) {
        foil_box(MID + i * step + ox, 0, 2, SIDE, 0, line, 255);
        foil_box(0, MID + i * step + oy, SIDE, 2, 0, line, 255);
    }
    const int wave = ms / 6 % 300;
    if (wave < 226) ring(MID, MID, wave + 8, 2, blend(back, RGB(150, 255, 170), 200 - wave * 200 / 230));
    for (int i = 0; i < 7; i++) {
        if (orb[i].found) continue;
        float x = (orb[i].x - mx) * k, y = (orb[i].y - my) * k;
        const float d = sqrtf(x * x + y * y);
        const int far = d > 188;
        if (far) x *= 188 / d, y *= 188 / d;
        const int cx = MID + (int) x, cy = MID + (int) y, r = (far ? 6 : 12) + (ms / 260 + i) % 2 * 2;
        for (int k = 3; k > 0; k--) disc(cx, cy, r + k * 5, amber, 40 + (3 - k) * 20);
        disc(cx, cy, r, far ? RGB(255, 176, 60) : RGB(255, 226, 110), 255);
        if (!far) disc(cx, cy, r / 2, RGB(255, 250, 220), 255);
    }
    foil_triangle(px(heading, 26), py(heading, 26), px(heading + 140, 24), py(heading + 140, 24), px(heading - 140, 24), py(heading - 140, 24), RGB(240, 60, 50));
    ring(MID, MID, 233, 24, RGB(176, 178, 170)), ring(MID, MID, 229, 11, RGB(214, 216, 206)), ring(MID, MID, 210, 3, RGB(96, 100, 92));
    foil_box(196, 0, 74, 34, 14, RGB(214, 220, 214), 255);
    middle(small, zoom == 0 ? "x1" : zoom == 1 ? "x2" : "x4", MID, 4, RGB(30, 60, 40));
    for (int i = 0; i < 7; i++) {
        const int x = MID + (i - 3) * 30;
        disc(x, 392 - (i - 3) * (i - 3) * 3, 11, i < found ? RGB(255, 206, 40) : RGB(24, 54, 30), 255);
    }
    if (found == 7) {
        foil_box(93, 190, 280, 86, 26, RGB(255, 206, 40), 255);
        middle(big, "다 찾았다!", MID, 208, RGB(60, 40, 0));
    }
}
