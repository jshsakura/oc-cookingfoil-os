/* Letters put together: a consonant and a vowel become a syllable, syllables become a word, and the word a sticker.
 *
 * For the tablet alone, and for a child that cannot read yet: everything is said, and a wrong pair is a syllable too:
 * it is read out, and the letter goes back. Four ways to make a syllable, each with another movement of the hand (push
 * together, stir, turn, pull apart), and then the syllables take their seats in a train. */
#ifdef PILOT                                                  /* plays by itself: make/play_test.py */
#include "foil.h"
static int pilot_touch(void);
#define foil_touch pilot_touch
#endif
#include "../monisaba.h"

#define WORDS 24
enum { GREEN = RGB(142, 211, 111), VIOLET = RGB(196, 155, 255), WOOD = RGB(196, 138, 84), FAINT = RGB(200, 190, 168) };
/* A syllable is a consonant * 10 + a vowel. The table is what make/words.py prints. */
static const struct { int count; unsigned char part[3]; } WORD[WORDS] = {
    {2, {10, 59}}, {2, {44, 80}}, {2, {60, 80}}, {2, {76, 77}}, {2, {124, 24}}, {2, {74, 39}}, {2, {9, 90}}, {2, {10, 46}}, {2, {130, 40}}, {2, {73, 76}},
    {2, {99, 88}}, {2, {129, 80}}, {3, {50, 10, 10}}, {2, {52, 68}}, {2, {2, 49}}, {2, {6, 26}}, {2, {64, 30}}, {2, {74, 79}}, {2, {120, 24}}, {2, {102, 129}}, {3, {30, 29, 74}}, {3, {114, 40, 114}}, {2, {0, 89}}, {3, {129, 70, 14}},
};
static const char *const NAME[WORDS] = {"나비", "모자", "사자", "우유", "포도", "오리", "기차", "나무", "하마", "여우", "치즈", "피자", "바나나", "버스", "거미", "구두", "소라", "오이", "파도", "커피", "라디오", "토마토", "가지", "피아노"};
static const char *const CONSONANT[] = {"ㄱ", "ㄴ", "ㄷ", "ㄹ", "ㅁ", "ㅂ", "ㅅ", "ㅇ", "ㅈ", "ㅊ", "ㅋ", "ㅌ", "ㅍ", "ㅎ"}, *const VOWEL[] = {"ㅏ", "ㅑ", "ㅓ", "ㅕ", "ㅗ", "ㅛ", "ㅜ", "ㅠ", "ㅡ", "ㅣ"};
static const char *syllable(int n)
{
    static const unsigned char LEAD[] = {0, 2, 3, 5, 6, 7, 9, 11, 12, 14, 15, 16, 17, 18}, MIDDLE[] = {0, 2, 4, 6, 8, 12, 13, 17, 18, 20};
    static char s[4][4];
    static int turn;
    const int code = 0xac00 + LEAD[n / 10] * 588 + MIDDLE[n % 10] * 28;
    char *const p = s[turn = (turn + 1) % 4];
    p[0] = (char) (0xe0 | code >> 12), p[1] = (char) (0x80 | (code >> 6 & 63)), p[2] = (char) (0x80 | (code & 63)), p[3] = 0;
    return p;
}

static struct { int magic, words, syllables; unsigned char sticker[WORDS]; } kept;
#define MAGIC 0x4d495831
static int back, buttons, monibig, saba, small, pot, engine, door;
static int word_picture, moni_dance, saba_dance;
static int text_mid, text_word, text_tile, text_big, text_giant;
enum { HOME, PLAY_, DONE } scene;
static int scene_at;

/* ---- where things stand */
static struct { int x, y; } card, friend_, home, voice, next, basket, shelf, open_;
static int BX, BY, SIDE_, SHELF_STEP;                         /* the paper; the stickers */
#define CARD 250
#define BUTTON 96
#define SABA_W 184
#define SABA_H 223
#define ACROSS 8
static void arrange(void)
{
    foil_slot_info(&glass, sizeof glass);
    W = glass.width, H = glass.height, lies = W > H;
    SIDE_ = lies ? 540 : 560, BX = lies ? 104 : 20, BY = lies ? 30 : 100;
    card.x = lies ? 672 : 30, card.y = lies ? 116 : 690;
    friend_.x = lies ? 836 : 400, friend_.y = lies ? 368 : 796;
    home.x = lies ? 4 : 488, home.y = lies ? 96 : 2;
    voice.x = lies ? 4 : 380, voice.y = lies ? 206 : 2;
    next.x = lies ? 750 : 452, next.y = lies ? 470 : 690;
    basket.x = lies ? 700 : 96, basket.y = lies ? 28 : 24;
    SHELF_STEP = lies ? 78 : 71, shelf.x = lies ? 390 : 20, shelf.y = lies ? 108 : 120;
    open_.x = lies ? 610 : 205, open_.y = lies ? 376 : 420;
}

