/* A worn glass screen with a sweeping hand. Signals drift by; tap to change the phosphor, drag up and down to tune in. */
#include "../kit.h"
static float hand, tune_at = 97.5f;
static int amber, crackle;
static struct { float a, r; int lit; float hz; } sig[7];
static void init(void) { for (int i = 0; i < 7; i++) sig[i].a = (float) (i * 51 + rnd(40)), sig[i].r = (float) (46 + rnd(120)), sig[i].hz = 88.f + (float) i * 3 + (float) rnd(20) / 10; }
static void tick(void)
{
    const float was = hand;
    hand += 3;
    if (hand >= 360) hand -= 360;
    if (down) tune_at -= (float) dy * .04f;
    if (tune_at < 87.5f) tune_at = 87.5f;
    if (tune_at > 108) tune_at = 108;
    if (lifted && (fx - from_x) * (fx - from_x) + (fy - from_y) * (fy - from_y) < 100) amber = !amber, foil_tone(180, 60, 50, TONE_SQUARE);
    for (int i = 0; i < 7; i++) if (sig[i].a >= was && sig[i].a < was + 3) {
        sig[i].lit = ms;
        const float off = fabsf(sig[i].hz - tune_at);
        if (off < 1) foil_tone(523 + i * 80, 180, 45, TONE_SOFT);
        else if (ms - crackle > 300) crackle = ms, foil_tone(2400, 25, 14, TONE_NOISE);
    }
}
static void paint(void)
{
    const int ink = amber ? RGB(255, 176, 40) : RGB(70, 255, 110), back = blend(0, ink, 22), dim = blend(back, ink, 80);
    fill(back);
    for (int i = 12; i > 0; i--) arc(hand - (float) i * 6, hand - (float) i * 6 + 6, 0, 196, blend(back, ink, (13 - i) * 8));
    for (int r = 65; r <= 195; r += 65) ring(MID, MID, r, 2, dim);
    for (int a = 0; a < 360; a += 45) spoke((float) a, 20, 196, 2, dim);
    spoke(hand, 0, 196, 5, ink);
    for (int i = 0; i < 7; i++) {
        const int age = sig[i].lit ? ms - sig[i].lit : 9999, tuned = fabsf(sig[i].hz - tune_at) < 1;
        if (age > 3600) continue;
        const int x = px(sig[i].a, sig[i].r), y = py(sig[i].a, sig[i].r), c = blend(back, ink, 256 - age / 16);
        if (tuned) foil_box(x - 11, y - 11, 22, 22, 3, c, 255), foil_frame(x - 18, y - 18, 36, 36, 4, 2, c);
        else disc(x, y, 6, c, 255);
    }
    ring(MID, MID, 226, 4, dim);
    for (int i = -12; i <= 12; i++) {
        const float a = 90 + (float) i * 5 - fmodf(tune_at, 1) * 5;
        if (a > 34 && a < 146) spoke(a, 204, 218, 3, dim);
    }
    foil_triangle(434, MID, 452, MID - 9, 452, MID + 9, ink);
    char s[16];
    snprintf(s, sizeof s, "%.1f MHz", (double) tune_at);
    middle(small, s, MID, 368, ink);
    clock_at(big, MID, 46, ink);
    for (int y = (ms / 60) % 4; y < SIDE; y += 4) foil_box(0, y, SIDE, 1, 0, 0, 90);
}
