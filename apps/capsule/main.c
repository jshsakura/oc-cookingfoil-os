/* A toy capsule with the time on its clasp. Tap it, it shakes and opens on one of 64 small creatures of its own making. */
#include "../kit.h"
static struct { int magic, met; unsigned char count[64]; } kept;
static int state, since, who = -1, turns, picked = -1; /* 0 closed, 1 shaking, 2 open */
static const short OPEN[] = {523, 784, 1047}, FIRST[] = {523, 659, 784, 1047, 1319};
static void init(void) { foil_kept(&kept, sizeof kept); room = RGB(255, 226, 170); }
static void tick(void)
{
    if (card_hit == 0 && in_box(14, 14, 256, 256) && kept.count[(cy - 14) / 32 * 8 + (cx - 14) / 32]) picked = (cy - 14) / 32 * 8 + (cx - 14) / 32, foil_tone(880, 60, 35, TONE_SOFT);
    if (state == 0 && tapped) state = 1, since = ms;
    else if (state == 1) {
        if (ms - since < 1500) { if ((ms - since) % 500 < 34) foil_tone(196, 70, 50, TONE_SOFT); }
        else {
            state = 2, since = ms, who = picked = rnd(64);
            if (!kept.count[who]) kept.met++, PLAY(FIRST, 90); else PLAY(OPEN, 90);
            if (kept.count[who] < 255) kept.count[who]++;
            foil_keep(&kept, sizeof kept);
        }
    } else if (state == 2 && tapped && ms - since > 700) state = 0, turns++;
}
/* Twelve by twelve, the same on both sides; its number decides everything. */
static void creature(int n, int cx, int cy, int size, int still)
{
    static const int BODY[] = {RGB(255, 120, 90), RGB(100, 180, 255), RGB(130, 220, 120), RGB(255, 200, 70), RGB(200, 140, 255), RGB(255, 150, 200), RGB(110, 220, 210), RGB(170, 170, 190)};
    unsigned s = (unsigned) n * 2654435761u + 12345u;
    const int body = BODY[n % 8], dark = blend(body, 0, 80), x0 = cx - size * 6, y0 = cy - size * 6 + (still ? 0 : (ms / 300 % 2) * 3);
    static const unsigned char WIDE[4][12] = {{2, 3, 4, 5, 5, 5, 4, 5, 5, 5, 4, 2}, {0, 2, 4, 4, 4, 3, 4, 5, 6, 6, 5, 3}, {3, 5, 6, 6, 6, 5, 3, 3, 4, 4, 3, 2}, {1, 2, 3, 4, 5, 6, 6, 6, 6, 5, 4, 4}};
    const unsigned char *wide = WIDE[n / 8 % 4];
    for (int r = 0; r < 12; r++) for (int c = 0; c < 6; c++) {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        int on = 6 - c <= wide[r], ink = body;
        if (r < 2) on = (n >> 5 & 1) ? c == 2 || c == 1 : c == 0 + r || c == 4;     /* ears or horns */
        if (r == 11) on = c == 2 || c == 3;                                          /* feet */
        if (!on) continue;
        if (r > 6 && c > 3) ink = blend(body, RGB(255, 255, 255), 150);
        else if ((s >> 8) % 7 == 0 || r == 11) ink = dark;
        if (r == 4 && c == 3) ink = RGB(255, 255, 255);
        if (r == 5 && c == 3) ink = RGB(20, 20, 30);
        foil_box(x0 + c * size, y0 + r * size, size, size, 0, ink, 255);
        foil_box(x0 + (11 - c) * size, y0 + r * size, size, size, 0, ink, 255);
    }
    foil_box(cx - size, y0 + 6 * size + size / 3, size * 2, size / 2, 0, RGB(20, 20, 30), 255);
}
static void paint(void)
{
    static const int LIDS[] = {RGB(236, 56, 52), RGB(60, 150, 240), RGB(255, 170, 30), RGB(70, 190, 120), RGB(170, 110, 230)};
    const int lid = LIDS[turns % LEN(LIDS)], ink = RGB(24, 24, 30), pale = RGB(246, 246, 248);
    if (state == 2) {
        const int t = clamp(ms - since, 0, 500), gap = t * 236 / 500;
        fill(RGB(255, 246, 214));
        for (int i = 0; i < 12; i++) arc((float) (i * 30 + ms / 40), (float) (i * 30 + ms / 40) + 14, 0, 236, RGB(255, 228, 150));
        creature(who, MID, 210, 16, 0);
        char s[24];
        foil_box(133, 330, 200, 84, 26, RGB(60, 50, 40), 235);
        snprintf(s, sizeof s, "No.%02d", who + 1);
        middle(small, s, MID, 338, RGB(255, 220, 120));
        snprintf(s, sizeof s, "%d / 64", kept.met);
        middle(small, s, MID, 372, pale);
        if (kept.count[who] == 1) foil_box(181, 40, 104, 40, 20, lid, 255), middle(small, "새 친구", MID, 44, pale);
        if (gap < 236) foil_box(0, -gap, SIDE, MID, 0, lid, 255), foil_box(0, MID + gap, SIDE, MID, 0, pale, 255);
        return;
    }
    const float tilt = state ? sinf((float) (ms - since) / 60) * 14 * (float) ((ms - since) % 500 < 300) : 0;
    fill(pale);
    /* The lid is two large triangles, so that it can lean. */
    const float c = cosf(rad(tilt)), n = sinf(rad(tilt));
#define P(u, v) (int) (MID + c * (u) - n * (v)), (int) (MID + n * (u) + c * (v))
    foil_triangle(P(-420, 0), P(420, 0), P(420, -520), lid);
    foil_triangle(P(-420, 0), P(420, -520), P(-420, -520), lid);
#undef P
    for (int i = 0; i < 4; i++) disc(px(-50 + (float) i * 34 + tilt, 168), py(-50 + (float) i * 34 + tilt, 168), 15 - i * 3, blend(lid, pale, 110), 255);
    spoke(90 + tilt, -240, 240, 14, blend(lid, 0, 90));
    foil_box(MID - 78, MID - 52, 156, 104, 34, blend(lid, 0, 90), 255);
    foil_box(MID - 70, MID - 44, 140, 88, 28, pale, 255);
    if (state) for (int i = 0; i < 3; i++) disc(MID + (i - 1) * 36, MID, (ms - since) / 170 % 3 == i ? 13 : 8, lid, 255);
    else clock_at(big, MID, 206, ink);
    ring(MID, MID, 233, 6, blend(lid, 0, 60));
    char s[16];
    snprintf(s, sizeof s, "%d / 64", kept.met);
    if (!state) middle(small, s, MID, 384, RGB(120, 120, 130));
}
/* All of them, and the one that was met last or is pressed. */
static int look(int i) { return i ? (picked + 1) * 1000 + (picked < 0 ? 0 : kept.count[picked]) * 2 + ms / 300 % 2 : kept.met * 100 + picked; }
static void card(int i)
{
    const int brown = RGB(96, 70, 44);
    sheet(RGB(255, 250, 236));
    if (!i) {
        for (int n = 0; n < 64; n++) {
            const int x = 30 + n % 8 * 32, y = 30 + n / 8 * 32;
            if (n == picked) foil_box(x - 16, y - 16, 32, 32, 8, RGB(255, 214, 120), 255);
            if (kept.count[n]) creature(n, x, y, 2, 1); else disc(x, y, 4, RGB(232, 218, 188), 255);
        }
        return;
    }
    if (picked < 0) { middle(small, "캡슐을 눌러요", CARD / 2, 126, brown); return; }
    char s[32];
    creature(picked, CARD / 2, 112, 12, 0);
    snprintf(s, sizeof s, "No.%02d", picked + 1);
    middle(big, s, CARD / 2, 188, brown);
    snprintf(s, sizeof s, "%d번 만났어요", kept.count[picked]);
    middle(small, s, CARD / 2, 240, RGB(170, 130, 80));
}