/* ---- the lines */
#define CALLS 16
#define SABA_LINES 12
#define MONI_LINES 10
static int cheer_at, saba_frame, calm;
#define CALM 300                                              /* how long a picture of a cat at rest stays */
static const char *cheer(void)
{
    static struct deck calls = {.count = CALLS};
    cheer_at = ms;
    return named('m', draw_card(&calls), "");
}
static const char *joke(void)
{
    static struct deck lines = {.count = SABA_LINES + MONI_LINES};
    const int c = draw_card(&lines);
    cheer_at = ms;
    return c < SABA_LINES ? named('j', c, "") : named('k', c - SABA_LINES, "");
}


/* ---- one syllable after the other, and the train at last */
enum { MERGE, STIR, REEL, PULL, KINDS, TRAIN = KINDS };
static int word, kind, want, won_at, filled;           /* `filled`: a bit for every place of the word */
#define TILE 130
static struct { int x, y, what, gone; } tile[4];              /* vowels, letters or syllables that can be dragged */
static int tiles, taken, pressed_x, pressed_y, moved;
#define MIDDLE_X (BX + SIDE_ / 2)
#define MIDDLE_Y (BY + 88 + (SIDE_ - 104) / 2)
static const int TINT[] = {PINK, YELLOW, BLUE, RGB(142, 211, 111), RGB(196, 155, 255)};

static void block(int x, int y, int side, int color, const char *glyph)
{
    if (!seen(x - 5, y - 5, side + 10, side + 16)) return;
    plate(x, y, side, side, side / 5, color);
    words(text_giant, glyph, x + side / 2, y + (side - foil_letters_height(text_giant)) / 2, INK);
}
#define BLOCK_TOUCH(x, y, side) touch((x) - 5, (y) - 5, (side) + 10, (side) + 16)
static int slot_x(int i) { return MIDDLE_X + (i * 2 - WORD[word].count + 1) * 37 - 29; }
static void enter(int to) { scene = to, scene_at = ms, burst_at = cheer_at = 0, touch_all(); }
static void won(void)
{
    if (won_at) return;
    won_at = ms, PLAY(WON, 90);
    if (kind == TRAIN) { say(named('w', word, "v"), cheer()); return; }
    for (int i = 0; i < WORD[word].count; i++) if (WORD[word].part[i] == want) filled |= 1 << i;
    kept.syllables++, touch(MIDDLE_X - 130, BY + 6, 260, 78), touch(BX, BY + 84, SIDE_, SIDE_ - 84), burst(MIDDLE_X, MIDDLE_Y);
    if (kind == PULL) say(named('y', want, ""), cheer());
    else say(named('n', want / 10, ""), named('n', 14 + want % 10, "")), also(named('y', want, "")), also(cheer());
}
/* Takes the tile under the finger along. 1 when it was just let go; `moved` says whether it was dragged at all. */
static int drag_tiles(int side)
{
    if (tapped && taken < 0) for (int i = tiles - 1; i >= 0; i--) if (!tile[i].gone && in(tile[i].x - 8, tile[i].y - 8, side + 16, side + 24)) {
        taken = i, moved = 0, pressed_x = fx, pressed_y = fy, foil_tone(700, 60, 24, TONE_SOFT);
        break;
    }
    if (taken < 0) return 0;
    if (!down) return 1;
    if (abs(fx - pressed_x) > 16 || abs(fy - pressed_y) > 16) moved = 1;
    int x = fx - side / 2, y = fy - side / 2;
    x = x < BX + 8 ? BX + 8 : x > BX + SIDE_ - side - 8 ? BX + SIDE_ - side - 8 : x, y = y < BY + 8 ? BY + 8 : y > BY + SIDE_ - side - 14 ? BY + SIDE_ - side - 14 : y;
    if (!moved || (x == tile[taken].x && y == tile[taken].y)) return 0;
    BLOCK_TOUCH(tile[taken].x, tile[taken].y, side), tile[taken].x = x, tile[taken].y = y, BLOCK_TOUCH(x, y, side), asleep_at = ms;
    return 0;
}
static float apart(int x0, int y0, int x1, int y1) { return hypotf((float) (x0 - x1), (float) (y0 - y1)); }

static int below(void) { return want % 10 >= 4 && want % 10 <= 8; } /* the vowel sits under the consonant */

/* MERGE: three vowels, and one of them makes the syllable */
#define HOLD_X (BX + 70)
#define HOLD_Y (MIDDLE_Y - TILE / 2)
static int wrong, wrong_at;                                   /* the syllable that came out instead, for a moment */
static void merge_home(int i) { tile[i].x = BX + SIDE_ - TILE - 36, tile[i].y = BY + 94 + i * 146; }
static void merge_tick(void)
{
    if (won_at) return;
    if (wrong_at && ms - wrong_at > 1000) wrong_at = 0, BLOCK_TOUCH(HOLD_X, HOLD_Y, TILE);
    if (!drag_tiles(TILE)) return;
    const int i = taken, near = moved && apart(tile[i].x, tile[i].y, HOLD_X, HOLD_Y) < 145;
    taken = -1;
    if (near && tile[i].what == want % 10) { tile[i].gone = 1, won(); return; }
    BLOCK_TOUCH(tile[i].x, tile[i].y, TILE), merge_home(i), BLOCK_TOUCH(tile[i].x, tile[i].y, TILE);
    if (near) wrong = want / 10 * 10 + tile[i].what, wrong_at = ms, BLOCK_TOUCH(HOLD_X, HOLD_Y, TILE), PLAY(SLIP, 90), say(named('y', wrong, ""), "oops");
    else say(named('n', 14 + tile[i].what, ""), 0);
}
static void paint_merge(void)
{
    /* Where the vowel will sit: beside, or below. */
    const int under = below();
    if (!wrong_at && seen(HOLD_X - 10, HOLD_Y - 10, 290, 290)) foil_frame(HOLD_X + (under ? 0 : TILE + 12), HOLD_Y + (under ? TILE + 20 : 0), TILE, under ? 90 : TILE, 26, 6, FAINT);
    block(HOLD_X, HOLD_Y, TILE, wrong_at ? DIM : YELLOW, wrong_at ? syllable(wrong) : CONSONANT[want / 10]);
    for (int k = 0; k <= tiles; k++) {
        const int i = k == tiles ? taken : k;
        if (i >= 0 && (k == tiles || i != taken) && !tile[i].gone) block(tile[i].x, tile[i].y, TILE, TINT[i * 2], VOWEL[tile[i].what]);
    }
}

