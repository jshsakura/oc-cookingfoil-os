/* Learning to read a clock: drag a hand and hear the time, or answer the question that is asked. The key in the middle changes between the two. */
#include "../kit.h"
static struct { int magic, right; } kept;
static int hours = 3, half, asking, want, want_half, won = -9999, held, silent, told = -1;
static const char *const H[] = {"h12", "h1", "h2", "h3", "h4", "h5", "h6", "h7", "h8", "h9", "h10", "h11"};
static const short RIGHT[] = {659, 784, 1047};
static void ask(void)
{
    const int was = want;
    while ((want = rnd(12)) == was || want == hours) {}
    want_half = kept.right > 9 && rnd(2);
    say("make", H[want], want_half ? "half" : "oclock");
    asking = 1;
}
static void init(void) { foil_kept(&kept, sizeof kept); say("hello", 0, 0); }
static void tick(void)
{
    talk();
    if (card_hit == 0 && won < 0) say(H[hours], half ? "half" : "oclock", 0);
    if (won > 0) { if (ms - won > 1500 && !talking()) won = -9999, ask(); return; }
    if (tapped && near(MID, MID, 44)) {
        if (asking) asking = 0, say("free", 0, 0); else ask();
        silent = 1;
        return;
    }
    if (tapped) held = 1, silent = 0;
    if (down && held && !near(MID, MID, 40)) {
        const float a = bearing(fx, fy);
        /* Half an hour is a step; before the tenth answer only whole hours. */
        const int step = kept.right > 9 || !asking ? (int) (a / 15 + .5f) % 24 : (int) (a / 30 + .5f) % 12 * 2;
        if (step != hours * 2 + half) hours = step / 2, half = step % 2, foil_tone(700 + step * 12, 40, 35, TONE_SOFT);
    }
    if (!lifted || !held) return;
    held = 0;
    if (silent) return;
    told = ms;
    if (!asking) say(H[hours], half ? "half" : "oclock", 0);
    else if (hours == want && half == want_half) { won = ms, kept.right++, foil_keep(&kept, sizeof kept); PLAY(RIGHT, 90); say("good", 0, 0); }
    else say(H[hours], half ? "half" : "oclock", "again");
}
static void paint(void)
{
    const int face = RGB(255, 250, 238), ink = RGB(60, 60, 90), hot = RGB(255, 110, 90), cool = RGB(80, 150, 240);
    static const int DOT[] = {RGB(255, 140, 120), RGB(255, 190, 90), RGB(150, 210, 110), RGB(110, 190, 240)};
    char s[16];
    fill(face);
    ring(MID, MID, 233, 14, asking ? RGB(255, 200, 80) : RGB(150, 210, 240));
    for (int i = 0; i < 12; i++) {
        const int x = px((float) (i * 30), 180), y = py((float) (i * 30), 180), on = i == hours;
        disc(x, y, on ? 33 : 27, on ? hot : DOT[i % 4], 255);
        number(big, i ? i : 12, x, y - 27, RGB(255, 255, 255));
    }
    spoke(half ? 180 : 0, 0, 134, 12, cool), disc(px(half ? 180 : 0, 134), py(half ? 180 : 0, 134), 9, cool, 255);
    const float a = (float) (hours * 30 + half * 15);
    spoke(a, 0, 88, 20, hot), disc(px(a, 92), py(a, 92), 17, hot, 255);
    disc(MID, MID, 40, ink, 255);
    if (asking) middle(big, "?", MID, 206, RGB(255, 220, 100));
    else foil_triangle(MID - 11, MID - 16, MID - 11, MID + 16, MID + 18, MID, RGB(255, 255, 255));
    if (asking && won < 0) {
        snprintf(s, sizeof s, want_half ? "%d시 반" : "%d시", want ? want : 12);
        /* On the side the hand is not. */
        const int x = hours > 0 && hours < 7 ? 134 : 332;
        foil_box(x - 56, 246, 112, 52, 26, ink, 255);
        middle(want_half ? small : big, s, x, want_half ? 255 : 246, RGB(255, 255, 255));
    }
    if (won > 0) stars(ms - won);
}
static int look(int i) { return i ? kept.right : hours * 2 + half; }
static void card(int i)
{
    const int ink = RGB(60, 60, 90), hot = RGB(255, 110, 90), cool = RGB(80, 150, 240);
    char s[24];
    sheet(RGB(255, 255, 255));
    if (!i) {
        /* The hour in the colour of its hand, and the minutes in theirs. */
        snprintf(s, sizeof s, "%d", hours ? hours : 12);
        foil_box(26, 40, 104, 104, 24, hot, 255), foil_box(154, 40, 104, 104, 24, cool, 255);
        middle(big, s, 78, 66, RGB(255, 255, 255)), middle(big, half ? "30" : "00", 206, 66, RGB(255, 255, 255));
        disc(CARD / 2, 76, 6, ink, 255), disc(CARD / 2, 108, 6, ink, 255);
        snprintf(s, sizeof s, half ? "%d시 반" : "%d시", hours ? hours : 12);
        middle(big, s, CARD / 2, 184, ink);
        return;
    }
    middle(small, "맞힌 문제", CARD / 2, 26, ink);
    number(big, kept.right, CARD / 2, 62, hot);
    for (int k = 0; k < 10; k++) {
        const int x = CARD / 2 + (k % 5 - 2) * 48, y = 156 + k / 5 * 54, c = k < (kept.right % 10 ? kept.right % 10 : kept.right ? 10 : 0) ? RGB(255, 200, 60) : RGB(232, 230, 222);
        foil_triangle(x, y - 18, x - 16, y + 9, x + 16, y + 9, c), foil_triangle(x, y + 18, x - 16, y - 9, x + 16, y - 9, c);
    }
}
