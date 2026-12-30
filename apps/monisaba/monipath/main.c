/* Moni's letter road: a Korean letter is a road, and Moni walks it stroke by stroke, in the order it is written.
 *
 * For the tablet alone, and for a child that cannot read yet: everything is said, nothing is lost, and there
 * is no wrong end. Two scenes: the village (all 24 letters) and the road (one of them). Only what changed is
 * drawn: touch(x, y, w, h) asks for a part of the glass, and draw() paints the scene through that hole. */
#ifdef PILOT                                                  /* plays by itself: make/play_test.py */
#include "foil.h"
static int pilot_touch(void);
#define foil_touch pilot_touch
#endif
#include "../monisaba.h"

#define LETTERS 24
#define STROKES 4

/* ---- the letters: points of 0..100, a stroke ends with -1, a letter with -2 */
static const signed char G0[] = {18, 20, 78, 20, 72, 88, -1, -2}, G1[] = {24, 16, 24, 80, 82, 80, -1, -2}, G2[] = {20, 20, 80, 20, -1, 20, 20, 20, 80, 82, 80, -1, -2},
    G3[] = {20, 16, 78, 16, 78, 48, -1, 78, 48, 20, 48, -1, 20, 48, 20, 84, 82, 84, -1, -2}, G4[] = {22, 20, 22, 80, -1, 22, 20, 78, 20, 78, 80, -1, 22, 80, 78, 80, -1, -2},
    G5[] = {24, 14, 24, 84, -1, 76, 14, 76, 84, -1, 24, 48, 76, 48, -1, 24, 84, 76, 84, -1, -2}, G6[] = {50, 16, 42, 46, 16, 84, -1, 44, 42, 84, 84, -1, -2},
    G7[] = {0, -1, -2}, G8[] = {18, 20, 80, 20, 52, 54, 16, 86, -1, 52, 54, 84, 86, -1, -2}, G9[] = {36, 12, 64, 12, -1, 18, 34, 80, 34, 52, 62, 16, 90, -1, 52, 62, 84, 90, -1, -2},
    G10[] = {20, 18, 78, 18, 70, 88, -1, 18, 50, 74, 50, -1, -2}, G11[] = {22, 16, 80, 16, -1, 22, 48, 78, 48, -1, 22, 16, 22, 82, 82, 82, -1, -2},
    G12[] = {14, 20, 86, 20, -1, 36, 20, 36, 80, -1, 64, 20, 64, 80, -1, 14, 80, 86, 80, -1, -2}, G13[] = {38, 10, 62, 10, -1, 18, 30, 82, 30, -1, 0, -1, -2},
    G14[] = {42, 12, 42, 90, -1, 42, 50, 78, 50, -1, -2}, G15[] = {42, 12, 42, 90, -1, 42, 36, 78, 36, -1, 42, 62, 78, 62, -1, -2},
    G16[] = {22, 50, 58, 50, -1, 58, 12, 58, 90, -1, -2}, G17[] = {22, 36, 58, 36, -1, 22, 62, 58, 62, -1, 58, 12, 58, 90, -1, -2},
    G18[] = {50, 26, 50, 72, -1, 12, 72, 88, 72, -1, -2}, G19[] = {36, 28, 36, 72, -1, 64, 28, 64, 72, -1, 12, 72, 88, 72, -1, -2},
    G20[] = {12, 32, 88, 32, -1, 50, 32, 50, 84, -1, -2}, G21[] = {12, 32, 88, 32, -1, 36, 32, 36, 82, -1, 64, 32, 64, 82, -1, -2}, G22[] = {12, 52, 88, 52, -1, -2}, G23[] = {50, 12, 50, 90, -1, -2};
static const signed char *const SHAPE[LETTERS] = {G0, G1, G2, G3, G4, G5, G6, G7, G8, G9, G10, G11, G12, G13, G14, G15, G16, G17, G18, G19, G20, G21, G22, G23};
/* A stroke that is a single 0 is a ring: the middle down and the radius, for ㅇ and ㅎ. */
static void ring_of(int letter, float *y, float *r) { *y = letter == 7 ? 50 : 66, *r = letter == 7 ? 34 : 23; }

static const char *const GLYPH[LETTERS] = {"ㄱ", "ㄴ", "ㄷ", "ㄹ", "ㅁ", "ㅂ", "ㅅ", "ㅇ", "ㅈ", "ㅊ", "ㅋ", "ㅌ", "ㅍ", "ㅎ", "ㅏ", "ㅑ", "ㅓ", "ㅕ", "ㅗ", "ㅛ", "ㅜ", "ㅠ", "ㅡ", "ㅣ"};
static const char *const WORD[LETTERS] = {"가방", "나비", "다람쥐", "라디오", "모자", "바나나", "사자", "우유", "자동차", "치즈", "코끼리", "토끼", "포도", "하마",
    "아이스크림", "야구공", "어묵", "여우", "오리", "요요", "우산", "유니콘", "음악", "이빨"};
/* ---- what is kept, and the glass */
static struct { int magic, fish, last; unsigned char walked[LETTERS]; } kept;
#define MAGIC 0x4d4f4e31
static int moni_dance, saba_dance;
static int ground, buttons, moni, monibig, saba, fish, big_fish, cloth, word_picture, under_picture;
static int text_mid, text_word, text_tile, text_huge;
static enum { VILLAGE, WALK, PLAY, DONE } scene;
static int letter, scene_at;