/* STIR: both letters into the pot, and then round and round */
#define POT_X (MIDDLE_X - 180)
#define POT_Y (BY + SIDE_ - 378)
#define STIRRED 15.0f                                         /* a little more than two rounds */
static float stirred, stir_from;
static int stirring;
static void stir_home(int i) { tile[i].x = i ? BX + SIDE_ - 122 : BX + 14, tile[i].y = BY + 88; }
static void stir_tick(void)
{
    if (won_at) return;
    const int cx = POT_X + 180, cy = POT_Y + 180;
    if (!tile[0].gone || !tile[1].gone) {
        if (!drag_tiles(108)) return;
        const int i = taken;
        taken = -1, BLOCK_TOUCH(tile[i].x, tile[i].y, 108);
        if (moved && apart(tile[i].x + 54, tile[i].y + 54, cx, cy) > 165) { stir_home(i), BLOCK_TOUCH(tile[i].x, tile[i].y, 108); return; }
        tile[i].gone = 1, touch(POT_X, POT_Y, 360, 360), PLAY(POP, 70);
        say(named('n', tile[i].what, ""), tile[0].gone && tile[1].gone ? "stir" : 0);
        return;
    }
    if (!down) { stirring = 0; return; }
    if (apart(fx, fy, cx, cy) < 24 || apart(fx, fy, cx, cy) > 230) { stirring = 0; return; }
    const float a = atan2f((float) (fy - cy), (float) (fx - cx));
    if (stirring) {
        float way = a - stir_from;
        if (way > 3.1416f) way -= 6.2832f; else if (way < -3.1416f) way += 6.2832f;
        const int before = (int) (stirred * 1.5f);
        stirred += fabsf(way) > 1.3f ? 1.3f : fabsf(way), asleep_at = ms;
        if ((int) (stirred * 1.5f) != before) foil_tone(SCALE[before / 3 % 8], 70, 24, TONE_SOFT);
        touch(cx - 134, cy - 134, 268, 268);
    }
    stirring = 1, stir_from = a;
    if (stirred >= STIRRED) won();
}
static void paint_stir(void)
{
    static const int SOUP[] = {RGB(181, 140, 255), RGB(255, 143, 180), RGB(255, 170, 70), YELLOW};
    const int cx = POT_X + 180, cy = POT_Y + 180, inside = tile[0].gone + tile[1].gone;
    const float done = stirred / STIRRED < 1 ? stirred / STIRRED : 1;
    show(pot, 0, POT_X, POT_Y, 0);
    dot((float) cx, (float) cy, 131, SOUP[(int) (done * 3.99f)]);
    /* Bubbles go round with the spoon. */
    for (int i = 0; i < 6; i++) dot((float) cx + cosf(stirred * .7f + (float) i * 1.047f) * 106, (float) cy + sinf(stirred * .7f + (float) i * 1.047f) * 106, 8 + i % 3 * 3, WHITE);
    for (int i = 0; i < 2 && !won_at; i++) if (tile[i].gone) {
        const float a = stirred + (i ? 0 : 3.1416f), r = inside == 2 ? 62 * (1 - done * .75f) : 56;
        words(text_giant, i ? VOWEL[tile[i].what - 14] : CONSONANT[tile[i].what], cx + (int) (cosf(a) * r), cy + (int) (sinf(a) * r) - foil_letters_height(text_giant) / 2, INK);
    }
    for (int i = 0; i < 2; i++) if (!tile[i].gone) block(tile[i].x, tile[i].y, 108, i ? PINK : YELLOW, i ? VOWEL[tile[i].what - 14] : CONSONANT[tile[i].what]);
}

