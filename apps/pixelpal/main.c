/* A pal of a few dots that hatches, grows and earns eight crests of light. The keys below: food, play, sleep. */
#include "../kit.h"
static struct { int magic, stage, xp, food, joy, rest; int64_t seen; } kept;
static int doing, since, sleeping, last;
static const short EAT[] = {660, 0, 660, 0, 880}, JOY[] = {784, 988, 1175, 1568}, GROW[] = {523, 587, 659, 784, 1047, 1319}, NIGHT[] = {523, 440, 349};
static const char *const EGG[] = {"....aaaa....", "...abbbba...", "..abbccbba..", ".abbbccbbba.", ".abbbbbbbba.", "abbccbbbbbba", "abbccbbccbba", "abbbbbbccbba", ".abbbbbbbba.", ".aabbbbbbaa.", "..aaaaaaaa.."};
static const char *const BABY[] = {".aa......aa.", "abba....abba", "abbbaaaabbba", ".abbbbbbbba.", "abbbbbbbbbba", "abbdbbbbdbba", "abbdbbbbdbba", "abcbbbbbbcba", ".abbbaabbba.", "..aabbbbaa..", ".abba..abba.", ".aaa....aaa."};
static const char *const KID[] = {"a....aa....a", "ba..abba..ab", "bbaabbbbaabb", ".abbbbbbbba.", ".abdbbbbdba.", ".abdbbbbdba.", ".acbbaabbca.", "aabbbbbbbbaa", "abbccccccbba", ".aaccccccaa.", "..abbccbba..", ".abba..abba.", ".aaaa..aaaa."};
static const char *const HERO[] = {".....ee.....", "a...eeee...a", "ba.aeeeea.ab", "bbabbbbbbabb", ".bbdbbbbdbb.", ".abdbbbbdba.", ".abbbaabbba.", "eabbbbbbbbae", "eebccccccbee", "eabccccccbae", ".abbccccbba.", ".abbaaaabba.", "abbba..abbba", "aaaaa..aaaaa"};
static const struct { const char *const *rows; int count, need; } STAGE[] = {{EGG, LEN(EGG), 6}, {BABY, LEN(BABY), 40}, {KID, LEN(KID), 120}, {HERO, LEN(HERO), 1 << 30}};

