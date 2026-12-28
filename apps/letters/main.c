/* A syllable is said, and three stand to choose from. The one in the middle says it again. */
#include "../kit.h"
static struct { int magic, level; } kept;
static const char *const S[] = {"가", "나", "다", "라", "마", "바", "사", "아", "자", "차", "카", "타", "파", "하"};
static const char *const W[] = {"가방", "나비", "다람쥐", "라면", "마늘", "바나나", "사자", "아기", "자전거", "차표", "카메라", "타조", "파도", "하마"};
static const char *const V[] = {"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11", "s12", "s13"}, *const VW[] = {"w0", "w1", "w2", "w3", "w4", "w5", "w6", "w7", "w8", "w9", "w10", "w11", "w12", "w13"};
static int want = -1, pick[3], won = -9999, wrong = -1, wrong_at;
static const short RIGHT[] = {659, 784, 1047}, NO[] = {330, 262};
#define KX(i) px(180.f + (float) ((i) - 1) * -100.f, 148)
#define KY(i) py(180.f + (float) ((i) - 1) * -100.f, 148)
static void deal(void)
{
    const int most = clamp(5 + kept.level / 3, 5, LEN(S)), was = want, at = rnd(3);
    while ((want = rnd(most)) == was) {}
    for (int i = 0; i < 3; i++) {
        if (i == at) { pick[i] = want; continue; }
        do pick[i] = rnd(most); while (pick[i] == want || (i && pick[i] == pick[0]) || (i == 2 && pick[2] == pick[1]));
    }
    wrong = -1;
    say("find", V[want], 0);
}
static void init(void) { foil_kept(&kept, sizeof kept); deal(); }
static void tick(void)
{
    talk();
    if (won > 0) { if (ms - won > 2600 && !talking()) won = -9999, deal(); return; }
    if (!tapped) return;
    if (near(MID, MID, 66)) { say(V[want], 0, 0); return; }
    for (int i = 0; i < 3; i++) if (near(KX(i), KY(i), 68)) {
        if (pick[i] == want) { won = ms, kept.level++; foil_keep(&kept, sizeof kept); PLAY(RIGHT, 90); say(V[want], VW[want], "good"); }
        else { wrong = i, wrong_at = ms, kept.level = clamp(kept.level - 1, 0, 99); PLAY(NO, 110); say(V[pick[i]], "again", V[want]); }
    }
}
static void paint(void)
{
    static const int KEY[] = {RGB(255, 130, 120), RGB(110, 190, 110), RGB(110, 160, 245)};
    const int ink = RGB(70, 60, 90);
    fill(RGB(255, 244, 214));
    if (won > 0) {
        disc(MID, MID, 170, RGB(255, 255, 255), 255);
        middle(huge, S[want], MID, 120, RGB(255, 110, 90));
        middle(big, W[want], MID, 250, ink);
        stars(ms - won);
        return;
    }
    const int beat = talking() ? (int) (6 * sinf((float) ms / 90)) : 0;
    disc(MID, MID, 62 + beat, RGB(255, 200, 70), 255);
    foil_box(MID - 30, MID - 12, 18, 24, 3, ink, 255), foil_triangle(MID - 20, MID, MID + 4, MID - 26, MID + 4, MID + 26, ink);
    for (int i = 0; i < 2; i++) arc(56, 124, 26 + (float) i * 13, 32 + (float) i * 13, ink);
    for (int i = 0; i < 3; i++) {
        const int x = KX(i) + (wrong == i && ms - wrong_at < 400 ? ms / 50 % 2 * 12 - 6 : 0), y = KY(i);
        disc(x, y + 6, 66, blend(KEY[i], 0, 70), 255), disc(x, y, 66, KEY[i], 255);
        middle(huge, S[pick[i]], x, y - 51, RGB(255, 255, 255));
    }
}