/* REEL: two drums, turned up and down until they show the syllable */
#define DRUMS 4
#define ROW 112
#define DRUM_W 138
#define DRUM_H (ROW * 3)
#define DRUM_X(d) (BX + 24 + (d) * 156)
#define DRUM_Y (MIDDLE_Y - DRUM_H / 2)
#define SHOWN_X (BX + SIDE_ - TILE - 36)
static unsigned char drum[2][DRUMS];
static float turned[2];
static int turning, last_y, landed;                           /* which drum the finger has, or -1; a bit for each that is still */
static int at_drum(int d) { return ((int) lroundf(turned[d] / ROW) % DRUMS + DRUMS) % DRUMS; }
static int spelled(void) { return drum[0][at_drum(0)] * 10 + drum[1][at_drum(1)]; }
static void reel_tick(void)
{
    if (won_at) return;
    static int said;
    if (tapped) for (int d = 0; d < 2; d++) if (in(DRUM_X(d) - 6, DRUM_Y - 10, DRUM_W + 12, DRUM_H + 20)) turning = d, last_y = fy, landed &= ~(1 << d), said = spelled();
    if (turning >= 0 && down) {
        if (fy != last_y) {
            const int before = at_drum(turning);
            turned[turning] -= (float) (fy - last_y), last_y = fy, asleep_at = ms;
            touch(DRUM_X(turning), DRUM_Y, DRUM_W, DRUM_H);
            if (at_drum(turning) != before) foil_tone(900, 30, 26, TONE_SOFT), BLOCK_TOUCH(SHOWN_X, MIDDLE_Y - TILE / 2, TILE);
        }
        return;
    }
    turning = -1;
    for (int d = 0; d < 2; d++) if (!(landed >> d & 1)) {
        const float to = (float) ((int) lroundf(turned[d] / ROW) * ROW), way = to - turned[d];
        turned[d] += fabsf(way) < 3 ? way : way * .4f, touch(DRUM_X(d), DRUM_Y, DRUM_W, DRUM_H);
        if (fabsf(way) >= 3) continue;
        landed |= 1 << d;
        if (landed != 3) continue;
        if (spelled() == want) won(); else if (spelled() != said) say(named('y', spelled(), ""), 0), said = spelled();
    }
}
static void paint_reel(void)
{
    for (int d = 0; d < 2; d++) {
        const int x = DRUM_X(d), y = DRUM_Y;
        if (!seen(x - 7, y - 7, DRUM_W + 14, DRUM_H + 14)) continue;
        foil_box(x - 7, y - 7, DRUM_W + 14, DRUM_H + 14, 30, INK, 255), foil_box(x, y, DRUM_W, DRUM_H, 24, WHITE, 255);
        foil_box(x, y + ROW, DRUM_W, ROW, 0, d ? PINK : YELLOW, 255);
        /* Only what is in the window. */
        const int x0 = hole_x > x ? hole_x : x, y0 = hole_y > y + 8 ? hole_y : y + 8, x1 = hole_x + hole_w < x + DRUM_W ? hole_x + hole_w : x + DRUM_W, y1 = hole_y + hole_h < y + DRUM_H - 8 ? hole_y + hole_h : y + DRUM_H - 8;
        if (x1 <= x0 || y1 <= y0) continue;
        foil_clip(x0, y0, x1 - x0, y1 - y0);
        for (int i = 0; i < DRUMS; i++) {
            float at = fmodf((float) (i * ROW) - turned[d], DRUMS * ROW);
            if (at < -2 * ROW) at += DRUMS * ROW; else if (at >= 2 * ROW) at -= DRUMS * ROW;
            words(text_giant, d ? VOWEL[drum[d][i]] : CONSONANT[drum[d][i]], x + DRUM_W / 2, y + ROW + ROW / 2 + (int) at - foil_letters_height(text_giant) / 2, fabsf(at) < ROW / 2 ? INK : FAINT);
        }
        foil_clip(hole_x, hole_y, hole_w, hole_h);
    }
    block(SHOWN_X, MIDDLE_Y - TILE / 2, TILE, won_at ? GREEN : PAPER, syllable(spelled()));
}

