/* How many are there? Tap each one to count it aloud, then choose the number. */
#include "../kit.h"
static struct { int magic, level, right; } kept;
static int n, what, pick[3], sx[10], sy[10], counted[10], sum, won = -9999, wrong = -1, wrong_at;
static const char *const N[] = {"", "n1", "n2", "n3", "n4", "n5", "n6", "n7", "n8", "n9", "n10"};
static const short RIGHT[] = {659, 784, 1047}, NO[] = {330, 262};
static void deal(void)
{
    const int most = clamp(3 + kept.level / 3, 3, 10), was = n;
    while ((n = 1 + rnd(most)) == was) {}
    what = rnd(5), sum = 0, wrong = -1;
    for (int i = 0; i < n; i++) {
        counted[i] = 0;
        for (int tries = 0, ok = 0; !ok && tries < 400; tries++) {
            sx[i] = 92 + rnd(283), sy[i] = 76 + rnd(196), ok = (sx[i] - MID) * (sx[i] - MID) + (sy[i] - MID) * (sy[i] - MID) < 178 * 178;
            for (int k = 0; k < i; k++) if ((sx[i] - sx[k]) * (sx[i] - sx[k]) + (sy[i] - sy[k]) * (sy[i] - sy[k]) < 62 * 62) ok = 0;
        }
    }
    const int at = rnd(3);
    int low = n - at;
    if (low < 1) low = 1;
    if (low > 8) low = 8;
    for (int i = 0; i < 3; i++) pick[i] = low + i;
    say("howmany", 0, 0);
}
static void init(void) { foil_kept(&kept, sizeof kept); deal(); }
static void tick(void)
{
    talk();
    if (won > 0) { if (ms - won > 1600 && !talking()) won = -9999, deal(); return; }
    if (!tapped) return;
    for (int i = 0; i < 3; i++) if (near(MID + (i - 1) * 104, 358 + (i == 1 ? 26 : 0), 48)) {
        if (pick[i] == n) { won = ms, kept.level++, kept.right++, foil_keep(&kept, sizeof kept); PLAY(RIGHT, 90); say(N[n], "good", 0); }
        else { wrong = i, wrong_at = ms, kept.level = clamp(kept.level - 1, 0, 99); PLAY(NO, 110); say("again", 0, 0); for (int k = 0; k < n; k++) counted[k] = 0; sum = 0; }
        return;
    }
    for (int i = 0; i < n; i++) if (!counted[i] && near(sx[i], sy[i], 36)) { counted[i] = ++sum; foil_tone(440 + sum * 60, 70, 35, TONE_SOFT); say(N[sum], 0, 0); return; }
}
static void thing(int kind, int x, int y)
{
    const int red = RGB(236, 76, 70), leaf = RGB(90, 180, 80), dark = RGB(60, 50, 50), white = RGB(255, 255, 255);
    switch (kind) {
    case 0: disc(x - 8, y + 2, 19, red, 255), disc(x + 8, y + 2, 19, red, 255), foil_box(x - 2, y - 28, 5, 14, 2, RGB(120, 80, 40), 255), foil_box(x + 3, y - 27, 17, 9, 5, leaf, 255), disc(x - 14, y - 5, 4, RGB(255, 190, 180), 255); break;
    case 1: foil_triangle(x + 16, y, x + 32, y - 14, x + 32, y + 14, RGB(255, 150, 50)), foil_box(x - 26, y - 17, 50, 34, 17, RGB(255, 170, 60), 255), disc(x - 13, y - 4, 5, dark, 255), foil_box(x + 1, y - 13, 5, 26, 2, white, 200); break;
    case 2: for (int i = 0; i < 5; i++) disc(x + (int) (sinf((float) i * 1.2566f) * 17), y - (int) (cosf((float) i * 1.2566f) * 17), 13, RGB(255, 140, 190), 255); disc(x, y, 10, RGB(255, 215, 70), 255); break;
    case 3: disc(x, y + 4, 21, RGB(255, 214, 60), 255), disc(x, y - 14, 14, RGB(255, 214, 60), 255), disc(x - 5, y - 17, 3, dark, 255), disc(x + 5, y - 17, 3, dark, 255), foil_triangle(x - 5, y - 11, x + 5, y - 11, x, y - 4, RGB(255, 130, 40)); break;
    default: foil_box(x - 27, y - 5, 54, 20, 7, RGB(80, 150, 240), 255), foil_box(x - 16, y - 20, 32, 20, 8, RGB(80, 150, 240), 255), foil_box(x - 11, y - 15, 22, 11, 3, RGB(210, 236, 255), 255), disc(x - 14, y + 15, 8, dark, 255), disc(x + 14, y + 15, 8, dark, 255);
    }
}
static void paint(void)
{
    static const int KEY[] = {RGB(255, 130, 110), RGB(255, 184, 60), RGB(100, 180, 240)};
    char s[8];
    fill(RGB(236, 248, 226));
    if (!wide) foil_box(0, 300, SIDE, 166, 0, RGB(196, 226, 170), 255);
    for (int i = 0; i < n; i++) {
        const int up = won > 0 ? (int) (fabsf(sinf((float) (ms - won) / 150 + (float) i)) * 16) : 0;
        if (counted[i]) disc(sx[i], sy[i] - up, 36, RGB(255, 255, 255), 255);
        thing(what, sx[i], sy[i] - up);
        if (counted[i] && won < 0) disc(sx[i] + 24, sy[i] - 22, 17, RGB(70, 80, 110), 255), snprintf(s, sizeof s, "%d", counted[i]), middle(small, s, sx[i] + 24, sy[i] - 39, RGB(255, 255, 255));
    }
    for (int i = 0; i < 3; i++) {
        const int shake = wrong == i && ms - wrong_at < 400 ? (ms / 50 % 2 * 12 - 6) : 0, x = MID + (i - 1) * 104 + shake, y = 358 + (i == 1 ? 26 : 0), good = won > 0 && pick[i] == n;
        disc(x, y + 5, 47, blend(KEY[i], 0, 70), 255), disc(x, y, 47, good ? RGB(90, 200, 110) : KEY[i], 255);
        number(huge, pick[i], x, y - 45, RGB(255, 255, 255));
    }
    if (won > 0) stars(ms - won);
}
/* The frame of ten that fills while they are counted, and how many were right. */
static int look(int i) { return i ? kept.right : sum * 100 + what * 10 + (won > 0); }
static void card(int i)
{
    const int ink = RGB(70, 80, 110);
    sheet(RGB(255, 255, 255));
    if (!i) {
        const int full = won > 0 ? n : sum;
        for (int k = 0; k < 10; k++) {
            const int x = 34 + k % 5 * 54, y = 50 + k / 5 * 62;
            foil_box(x - 25, y - 28, 50, 56, 12, k < full ? RGB(255, 214, 90) : RGB(238, 240, 232), 255);
            if (k < full) disc(x, y, 14, RGB(236, 76, 70), 255);
        }
        if (full) number(huge, full, CARD / 2, 176, ink); else middle(small, "눌러서 세어 봐요", CARD / 2, 206, ink);
        return;
    }
    middle(small, "맞힌 문제", CARD / 2, 26, ink);
    number(big, kept.right, CARD / 2, 62, RGB(255, 130, 110));
    for (int k = 0; k < 10; k++) {
        const int x = CARD / 2 + (k % 5 - 2) * 48, y = 156 + k / 5 * 54, c = k < (kept.right % 10 ? kept.right % 10 : kept.right ? 10 : 0) ? RGB(255, 200, 60) : RGB(230, 236, 224);
        foil_triangle(x, y - 18, x - 16, y + 9, x + 16, y + 9, c), foil_triangle(x, y + 18, x - 16, y - 9, x + 16, y - 9, c);
    }
}
