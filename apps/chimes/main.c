/* Eight bells in a ring. Play them as you like, or press the middle: it plays a few and you play them after it, one more each time. */
#include "../kit.h"
static struct { int magic, best; } kept;
static const short NOTE[] = {523, 587, 659, 698, 784, 880, 988, 1047};
static const char *const DO[] = {"도", "레", "미", "파", "솔", "라", "시", "도"};
static const int INK[] = {RGB(240, 70, 70), RGB(255, 150, 40), RGB(255, 214, 50), RGB(110, 200, 80), RGB(60, 190, 200), RGB(70, 120, 235), RGB(150, 90, 220), RGB(240, 110, 180)};
/* Old tunes everyone may play: the bell, and 8 more for a note twice as long. */
static const signed char STAR[] = {0, 0, 4, 4, 5, 5, 12, 3, 3, 2, 2, 1, 1, 8}, PLANE[] = {2, 1, 0, 1, 2, 2, 10, 1, 1, 9, 2, 4, 12, 2, 1, 0, 1, 2, 2, 2, 1, 1, 2, 1, 8}, JOY[] = {2, 2, 3, 4, 4, 3, 2, 1, 0, 0, 1, 2, 10, 1, 9};
static const struct { const char *name; const signed char *notes; int count; } TUNE[] = {{"작은 별", STAR, LEN(STAR)}, {"비행기", PLANE, LEN(PLANE)}, {"기쁨의 노래", JOY, LEN(JOY)}};
static int which;
static int lit = -1, lit_at, song[32], len, at, state, next, good = -9999; /* 0 free, 1 it plays, 2 yours, 3 a tune */
static const short NO[] = {330, 262, 196}, YES[] = {1047, 1319, 1568};
static void ring_bell(int i) { lit = i, lit_at = ms; foil_tone(NOTE[i], 420, 60, TONE_SOFT); }
static void longer(void) { if (len < LEN(song)) song[len++] = rnd(len < 5 ? 5 : 8); state = 1, at = 0, next = ms + 900; }
static void init(void) { foil_kept(&kept, sizeof kept); say("hello", 0, 0); }
static void tick(void)
{
    talk();
    if (card_hit == 1) for (int i = 0; i < 3; i++) if (in_box(16, 16 + i * 86, 252, 78)) {
        if (state == 3 && which == i) state = 0; else state = 3, which = i, at = 0, next = ms, speech.count = 0;
        return;
    }
    if (state == 3) {
        if (tapped) { state = 0; return; }
        if (ms < next) return;
        if (at == TUNE[which].count) { state = 0; return; }
        const int n = TUNE[which].notes[at++];
        ring_bell(n % 8), next = ms + (n > 7 ? 760 : 380);
        return;
    }
    if (state == 1) {
        if (ms < next || talking()) return;
        if (at == len) state = 2, at = 0, say("your", 0, 0); else ring_bell(song[at++]), next = ms + 560;
        return;
    }
    if (near(MID, MID, 62)) {
        if (!tapped) return;
        if (state) state = 0, len = 0, say("free", 0, 0);
        else { len = 0; longer(); say("listen", 0, 0); }
        return;
    }
    if (!down || (fx - MID) * (fx - MID) + (fy - MID) * (fy - MID) < 80 * 80) return;
    const int i = (int) ((bearing(fx, fy) + 22.5f) / 45) % 8;
    /* A finger that slides plays all it passes, but only when it is free. */
    if (!tapped && (state || i == lit)) return;
    ring_bell(i);
    if (state != 2) return;
    if (i != song[at]) { if (len - 1 > kept.best) kept.best = len - 1, foil_keep(&kept, sizeof kept); state = 0, len = 0; PLAY(NO, 130); say("again", 0, 0); return; }
    if (++at < len) return;
    good = ms;
    PLAY(YES, 90);
    longer();
    next = ms + 1500;
}
static void scene(int glow, int party)
{
    fill(RGB(30, 28, 48));
    for (int i = 0; i < 8; i++) {
        const float a = (float) (i * 45);
        const int c = i == glow ? blend(INK[i], RGB(255, 255, 255), 130) : INK[i], x = px(a, 158), y = py(a, 158);
        arc(a - 20.5f, a + 20.5f, i == glow ? 84 : 92, i == glow ? 232 : 222, c);
        middle(big, DO[i], x, y - 27, i == 2 ? RGB(80, 60, 20) : RGB(255, 255, 255));
    }
    disc(MID, MID, 66, state == 2 ? RGB(90, 200, 120) : RGB(250, 246, 236), 255);
    if (state == 1 || state == 2) number(big, len, MID, 206, RGB(50, 46, 70));
    else foil_triangle(MID - 16, MID - 24, MID - 16, MID + 24, MID + 28, MID, RGB(90, 80, 130));
    if (party) stars(ms - good);
}
/* One bell alone: the box round it. */
static void bell(int i, int glow)
{
    const float a = (float) (i * 45);
    int x0 = SIDE, y0 = SIDE, x1 = 0, y1 = 0;
    for (int k = -2; k <= 2; k++) for (int far = 0; far < 2; far++) {
        const int x = px(a + (float) k * 11.5f, far ? 235 : 80), y = py(a + (float) k * 11.5f, far ? 235 : 80);
        if (x - 3 < x0) x0 = x - 3;
        if (y - 3 < y0) y0 = y - 3;
        if (x + 4 > x1) x1 = x + 4;
        if (y + 4 > y1) y1 = y + 4;
    }
    foil_clip(x0, y0, x1 - x0, y1 - y0);
    scene(glow, 0);
}
static void paint(void)
{
    static int was_lit = -2, was_state = -1, was_at = -1, stale;
    const int glow = lit >= 0 && ms - lit_at < 320 ? lit : -1, party = ms - good < 1200;
    if (glow == was_lit && state == was_state && was_at == len && !party && !stale && !fresh) return;
    const int whole = party || stale || fresh;
    if (whole) foil_clip(0, 0, SIDE, SIDE), scene(glow, party);
    else {
        if (glow != was_lit && was_lit >= 0) bell(was_lit, glow);
        if (glow != was_lit && glow >= 0) bell(glow, glow);
        if (state != was_state || len != was_at) foil_clip(MID - 68, MID - 68, 136, 136), scene(glow, 0);
    }
    was_lit = glow, was_state = state, was_at = len, stale = party;
}
static int look(int i) { return i ? state == 3 ? which + 1 : 0 : kept.best * 100 + (state == 3 ? 0 : len); }
static void card(int i)
{
    const int back = RGB(50, 46, 78), pale = RGB(236, 232, 250), gold = RGB(255, 214, 80);
    sheet(back);
    if (i) {
        for (int k = 0; k < 3; k++) {
            const int on = state == 3 && which == k, y = 16 + k * 86;
            foil_box(16, y, 252, 78, 20, on ? INK[k * 2 + 3] : RGB(70, 64, 106), 255);
            if (on) foil_box(36, y + 28, 22, 22, 4, pale, 255); else foil_triangle(36, y + 26, 36, y + 52, 58, y + 39, INK[k * 2]);
            foil_text(small, TUNE[k].name, 78, y + 22, 1, pale);
        }
        return;
    }
    middle(small, "따라 치기 최고", CARD / 2, 26, pale);
    number(big, kept.best, CARD / 2, 66, gold);
    /* One lamp for each note that was kept. */
    for (int k = 0; k < 16; k++) disc(CARD / 2 + (k % 8 * 2 - 7) * 15, 152 + k / 8 * 32, 11, k < kept.best ? INK[k % 8] : RGB(74, 70, 108), 255);
    char s[24];
    snprintf(s, sizeof s, "지금 %d", state == 3 ? 0 : len);
    middle(small, s, CARD / 2, 224, pale);
}