/* PULL: the syllable comes apart, and the two run back to each other */
static int broken_at, back_at, pull_x, pull_y;                /* how far it is pulled */
static int pull_x0, pull_y0, pull_x1, pull_y1;
/* The middles of both. However it is pulled, the vowel stays on its side: beside or below, as it is written. */
static void ends(int *cx, int *cy, int *vx, int *vy)
{
    const float back_ = back_at ? 1 - fminf(1, (float) (ms - back_at) / 260) : 1, far = hypotf((float) pull_x, (float) pull_y) * .75f * back_;
    const int down_ = below(), mine = (down_ ? pull_y : pull_x) >= 0;      /* the finger has the vowel */
    const int most = down_ ? SIDE_ / 2 - 130 : SIDE_ / 2 - 80, side = (int) ((float) (down_ ? pull_x : pull_y) * .25f * back_);
    int near = (int) (far * (mine ? .5f : 1)), away = (int) (far * (mine ? 1 : .5f));
    near = near > most ? most : near, away = away > most ? most : away;
    *cx = MIDDLE_X + (down_ ? mine ? 0 : side : -near), *cy = MIDDLE_Y + (down_ ? -near : mine ? 0 : side);
    *vx = MIDDLE_X + (down_ ? mine ? side : 0 : away), *vy = MIDDLE_Y + (down_ ? away : mine ? side : 0);
}
static void touch_ends(void)
{
    int cx, cy, vx, vy;
    if (pull_x1) touch(pull_x0, pull_y0, pull_x1 - pull_x0, pull_y1 - pull_y0);
    ends(&cx, &cy, &vx, &vy);
    pull_x0 = (cx < vx ? cx : vx) - 84, pull_x1 = (cx > vx ? cx : vx) + 84, pull_y0 = (cy < vy ? cy : vy) - 84, pull_y1 = (cy > vy ? cy : vy) + 90;
    touch(pull_x0, pull_y0, pull_x1 - pull_x0, pull_y1 - pull_y0);
}
static void pull_tick(void)
{
    if (won_at) return;
    if (back_at) { touch_ends(); if (ms - back_at > 260) won(); return; }
    if (broken_at) { if (ms - broken_at > 700 && !talking()) back_at = ms, foil_tone(400, 200, 30, TONE_SOFT); return; }
    if (tapped && in(MIDDLE_X - 95, MIDDLE_Y - 95, 190, 200)) taken = 0, pressed_x = fx, pressed_y = fy, foil_tone(500, 60, 24, TONE_SOFT);
    if (taken < 0) return;
    if (!down) { taken = -1, pull_x = pull_y = 0, touch_ends(), foil_tone(250, 90, 24, TONE_SOFT); return; }
    if (fx - pressed_x == pull_x && fy - pressed_y == pull_y) return;
    const int before = (int) hypotf((float) pull_x, (float) pull_y) / 24;
    pull_x = fx - pressed_x, pull_y = fy - pressed_y, touch_ends(), asleep_at = ms;
    const int far = (int) hypotf((float) pull_x, (float) pull_y);
    if (far / 24 > before) foil_tone(300 + far * 2, 50, 26, TONE_SOFT);
    if (far > 185) {
        /* Far enough apart that both can be seen, whichever way it was pulled. */
        const float k = 230 / (float) far;
        pull_x = (int) ((float) pull_x * k), pull_y = (int) ((float) pull_y * k), taken = -1, broken_at = ms, touch_ends(), PLAY(POP, 50);
        say(named('n', want / 10, ""), named('n', 14 + want % 10, ""));
    }
}
static void paint_pull(void)
{
    int cx, cy, vx, vy;
    ends(&cx, &cy, &vx, &vy);
    const int far = (int) apart(cx, cy, vx, vy);
    if (won_at || far < 14) { block(MIDDLE_X - 75, MIDDLE_Y - 75, 150, won_at ? GREEN : YELLOW, syllable(want)); return; }
    if (!broken_at && seen(pull_x0, pull_y0, pull_x1 - pull_x0, pull_y1 - pull_y0)) {
        const int thick = far > 210 ? 10 : 52 - far / 5;
        foil_line(cx, cy, vx, vy, thick + 10, INK), foil_line(cx, cy, vx, vy, thick, WALKED);
    }
    block(cx - 65, cy - 65, TILE, YELLOW, CONSONANT[want / 10]), block(vx - 65, vy - 65, TILE, PINK, VOWEL[want % 10]);
}

/* TRAIN: the syllables take their seats in the order of the word */
#define SEAT 104
#define SEAT_X(i) (BX + 156 + (i) * 124)
#define SEAT_Y (BY + 128)
static int rode(void) { const float t = won_at && ms - won_at > 900 ? (float) (ms - won_at - 900) / 1000 : 0; return (int) (t * t * 420); }
static void train_home(int i) { tile[i].x = MIDDLE_X + (i * 2 - tiles + 1) * 62 - SEAT / 2, tile[i].y = BY + SIDE_ - 176; }
static void train_tick(void)
{
    if (won_at) {
        static int was;
        if (rode() != was) was = rode(), touch(BX, SEAT_Y - 34, SIDE_, 190);
        return;
    }
    if (!drag_tiles(SEAT)) return;
    const int i = taken;
    taken = -1;
    for (int s = 0; s < WORD[word].count && moved; s++) if (apart(tile[i].x, tile[i].y, SEAT_X(s), SEAT_Y) < 92 && WORD[word].part[s] == tile[i].what && !(filled >> s & 1)) {
        BLOCK_TOUCH(tile[i].x, tile[i].y, SEAT), tile[i].gone = 1, filled |= 1 << s, BLOCK_TOUCH(SEAT_X(s), SEAT_Y, SEAT), PLAY(STROKE, 70);
        if (filled == (1 << WORD[word].count) - 1) won(); else say(named('y', tile[i].what, ""), 0);
        return;
    }
    if (moved && tile[i].y < SEAT_Y + 130) PLAY(SLIP, 90);
    BLOCK_TOUCH(tile[i].x, tile[i].y, SEAT), train_home(i), BLOCK_TOUCH(tile[i].x, tile[i].y, SEAT), say(named('y', tile[i].what, ""), 0);
}
static void paint_train(void)
{
    const int gone = rode();
    foil_box(BX + 20, SEAT_Y + 146, SIDE_ - 40, 10, 5, ROAD_RIM, 255);
    if (gone < SIDE_ + 100) for (int s = WORD[word].count - 1; s >= 0; s--) {
        const int x = SEAT_X(s) - gone;
        if (x < BX - SEAT) continue;                          /* only the strip on the paper is drawn while it moves */
        if (seen(x - 30, SEAT_Y + 60, 40, 20)) foil_box(x - 24, SEAT_Y + 84, 30, 10, 0, INK, 255);
        for (int w = 0; w < 2; w++) dot((float) (x + 24 + w * 56), (float) (SEAT_Y + 126), 20, INK), dot((float) (x + 24 + w * 56), (float) (SEAT_Y + 126), 10, YELLOW);
        if (filled >> s & 1) block(x, SEAT_Y, SEAT, TINT[s], syllable(WORD[word].part[s]));
        else plate(x, SEAT_Y, SEAT, SEAT, 20, WOOD), foil_frame(x + 14, SEAT_Y + 14, SEAT - 28, SEAT - 28, 14, 5, ROAD);
    }
    if (gone < 144) show(engine, 0, BX + 14 - gone, SEAT_Y + 16, 0);
    for (int k = 0; k <= tiles; k++) {
        const int i = k == tiles ? taken : k;
        if (i >= 0 && (k == tiles || i != taken) && !tile[i].gone) block(tile[i].x, tile[i].y, SEAT, PAPER, syllable(tile[i].what));
    }
}

