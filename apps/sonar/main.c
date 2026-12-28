/* A submarine's sonar: what the hand sweeps over answers. Tap an echo to hear what it is; six kinds to find. */
#include "../kit.h"
static struct { int magic, seen; } kept;
static const char *const NAMES[] = {"물고기 떼", "고래", "잠수함", "난파선", "해파리", "보물 상자"};
static struct { float a, r, da; int kind, lit; } echo[6];
static float hand;
static int shown = -1, shown_at, depth = 120;
static const short NEW[] = {784, 988, 1319};
static void place(int i) { echo[i].a = (float) rnd(360), echo[i].r = (float) (50 + rnd(140)), echo[i].da = (float) (rnd(7) - 3) * .02f, echo[i].kind = rnd(LEN(NAMES)), echo[i].lit = 0; }
static void init(void) { foil_kept(&kept, sizeof kept); for (int i = 0; i < 6; i++) place(i); }
static void tick(void)
{
    const float was = hand;
    hand += 2.4f;
    if (hand >= 360) hand -= 360, foil_tone(1480, 420, 26, TONE_SOFT);
    for (int i = 0; i < 6; i++) {
        echo[i].a += echo[i].da;
        if (echo[i].a < 0) echo[i].a += 360;
        if (echo[i].a >= 360) echo[i].a -= 360;
        if (echo[i].a >= was && echo[i].a < was + 2.4f) echo[i].lit = ms, foil_tone(880 - (int) echo[i].r * 2, 160, 30, TONE_SOFT);
        if (tapped && echo[i].lit && near(px(echo[i].a, echo[i].r), py(echo[i].a, echo[i].r), 34)) {
            shown = echo[i].kind, shown_at = ms, depth = 80 + (int) echo[i].r * 4;
            if (!(kept.seen >> shown & 1)) { kept.seen |= 1 << shown; foil_keep(&kept, sizeof kept); PLAY(NEW, 100); }
            else foil_tone(660, 120, 40, TONE_SOFT);
            place(i);
            tapped = 0;
        }
    }
    if (shown >= 0 && ms - shown_at > 2600) shown = -1;
}
static void paint(void)
{
    const int back = RGB(2, 16, 34), line = RGB(18, 84, 110), ink = RGB(90, 240, 210);
    fill(back);
    for (int i = 10; i > 0; i--) arc(hand - (float) i * 7, hand - (float) i * 7 + 7, 0, 206, blend(back, RGB(20, 130, 130), (11 - i) * 17));
    for (int r = 52; r <= 208; r += 52) ring(MID, MID, r, 2, line);
    foil_box(MID - 1, 25, 2, 416, 0, line, 255);
    foil_box(25, MID - 1, 416, 2, 0, line, 255);
    for (int a = 0; a < 360; a += 10) spoke((float) a, a % 30 ? 214 : 208, 222, a % 30 ? 2 : 4, line);
    spoke(hand, 0, 206, 4, ink);
    for (int i = 0; i < 6; i++) {
        const int age = echo[i].lit ? ms - echo[i].lit : 9999;
        if (age > 4800) continue;
        const int x = px(echo[i].a, echo[i].r), y = py(echo[i].a, echo[i].r), part = 256 - age * 230 / 4800;
        disc(x, y, 8 + (echo[i].kind == 1 ? 6 : 0), blend(back, ink, part), 255);
        if (age < 700) ring(x, y, 14 + age / 30, 2, blend(back, ink, 200 - age / 4));
    }
    disc(MID, MID, 7, ink, 255);
    for (int i = 0; i < 6; i++) disc(MID + (i * 2 - 5) * 11, 420, 7, kept.seen >> i & 1 ? RGB(255, 206, 80) : line, 255);
    if (shown >= 0) {
        char s[24];
        foil_box(103, 172, 260, 116, 28, RGB(6, 40, 60), 240);
        foil_frame(103, 172, 260, 116, 28, 3, ink);
        middle(big, NAMES[shown], MID, 184, RGB(240, 255, 250));
        snprintf(s, sizeof s, "깊이 %dm", depth);
        middle(small, s, MID, 244, ink);
    } else clock_at(small, MID, 40, ink);
}
