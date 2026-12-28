/* Three pots round a bowl: two drops make another colour, and its name is said. All six to find, then the bowl asks for one. */
#include "../kit.h"
static struct { int magic, met; } kept;
static const int POT[] = {RGB(236, 60, 56), RGB(255, 214, 40), RGB(50, 110, 230)};
/* by the drops in the bowl: 1 red, 2 yellow, 4 blue */
static const int MIX[] = {RGB(250, 250, 250), RGB(236, 60, 56), RGB(255, 214, 40), RGB(255, 140, 30), RGB(50, 110, 230), RGB(140, 70, 200), RGB(70, 180, 80), RGB(120, 80, 50)};
static const char *const NAME[] = {"", "빨강", "노랑", "주황", "파랑", "보라", "초록", "갈색"}, *const V[] = {"", "red", "yellow", "orange", "blue", "purple", "green", "brown"};
static int in, from, poured = -9999, order, won = -9999, pot, empty_at = -9999;
static const short RIGHT[] = {659, 784, 1047};
static void ask(void) { static const int C[] = {3, 5, 6, 7}; const int was = order; while ((order = C[rnd(4)]) == was) {} say("make", V[order], 0); }
static void init(void) { foil_kept(&kept, sizeof kept); say("hello", 0, 0); }
static void tick(void)
{
    talk();
    if (won > 0) { if (ms - won > 1700 && !talking()) won = -9999, in = 0, ask(); return; }
    if (!tapped) return;
    if (near(MID, MID, 98)) {
        if (in) in = 0, empty_at = ms, foil_tone(300, 260, 40, TONE_NOISE);
        else if (order) say("make", V[order], 0);
        else if (__builtin_popcount((unsigned) kept.met) >= 7) ask();
        return;
    }
    for (int i = 0; i < 3; i++) if (near(px((float) (i * 120), 168), py((float) (i * 120), 168), 62)) {
        if (in >> i & 1) { say(V[1 << i], 0, 0); return; }
        from = in, in |= 1 << i, pot = i, poured = ms;
        foil_tone(520 + i * 120, 160, 45, TONE_SOFT);
        if (!(kept.met >> in & 1)) kept.met |= 1 << in, foil_keep(&kept, sizeof kept);
        if (order && in == order) { won = ms; PLAY(RIGHT, 90); say(V[in], "good", 0); }
        else say(V[in], 0, 0);
        if (!order && __builtin_popcount((unsigned) kept.met) >= 7) speech.list[speech.count++] = "all";
        return;
    }
}
static void paint(void)
{
    const int age = ms - poured, now = age < 700 ? blend(MIX[from], MIX[in], clamp(age * 256 / 700, 0, 256)) : MIX[in], ink = RGB(70, 60, 80);
    fill(RGB(246, 238, 250));
    disc(MID, MID + 6, 104, RGB(190, 180, 200), 255), disc(MID, MID, 104, RGB(255, 255, 255), 255), disc(MID, MID, 90, now, 255);
    if (in && age < 900) for (int i = 0; i < 6; i++) { const float a = (float) (i * 60 + age / 4), r = 20 + (float) (i * 9 % 40); disc(px(a, r), py(a, r), clamp(22 - age / 45, 1, 22), POT[pot], 255); }
    if (in) {
        const int dark = in == 2 || in == 3;
        middle(big, NAME[in], MID, 206, dark ? ink : RGB(255, 255, 255));
    } else if (order) disc(MID, MID, 56, MIX[order], 255), middle(big, "?", MID, 206, RGB(255, 255, 255));
    for (int i = 0; i < 3; i++) {
        const int x = px((float) (i * 120), 168), y = py((float) (i * 120), 168), up = pot == i && age < 260 ? 8 : 0;
        disc(x, y + 6, 56, blend(POT[i], 0, 80), 255), disc(x, y - up, 56, POT[i], 255), disc(x - 18, y - 20 - up, 10, blend(POT[i], RGB(255, 255, 255), 150), 255);
        if (in >> i & 1) disc(x, y - up, 14, RGB(255, 255, 255), 255);
    }
    static const int ORDER[] = {1, 3, 2, 6, 4, 5, 7};
    for (int i = 0; i < 7; i++) {
        const float a = 40 + (float) i * 6.7f;
        const int x = px(a, 214), y = py(a, 214), met = kept.met >> ORDER[i] & 1;
        disc(x, y, met ? 11 : 9, met ? MIX[ORDER[i]] : RGB(214, 204, 222), 255);
    }
    if (won > 0) stars(ms - won);
}