/* ---- the way through a word */
static void others(unsigned char *into, int n, int right, int of)  /* n different ones out of `of`, and the right one among them */
{
    unsigned char all[14];
    shuffle(all, of);
    int have = 0;
    for (int i = 0; i < n; i++) into[i] = all[i], have |= all[i] == right;
    if (!have) into[foil_random() % n] = (unsigned char) right;
}
static void begin_play(void)
{
    won_at = wrong_at = tiles = 0, taken = turning = -1, memset(tile, 0, sizeof tile);
    if (kind == MERGE) {
        unsigned char v[3];
        others(v, 3, want % 10, 10), tiles = 3;
        for (int i = 0; i < 3; i++) tile[i].what = v[i], merge_home(i);
    } else if (kind == STIR) {
        tiles = 2, stirred = 0, stirring = 0, tile[0].what = want / 10, tile[1].what = 14 + want % 10;
        for (int i = 0; i < 2; i++) stir_home(i);
    } else if (kind == REEL) {
        others(drum[0], DRUMS, want / 10, 14), others(drum[1], DRUMS, want % 10, 10), landed = 3;
        for (int d = 0; d < 2; d++) {                         /* both begin beside the right one */
            int right = 0;
            while (drum[d][right] != (d ? want % 10 : want / 10)) right++;
            turned[d] = (float) ((right + 1 + foil_random() % (DRUMS - 1)) % DRUMS * ROW);
        }
    } else if (kind == PULL) broken_at = back_at = pull_x = pull_y = pull_x1 = 0;
    else {
        /* The syllables of the word, and one that has no seat. */
        const int n = WORD[word].count;
        unsigned char at[4];
        int more;
        do {
            more = foil_random() % 140;
            for (int i = 0; i < n; i++) if (WORD[word].part[i] == more) more = -1;
        } while (more < 0);
        filled = 0, tiles = n + 1, shuffle(at, tiles);
        for (int i = 0; i < tiles; i++) tile[i].what = at[i] == n ? more : WORD[word].part[at[i]], train_home(i);
    }
    touch_all();
}
static void ask(void)
{
    static const char *const SAY[] = {"merge", "putin", "reel", "pull"};
    if (kind == TRAIN) say(named('w', word, "v"), "train");
    else say(named('y', want, ""), kind == STIR && tile[0].gone && tile[1].gone ? "stir" : SAY[kind]);
}
static void next_stage(void)
{
    static struct deck kinds = {.count = KINDS};
    int left = 0;
    while (left < WORD[word].count && filled >> left & 1) left++;
    if (left == WORD[word].count) kind = TRAIN; else want = WORD[word].part[left], kind = draw_card(&kinds);
    enter(PLAY_), begin_play(), ask();
}
static void close_word(void) { foil_picture_close(word_picture), foil_picture_close(moni_dance), foil_picture_close(saba_dance), word_picture = moni_dance = saba_dance = 0; }
#define DANCES 4
#define DANCE_STEPS 15
static void go_word(int which)
{
    static char m[] = "md0", s[] = "sd0";
    foil_sound_stop(SOUND_VOICE), close_word();
    m[2] = (char) ('0' + kept.words % DANCES), s[2] = (char) ('0' + (kept.words + kept.words / DANCES) % DANCES);
    word = which, filled = 0, word_picture = foil_picture_open(named('w', which, "")), moni_dance = foil_picture_open(m), saba_dance = foil_picture_open(s);
    next_stage();
}
static int next_word(void)                                    /* one that has no sticker yet, as long as there is any */
{
    int left = 0, which = foil_random() % WORDS;
    for (int i = 0; i < WORDS; i++) left += !kept.sticker[i];
    if (left) while (kept.sticker[which]) which = (which + 1) % WORDS;
    else if (which == word) which = (which + 1) % WORDS;
    return which;
}
static void go_home(int greet)
{
    close_word(), enter(HOME);
    if (greet) say("hello", "choose"); else say("choose", 0);
}
static int dance_step;
static void finish(void)
{
    if (kept.sticker[word] < 200) kept.sticker[word]++;
    kept.words++, foil_keep(&kept, sizeof kept);
    enter(DONE), dance_step = 0, say(named('w', word, "v"), "sticker"), also(joke());
}
static int stickers(void) { int n = 0; for (int i = 0; i < WORDS; i++) n += kept.sticker[i] > 0; return n; }
static int dance_x(int cat, int *w, int *h)
{
    const int size = foil_picture_size(cat ? saba_dance : moni_dance);
    *w = size & 0xffff, *h = size >> 16;
    return BX + SIDE_ / 4 + (cat ? SIDE_ / 2 : 0) - *w / 2;
}

