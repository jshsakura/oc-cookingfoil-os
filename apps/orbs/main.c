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
static void init(void) { foil_kept(&kept, sizeof kept); scatter(); room = RGB(232, 234, 224); }
static void tick(void)
{
    if ((tapped && fy < 74 && fx > 180 && fx < 286) || card_hit == 0) { zoom = (zoom + 1) % 3; foil_tone(660, 50, 40, TONE_SQUARE); return; }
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
/* A light without an edge. */
static void shine(int x, int y, int r, int bright)
{
    for (int k = 0; k < 7; k++) disc(x, y, r * (7 - k) / 7, RGB(246, 142, 48), 26 + k * 9);
    if (bright) for (int k = 0; k < 4; k++) disc(x, y, r * (4 - k) / 8 + 2, RGB(255, 232, 112), 90 + k * 30);
}
static void paint(void)
{
    const int glass = RGB(84, 110, 73), line = RGB(158, 190, 150), ink = RGB(48, 48, 40), metal = RGB(208, 210, 196);
    const float k = SCALE[zoom], s = .342f, c = .94f;
    fill(glass);
    /* The grid leans, and slides under the one who walks. */
    for (int n = 0; n < 2; n++) {
        const float nx = n ? s : c, ny = n ? c : -s, tx = n ? c : s, ty = n ? -s : c, slide = fmodf(-(mx * nx + my * ny) * k, 34);
        for (int i = -7; i <= 7; i++) {
            const float off = (float) i * 34 + slide;
            foil_line((int) (MID + nx * off - tx * 226), (int) (MID + ny * off - ty * 226), (int) (MID + nx * off + tx * 226), (int) (MID + ny * off + ty * 226), 2, line);
        }
    }
    for (int i = 0; i < 7; i++) {
        if (orb[i].found) continue;
        float x = (orb[i].x - mx) * k, y = (orb[i].y - my) * k;
        const float d = sqrtf(x * x + y * y);
        const int far = d > 184;
        if (far) x *= 184 / d, y *= 184 / d;
        shine(MID + (int) x, MID + (int) y, (far ? 22 : 34) + (int) (3 * sinf((float) ms / 380 + (float) i)), !far);
    }
    foil_triangle(px(heading, 18), py(heading, 18), px(heading + 140, 17), py(heading + 140, 17), px(heading - 140, 17), py(heading - 140, 17), RGB(214, 40, 34));
    ring(MID, MID, 234, 27, metal), ring(MID, MID, 220, 2, blend(metal, ink, 150)), ring(MID, MID, 209, 3, ink), ring(MID, MID, 233, 2, ink);
    foil_box(187, -8, 92, 46, 10, ink, 255), foil_box(190, -8, 86, 43, 8, RGB(128, 128, 120), 255);
    middle(small, zoom == 0 ? "x1" : zoom == 1 ? "x2" : "x4", MID, 1, RGB(255, 255, 255));
    for (int i = 0; i < 7; i++) {
        const int x = MID + (i - 3) * 28;
        disc(x, 400 - (i - 3) * (i - 3) * 3, 9, ink, 255), disc(x, 400 - (i - 3) * (i - 3) * 3, 7, i < found ? RGB(255, 190, 60) : RGB(60, 82, 52), 255);
    }
    if (found == 7) {
        foil_box(93, 190, 280, 86, 26, RGB(255, 206, 40), 255);
        middle(big, "다 찾았다!", MID, 208, RGB(60, 40, 0));
    }
}
static void nearest(int *far, float *way)
{
    float best = 1e9f;
    for (int i = 0; i < 7; i++) {
        const float x = orb[i].x - mx, y = orb[i].y - my, d = sqrtf(x * x + y * y);
        if (!orb[i].found && d < best) best = d, *way = atan2f(x, -y) * 57.29578f;
    }
    *far = best < 1e8f ? (int) best : -1;
}
/* Where the nearest is, and how many there are by now. */
static int look(int i)
{
    int far;
    float way = 0;
    if (i) return found * 1000 + kept.rounds;
    nearest(&far, &way);
    return far * 4000 + (int) way / 2 * 4 + zoom;
}
static void card(int i)
{
    const int glass = RGB(84, 110, 73), ink = RGB(48, 48, 40), lamp = RGB(255, 190, 60);
    char s[24];
    if (i) {
        sheet(RGB(250, 250, 244));
        for (int k = 0; k < 7; k++) {
            const int x = k < 3 ? 78 + k * 64 : 46 + (k - 3) * 64, y = k < 3 ? 62 : 126;
            disc(x, y, 27, k < found ? RGB(236, 130, 30) : RGB(222, 222, 212), 255), disc(x, y, 23, k < found ? lamp : RGB(236, 236, 228), 255);
            if (k < found) disc(x - 8, y - 9, 6, RGB(255, 236, 180), 255);
        }
        snprintf(s, sizeof s, "%d / 7", found);
        middle(big, s, CARD / 2, 168, ink);
        snprintf(s, sizeof s, "모두 모은 횟수 %d", kept.rounds);
        middle(small, s, CARD / 2, 228, RGB(130, 130, 116));
        return;
    }
    int far;
    float way = 0;
    nearest(&far, &way);
    sheet(glass);
    if (far >= 0) {
        const float n = sinf(rad(way)), c = -cosf(rad(way)), x = 142, y = 92;
        fine(x + n * 62, y + c * 62, x - n * 34 - c * 40, y - c * 34 + n * 40, x - n * 14, y - c * 14, lamp);
        fine(x + n * 62, y + c * 62, x - n * 34 + c * 40, y - c * 34 - n * 40, x - n * 14, y - c * 14, lamp);
        snprintf(s, sizeof s, "%dm", far);
        middle(big, s, CARD / 2, 160, RGB(250, 255, 240));
    } else middle(big, "다 찾았다!", CARD / 2, 100, lamp);
    foil_box(82, 222, 120, 44, 14, ink, 255);
    middle(small, zoom == 0 ? "x1" : zoom == 1 ? "x2" : "x4", CARD / 2, 228, RGB(255, 255, 255));
}