/* ---- where things stand */
static struct { int x, y, side; } board;                      /* where the road lies */
static struct { int x, y; } card, friend_, home, voice, next, again, basket, stars;
static int tile, tiles_x, tiles_y;
#define CARD 250
#define CARD_H 294
#define BUTTON 96
#define SABA_W 184
#define SABA_H 223
static void arrange(void)
{
    foil_slot_info(&glass, sizeof glass);
    W = glass.width, H = glass.height, lies = W > H;
    board.side = lies ? 500 : 460;
    board.x = lies ? 196 : 70, board.y = lies ? 50 : 160;
    card.x = lies ? 744 : 56, card.y = lies ? 74 : 640;
    friend_.x = lies ? 836 : 398, friend_.y = lies ? 372 : 790;
    home.x = lies ? 4 : 488, home.y = lies ? 96 : 2;
    voice.x = lies ? 4 : 380, voice.y = lies ? 206 : 2;
    again.x = lies ? 812 : 190, again.y = lies ? 480 : 908;
    next.x = lies ? 914 : 314, next.y = again.y;
    basket.x = lies ? 878 : 96, basket.y = lies ? 10 : 24;
    stars.x = lies ? 512 : 140, stars.y = lies ? 34 : 128;
    tile = lies ? 88 : 80;
    tiles_x = lies ? 380 : 20, tiles_y = lies ? 100 : 120;
}

/* ---- the road of the letter: its strokes as points on the glass, a step of STEP apart */
#define STEP 4.0f
#define POINTS 700
static float rx[POINTS], ry[POINTS];
static int first[STROKES + 1], strokes;
static int corner[24], corners;                              /* where a straight piece begins or ends */
static float ring_x, ring_y, ring_r;
static int ring_stroke;
static int stroke, at_point;                                  /* where Moni is */
static int held, facing, hop_at, slip_at, walked_far;         /* the finger has her; she looks left; she hops to the next stroke; it slipped */
static float hop_x, hop_y;

static void add(float x, float y) { if (first[strokes] < POINTS) rx[first[strokes]] = x, ry[first[strokes]++] = y; }
static void lay_road(void)
{
    const float k = (float) board.side * 0.84f / 100, x0 = (float) board.x + (float) board.side * 0.08f, y0 = (float) board.y + (float) board.side * 0.12f;
    const signed char *p = SHAPE[letter];
    int n = 0;
    strokes = corners = 0, ring_stroke = -1;
    while (*p != -2) {
        first[strokes] = n, first[strokes + 1] = n, strokes++;
        if (p[1] == -1) {
            float cy, r;
            ring_of(letter, &cy, &r);
            const int count = (int) (6.2832f * r * k / STEP);
            ring_stroke = strokes - 1, ring_x = x0 + 50 * k, ring_y = y0 + cy * k, ring_r = r * k;
            /* From the top, against the clock: so it is written. */
            for (int i = 0; i <= count; i++) add(x0 + (50 - sinf(6.2832f * (float) i / (float) count) * r) * k, y0 + (cy - cosf(6.2832f * (float) i / (float) count) * r) * k);
            p += 2;
        } else {
            for (; p[2] != -1; p += 2) {
                const float ax = (float) p[0], ay = (float) p[1], bx = (float) p[2], by = (float) p[3], l = hypotf(bx - ax, by - ay) * k;
                const int count = (int) (l / STEP);
                corner[corners++] = first[strokes];
                for (int i = 0; i < count; i++) add(x0 + (ax + (bx - ax) * (float) i / (float) count) * k, y0 + (ay + (by - ay) * (float) i / (float) count) * k);
            }
            corner[corners++] = first[strokes];
            add(x0 + (float) p[0] * k, y0 + (float) p[1] * k);
            p += 3;
        }
        n = first[strokes];
    }
}

/* ---- pieces of the picture */
static void enter(int to), open_ground(void);
/* A straight piece with round ends: one box, or a leaning one with a disc at each end. */
static void piece(int a, int b, int r, int color)
{
    const float x0 = rx[a], y0 = ry[a], x1 = rx[b], y1 = ry[b], dx = x1 - x0, dy = y1 - y0, l = hypotf(dx, dy);
    const int left = (int) lroundf(fminf(x0, x1)) - r, top = (int) lroundf(fminf(y0, y1)) - r, w = (int) lroundf(fabsf(dx)) + r * 2, h = (int) lroundf(fabsf(dy)) + r * 2;
    if (!seen(left, top, w, h)) return;
    if (fabsf(dx) < 1 || fabsf(dy) < 1) { foil_box(left, top, w, h, r, color, 255); return; }
    const float nx = -dy / l * (float) r, ny = dx / l * (float) r;
    #define AT(v) ((int) lroundf(v))
    foil_triangle(AT(x0 + nx), AT(y0 + ny), AT(x1 + nx), AT(y1 + ny), AT(x1 - nx), AT(y1 - ny), color);
    foil_triangle(AT(x0 + nx), AT(y0 + ny), AT(x1 - nx), AT(y1 - ny), AT(x0 - nx), AT(y0 - ny), color);
    #undef AT
    dot(x0, y0, r, color), dot(x1, y1, r, color);
}
/* The road up to a point: whole strokes, and the last one as far as it was walked. */
static void road(int to, int r, int color)
{
    for (int s = 0; s < strokes && first[s] < to; s++) {
        const int end = first[s + 1] < to ? first[s + 1] : to;
        if (s == ring_stroke) {
            if (end == first[s + 1]) {
                const int out = (int) lroundf(ring_r) + r;
                if (seen((int) ring_x - out, (int) ring_y - out, out * 2, out * 2)) foil_frame((int) lroundf(ring_x) - out, (int) lroundf(ring_y) - out, out * 2, out * 2, out, r * 2, color);
            } else for (int i = first[s]; i < end; i += 3) dot(rx[i], ry[i], r, color);
            continue;
        }
        for (int i = 0; i + 1 < corners; i++) {
            if (corner[i] < first[s] || corner[i + 1] >= first[s + 1] || corner[i] >= end) continue;
            piece(corner[i], corner[i + 1] < end ? corner[i + 1] : end - 1, r, color);
        }
    }
}
static void press_here(int which, int x, int y) { show(buttons, which, x, y, 0); }
static void number_of_fish(void)
{
    char s[8];
    int n = kept.fish > 999 ? 999 : kept.fish, i = 7;
    s[i] = 0;
    do s[--i] = (char) ('0' + n % 10), n /= 10; while (n);
    plate(basket.x, basket.y, 138, 54, 27, WHITE);
    show(fish, 0, basket.x + 10, basket.y + 3, 0);
    words(text_mid, s + i, basket.x + 92, basket.y + (54 - foil_letters_height(text_mid)) / 2, INK);
}

