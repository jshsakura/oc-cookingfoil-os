/* Eight bells in a ring. Play them as you like, or press the middle: it plays a few and you play them after it, one more each time. */
#include "../kit.h"
static struct { int magic, best; } kept;
static const short NOTE[] = {523, 587, 659, 698, 784, 880, 988, 1047};
static const char *const DO[] = {"도", "레", "미", "파", "솔", "라", "시", "도"};
static const int INK[] = {RGB(240, 70, 70), RGB(255, 150, 40), RGB(255, 214, 50), RGB(110, 200, 80), RGB(60, 190, 200), RGB(70, 120, 235), RGB(150, 90, 220), RGB(240, 110, 180)};
static int lit = -1, lit_at, song[32], len, at, state, next, good = -9999; /* 0 free, 1 it plays, 2 yours */
static const short NO[] = {330, 262, 196}, YES[] = {1047, 1319, 1568};
static void ring_bell(int i) { lit = i, lit_at = ms; foil_tone(NOTE[i], 420, 60, TONE_SOFT); }
static void longer(void) { if (len < LEN(song)) song[len++] = rnd(len < 5 ? 5 : 8); state = 1, at = 0, next = ms + 900; }
static void init(void) { foil_kept(&kept, sizeof kept); say("hello", 0, 0); }
static void tick(void)
{
    talk();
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
static void paint(void)
{
    static int was_lit = -2, was_state = -1, was_at = -1, stale;
    const int glow = lit >= 0 && ms - lit_at < 320 ? lit : -1, party = ms - good < 1200;
    if (glow == was_lit && state == was_state && was_at == len && !party && !stale) return;
    was_lit = glow, was_state = state, was_at = len, stale = party;
    fill(RGB(30, 28, 48));
    for (int i = 0; i < 8; i++) {
        const float a = (float) (i * 45);
        const int c = i == glow ? blend(INK[i], RGB(255, 255, 255), 130) : INK[i], x = px(a, 158), y = py(a, 158);
        arc(a - 20.5f, a + 20.5f, i == glow ? 84 : 92, i == glow ? 232 : 222, c);
        middle(big, DO[i], x, y - 27, i == 2 ? RGB(80, 60, 20) : RGB(255, 255, 255));
    }
    disc(MID, MID, 66, state == 2 ? RGB(90, 200, 120) : RGB(250, 246, 236), 255);
    if (state) number(big, len, MID, 206, RGB(50, 46, 70));
    else foil_triangle(MID - 16, MID - 24, MID - 16, MID + 24, MID + 28, MID, RGB(90, 80, 130));
    if (party) stars(ms - good);
}