/* ---- the pictures of the scenes */
static int big_frame(void) { return (ms - scene_at) / 133 % 14; }
#define BIG_X (lies ? 20 : 60)
#define BIG_Y (lies ? 300 : 690)
#define PAL_X (lies ? 188 : 330)
#define PAL_Y (lies ? 360 : 750)
#define SHELF_X(i) (shelf.x + (i) % ACROSS * SHELF_STEP)
#define SHELF_Y(i) (shelf.y + (i) / ACROSS * (SHELF_STEP + 8))
static void paint_stickers(void)
{
    plate(basket.x, basket.y, 138, 54, 27, WHITE);
    star(basket.x + 34, basket.y + 28, 20, INK), star(basket.x + 34, basket.y + 28, 15, YELLOW);
    digits(text_mid, stickers(), basket.x + 88, basket.y + (54 - foil_letters_height(text_mid)) / 2, INK);
}
static void paint_home(void)
{
    for (int i = 0; i < WORDS; i++) {
        const int x = SHELF_X(i), y = SHELF_Y(i);
        plate(x, y, 60, 60, 16, kept.sticker[i] ? TINT[i % 5] : PAPER);
        if (seen(x, y, 60, 60)) foil_picture(small, i, x + 2, y + 2, 1, 0, kept.sticker[i] ? -1 : FAINT);
    }
    show(door, 0, open_.x, open_.y - (big_frame() % 4 < 2 ? 8 : 0), 0);
    show(monibig, big_frame(), BIG_X, BIG_Y, 0);
    show(saba, 18 + (big_frame() + 5) % 14, PAL_X, PAL_Y, 0);
    paint_stickers();
}
static void paint_board(void)
{
    plate(BX, BY, SIDE_, SIDE_, 36, PAPER);
    if (!seen(BX, BY, SIDE_, SIDE_)) return;
    if (scene == DONE) {
        show(word_picture, 0, BX + (SIDE_ - 230) / 2, BY + 24, 0);
        for (int cat = 0; cat < 2; cat++) {
            int w, h, i = (dance_step + cat * 7) % (DANCE_STEPS * 2 - 2);
            const int x = dance_x(cat, &w, &h);
            show(cat ? saba_dance : moni_dance, i < DANCE_STEPS ? i : DANCE_STEPS * 2 - 2 - i, x, BY + SIDE_ - 24 - h, 0);
        }
        return;
    }
    if (kind == TRAIN) { paint_train(); return; }
    /* The word, and which syllable of it is made now. */
    for (int i = 0; i < WORD[word].count; i++) {
        const int full = filled >> i & 1, now = !full && WORD[word].part[i] == want;
        plate(slot_x(i), BY + 14, 58, 56, 14, full ? YELLOW : now ? BLUE : WHITE);
        words(text_tile, syllable(WORD[word].part[i]), slot_x(i) + 29, BY + 42 - foil_letters_height(text_tile) / 2, full || now ? INK : FAINT);
    }
    if (kind == MERGE && !won_at) paint_merge();
    else if (kind == STIR) paint_stir();
    else if (kind == REEL) paint_reel();
    else if (kind == PULL) paint_pull();
    if (won_at && (kind == MERGE || kind == STIR)) block(MIDDLE_X - 75, (kind == STIR ? POT_Y + 180 : MIDDLE_Y) - 75, 150, GREEN, syllable(want));
}
static void paint_card(void)
{
    if (!seen(card.x - 5, card.y - 5, CARD + 10, CARD + 80)) return;
    plate(card.x, card.y, CARD, CARD, 36, WHITE);
    if (scene == DONE) {                                      /* the picture dances with the cats; here is how it is written */
        words(text_big, NAME[word], card.x + CARD / 2, card.y + CARD / 2 - foil_letters_height(text_big) / 2, INK);
        return;
    }
    show(word_picture, 0, card.x + 10, card.y + 8, 0);
    words(text_word, NAME[word], card.x + (lies ? 84 : CARD / 2), card.y + CARD + 14, INK);
}
static void paint(void)
{
    /* On the paper nothing of the room is seen. */
    if (scene == HOME || hole_x < BX + 12 || hole_y < BY + 12 || hole_x + hole_w > BX + SIDE_ - 12 || hole_y + hole_h > BY + SIDE_ - 12) foil_picture(back, 0, 0, 0, 1, 0, -1);
    if (scene == HOME) { paint_home(); paint_burst(); return; }
    paint_board(), paint_card();
    if (scene != DONE) show(saba, saba_frame, friend_.x, friend_.y, 0);
    show(buttons, 0, home.x, home.y, 0), show(buttons, 1, voice.x, voice.y, 0);
    if (scene == DONE) show(buttons, 2, next.x, next.y - (dance_step % 6 < 3 ? 8 : 0), 0);
    paint_stickers(), paint_burst();
}