static void save(void) { kept.seen = foil_now(); foil_keep(&kept, sizeof kept); }
static void init(void)
{
    if (!foil_kept(&kept, sizeof kept) || kept.magic != 1) { memset(&kept, 0, sizeof kept); kept.magic = 1, kept.food = kept.joy = kept.rest = 60, kept.seen = foil_now(); }
    const int away = (int) clamp((int) ((foil_now() - kept.seen) / 600), 0, 144);
    kept.food = clamp(kept.food - away / 2, 15, 100), kept.joy = clamp(kept.joy - away / 2, 15, 100), kept.rest = clamp(kept.rest + away, 15, 100);
}
static void act(int what)
{
    doing = what + 1, since = ms;
    int *const v = what == 0 ? &kept.food : what == 1 ? &kept.joy : &kept.rest;
    kept.xp += *v < 80 ? 3 : 1, *v = clamp(*v + 18, 0, 100);
    if (what == 1) kept.rest = clamp(kept.rest - 5, 5, 100), PLAY(JOY, 80);
    else if (what == 0) PLAY(EAT, 90);
    else sleeping = 1, PLAY(NIGHT, 160);
    if (kept.xp >= STAGE[kept.stage].need) kept.stage++, doing = 4, sleeping = 0, PLAY(GROW, 110);
    save();
}
static void tick(void)
{
    if (ms - last > 20000) last = ms, kept.food = clamp(kept.food - 1, 5, 100), kept.joy = clamp(kept.joy - 1, 5, 100), kept.rest = clamp(kept.rest + (sleeping ? 6 : -1), 5, 100);
    if (doing && ms - since > (doing == 4 ? 2400 : 1300)) doing = 0;
    if (!tapped) return;
    if (kept.stage == 0) { kept.xp++, since = ms, doing = 5, foil_tone(392 + kept.xp * 60, 80, 45, TONE_SOFT); if (kept.xp >= STAGE[0].need) kept.stage = 1, doing = 4, PLAY(GROW, 110); save(); return; }
    for (int i = 0; i < 3; i++) if (near(MID + (i - 1) * 88, 388 - (i == 1 ? -14 : 0), 42) && !doing) { sleeping = 0; act(i); return; }
    if (near(MID, 230, 110)) sleeping = 0, doing = 2, since = ms, foil_tone(880, 80, 40, TONE_SOFT);
}
/* Eight crests of our own, round the rim. */
static void crest(int i, int x, int y, int color)
{
    switch (i) {
    case 0: disc(x, y, 8, color, 255); for (int k = 0; k < 4; k++) foil_box(x - 1 + (k == 0 ? 13 : k == 1 ? -13 : 0), y - 1 + (k == 2 ? 13 : k == 3 ? -13 : 0), 4, 4, 1, color, 255); break;
    case 1: foil_triangle(x, y - 14, x - 12, y + 8, x + 12, y + 8, color); break;
    case 2: foil_triangle(x, y - 14, x - 10, y, x + 10, y, color), foil_triangle(x, y + 14, x - 10, y, x + 10, y, color); break;
    case 3: disc(x - 6, y - 4, 8, color, 255), disc(x + 6, y - 4, 8, color, 255), foil_triangle(x - 13, y, x + 14, y, x, y + 14, color); break;
    case 4: disc(x, y + 3, 10, color, 255), foil_triangle(x - 9, y, x + 9, y, x, y - 15, color); break;
    case 5: ring(x, y, 13, 4, color), disc(x, y, 4, color, 255); break;
    case 6: foil_box(x - 3, y - 13, 6, 26, 2, color, 255), foil_box(x - 13, y - 3, 26, 6, 2, color, 255); break;
    default: disc(x, y, 12, color, 255), disc(x + 6, y - 4, 10, RGB(30, 36, 44), 255); break;
    }
}
static void paint(void)
{
    const int glass = sleeping ? RGB(70, 86, 96) : RGB(196, 214, 176), shell = RGB(30, 36, 44), ink = RGB(44, 52, 48);
    static const int LIGHT[] = {RGB(255, 160, 40), RGB(80, 160, 255), RGB(255, 90, 90), RGB(255, 120, 190), RGB(90, 210, 230), RGB(200, 140, 255), RGB(255, 220, 80), RGB(150, 230, 130)};
    static const int COLORS[4][5] = {{RGB(60, 60, 70), RGB(250, 244, 226), RGB(255, 170, 90)}, {RGB(60, 60, 70), RGB(255, 190, 90), RGB(255, 130, 130), RGB(30, 30, 40)},
        {RGB(50, 60, 80), RGB(100, 190, 240), RGB(230, 246, 255), RGB(30, 30, 40)}, {RGB(50, 40, 70), RGB(150, 120, 240), RGB(240, 232, 255), RGB(30, 30, 40), RGB(255, 200, 60)}};
    fill(shell);
    const int won = kept.xp / 20;
    for (int i = 0; i < 8; i++) {
        const float a = -84 + (float) i * 24;
        const int on = i < won, c = on ? blend(LIGHT[i], RGB(255, 255, 255), 40 + (int) (40 * sinf((float) ms / 300 + (float) i))) : RGB(62, 70, 80);
        if (on) disc(px(a, 205), py(a, 205), 21, LIGHT[i], 60);
        crest(i, px(a, 205), py(a, 205), c);
    }
    foil_box(93, 86, 280, 242, 34, glass, 255);
    const int size = kept.stage == 3 ? 13 : 14, w = 12 * size, h = STAGE[kept.stage].count * size;
    int x = MID - w / 2, y = 300 - h;
    if (kept.stage && !sleeping && !doing) x += (int) (sinf((float) ms / 900) * 34), y -= ms / 400 % 2 * 6;
    if (doing == 2) y -= (int) (fabsf(sinf((float) (ms - since) / 160)) * 34);
    if (doing == 5) x += ms / 50 % 2 * 8 - 4;
    if (doing == 4 && ms / 120 % 2) foil_box(93, 86, 280, 242, 34, RGB(255, 255, 255), 255);
    else pixels(STAGE[kept.stage].rows, STAGE[kept.stage].count, x, y, size, COLORS[kept.stage], sinf((float) ms / 900 + 1.57f) < 0);
    if (doing == 1) disc(130, 280 - (ms - since) / 40, 16, RGB(230, 80, 70), 255), foil_box(128, 256 - (ms - since) / 40, 4, 12, 1, RGB(90, 130, 60), 255);
    if (sleeping) middle(big, ms / 700 % 2 ? "z Z" : "Z z", 310, 100, RGB(230, 240, 250));
    if (!kept.stage) { middle(small, "톡톡 두드려요", MID, 344, RGB(230, 236, 240)); return; }
    const int bars[] = {kept.food, kept.joy, kept.rest}, tints[] = {RGB(255, 120, 90), RGB(255, 200, 70), RGB(120, 170, 255)};
    for (int i = 0; i < 3; i++) {
        const int cx = MID + (i - 1) * 88, cy = 388 + (i == 1 ? 14 : 0);
        disc(cx, cy, 36, blend(shell, tints[i], 90), 255);
        foil_clip(cx - 36, cy + 36 - bars[i] * 72 / 100, 72, 72), disc(cx, cy, 36, tints[i], 255), foil_clip(0, 0, SIDE, SIDE);
        if (i == 0) disc(cx, cy + 3, 13, ink, 255), foil_box(cx - 1, cy - 18, 4, 10, 1, ink, 255);
        else if (i == 1) foil_triangle(cx - 9, cy - 13, cx - 9, cy + 13, cx + 15, cy, ink);
        else disc(cx, cy, 15, ink, 255), disc(cx + 7, cy - 5, 12, tints[i], 255);
    }
}
/* How it is, and how far it has come. */
static int look(int i) { return i ? kept.xp * 4 + kept.stage : kept.food * 1000000 + kept.joy * 1000 + kept.rest; }
static void card(int i)
{
    static const char *const FEELS[] = {"밥", "기분", "잠"}, *const NAMES[] = {"알", "아기", "어린이", "용사"};
    static const int TINT[] = {RGB(255, 120, 90), RGB(255, 200, 70), RGB(120, 170, 255)};
    const int pale = RGB(230, 236, 240), quiet = RGB(140, 150, 164), track = RGB(66, 74, 86);
    char s[24];
    sheet(RGB(44, 52, 62));
    if (!i) {
        const int now[] = {kept.food, kept.joy, kept.rest};
        for (int k = 0; k < 3; k++) {
            const int y = 26 + k * 82;
            foil_text(small, FEELS[k], 24, y, 1, pale);
            snprintf(s, sizeof s, "%d", now[k]), foil_text(small, s, 260 - foil_letters_width(small, s, 1), y, 1, TINT[k]);
            foil_box(24, y + 38, 236, 20, 10, track, 255), foil_box(24, y + 38, 20 + 216 * clamp(now[k], 0, 100) / 100, 20, 10, TINT[k], 255);
        }
        return;
    }
    const int from = kept.stage ? STAGE[kept.stage - 1].need : 0, last = kept.stage == 3, to = last ? 160 : STAGE[kept.stage].need;
    middle(big, NAMES[kept.stage], CARD / 2, 26, RGB(255, 214, 120));
    middle(small, last ? "빛나는 문장 모으기" : "다음 모습까지", CARD / 2, 92, quiet);
    foil_box(24, 134, 236, 24, 12, track, 255), foil_box(24, 134, 24 + 212 * clamp(kept.xp - (last ? 0 : from), 0, to - (last ? 0 : from)) / (to - (last ? 0 : from)), 24, 12, RGB(150, 230, 130), 255);
    snprintf(s, sizeof s, "경험 %d", kept.xp), middle(small, s, CARD / 2, 172, pale);
    snprintf(s, sizeof s, "문장 %d / 8", clamp(kept.xp / 20, 0, 8)), middle(small, s, CARD / 2, 218, pale);
}