/* ---- the village */
/* Two rows of seven consonants, then two rows of five vowels. */
static void tile_at(int i, int *x, int *y)
{
    const int vowel = i >= 14, n = vowel ? i - 14 : i, across = vowel ? 5 : 7;
    *x = tiles_x + n % across * tile + (vowel ? tile : 0), *y = tiles_y + (vowel ? 2 * tile + 24 : 0) + n / across * (tile + 4);
}
static int first_new(void)
{
    for (int i = 0; i < LETTERS; i++) if (!kept.walked[i]) return i;
    return kept.last;
}
static int big_frame(void) { return (ms - scene_at) / 133 % 14; }
#define BIG_X (lies ? 20 : 60)
#define BIG_Y (lies ? 300 : 690)
#define PAL_X (lies ? 178 : 330)
#define PAL_Y (lies ? 360 : 750)
static void paint_village(void)
{
    static const int TINT[] = {PINK, YELLOW, BLUE, RGB(142, 211, 111), RGB(196, 155, 255)};
    const int now = first_new();
    for (int i = 0; i < LETTERS; i++) {
        int x, y;
        tile_at(i, &x, &y);
        const int side = tile - 14, up = i == now ? (big_frame() % 4 < 2 ? 7 : 0) : 0;
        if (!seen(x - 5, y - 14, side + 10, side + 32)) continue;
        plate(x, y - up, side, side, 20, kept.walked[i] ? TINT[i % 5] : i == now ? WHITE : PAPER);
        words(text_tile, GLYPH[i], x + side / 2, y - up + (side - foil_letters_height(text_tile)) / 2, INK);
        if (kept.walked[i]) star(x + side - 6, y + 6, 15, INK), star(x + side - 6, y + 6, 11, YELLOW);
    }
    show(monibig, big_frame(), BIG_X, BIG_Y, 0);
    show(saba, 18 + (big_frame() + 5) % 14, PAL_X, PAL_Y, 0);
    number_of_fish();
    PAINT_DOOR(home);
}

/* ---- the road */
#define MONI_W 92
#define MONI_H 142
enum { F_WALK = 0, F_STAND = 10, F_CHEER = 16, F_OOPS = 28 };
#define CALM 300                                              /* how long a picture of a cat at rest stays: all of them change together */
static int moni_x, moni_y, moni_frame, moni_flip;             /* as she is drawn */
static int saba_frame;
static int cheer_at;                                          /* Saba calls out and dances for a moment */
#define CALLS 40
#define SABA_LINES 25
#define MONI_LINES 20
static const char *cheer(void)                                /* a short call of Saba's, in the middle of a play */
{
    static struct deck calls = {.count = CALLS};
    cheer_at = ms;
    return named('h', draw_card(&calls), "");
}
static const char *joke(void)                                 /* a longer line of either, when a letter is done */
{
    static struct deck lines = {.count = SABA_LINES + MONI_LINES};
    const int c = draw_card(&lines);
    cheer_at = ms;
    return c < SABA_LINES ? named('j', c, "") : named('k', c - SABA_LINES, "");
}
static int calm;

static void put_moni(int nx, int ny, int frame, int flip)
{
    if (nx == moni_x && ny == moni_y && frame == moni_frame && flip == moni_flip) return;
    if (moni_x > -500) touch(moni_x, moni_y, MONI_W, MONI_H);
    touch(nx, ny, MONI_W, MONI_H);
    moni_x = nx, moni_y = ny, moni_frame = frame, moni_flip = flip;
}
static void place_moni(void)
{
    const int here = first[stroke] + at_point;
    float x = rx[here], y = ry[here];
    int frame = F_STAND + ms / CALM % 6;
    if (hop_at) {
        const float t = (float) (ms - hop_at) / 420;
        if (t >= 1) hop_at = 0;
        else x = hop_x + (x - hop_x) * t, y = hop_y + (y - hop_y) * t - sinf(t * 3.1416f) * 54, frame = F_CHEER + 3;
    } else if (slip_at && ms - slip_at < 700) frame = F_OOPS;
    else if (held && ms - walked_far < 200) frame = F_WALK + at_point / 5 % 10;
    put_moni((int) lroundf(x) - MONI_W / 2, (int) lroundf(y) - MONI_H + 8, frame, facing);
}
#define ROAD_R 33
static void paint_letter(void)
{
    const int all = first[strokes], done = first[stroke] + at_point + 1, guided = !kept.walked[letter];
    road(all, ROAD_R + 5, guided ? ROAD_RIM : DIM);
    road(all, ROAD_R, guided ? ROAD : RGB(243, 237, 220));
    /* White steps show the way of this stroke. The second time there is only the letter. */
    if (guided) for (int i = first[stroke] + (done - first[stroke]) / 9 * 9; i < first[stroke + 1] - 6; i += 9) dot(rx[i], ry[i], 5, WHITE);
    road(done, ROAD_R - 6, WALKED);
    const int end = first[stroke + 1] - 1, r = calm % 2 ? 15 : 19;
    star((int) rx[end], (int) ry[end], r + 5, INK), star((int) rx[end], (int) ry[end], r, YELLOW);
}