/* ---- what the system calls */
static void open_ground(void) { foil_picture_close(back), back = foil_picture_open(lies ? "lying" : "standing"); }
FOIL_OUT(start)
{
    foil_kept(&kept, sizeof kept);
    if (kept.magic != MAGIC) memset(&kept, 0, sizeof kept), kept.magic = MAGIC;
    text_mid = foil_letters_open("mid"), text_word = foil_letters_open("word"), text_tile = foil_letters_open("tile"), text_big = foil_letters_open("big"), text_giant = foil_letters_open("giant");
    buttons = foil_picture_open("button"), monibig = foil_picture_open("monibig"), saba = foil_picture_open("saba"), small = foil_picture_open("small"), pot = foil_picture_open("pot"), engine = foil_picture_open("engine"), door = foil_picture_open("door");
    arrange(), open_ground();
    ms = foil_ms();
    go_home(1);
}
FOIL_OUT(resized)
{
    arrange(), open_ground(), burst_at = 0;
    if (scene == PLAY_ && !won_at) begin_play();               /* its things lie elsewhere now */
    pull_x1 = 0, touch_all();
}
FOIL_OUT(leave) { foil_keep(&kept, sizeof kept); }

static void home_tick(void)
{
    static int frame;
    if (big_frame() != frame) {
        const int was_up = frame % 4 < 2;
        frame = big_frame(), touch(BIG_X, BIG_Y, 174, 276), touch(PAL_X, PAL_Y, SABA_W, SABA_H);
        if (was_up != (frame % 4 < 2)) touch(open_.x, open_.y - 8, 190, 204);
    }
    burst_tick();
    if (tapped) {
        for (int i = 0; i < WORDS; i++) if (in(SHELF_X(i) - 5, SHELF_Y(i) - 5, SHELF_STEP - 1, SHELF_STEP + 6)) { PLAY(POP, 70), go_word(i); return; }
        if (in(open_.x - 10, open_.y - 16, 210, 220) || in(BIG_X, BIG_Y, 158, 276) || in(PAL_X, PAL_Y, SABA_W, SABA_H)) { PLAY(POP, 70), go_word(next_word()); return; }
    }
    remind("choose");
}
static void saba_tick(void)
{
    /* What rests changes three times a second, and not while a finger is at work. */
    if (scene == DONE) return;
    if (ms / CALM != calm && !down && !cheer_at) calm = ms / CALM, saba_frame = calm % 6, touch(friend_.x, friend_.y, SABA_W, SABA_H);
    if (!cheer_at) return;
    const int on = ms - cheer_at < 1000, f = on ? 6 + (ms - cheer_at) / 100 % 12 : calm % 6;
    if (!on) cheer_at = 0;
    if (saba_frame != f) saba_frame = f, touch(friend_.x, friend_.y, SABA_W, SABA_H);
}
static void play_tick(void)
{
    static const char *const SAY[] = {"merge", "putin", "reel", "pull", "train"};
    if (tapped && !won_at && (in(voice.x, voice.y, BUTTON, 100) || in(card.x, card.y, CARD, CARD))) ask();
    if (kind == MERGE) merge_tick();
    else if (kind == STIR) stir_tick();
    else if (kind == REEL) reel_tick();
    else if (kind == PULL) pull_tick();
    else train_tick();
    if (!won_at) remind(kind == STIR && tile[0].gone && tile[1].gone ? "stir" : SAY[kind]);
    else if (ms - won_at > (kind == TRAIN ? 2400 : 1200) && !talking()) { if (kind == TRAIN) finish(); else next_stage(); }
}
static void done_tick(void)
{
    if (tapped && (in(voice.x, voice.y, BUTTON, 100) || in(card.x, card.y, CARD, CARD))) say(named('w', word, "v"), 0);
    if (tapped && in(next.x - 6, next.y - 12, BUTTON + 12, 118)) { PLAY(POP, 70), go_word(next_word()); return; }
    const int step = (ms - scene_at) / 100;
    if (step == dance_step) return;
    if (step % 3 == 0) touch(next.x, next.y - 10, BUTTON, 112);
    dance_step = step;
    for (int cat = 0; cat < 2; cat++) {
        int w, h;
        const int x = dance_x(cat, &w, &h);
        touch(x, BY + SIDE_ - 24 - h, w, h);
        /* While they dance one calls out now and then, and then lets it be. */
        if (cat && step > 80 && step < 190 && step % 40 == 0 && !talking()) say(joke(), 0), burst(x + w / 2, BY + SIDE_ - 24 - h + 60);
    }
}
FOIL_OUT(update)
{
    begin_update();
    if (scene == HOME) { home_tick(); return; }
    if (tapped && in(home.x, home.y, BUTTON, 100)) { PLAY(POP, 70), go_home(0); return; }
    saba_tick(), burst_tick();
    if (scene == PLAY_) play_tick(); else done_tick();
}
FOIL_OUT(draw) { paint_parts(paint); }
#ifdef PILOT
#include "make/pilot.h"
#endif