/* ---- four things to do with the letter, each with another movement of the hand: rub, tap, drag, slide */
enum { RUB, POP_UP, FEED, CATCH, KINDS };
static int kind, got, won_at;
#define CELLS 9
static unsigned char cover[CELLS][CELLS];
static int covered;
#define SPOTS 9
static struct { int letter, since, gone; } spot[SPOTS];       /* bubbles; letter -1 is an empty place */
static int spot_next;
#define FISH 5
static struct { int x, y, eaten; } food[FISH];
static int taken = -1;                                        /* the fish at the finger */
static int fall_x, fall_y, fall_was;
#define BX board.x
#define BY board.y
#define SIDE_ board.side
#define RUBBED (lies ? 460 : 430)                              /* what the paint covers */
#define CELL (RUBBED / CELLS + 1)
#define COVER_X (BX + (SIDE_ - CELL * CELLS) / 2)
#define COVER_Y (BY + (SIDE_ - CELL * CELLS) / 2)
#define SPOT_X(i) (lies ? 196 + (i) % 3 * 216 : 104 + (i) % 3 * 196)
#define SPOT_Y(i) (lies ? 134 + (i) / 3 * 168 : 230 + (i) / 3 * 164)
#define EATER_X (lies ? 556 : 210)
#define EATER_Y (lies ? 190 : 170)
#define CLOTH_X (lies ? 104 : 75)
#define CLOTH_Y (lies ? 252 : 420)
#define FISH_W 108
#define FISH_H 96
#define LEFT (lies ? 110 : 8)
#define RIGHT (lies ? 736 : 592)
#define FLOOR (lies ? 566 : 632)                              /* where Moni catches */

static int goal(void) { return scene != PLAY || kind == RUB ? 0 : kind == POP_UP ? 3 : FISH; }
static void tally(void)                                       /* as many stars as there are to win */
{
    if (!goal()) return;
    plate(stars.x - 124, stars.y - 24, 248, 48, 24, WHITE);
    for (int i = 0; i < goal(); i++) {
        const int x = stars.x + (i * 2 - goal() + 1) * 24;
        star(x, stars.y, 18, INK), star(x, stars.y, 14, i < got ? YELLOW : WHITE);
    }
}
#define TALLY() touch(stars.x - 130, stars.y - 30, 260, 66)
static int bubble_size(int i)
{
    const int age = ms - spot[i].since;
    if (spot[i].gone) return ms - spot[i].gone < 120 ? 74 : 0;
    return age < 70 ? 30 : age < 140 ? 58 : 66;
}
static void paint_play(void)
{
    if (kind == RUB) {
        show(under_picture, 0, BX + (SIDE_ - 380) / 2, BY + (SIDE_ - 380) / 2, 0);
        for (int y = 0; y < CELLS; y++) for (int x = 0; x < CELLS; x++) {
            const int px = COVER_X + x * CELL, py = COVER_Y + y * CELL;
            if (cover[y][x] && seen(px - 5, py - 5, CELL + 10, CELL + 10)) foil_box(px - 5, py - 5, CELL + 10, CELL + 10, 18, (x + y) % 2 ? PINK : RGB(255, 160, 192), 255);
        }
    } else if (kind == POP_UP) {
        for (int i = 0; i < SPOTS; i++) {
            const int x = SPOT_X(i), y = SPOT_Y(i) + 14, r = spot[i].letter < 0 ? 0 : bubble_size(i);
            if (!seen(x - 80, y - 80, 160, 160)) continue;
            if (!r) continue;
            static const int TINT[] = {PINK, YELLOW, BLUE, RGB(142, 211, 111), RGB(196, 155, 255)};
            dot((float) x, (float) y, r, INK), dot((float) x, (float) y, r - 5, TINT[spot[i].letter % 5]);
            if (r == 66) foil_box(x - 40, y - 48, 34, 20, 10, WHITE, 170), words(text_huge, GLYPH[spot[i].letter], x, y - foil_letters_height(text_huge) / 2, INK);
        }
    } else if (kind == FEED) {
        show(cloth, 0, CLOTH_X, CLOTH_Y, 0), show(saba, saba_frame, EATER_X, EATER_Y, 0);
        for (int i = 0; i < FISH; i++) if (!food[i].eaten && i != taken) show(big_fish, 0, food[i].x, food[i].y, 0);
        if (taken >= 0) show(big_fish, 0, food[taken].x, food[taken].y, 0);
    } else {
        show(moni, moni_frame, moni_x, moni_y, moni_flip);
        if (!won_at) show(big_fish, 0, fall_x, fall_y, 0);
    }
}
static void new_fish(void)
{
    /* Never far from where Moni is, so that a small hand gets there. */
    int x = moni_x + MONI_W / 2 + foil_random() % 320 - 160;
    if (x < LEFT + 60) x = LEFT + 60 + foil_random() % 80;
    if (x > RIGHT - 60) x = RIGHT - 60 - foil_random() % 80;
    fall_x = x - FISH_W / 2, fall_y = lies ? 64 : 166, fall_was = ms;
}
static void begin_play(void)
{
    static const char *const SAY[] = {"rub", "pop", "feed", "catch"};
    kind = (kept.fish - 1) % KINDS, have(&under_picture), got = won_at = 0, taken = -1;
    memset(cover, 1, sizeof cover), covered = CELLS * CELLS;
    for (int i = 0; i < SPOTS; i++) spot[i].letter = -1, spot[i].gone = 0;
    spot_next = ms + 900;
    for (int i = 0; i < FISH; i++) food[i].x = CLOTH_X + 22 + (i < 3 ? i * 146 : 74 + (i - 3) * 146), food[i].y = CLOTH_Y - 8 + i / 3 * 86, food[i].eaten = 0;
    enter(PLAY);
    if (kind == CATCH) moni_x = -999, put_moni((LEFT + RIGHT) / 2 - MONI_W / 2, FLOOR - MONI_H, F_STAND, 0), new_fish();
    say(SAY[kind], 0);
}
static void won(void)
{
    if (won_at) return;
    won_at = ms, PLAY(WON, 90);
    if (kind != FEED) say(cheer(), 0);
}
static void rub_tick(void)
{
    if (!down || won_at) return;
    int wiped = 0, x0 = 99, y0 = 99, x1 = -1, y1 = -1;
    for (int y = 0; y < CELLS; y++) for (int x = 0; x < CELLS; x++) {
        const int dx = COVER_X + x * CELL + CELL / 2 - fx, dy = COVER_Y + y * CELL + CELL / 2 - fy;
        if (!cover[y][x] || dx * dx + dy * dy > 58 * 58) continue;
        cover[y][x] = 0, covered--, wiped++;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    if (!wiped) return;
    asleep_at = ms, foil_tone(500 + (81 - covered) * 9, 40, 18, TONE_NOISE);
    if (covered < 14) memset(cover, 0, sizeof cover), touch(COVER_X - 6, COVER_Y - 6, CELL * CELLS + 12, CELL * CELLS + 12), touch(card.x - 5, card.y - 5, CARD + 10, CARD_H + 16), won();
    else touch(COVER_X + x0 * CELL - 6, COVER_Y + y0 * CELL - 6, (x1 - x0 + 1) * CELL + 12, (y1 - y0 + 1) * CELL + 12);
}
#define SPOT_TOUCH(i) touch(SPOT_X(i) - 76, SPOT_Y(i) - 62, 152, 152)
static void pop_tick(void)
{
    int shown = 0, right = 0;
    for (int i = 0; i < SPOTS; i++) {
        if (spot[i].letter < 0) continue;
        const int age = ms - spot[i].since;
        if (spot[i].gone ? ms - spot[i].gone < 160 : age < 180) SPOT_TOUCH(i);
        if (spot[i].gone && ms - spot[i].gone >= 120) { spot[i].letter = -1, spot[i].gone = 0, SPOT_TOUCH(i); continue; }
        if (!spot[i].gone && age > 5200) spot[i].gone = ms;
        shown++, right += spot[i].letter == letter && !spot[i].gone;
        if (tapped && !won_at && !spot[i].gone && in(SPOT_X(i) - 74, SPOT_Y(i) - 60, 148, 148)) {
            asleep_at = ms;
            if (spot[i].letter == letter) {
                spot[i].gone = ms, got++, right--, TALLY(), burst(SPOT_X(i), SPOT_Y(i) + 14);
                if (got == 3) won(); else PLAY(STROKE, 70), say(named('n', letter, ""), cheer());
            } else spot[i].gone = ms, PLAY(SLIP, 90), say(named('n', spot[i].letter, ""), 0); /* what that one is called */
        }
    }
    if (won_at || ms < spot_next || shown > 3) return;
    int at = foil_random() % SPOTS;
    if (spot[at].letter >= 0) return;
    /* There is always one that is wanted. */
    int other = foil_random() % LETTERS;
    spot[at].letter = !right || foil_random() % 3 == 0 ? letter : other, spot[at].since = ms, spot[at].gone = 0;
    spot_next = ms + 650, SPOT_TOUCH(at), foil_tone(660, 50, 20, TONE_SOFT);
}
static void feed_tick(void)
{
    if (tapped && !won_at) for (int i = 0; i < FISH; i++) if (!food[i].eaten && in(food[i].x - 14, food[i].y - 4, FISH_W + 24, FISH_H + 8)) { taken = i, foil_tone(700, 60, 24, TONE_SOFT); break; }
    if (taken < 0) return;
    if (down) {
        const int x = fx - FISH_W / 2, y = fy - FISH_H / 2;
        if (x == food[taken].x && y == food[taken].y) return;
        touch(food[taken].x, food[taken].y, FISH_W, FISH_H), food[taken].x = x, food[taken].y = y, touch(x, y, FISH_W, FISH_H);
        asleep_at = ms;
    }
    /* She eats what comes near, whether it is let go or not. */
    const int cx_ = food[taken].x + FISH_W / 2, cy_ = food[taken].y + FISH_H / 2;
    if (cx_ > EATER_X + 10 && cx_ < EATER_X + SABA_W && cy_ > EATER_Y - 20 && cy_ < EATER_Y + SABA_H) {
        food[taken].eaten = 1, touch(food[taken].x, food[taken].y, FISH_W, FISH_H), taken = -1, got++, TALLY(), burst(EATER_X + SABA_W / 2, EATER_Y + 70);
        say(named('c', got, ""), got == FISH ? "yum" : 0);
        cheer_at = ms;
        if (got == FISH) won(); else PLAY(POP, 60);
    } else if (!down) taken = -1;
}
static void catch_tick(void)
{
    int frame = F_STAND + ms / CALM % 6, x = moni_x, flip = moni_flip;
    if (down && !won_at) {
        int to = fx - MONI_W / 2;
        if (to < LEFT) to = LEFT;
        if (to > RIGHT - MONI_W) to = RIGHT - MONI_W;
        const int way = to - x;
        if (way > 3 || way < -3) x += way > 26 ? 26 : way < -26 ? -26 : way, flip = way < 0, frame = F_WALK + ms / 66 % 10, asleep_at = ms;
    }
    put_moni(x, moni_y, frame, flip);
    if (won_at) return;
    touch(fall_x, fall_y, FISH_W, FISH_H);
    fall_y += 6 + got / 2;
    const int middle = fall_x + FISH_W / 2 - moni_x - MONI_W / 2;
    if (fall_y + 60 > moni_y && middle > -78 && middle < 78) {
        got++, TALLY(), burst(moni_x + MONI_W / 2, moni_y + 20), say(named('c', got, ""), got == 3 ? cheer() : 0);
        if (got == FISH) { won(); return; }
        PLAY(POP, 60), new_fish();
    } else if (fall_y > FLOOR - 70) new_fish();
    touch(fall_x, fall_y, FISH_W, FISH_H);
}

/* ---- what is round the paper, and the end of it all */
#define DANCES 4
#define DANCE_STEPS 15
#define STAGE (lies ? 584 : 886)
#define SHOWN_X (lies ? 526 : 318)                            /* the picture, beside its letter */
#define SHOWN_Y (lies ? 92 : 216)
#define GLYPH_X (lies ? 262 : 40)
#define GLYPH_Y (lies ? 82 : 204)
static int dance_step;
static int dance_x(int who, int *w, int *h)
{
    const int size = foil_picture_size(who ? saba_dance : moni_dance);
    *w = size & 0xffff, *h = size >> 16;
    return W / 2 + (who ? 1 : -1) * (lies ? 196 : 146) - *w / 2;
}
static void paint_done(void)
{
    plate(GLYPH_X, GLYPH_Y, 230, 230, 36, WHITE);
    if (seen(GLYPH_X, GLYPH_Y, 230, 230)) foil_text(text_huge, GLYPH[letter], GLYPH_X + 115 - foil_letters_width(text_huge, GLYPH[letter], 2) / 2, GLYPH_Y + 115 - foil_letters_height(text_huge), 2, WALKED);
    show(word_picture, 0, SHOWN_X, SHOWN_Y - (dance_step % 8 < 4 ? 8 : 0), 0);
    words(text_word, WORD[letter], lies ? W / 2 : 431, lies ? 322 : 452, INK);
    /* To and fro, and Saba half a turn behind: they never do the same. */
    for (int who = 0; who < 2; who++) {
        int w, h, i = (dance_step + who * 7) % (DANCE_STEPS * 2 - 2);
        const int x = dance_x(who, &w, &h);
        show(who ? saba_dance : moni_dance, i < DANCE_STEPS ? i : DANCE_STEPS * 2 - 2 - i, x, STAGE - h, 0);
    }
}
static void paint_road(void)
{
    if (scene == WALK) paint_letter(), show(moni, moni_frame, moni_x, moni_y, moni_flip);
    else if (scene == PLAY) paint_play();
    else paint_done();
    if (scene != DONE && seen(card.x - 5, card.y - 5, CARD + 10, CARD_H + 16)) {
        plate(card.x, card.y, CARD, CARD_H, 36, WHITE);
        /* What hides under the paint is not told beforehand. */
        const int hidden = scene == PLAY && kind == RUB && !won_at;
        if (hidden) foil_text(text_huge, GLYPH[letter], card.x + CARD / 2 - foil_letters_width(text_huge, GLYPH[letter], 2) / 2, card.y + CARD_H / 2 - foil_letters_height(text_huge), 2, WALKED);
        else show(word_picture, 0, card.x + 12, card.y + 4, 0), words(text_word, WORD[letter], card.x + CARD / 2, card.y + 234, INK);
    }
    if (scene != DONE && !(scene == PLAY && kind == FEED)) show(saba, saba_frame, friend_.x, friend_.y, 0);
    press_here(0, home.x, home.y), press_here(1, voice.x, voice.y);
    if (scene == DONE) press_here(3, again.x, again.y), press_here(2, next.x, next.y - (dance_step % 6 < 3 ? 8 : 0));
    tally(), number_of_fish();
    paint_burst();
}

static void enter(int to)
{
    scene = to, scene_at = ms, burst_at = cheer_at = 0, open_ground();
    touch_all();
}
static void go_village(int greet)
{
    later(&word_picture, 0), later(&under_picture, 0);
    enter(VILLAGE);
    if (greet) say("hello", "choose"); else say("choose", 0);
}
static void go_letter(int which)
{
    letter = which, kept.last = which;
    foil_sound_stop(SOUND_VOICE);
    later(&word_picture, named('w', which, "")), have(&word_picture), later(&under_picture, kept.fish % KINDS == RUB ? named('x', which, "") : 0);
    /* Two dances that were not together last time. */
    static char m[] = "md0", s[] = "sd0";
    m[2] = (char) ('0' + kept.fish % DANCES), s[2] = (char) ('0' + (kept.fish + kept.fish / DANCES) % DANCES);
    later(&moni_dance, m), later(&saba_dance, s);
    stroke = at_point = held = facing = hop_at = slip_at = 0;
    lay_road();
    enter(WALK);
    moni_x = -999, moni_y = -999, moni_frame = -1, place_moni();
    say(named('n', which, ""), "follow");
}
static int walked_at;                                         /* the letter is written; the play comes in a moment */
static void finish(void)
{
    kept.fish++, held = 0, walked_at = ms;
    foil_keep(&kept, sizeof kept);
    burst(moni_x + MONI_W / 2, moni_y + 60), touch(basket.x - 6, basket.y - 6, 156, 74);
    PLAY(WON, 100), say(cheer(), named('w', letter, "v"));
}
static void finale(void)
{
    if (kept.walked[letter] < 200) kept.walked[letter]++;
    foil_keep(&kept, sizeof kept);
    have(&moni_dance), have(&saba_dance);
    enter(DONE), dance_step = 0;
    say(named('w', letter, "v"), joke());
}

static void touch_way(int a, int to)                          /* the road from one point to before another */
{
    float x0 = rx[a], x1 = rx[a], y0 = ry[a], y1 = ry[a];
    for (int i = a; i < to; i++) x0 = fminf(x0, rx[i]), x1 = fmaxf(x1, rx[i]), y0 = fminf(y0, ry[i]), y1 = fmaxf(y1, ry[i]);
    touch((int) x0 - ROAD_R, (int) y0 - ROAD_R, (int) (x1 - x0) + ROAD_R * 2 + 2, (int) (y1 - y0) + ROAD_R * 2 + 2);
}
/* The finger takes Moni along the road, never back and never over a corner that was not walked. */
static void walk(void)
{
    if (walked_at) return;
    const int from = first[stroke], last = first[stroke + 1] - 1 - from;
    const float x = (float) fx, y = (float) fy;
    #define FAR(i) hypotf(x - rx[from + (i)], y - ry[from + (i)])
    if (!down) { held = 0; return; }
    if (hop_at) return;
    if (!held) {
        /* She may be taken by the feet or by any part of her. */
        const int on_her = in(moni_x - 16, moni_y - 10, MONI_W + 32, MONI_H + 40);
        if (FAR(at_point) < 75 || (tapped && on_her)) held = FAR(at_point) < 75 ? 1 : 2, slip_at = 0;
        else return;
    }
    int best = at_point;
    float least = FAR(at_point);
    for (int i = at_point + 1; i <= last && i <= at_point + 24; i++) if (FAR(i) < least) least = FAR(i), best = i;
    /* Taken by the hat she waits until the finger is on the road. */
    if (held == 2) { if (least < 60) held = 1; else return; }
    if (least > 100) {
        held = 0, slip_at = ms, PLAY(SLIP, 130), say("again", 0);
        return;
    }
    if (best > at_point) {
        const float way = rx[from + best] - rx[from + at_point];
        if (way < -1.5f) facing = 1; else if (way > 1.5f) facing = 0;
        if (best / 16 != at_point / 16) foil_tone(SCALE[best / 16 % 8], 70, 26, TONE_SOFT);
        /* What gets the colour behind her. */
        touch_way(from + (at_point > 3 ? at_point - 3 : 0), from + best + 1);
        at_point = best, walked_far = ms, asleep_at = ms;
    }
    /* A small finger seldom stops right on the star: beside it will do. */
    if (at_point >= last - 8) {
        at_point = last;
        touch_way(from + (best > 3 ? best - 3 : 0), first[stroke + 1]);
        if (stroke + 1 == strokes) { finish(); return; }
        hop_x = rx[from + last], hop_y = ry[from + last], stroke++, at_point = 0, held = 0, facing = 0;
        /* A stroke that begins where the last one ended goes straight on. */
        if (hypotf(hop_x - rx[first[stroke]], hop_y - ry[first[stroke]]) > 12) hop_at = ms;
        PLAY(STROKE, 80), say(cheer(), 0);
        touch_way(first[stroke], first[stroke + 1]);
    }
    #undef FAR
}

/* ---- what the system calls */
static void open_ground(void)                                 /* every scene has a place of its own */
{
    static const char *const PLACE[][2] = {{"roadt", "roadw"}, {"meadowt", "meadoww"}, {"rivert", "riverw"}, {"staget", "stagew"}};
    ground = ground_of(PLACE, LEN(PLACE), scene == VILLAGE || (scene == PLAY && kind == CATCH) ? 0 : scene == DONE ? 3 : scene == PLAY && kind == POP_UP ? 2 : 1);
}
FOIL_OUT(start)
{
    foil_kept(&kept, sizeof kept);
    if (kept.magic != MAGIC) memset(&kept, 0, sizeof kept), kept.magic = MAGIC;
    if (kept.last < 0 || kept.last >= LETTERS) kept.last = 0;
    text_mid = foil_letters_open("mid"), text_word = foil_letters_open("word"), text_tile = foil_letters_open("tile"), text_huge = foil_letters_open("huge");
    buttons = foil_picture_open("button"), moni = foil_picture_open("moni"), monibig = foil_picture_open("monibig"), saba = foil_picture_open("saba"), fish = foil_picture_open("fish"), big_fish = foil_picture_open("bigfish"), cloth = foil_picture_open("cloth");
    arrange();
    ms = foil_ms();
    go_village(1);
}
FOIL_OUT(resized)
{
    const float share = first[stroke + 1] > first[stroke] + 1 ? (float) at_point / (float) (first[stroke + 1] - first[stroke] - 1) : 0;
    arrange(), open_ground();
    if (scene != VILLAGE) lay_road(), at_point = (int) (share * (float) (first[stroke + 1] - first[stroke] - 1)), hop_at = held = 0, moni_x = -999;
    if (scene == WALK) place_moni();
    if (scene == PLAY) begin_play(); /* its things lie elsewhere now */
    touch_all();
}
#ifdef PART
FOIL_OUT(again) { go_village(0); }
#endif
FOIL_OUT(leave) { foil_keep(&kept, sizeof kept); }

static void village_tick(void)
{
    if (tapped) {
        for (int i = 0; i < LETTERS; i++) {
            int x, y;
            tile_at(i, &x, &y);
            if (in(x - 5, y - 8, tile - 4, tile + 2)) { PLAY(POP, 70), go_letter(i); return; }
        }
        if (in(BIG_X, BIG_Y, 158, 276) || in(PAL_X, PAL_Y, SABA_W, SABA_H)) PLAY(POP, 70), go_letter(first_new());
    }
    static int frame, up;
    if (big_frame() != frame) frame = big_frame(), touch(BIG_X, BIG_Y, 174, 276), touch(PAL_X, PAL_Y, SABA_W, SABA_H);
    int x, y;
    const int now = big_frame() % 4 < 2 ? 7 : 0;
    tile_at(first_new(), &x, &y);
    if (now != up) up = now, touch(x - 5, y - 14, tile, tile + 14);
    remind("choose");
}
static void road_tick(void)
{
    if (tapped && in(home.x, home.y, BUTTON, 100)) { walked_at = 0, PLAY(POP, 70), go_village(0); return; }
    if (tapped && in(voice.x, voice.y, BUTTON, 100)) say(named('n', letter, ""), named('w', letter, "v"));
    else if (tapped && scene != DONE && in(card.x, card.y, CARD, CARD_H)) say(scene == PLAY && kind == RUB ? named('n', letter, "") : named('w', letter, "v"), 0);
    /* Cats at rest and the star change their picture together, three times a second, and not while a finger is
     * at work: a glass that is sent out for every little thing leaves no time for the rest. */
    if (ms / CALM != calm && !down && !cheer_at) {
        calm = ms / CALM;
        saba_frame = calm % 6;
        if (scene == PLAY && kind == FEED) touch(EATER_X, EATER_Y, SABA_W, SABA_H);
        else if (scene != DONE) touch(friend_.x, friend_.y, SABA_W, SABA_H);
        if (scene == WALK) {
            const int end = first[stroke + 1] - 1;
            touch((int) rx[end] - 26, (int) ry[end] - 26, 52, 52);
        }
    }
    if (cheer_at && scene != DONE) {
        /* Ten pictures a second for a moment, then she stands again. */
        const int f = 6 + (ms - cheer_at) / 100 % 12, on = ms - cheer_at < 1000;
        if (!on) cheer_at = 0;
        if (saba_frame != (on ? f : calm % 6)) {
            saba_frame = on ? f : calm % 6;
            if (scene == PLAY && kind == FEED) touch(EATER_X, EATER_Y, SABA_W, SABA_H); else touch(friend_.x, friend_.y, SABA_W, SABA_H);
        }
    }
    burst_tick();
    if (scene == WALK) {
        const int stroke_was = stroke, slipped = slip_at;
        walk();
        if (stroke != stroke_was || slip_at != slipped) asleep_at = ms;
        if (walked_at) {
            put_moni(moni_x, moni_y, F_CHEER + (ms - walked_at) / 100 % 12, moni_flip);
            if (ms - walked_at > 900 && !talking()) walked_at = 0, begin_play();
            return;
        }
        place_moni();
        remind("help");
    } else if (scene == PLAY) {
        if (kind == RUB) rub_tick();
        else if (kind == POP_UP) pop_tick();
        else if (kind == FEED) feed_tick();
        else catch_tick();
        static const char *const SAY[] = {"rub", "pop", "feed", "catch"};
        if (won_at && ms - won_at > 1100 && !talking()) finale();
        else if (!won_at) remind(SAY[kind]);
    } else {
        if (tapped && in(again.x, again.y, BUTTON, 100)) { PLAY(POP, 70), go_letter(letter); return; }
        if (tapped && in(next.x - 6, next.y - 12, BUTTON + 12, 118)) { PLAY(POP, 70), go_letter((letter + 1) % LETTERS); return; }
        const int step = (ms - scene_at) / 100;
        if (step != dance_step) {
            if (step % 3 == 0) touch(next.x, next.y - 10, BUTTON, 112);
            if (step % 4 == 0) touch(SHOWN_X, SHOWN_Y - 8, 226, 234);
            dance_step = step;
            /* While they dance she calls out now and then, and then lets it be. */
            if (step > 40 && step < 190 && step % 30 == 0 && !talking()) {
                int w, h;
                const int x = dance_x(1, &w, &h);
                say(joke(), 0), burst(x + w / 2, STAGE - h + 60);
            }
            for (int who = 0; who < 2; who++) {
                int w, h;
                const int x = dance_x(who, &w, &h);
                touch(x, STAGE - h, w, h);
            }
        }
    }
}
FOIL_OUT(update)
{
    begin_update();
    if (scene != VILLAGE) road_tick(); else if (!DOOR_TAPPED(home)) village_tick();
}
static void paint(void)
{
    foil_picture(ground, 0, 0, 0, 1, 0, -1);
    if (scene == VILLAGE) paint_village(); else paint_road();
}
FOIL_OUT(draw) { paint_parts(paint); }
#ifdef PILOT
#include "make/pilot.h"
#endif
