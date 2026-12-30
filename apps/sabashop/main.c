/* Saba's snack shop: five guests a day, and each wants a number of something.
 *
 * For the tablet alone, and for a child that cannot read yet: everything is said, nothing is lost, and what went
 * wrong is told and can be put right. Every guest brings another thing to do with the hand: drag, tap, pull and let go,
 * step from stone to stone, and write. After the fifth there is a present, and it stays on the shelf at home.
 *
 * Who is served stands at the counter, and the whole glass is the shop: walks in, waits, eats one after the other, walks out. */
#ifdef PILOT                                                  /* plays by itself: make/play_test.py */
#include "foil.h"
static int pilot_touch(void);
#define foil_touch pilot_touch
#endif
#include "../monisaba.h"

#define GUESTS 6
#define PRESENTS 12
#define A_DAY 5
enum { WOOD = RGB(196, 138, 84), WATER = RGB(150, 212, 244), STONE = RGB(214, 206, 196), GREEN = RGB(142, 211, 111), VIOLET = RGB(196, 155, 255) };

static struct { int magic, days, coins; unsigned char present[PRESENTS]; } kept;
#define MAGIC 0x53484f31
static int back, buttons, moni, monibig, saba, guests, foods, presents, boxes, bell, opener;
static int big_present, moni_dance, saba_dance;               /* open only at the end of a day */
static int counter, plates;                                  /* the shop from behind the counter */
static int text_mid, text_word, text_tile, text_huge;
enum { HOME, PLAY_, GIFT, DONE } scene;
static int scene_at;

/* ---- where things stand */
static struct { int x, y; } card, friend_, home, voice, next, basket, shelf, open_;
static int BX, BY, SIDE_;                                     /* the paper */
#define CARD 250
#define BUTTON 96
#define SABA_W 184
#define SABA_H 223
#define SHELF_STEP 92
#define FOOD 72
#define GUEST 170
/* The counter: its far edge, the middle of the guest, what is on it. */
static struct { int edge, gx, bubble_x, bubble_y, plate_x, plate_y, food_x, food_y, step, row, stars_x, stars_y; } shop;
#define BUBBLE_W 206
#define BUBBLE_H 226
static int at_counter(void);
static void place(void)                                       /* what stands elsewhere when the guest is at the counter */
{
    const int c = at_counter();
    friend_.x = c ? lies ? 236 : 0 : lies ? 836 : 400, friend_.y = c ? shop.edge - 176 : lies ? 368 : 796;
    basket.x = lies ? c ? 878 : 700 : 96, basket.y = lies ? c ? 10 : 40 : 24;
}
static void arrange(void)
{
    foil_slot_info(&glass, sizeof glass);
    W = glass.width, H = glass.height, lies = W > H;
    SIDE_ = lies ? 540 : 560, BX = lies ? 104 : 20, BY = lies ? 30 : 100;
    card.x = lies ? 672 : 30, card.y = lies ? 116 : 690;
    home.x = lies ? 4 : 488, home.y = lies ? 96 : 2;
    voice.x = lies ? 4 : 380, voice.y = lies ? 206 : 2;
    next.x = lies ? 750 : 452, next.y = lies ? 470 : 690;
    shelf.x = lies ? 440 : 30, shelf.y = lies ? 116 : 120;
    open_.x = lies ? 620 : 205, open_.y = lies ? 346 : 390;
    shop.edge = lies ? 400 : 520, shop.gx = lies ? 612 : 284;
    shop.bubble_x = lies ? 800 : 386, shop.bubble_y = lies ? 92 : 112;
    shop.plate_x = lies ? 468 : 24, shop.plate_y = lies ? 414 : 548;
    shop.food_x = lies ? 26 : 38, shop.food_y = lies ? 428 : 812, shop.step = lies ? 71 : 90, shop.row = lies ? 80 : 98;
    shop.stars_x = lies ? 512 : 140, shop.stars_y = lies ? 34 : 128;
    place();
}

/* ---- the lines */
#define CALLS 40
#define SABA_LINES 14
#define MONI_LINES 10
static int cheer_at, saba_frame, calm;
#define CALM 300                                              /* how long a picture of a cat at rest stays */
static const char *cheer(void)
{
    static struct deck calls = {.count = CALLS};
    cheer_at = ms;
    return named('h', draw_card(&calls), "");
}
static const char *joke(void)
{
    static struct deck lines = {.count = SABA_LINES + MONI_LINES};
    const int c = draw_card(&lines);
    cheer_at = ms;
    return c < SABA_LINES ? named('j', c, "") : named('k', c - SABA_LINES, "");
}

/* ---- a guest */
enum { SERVE, COUNT, THROW, STONES, WRITE, KINDS };
static const char *const SAY[] = {"serve", "count", "throw", "stones", "write"};
static int guest_no, who, kind, want, got, won_at;
#define THINGS 12
/* What lies on the paper: snacks, or stones. `mark`: SERVE in the basket; COUNT and STONES its number. */
static struct { int x, y, mark, at; } thing[THINGS];
static int things, taken, pressed_x, pressed_y, moved;
static int choice[3], choosing;                               /* COUNT: which number is it; 0 is one that was wrong */
static int moni_x, moni_y, moni_frame, moni_flip;

static void put_moni(int nx, int ny, int frame, int flip)
{
    if (nx == moni_x && ny == moni_y && frame == moni_frame && flip == moni_flip) return;
    if (moni_x > -500) touch(moni_x, moni_y, 92, 142);
    touch(nx, ny, 92, 142);
    moni_x = nx, moni_y = ny, moni_frame = frame, moni_flip = flip;
}
enum { F_WALK = 0, F_STAND = 10, F_CHEER = 16, F_OOPS = 28 };
static void won(void)
{
    if (won_at) return;
    won_at = ms, kept.coins++, PLAY(WON, 90), touch(basket.x - 6, basket.y - 6, 156, 74), touch(BX + SIDE_ / 2 - 130, BY + 6, 260, 46);
    touch(card.x - 5, card.y - 5, CARD + 10, CARD + 80);
    touch(shop.stars_x - 126, shop.stars_y - 28, 252, 62);
    if (kind == SERVE) burst(shop.gx, shop.edge - 280); else burst(card.x + CARD / 2, card.y + CARD / 2);
    say(named('t', who * 3 + foil_random() % 3, ""), guest_no % 2 ? joke() : 0), cheer_at = ms;
}

/* The guest at the counter. Its pictures: breathing 0-3, eyes shut 4, waving 5-7, mouth open 8-9, eating 10-13, joy 14-16, walking 17-20. */
enum { COMES, WAITS, GLAD, NO, EATS, JOY, GOES } act;
static int act_at, sheet, eaten, guest_x, guest_y, guest_frame = -1;
#define GUEST_W 300
#define GUEST_H 400
#define UNDER 60                                              /* so much of it is behind the counter */
#define WALK_MS 1000
#define BITE_MS (want > 5 ? 640 : 800)
static int at_counter(void) { return scene == PLAY_ && kind == SERVE; }
static void call_guest(int i) { foil_picture_close(sheet), sheet = i < 0 ? 0 : foil_picture_open(named('g', i, "")); }
static void acts(int a) { act = a, act_at = ms; }
#define MOUTH_AT (shop.edge - 152)
static void touch_bubble(void) { touch(shop.bubble_x - 40, shop.bubble_y - 6, BUBBLE_W + 46, BUBBLE_H + 16); }
static void touch_guest(void) { touch(guest_x, guest_y, GUEST_W, shop.edge - guest_y); }
static int bubble_on(void) { return !won_at && act != COMES && act != GOES; }
/* What the plate, the bell and a flying snack need. */
#define TRAY_X shop.plate_x
#define TRAY_Y shop.plate_y
#define TRAY_W 372
#define TRAY_H 172
#define BELL_X (lies ? 872 : 430)
#define BELL_Y (lies ? 446 : 572)
static int in_tray(void) { int n = 0; for (int i = 0; i < things; i++) n += thing[i].mark != 0; return n; }
static void lay(int i, int into)                              /* a snack to its place, or to the first free one on the plate */
{
    if (i != taken) touch(thing[i].x, thing[i].y, FOOD, FOOD);
    int at = 0;
    if (into) for (int again = 1; again;) {
        again = 0, at++;
        for (int j = 0; j < things; j++) if (j != i && thing[j].mark == at) again = 1;
    }
    thing[i].mark = at;
    /* Four in front, four behind them, and the rest between, as on a real plate. */
    static const short ON[12][2] = {{46, 62}, {112, 66}, {178, 66}, {244, 62}, {78, 14}, {144, 12}, {210, 14}, {14, 34}, {278, 34}, {112, 90}, {178, 90}, {144, 40}};
    if (into) at--, thing[i].x = TRAY_X + ON[at][0], thing[i].y = TRAY_Y + ON[at][1];
    else thing[i].x = shop.food_x + i % 6 * shop.step, thing[i].y = shop.food_y + i / 6 * shop.row;
    touch(thing[i].x, thing[i].y, FOOD, FOOD);
}
static int bite_x, bite_y;                                    /* the snack on its way to the mouth */
static void guest_tick(void)
{
    const int t = ms - act_at, beat = ms / 130;
    int x = 0, y = 0, f;
    if (act == COMES || act == GOES) {
        /* In from the right and out to the right, step by step. */
        float k = fminf((float) t / WALK_MS, 1);
        k = act == COMES ? (1 - k) * (1 - k) : k * k;
        x = (int) (k * (float) (W - shop.gx + GUEST_W / 2)), y = -abs((int) (sinf((float) t * .0126f) * 16)), f = 17 + t / 110 % 4;
        if (act == COMES && t >= WALK_MS) acts(WAITS), touch_bubble(), PLAY(POP, 60);
    } else if (act == WAITS) {
        static const unsigned char REST[] = {0, 1, 2, 3, 2, 1};
        static const unsigned char HAND[] = {5, 6, 7, 6};
        if (taken >= 0 && moved) f = 8 + beat % 2;
        else if (t < 1300) f = HAND[beat % 4];
        else f = beat % 24 == 0 ? 4 : REST[beat / 2 % 6];
    } else if (act == GLAD) {
        y = -(int) (sinf((float) t * .0105f) * 26), f = t < 60 ? 14 : 15;
        if (t > 300) acts(WAITS), act_at -= 1300, y = 0;
    } else if (act == NO) {
        x = (int) (sinf((float) t * .025f) * 14), f = 4;
        if (t > 760) acts(WAITS), act_at -= 1300, x = 0;
    } else if (act == EATS) {
        const int into = t % BITE_MS;
        f = into < 300 ? 8 + into / 150 : 10 + into / 90 % 4;
        if (t / BITE_MS >= want) acts(JOY), won(), touch_bubble(), y = 0, f = 14;
        else {
            int one = 0;
            while (one < things && thing[one].mark != t / BITE_MS + 1) one++;
            if (eaten < t / BITE_MS + 1) eaten++, say(named('c', eaten, ""), 0), speech.wait = ms, touch(thing[one].x, thing[one].y, FOOD, FOOD);
            touch(bite_x, bite_y, FOOD, FOOD);
            const float k = (float) into / 300;
            if (k < 1) {
                bite_x = (int) ((float) thing[one].x + (float) (shop.gx - FOOD / 2 - thing[one].x) * k);
                bite_y = (int) ((float) thing[one].y + (float) (MOUTH_AT - FOOD / 2 - thing[one].y) * k - sinf(k * 3.14f) * 60);
                touch(bite_x, bite_y, FOOD, FOOD);
            } else if (bite_x > -500) bite_x = -999, foil_tone(240, 70, 34, TONE_NOISE);
        }
    } else y = -abs((int) (sinf((float) t * .0078f) * 34)), f = y > -6 ? 14 : 15 + beat % 2;
    x += shop.gx - GUEST_W / 2, y += shop.edge + UNDER - GUEST_H;
    if (x == guest_x && y == guest_y && f == guest_frame) return;
    touch_guest(), guest_x = x, guest_y = y, guest_frame = f, touch_guest();
}
static void serve_tick(void)
{
    guest_tick();
    if (won_at || act >= EATS) return;
    if (tapped && act != COMES) {
        if (in(BELL_X - 12, BELL_Y - 12, 156, 148)) {
            const int n = in_tray();
            foil_tone(1568, 500, 50, TONE_SOFT);
            /* Eaten in the order they were put there; what was taken away again leaves no gap. */
            if (n == want) for (int m = 1, next = 1; m <= THINGS; m++) for (int i = 0; i < things; i++) if (thing[i].mark == m) { thing[i].mark = next++; break; }
            if (n == want) acts(EATS), eaten = 0, bite_x = -999, touch_bubble(); else acts(NO), say(n < want ? "less" : "more", 0);
            return;
        }
        for (int i = things - 1; i >= 0; i--) if (in(thing[i].x - 2, thing[i].y - 6, FOOD + 4, FOOD + 12)) {
            taken = i, moved = 0, pressed_x = fx, pressed_y = fy, foil_tone(700, 60, 24, TONE_SOFT);
            break;
        }
    }
    if (taken < 0) return;
    if (down) {
        if (abs(fx - pressed_x) > 16 || abs(fy - pressed_y) > 16) moved = 1;
        const int x = fx - FOOD / 2, y = fy - FOOD / 2;
        if (!moved || (x == thing[taken].x && y == thing[taken].y)) return;
        touch(thing[taken].x, thing[taken].y, FOOD, FOOD), thing[taken].x = x, thing[taken].y = y, touch(x, y, FOOD, FOOD);
        asleep_at = ms;
        return;
    }
    /* A snack that was only tapped goes to the other side by itself; held out to the guest it goes on the plate too. */
    const int was = thing[taken].mark != 0, i = taken, cx = thing[i].x + FOOD / 2, cy = thing[i].y + FOOD / 2;
    const int over = (cx > TRAY_X - 24 && cx < TRAY_X + TRAY_W + 24 && cy > TRAY_Y - 30 && cy < TRAY_Y + TRAY_H + 24) || (cy < shop.edge && abs(cx - shop.gx) < 150);
    touch(thing[i].x, thing[i].y, FOOD, FOOD), lay(i, moved ? over : !was), taken = -1;
    const int n = in_tray();
    if ((thing[i].mark != 0) != was) { PLAY(POP, 60); if (!was) acts(GLAD); if (n) say(named('c', n, ""), 0); }
}
static const char *const WORD[] = {"하나", "둘", "셋", "넷", "다섯", "여섯", "일곱", "여덟", "아홉", "열"};
static void paint_serve(void)
{
    /* The guest and Saba only down to the edge of the counter. */
    const int above = hole_y + hole_h > shop.edge ? shop.edge - hole_y : hole_h;
    if (above > 0) {
        foil_clip(hole_x, hole_y, hole_w, above);
        show(saba, saba_frame, friend_.x, friend_.y, 0);
        show(sheet, guest_frame < 0 ? 0 : guest_frame, guest_x, guest_y, 0);
        foil_clip(hole_x, hole_y, hole_w, hole_h);
    }
    show(plates, 0, TRAY_X, TRAY_Y, 0);
    show(bell, 0, BELL_X, BELL_Y, 0);
    /* Those farther away first. */
    for (int far = 1; far >= 0; far--) for (int i = 0; i < things; i++) {
        const int m = thing[i].mark, behind = m && thing[i].y < TRAY_Y + 50;
        if (i != taken && behind == far && !(act >= EATS && m && m <= eaten)) show(foods, who, thing[i].x, thing[i].y, 0);
    }
    const int bx = shop.bubble_x, by = shop.bubble_y;
    if (bubble_on() && seen(bx - 40, by - 6, BUBBLE_W + 46, BUBBLE_H + 16)) {
        foil_triangle(bx - 34, by + 150, bx + 14, by + 96, bx + 14, by + 140, INK);
        plate(bx, by, BUBBLE_W, BUBBLE_H, 40, WHITE);
        foil_triangle(bx - 22, by + 143, bx + 8, by + 106, bx + 8, by + 134, WHITE);
        digits(text_huge, want, bx + (want > 9 ? 62 : 58), by + 32, WALKED);
        show(foods, who, bx + 114, by + 44, 0);
        words(text_word, WORD[want - 1], bx + BUBBLE_W / 2, by + 146, INK);
    }
    if (act == EATS) show(foods, who, bite_x, bite_y, 0);
    if (taken >= 0) show(foods, who, thing[taken].x, thing[taken].y, 0);
}

/* COUNT: every snack gets its number, then the number of all of them is found among three */
#define CHOICE_W 130
#define CHOICE_X(i) (BX + SIDE_ / 2 - 215 + (i) * 150)
#define CHOICE_Y (BY + SIDE_ - 128)
static void count_tick(void)
{
    if (!tapped || won_at) return;
    if (!choosing) {
        for (int i = 0; i < things; i++) if (!thing[i].mark && in(thing[i].x - 14, thing[i].y - 14, FOOD + 28, FOOD + 28)) {
            thing[i].mark = ++got, touch(thing[i].x - 4, thing[i].y - 14, FOOD + 26, FOOD + 18), PLAY(POP, 60);
            if (got == want) choosing = 1, touch(BX + 20, CHOICE_Y - 10, SIDE_ - 40, 126);
            say(named('c', got, ""), choosing ? "howmany" : 0);
            return;
        }
        return;
    }
    for (int i = 0; i < 3; i++) if (choice[i] && in(CHOICE_X(i), CHOICE_Y - 8, CHOICE_W, 120)) {
        if (choice[i] == want) { won(); return; }
        PLAY(SLIP, 90), say(named('c', choice[i], ""), "howmany"), choice[i] = 0, touch(CHOICE_X(i) - 6, CHOICE_Y - 6, CHOICE_W + 12, 122);
    }
}
static void paint_count(void)
{
    static const int TINT[] = {PINK, YELLOW, BLUE};
    for (int i = 0; i < things; i++) {
        show(foods, who, thing[i].x, thing[i].y, 0);
        if (!thing[i].mark) continue;
        const int x = thing[i].x + FOOD - 6, y = thing[i].y + 8;
        dot((float) x, (float) y, 22, INK), dot((float) x, (float) y, 18, WHITE);
        digits(text_mid, thing[i].mark, x, y - foil_letters_height(text_mid) / 2, INK);
    }
    if (choosing) for (int i = 0; i < 3; i++) if (choice[i] && (!won_at || choice[i] == want)) {
        plate(CHOICE_X(i), CHOICE_Y, CHOICE_W, 100, 28, TINT[i]);
        digits(text_huge, choice[i], CHOICE_X(i) + CHOICE_W / 2, CHOICE_Y + 50 - foil_letters_height(text_huge) / 2, INK);
    }
}

/* THROW: pulled back and let go, it flies the way the dots show */
#define SLING_X (BX + 165)
#define SLING_Y (BY + SIDE_ - 185)
#define MOUTH_X (BX + SIDE_ - GUEST - 16)
static int mouth_y, flies, misses;
static float fly_x, fly_y, fly_vx, fly_vy;
#define PULL 0.21f
#define FALLS 0.9f
static void sling(int x, int y)                               /* where the snack is held, and how it would start */
{
    float dx = (float) (x - SLING_X), dy = (float) (y - SLING_Y);
    const float l = hypotf(dx, dy);
    if (l > 130) dx *= 130 / l, dy *= 130 / l;
    fly_x = (float) SLING_X + dx, fly_y = (float) SLING_Y + dy, fly_vx = -dx * PULL, fly_vy = -dy * PULL;
}
static void fly_step(float *x, float *y, float *vy) { *x += fly_vx, *y += *vy, *vy += FALLS; }
/* The snack and its dots, or the snack in the air. */
static int aim_x0, aim_y0, aim_x1, aim_y1;
static void touch_aim(void)
{
    float x = fly_x, y = fly_y, vy = fly_vy, x0 = fminf(x, (float) SLING_X), y0 = fminf(y, (float) SLING_Y), x1 = fmaxf(x, (float) SLING_X), y1 = fmaxf(y, (float) SLING_Y);
    if (aim_x1) touch(aim_x0, aim_y0, aim_x1 - aim_x0, aim_y1 - aim_y0);
    if (taken >= 0) for (int i = 0; i < 24; i++) fly_step(&x, &y, &vy), x0 = fminf(x0, x), y0 = fminf(y0, y), x1 = fmaxf(x1, x), y1 = fmaxf(y1, y);
    aim_x0 = (int) x0 - 40, aim_y0 = (int) y0 - 40, aim_x1 = (int) x1 + 40, aim_y1 = (int) y1 + 40;
    /* Never past the paper. */
    if (aim_x0 < BX) aim_x0 = BX;
    if (aim_y0 < BY) aim_y0 = BY;
    if (aim_x1 > BX + SIDE_) aim_x1 = BX + SIDE_;
    if (aim_y1 > BY + SIDE_) aim_y1 = BY + SIDE_;
    if (aim_x1 <= aim_x0 || aim_y1 <= aim_y0) aim_x0 = aim_y0 = aim_x1 = aim_y1 = 0;
    else touch(aim_x0, aim_y0, aim_x1 - aim_x0, aim_y1 - aim_y0);
}
static void reload(void)
{
    static const int HIGH[] = {190, 110, 260, 150, 225};
    touch(MOUTH_X - 4, mouth_y - 4, GUEST + 8, GUEST + 30), mouth_y = BY + HIGH[got % 5], touch(MOUTH_X - 4, mouth_y - 4, GUEST + 8, GUEST + 30);
    flies = 0, taken = -1, sling(SLING_X, SLING_Y), touch_aim();
}
static int hits(float x, float y) { return hypotf(x - (float) (MOUTH_X + GUEST / 2), y - (float) (mouth_y + GUEST / 2)) < 92; }
static void throw_tick(void)
{
    if (won_at) return;
    if (flies) {
        fly_step(&fly_x, &fly_y, &fly_vy), touch_aim(), asleep_at = ms;
        if (hits(fly_x, fly_y)) {
            got++, burst(MOUTH_X + GUEST / 2, mouth_y + GUEST / 2);
            if (got == want) { flies = 0, sling(SLING_X, SLING_Y), touch_aim(), won(); return; }
            PLAY(STROKE, 70), say(named('c', got, ""), got % 2 ? 0 : cheer()), reload();
        } else if (fly_x > (float) (BX + SIDE_ - 40) || fly_y > (float) (BY + SIDE_ - 40)) {
            PLAY(SLIP, 100), misses++, reload();
            if (misses % 2) say("miss", 0);
        }
        return;
    }
    if (tapped && in(SLING_X - 95, SLING_Y - 95, 190, 190)) taken = 0, foil_tone(500, 60, 24, TONE_SOFT);
    if (taken < 0) return;
    if (down) {
        const float x = fly_x, y = fly_y;
        sling(fx, fy), asleep_at = ms;
        if (fabsf(x - fly_x) > 1 || fabsf(y - fly_y) > 1) touch_aim();
        return;
    }
    taken = -1;
    if (hypotf(fly_vx, fly_vy) < 6 || fly_vx < 1) sling(SLING_X, SLING_Y); else flies = 1, foil_tone(300, 160, 30, TONE_NOISE);
    touch_aim();
}
static void band(int x0, int y0, int x1, int y1)              /* the rubber, only inside what is drawn now */
{
    foil_line(x0, y0, x1, y1, 9, INK);
}
static void paint_throw(void)
{
    show(guests, who, MOUTH_X, mouth_y, 0);
    foil_box(MOUTH_X + 10, mouth_y + GUEST + 2, GUEST - 20, 14, 7, WOOD, 255);
    if (seen(SLING_X - 50, SLING_Y - 20, 100, 200)) {
        foil_line(SLING_X, SLING_Y + 60, SLING_X, SLING_Y + 160, 26, INK), foil_line(SLING_X, SLING_Y + 60, SLING_X - 38, SLING_Y, 22, INK), foil_line(SLING_X, SLING_Y + 60, SLING_X + 38, SLING_Y, 22, INK);
        foil_line(SLING_X, SLING_Y + 60, SLING_X, SLING_Y + 156, 16, WOOD), foil_line(SLING_X, SLING_Y + 60, SLING_X - 38, SLING_Y, 12, WOOD), foil_line(SLING_X, SLING_Y + 60, SLING_X + 38, SLING_Y, 12, WOOD);
    }
    if (won_at) return;
    if (!flies) band(SLING_X - 38, SLING_Y, (int) fly_x, (int) fly_y), band(SLING_X + 38, SLING_Y, (int) fly_x, (int) fly_y);
    if (taken >= 0) {
        float x = fly_x, y = fly_y, vy = fly_vy;
        for (int i = 0; i < 24; i++) { fly_step(&x, &y, &vy); if (i % 3 == 2 && x < (float) (BX + SIDE_ - 20) && y > (float) (BY + 20)) dot(x, y, 7, WALKED); }
    }
    if (fly_y > (float) (BY + 40)) show(foods, who, (int) fly_x - FOOD / 2, (int) fly_y - FOOD / 2, 0);
}

/* STONES: over the water from one to the last */
#define STONE_R 46
static int on_stone, hop_at, hop_from;                        /* thing 0 is the bank */
static void stand(int i, float share, int frame)
{
    const float x = (float) thing[hop_from].x + (float) (thing[i].x - thing[hop_from].x) * share, y = (float) thing[hop_from].y + (float) (thing[i].y - thing[hop_from].y) * share - sinf(share * 3.1416f) * 50;
    put_moni((int) x - 46, (int) y - 124, frame, thing[i].x < thing[hop_from].x);
}
#define STONE_TOUCH(i) touch(thing[i].x - 58, thing[i].y - 58, 116, 122)
static void stones_tick(void)
{
    if (hop_at) {
        const float t = (float) (ms - hop_at) / 400;
        if (t < 1) { stand(on_stone, t, F_CHEER + 3); return; }
        hop_at = 0, hop_from = on_stone, stand(on_stone, 0, F_STAND), STONE_TOUCH(on_stone), foil_tone(SCALE[(got - 1) % 8], 120, 40, TONE_SOFT);
        if (got == want) { won(); return; }
        say(named('s', got, ""), 0);
    }
    stand(on_stone, 0, won_at ? F_CHEER + ms / 100 % 12 : F_STAND + ms / CALM % 6);
    for (int i = 1; i < things; i++) if (thing[i].at && ms - thing[i].at > 350) thing[i].at = 0, STONE_TOUCH(i);
    if (!tapped || won_at) return;
    for (int i = 1; i < things; i++) if (thing[i].mark > got && in(thing[i].x - 62, thing[i].y - 62, 124, 124)) {
        if (thing[i].mark == got + 1) got++, hop_from = on_stone, on_stone = i, hop_at = ms, asleep_at = ms;
        else thing[i].at = ms, STONE_TOUCH(i), PLAY(SLIP, 90), say(named('s', thing[i].mark, ""), 0);
        return;
    }
}
static void paint_stones(void)
{
    foil_box(BX + 14, BY + 54, SIDE_ - 28, SIDE_ - 68, 26, WATER, 255);
    for (int i = 0; i < 9; i++) {
        const int x = BX + 40 + i * 173 % (SIDE_ - 120), y = BY + 76 + i * 53;
        if (seen(x, y, 44, 6)) foil_box(x, y, 44, 6, 3, WHITE, 255);
    }
    for (int i = 0; i < things; i++) {
        const int r = thing[i].at ? STONE_R - 12 : STONE_R;
        if (!seen(thing[i].x - 58, thing[i].y - 58, 116, 122)) continue;
        dot((float) thing[i].x, (float) thing[i].y + 6, r + 5, INK);
        dot((float) thing[i].x, (float) thing[i].y, r, !i ? GREEN : thing[i].mark <= got ? YELLOW : STONE);
        if (i) digits(text_tile, thing[i].mark, thing[i].x, thing[i].y - foil_letters_height(text_tile) / 2, INK);
    }
    show(moni, moni_frame, moni_x, moni_y, moni_flip);
}

/* WRITE: the number is a road, as in the letter road */
#define STEP 4.0f
#define POINTS 700
#define ROAD_R 33
static float rx[POINTS], ry[POINTS];
static int first[4], strokes, stroke, at_point, held, facing, slip_at, walked_far;
static float hop_x, hop_y;
static void point(float x, float y)                           /* 0..100, a step or more from the last */
{
    const float k = (float) SIDE_ * .0078f;
    const int n = first[strokes];
    x = (float) BX + (float) SIDE_ * .11f + x * k, y = (float) BY + (float) SIDE_ * .17f + y * k;
    if (n < POINTS && (n == first[strokes - 1] || hypotf(x - rx[n - 1], y - ry[n - 1]) >= STEP - .1f)) rx[n] = x, ry[n] = y, first[strokes]++;
}
static void begin_stroke(void) { strokes++, first[strokes] = first[strokes - 1]; }
static void line_to(float x0, float y0, float x1, float y1) { for (int i = 0; i <= 100; i++) point(x0 + (x1 - x0) * (float) i / 100, y0 + (y1 - y0) * (float) i / 100); }
/* 0 is right, 90 below, 180 left, 270 above. */
static void bow(float x, float y, float w, float h, float from, float to)
{
    for (int i = 0; i <= 200; i++) { const float a = (from + (to - from) * (float) i / 200) * .0174533f; point(x + cosf(a) * w, y + sinf(a) * h); }
}
static void lay_number(int n)
{
    strokes = first[0] = 0, begin_stroke();
    if (n == 1) line_to(50, 10, 50, 92);
    else if (n == 2) bow(50, 34, 26, 23, 190, 395), line_to(71, 47, 20, 90), line_to(20, 90, 80, 90);
    else if (n == 3) bow(48, 31, 25, 20, 200, 450), bow(48, 71, 29, 21, 270, 520);
    else if (n == 4) line_to(58, 10, 16, 64), line_to(16, 64, 86, 64), begin_stroke(), line_to(64, 38, 64, 94);
    else if (n == 5) line_to(30, 12, 27, 48), bow(48, 65, 28, 25, 221, 510), begin_stroke(), line_to(30, 12, 76, 12);
    else if (n == 6) bow(68, 66, 44, 56, 270, 180), bow(50, 67, 26, 24, 180, -180);
    else if (n == 7) line_to(20, 14, 80, 14), line_to(80, 14, 44, 92);
    else if (n == 8) bow(50, 30, 22, 20, 270, 90), bow(50, 71, 27, 21, 270, 630), bow(50, 30, 22, 20, 90, -90);
    else if (n == 9) bow(48, 34, 26, 23, 0, -360), line_to(74, 34, 68, 92);
    else line_to(16, 12, 16, 92), begin_stroke(), bow(68, 52, 23, 40, 270, -90);
}
static void place_moni(void)
{
    const int here = first[stroke] + at_point;
    float x = rx[here], y = ry[here];
    int frame = won_at ? F_CHEER + ms / 100 % 12 : F_STAND + ms / CALM % 6;
    if (hop_at) {
        const float t = (float) (ms - hop_at) / 420;
        if (t >= 1) hop_at = 0;
        else x = hop_x + (x - hop_x) * t, y = hop_y + (y - hop_y) * t - sinf(t * 3.1416f) * 54, frame = F_CHEER + 3;
    } else if (slip_at && ms - slip_at < 700) frame = F_OOPS;
    else if (held && ms - walked_far < 200) frame = F_WALK + at_point / 5 % 10;
    put_moni((int) lroundf(x) - 46, (int) lroundf(y) - 134, frame, facing);
}
static void write_tick(void)
{
    #define FAR(i) hypotf((float) fx - rx[from + (i)], (float) fy - ry[from + (i)])
    const int from = first[stroke], last = first[stroke + 1] - 1 - from;
    if (won_at || !down || hop_at) held = 0;
    else if (held || FAR(at_point) < 75 || (tapped && in(moni_x - 16, moni_y - 10, 124, 182))) {
        if (!held) held = FAR(at_point) < 75 ? 1 : 2, slip_at = 0;
        int best = at_point;
        float least = FAR(at_point);
        for (int i = at_point + 1; i <= last && i <= at_point + 24; i++) if (FAR(i) < least) least = FAR(i), best = i;
        if (held == 2 && least < 60) held = 1;                /* taken by the hat she waits for the road */
        if (held == 1 && least > 100) held = 0, slip_at = ms, PLAY(SLIP, 130), say("again", 0);
        else if (held == 1 && best > at_point) {
            const float way = rx[from + best] - rx[from + at_point];
            if (way < -1.5f) facing = 1; else if (way > 1.5f) facing = 0;
            if (best / 16 != at_point / 16) foil_tone(SCALE[best / 16 % 8], 70, 26, TONE_SOFT);
            const int a = from + (at_point > 3 ? at_point - 3 : 0), b = from + best;
            float x0 = rx[a], x1 = rx[a], y0 = ry[a], y1 = ry[a];
            for (int i = a; i <= b; i++) x0 = fminf(x0, rx[i]), x1 = fmaxf(x1, rx[i]), y0 = fminf(y0, ry[i]), y1 = fmaxf(y1, ry[i]);
            touch((int) x0 - ROAD_R, (int) y0 - ROAD_R, (int) (x1 - x0) + ROAD_R * 2 + 2, (int) (y1 - y0) + ROAD_R * 2 + 2);
            at_point = best, walked_far = ms, asleep_at = ms;
            if (at_point >= last - 8) {
                at_point = last, held = 0;
                if (stroke + 1 == strokes) won();
                else {
                    hop_x = rx[from + last], hop_y = ry[from + last], stroke++, at_point = 0, facing = 0, hop_at = ms;
                    PLAY(STROKE, 80), say(cheer(), 0);
                }
                touch(BX, BY, SIDE_, SIDE_);
            }
        }
    }
    #undef FAR
    place_moni();
}
static void trail(int from, int to, int r, int color)
{
    for (int i = from; i < to; i += 2) dot(rx[i], ry[i], r, color);
    if (to > from) dot(rx[to - 1], ry[to - 1], r, color);
}
static void paint_write(void)
{
    const int all = first[strokes], done = first[stroke] + at_point + 1, end = first[stroke + 1] - 1, r = calm % 2 ? 15 : 19;
    trail(0, all, ROAD_R + 5, ROAD_RIM), trail(0, all, ROAD_R, ROAD);
    for (int i = done + 10; i < end - 5; i += 9) dot(rx[i], ry[i], 5, WHITE);
    trail(0, done, ROAD_R - 6, WALKED);
    if (!won_at) star((int) rx[end], (int) ry[end], r + 5, INK), star((int) rx[end], (int) ry[end], r, YELLOW);
    show(moni, moni_frame, moni_x, moni_y, moni_flip);
}

/* ---- a guest comes in */
static void enter(int to) { scene = to, place(), scene_at = ms, burst_at = cheer_at = 0, touch_all(); }
static void begin_play(void)
{
    unsigned char cell[12];
    shuffle(cell, 12);
    got = won_at = choosing = things = hop_at = 0, taken = -1, moni_x = -999, moni_frame = -1;
    memset(thing, 0, sizeof thing);
    if (kind == SERVE) {
        things = want + 3 > THINGS ? THINGS : want + 3;
        for (int i = 0; i < things; i++) lay(i, 0);
        acts(COMES), guest_x = W, guest_y = shop.edge + UNDER - GUEST_H, guest_frame = 17;
    } else if (kind == COUNT) {
        things = want;
        for (int i = 0; i < things; i++) thing[i].x = BX + 26 + cell[i] % 4 * (SIDE_ - 40) / 4 + foil_random() % 24, thing[i].y = BY + 66 + cell[i] / 4 * 112 + foil_random() % 22;
        /* The right one and two beside it. */
        const int at = foil_random() % 3, low = want - at < 1 ? 1 : want - at > 8 ? 8 : want - at;
        for (int i = 0; i < 3; i++) choice[i] = low + i;
    } else if (kind == THROW) misses = 0, aim_x0 = aim_x1 = 0, mouth_y = BY, reload();
    else if (kind == STONES) {
        things = want + 1, on_stone = hop_from = 0;
        for (int i = 0, c = 0; i < things; i++) {
            int at = 8;                                       /* the bank is at the lower left */
            if (i) { if (cell[c] == 8) c++; at = cell[c++]; }
            thing[i].x = BX + SIDE_ / 2 - 201 + at % 4 * 134, thing[i].y = BY + 140 + at / 4 * 168, thing[i].mark = i;
        }
        stand(0, 0, F_STAND);
    } else lay_number(want), stroke = at_point = held = facing = slip_at = 0, place_moni();
    touch_all();
}
static void ask(void)
{
    const char *const order = named('o', who * 10 + want - 1, "");
    if (kind == SERVE || kind == THROW) say(order, SAY[kind]);
    else say(kind == WRITE ? named('s', want, "") : SAY[kind], kind == WRITE ? SAY[kind] : 0);
}
static unsigned char kinds[KINDS], line_up[GUESTS];
static void next_guest(void)
{
    /* Three at first; a shop that has been open for some days counts to ten. */
    static int before;
    const int most = kept.days < 1 ? 3 : kept.days < 3 ? 5 : kept.days < 5 ? 7 : 10;
    who = line_up[guest_no], kind = kinds[guest_no];
    const int low = kind == STONES ? 3 : kind == WRITE || (kind == SERVE && kept.days < 1) ? 1 : 2, high = kind == THROW && most > 5 ? 5 : most;
    do want = low + foil_random() % (high - low + 1); while (want == before && high > low);
    before = want;
    call_guest(kind == SERVE ? who : -1), enter(PLAY_), begin_play(), ask();
}
static void begin_day(void)
{
    foil_picture_close(big_present), foil_picture_close(moni_dance), foil_picture_close(saba_dance), big_present = moni_dance = saba_dance = 0;
    shuffle(kinds, KINDS), shuffle(line_up, GUESTS);
    /* The first day begins with what is easiest to understand. */
    if (!kept.days) for (int i = 1; i < KINDS; i++) if (kinds[i] == SERVE) kinds[i] = kinds[0], kinds[0] = SERVE;
    guest_no = 0, next_guest();
}
static void go_home(int greet)
{
    foil_picture_close(big_present), foil_picture_close(moni_dance), foil_picture_close(saba_dance), big_present = moni_dance = saba_dance = 0;
    call_guest(-1), enter(HOME);
    if (greet) say("hello", "open"); else say("open", 0);
}

/* ---- the present, and the dance */
#define DANCES 4
#define DANCE_STEPS 15
#define BOX_X(i) (BX + SIDE_ / 2 - 75 + ((i) - 1) * 168)
#define BOX_Y (BY + SIDE_ / 2 - 90)
static int dance_step;
static void go_gift(void)
{
    static char m[] = "md0", s[] = "sd0";
    m[2] = (char) ('0' + kept.days % DANCES), s[2] = (char) ('0' + (kept.days + kept.days / DANCES) % DANCES);
    moni_dance = foil_picture_open(m), saba_dance = foil_picture_open(s);
    call_guest(-1), enter(GIFT), say("gift", 0);
}
static void unpack(void)
{
    /* One that is not on the shelf yet, as long as there is any. */
    int left = 0, which = foil_random() % PRESENTS;
    for (int i = 0; i < PRESENTS; i++) left += !kept.present[i];
    if (left) while (kept.present[which]) which = (which + 1) % PRESENTS;
    if (kept.present[which] < 200) kept.present[which]++;
    kept.days++, foil_keep(&kept, sizeof kept);
    big_present = foil_picture_open(named('z', which, ""));
    enter(DONE), dance_step = 0, PLAY(WON, 90), burst(BX + SIDE_ / 2, BY + 140), say("got", joke());
}
static int dance_x(int cat, int *w, int *h)
{
    const int size = foil_picture_size(cat ? saba_dance : moni_dance);
    *w = size & 0xffff, *h = size >> 16;
    return BX + SIDE_ / 4 + (cat ? SIDE_ / 2 : 0) - *w / 2;
}
static int have(void) { int n = 0; for (int i = 0; i < PRESENTS; i++) n += kept.present[i] > 0; return n; }

/* ---- the pictures of the scenes */
static int big_frame(void) { return (ms - scene_at) / 133 % 14; }
#define BIG_X (lies ? 20 : 60)
#define BIG_Y (lies ? 300 : 690)
#define PAL_X (lies ? 188 : 330)
#define PAL_Y (lies ? 360 : 750)
#define SHELF_X(i) (shelf.x + (i) % 6 * SHELF_STEP)
#define SHELF_Y(i) (shelf.y + (i) / 6 * (SHELF_STEP + 10))
static void paint_coins(void)
{
    plate(basket.x, basket.y, 138, 54, 27, WHITE);
    dot((float) basket.x + 32, (float) basket.y + 27, 20, INK), dot((float) basket.x + 32, (float) basket.y + 27, 16, YELLOW), dot((float) basket.x + 32, (float) basket.y + 27, 8, WALKED);
    digits(text_mid, kept.coins, basket.x + 88, basket.y + (54 - foil_letters_height(text_mid)) / 2, INK);
}
static void paint_home(void)
{
    static const int TINT[] = {PINK, YELLOW, BLUE, GREEN, VIOLET};
    for (int i = 0; i < PRESENTS; i++) {
        const int x = SHELF_X(i), y = SHELF_Y(i);
        plate(x, y, 78, 78, 20, kept.present[i] ? TINT[i % 5] : PAPER);
        if (kept.present[i]) show(presents, i, x + 4, y + 4, 0);
        else words(text_tile, "?", x + 39, y + 39 - foil_letters_height(text_tile) / 2, ROAD_RIM);
    }
    show(opener, 0, open_.x, open_.y - (big_frame() % 4 < 2 ? 8 : 0), 0);
    show(monibig, big_frame(), BIG_X, BIG_Y, 0);
    show(saba, 18 + (big_frame() + 5) % 14, PAL_X, PAL_Y, 0);
    paint_coins();
}
static void paint_card(void)
{
    if (!seen(card.x - 5, card.y - 5, CARD + 10, CARD + 80)) return;
    plate(card.x, card.y, CARD, CARD, 36, WHITE);
    if (scene != PLAY_) {
        show(boxes, 1, card.x + 12, card.y + 76, 0), digits(text_huge, have(), card.x + 192, card.y + 24, WALKED);
        return;
    }
    if (kind != THROW) show(guests, who, card.x + 6, card.y + 72, 0);
    const int secret = kind == COUNT && !won_at, x = card.x + (kind == THROW ? CARD / 2 : 192);
    if (secret) words(text_huge, "?", x, card.y + 14, WALKED); else digits(text_huge, want, x, card.y + (kind == THROW ? 50 : 14), WALKED);
    if (kind <= THROW) show(foods, who, kind == THROW ? card.x + 89 : card.x + 172, card.y + (kind == THROW ? 150 : 158), 0);
    if (!secret) words(text_word, WORD[want - 1], card.x + (lies ? 84 : CARD / 2), card.y + CARD + 14, INK);
}
static void paint_stars(int x, int y)                         /* one for every guest of the day */
{
    const int served = scene != PLAY_ ? A_DAY : guest_no + (won_at != 0);
    for (int i = 0; i < A_DAY; i++) star(x + (i - 2) * 48, y, 18, INK), star(x + (i - 2) * 48, y, 14, i < served ? YELLOW : WHITE);
}
static void paint_board(void)
{
    plate(BX, BY, SIDE_, SIDE_, 36, PAPER);
    if (seen(BX, BY, SIDE_, SIDE_)) {
        if (scene == PLAY_) {
            if (kind == COUNT) paint_count();
            else if (kind == THROW) paint_throw();
            else if (kind == STONES) paint_stones();
            else paint_write();
        } else if (scene == GIFT) for (int i = 0; i < 3; i++) show(boxes, i, BOX_X(i), BOX_Y - (calm % 3 == i ? 14 : 0), 0);
        else {
            show(big_present, 0, BX + (SIDE_ - 230) / 2, BY + 44, 0);
            for (int cat = 0; cat < 2; cat++) {
                int w, h, i = (dance_step + cat * 7) % (DANCE_STEPS * 2 - 2);
                const int x = dance_x(cat, &w, &h);
                show(cat ? saba_dance : moni_dance, i < DANCE_STEPS ? i : DANCE_STEPS * 2 - 2 - i, x, BY + SIDE_ - 24 - h, 0);
            }
        }
        paint_stars(BX + SIDE_ / 2, BY + 28);
    }
}
static void paint(void)
{
    if (at_counter()) {
        foil_picture(counter, 0, 0, 0, 1, 0, -1), paint_serve();
        show(buttons, 0, home.x, home.y, 0), show(buttons, 1, voice.x, voice.y, 0);
        plate(shop.stars_x - 124, shop.stars_y - 24, 248, 48, 24, WHITE), paint_stars(shop.stars_x, shop.stars_y);
        paint_coins(), paint_burst();
        return;
    }
    /* On the paper nothing of the shop is seen. */
    if (scene == HOME || hole_x < BX + 12 || hole_y < BY + 12 || hole_x + hole_w > BX + SIDE_ - 12 || hole_y + hole_h > BY + SIDE_ - 12) foil_picture(back, 0, 0, 0, 1, 0, -1);
    if (scene == HOME) { paint_home(); paint_burst(); return; }
    paint_board(), paint_card();
    if (scene != DONE) show(saba, saba_frame, friend_.x, friend_.y, 0);
    show(buttons, 0, home.x, home.y, 0), show(buttons, 1, voice.x, voice.y, 0);
    if (scene == DONE) show(buttons, 2, next.x, next.y - (dance_step % 6 < 3 ? 8 : 0), 0);
    paint_coins(), paint_burst();
}

/* ---- what the system calls */
static void open_ground(void) { foil_picture_close(back), back = foil_picture_open(lies ? "lying" : "standing"), foil_picture_close(counter), counter = foil_picture_open(lies ? "wide" : "tall"); }
FOIL_OUT(start)
{
    foil_kept(&kept, sizeof kept);
    if (kept.magic != MAGIC) memset(&kept, 0, sizeof kept), kept.magic = MAGIC;
    text_mid = foil_letters_open("mid"), text_word = foil_letters_open("word"), text_tile = foil_letters_open("tile"), text_huge = foil_letters_open("huge");
    buttons = foil_picture_open("button"), moni = foil_picture_open("moni"), monibig = foil_picture_open("monibig"), saba = foil_picture_open("saba");
    guests = foil_picture_open("guest"), foods = foil_picture_open("food"), presents = foil_picture_open("present"), boxes = foil_picture_open("box"), bell = foil_picture_open("bell"), plates = foil_picture_open("plate"), opener = foil_picture_open("door");
    arrange(), open_ground();
    ms = foil_ms();
    go_home(1);
}
FOIL_OUT(resized)
{
    arrange(), open_ground(), burst_at = 0;
    if (scene == PLAY_ && !won_at) begin_play();               /* its things lie elsewhere now */
    else if (scene == PLAY_) { const int then = won_at; begin_play(), won_at = then; }
    touch_all();
}
FOIL_OUT(leave) { foil_keep(&kept, sizeof kept); }

static void home_tick(void)
{
    static int frame;
    if (big_frame() != frame) {
        const int up = frame % 4 < 2;
        frame = big_frame(), touch(BIG_X, BIG_Y, 174, 276), touch(PAL_X, PAL_Y, SABA_W, SABA_H);
        if (up != (frame % 4 < 2)) touch(open_.x, open_.y - 8, 190, 204);
    }
    burst_tick();
    if (tapped) {
        if (in(open_.x - 10, open_.y - 16, 210, 220) || in(BIG_X, BIG_Y, 158, 276) || in(PAL_X, PAL_Y, SABA_W, SABA_H)) { PLAY(POP, 70), begin_day(); return; }
        for (int i = 0; i < PRESENTS; i++) if (in(SHELF_X(i) - 6, SHELF_Y(i) - 6, 90, 94)) {
            if (kept.present[i]) PLAY(STROKE, 70), burst(SHELF_X(i) + 39, SHELF_Y(i) + 39), say(joke(), 0);
            else say("shelf", 0);
        }
    }
    remind("open");
}
static void saba_tick(void)
{
    /* What rests changes together, three times a second, and not while a finger is at work. */
    if (ms / CALM != calm && !down && !cheer_at) {
        calm = ms / CALM, saba_frame = calm % 6;
        if (scene != DONE) touch(friend_.x, friend_.y, SABA_W, SABA_H);
        if (scene == GIFT) touch(BOX_X(0), BOX_Y - 14, BOX_X(2) + 150 - BOX_X(0), 176);
        if (scene == PLAY_ && kind == WRITE && !won_at) touch((int) rx[first[stroke + 1] - 1] - 26, (int) ry[first[stroke + 1] - 1] - 26, 52, 52);
    }
    if (!cheer_at || scene == DONE) return;
    const int on = ms - cheer_at < 1000, f = on ? 6 + (ms - cheer_at) / 100 % 12 : calm % 6;
    if (!on) cheer_at = 0;
    if (saba_frame != f) saba_frame = f, touch(friend_.x, friend_.y, SABA_W, SABA_H);
}
static void play_tick(void)
{
    if (tapped && !won_at && (in(voice.x, voice.y, BUTTON, 100) || (at_counter() ? in(shop.bubble_x, shop.bubble_y, BUBBLE_W, BUBBLE_H) || (taken < 0 && in(shop.gx - 100, shop.edge - 290, 200, 280)) : in(card.x, card.y, CARD, CARD)))) ask();
    if (kind == SERVE) serve_tick();
    else if (kind == COUNT) count_tick();
    else if (kind == THROW) throw_tick();
    else if (kind == STONES) stones_tick();
    else write_tick();
    if (at_counter() && !won_at && act == EATS) return;
    if (!won_at) remind(choosing ? "howmany" : SAY[kind]);
    else if (ms - won_at > 1100 && !talking()) {
        if (at_counter() && act != GOES) { acts(GOES); return; }
        if (at_counter() && ms - act_at < WALK_MS) return;
        foil_keep(&kept, sizeof kept);
        if (++guest_no < A_DAY) next_guest(); else go_gift();
    }
}
static void done_tick(void)
{
    if (tapped && in(voice.x, voice.y, BUTTON, 100)) say("got", 0);
    if (tapped && in(next.x - 6, next.y - 12, BUTTON + 12, 118)) { PLAY(POP, 70), begin_day(); return; }
    const int step = (ms - scene_at) / 100;
    if (step == dance_step) return;
    if (step % 3 == 0) touch(next.x, next.y - 10, BUTTON, 112);
    dance_step = step;
    for (int cat = 0; cat < 2; cat++) {
        int w, h;
        const int x = dance_x(cat, &w, &h);
        touch(x, BY + SIDE_ - 24 - h, w, h);
        /* While they dance one calls out now and then, and then lets it be. */
        if (cat && step > 60 && step < 190 && step % 40 == 0 && !talking()) say(joke(), 0), burst(x + w / 2, BY + SIDE_ - 24 - h + 60);
    }
}
FOIL_OUT(update)
{
    begin_update();
    if (scene == HOME) { home_tick(); return; }
    if (tapped && in(home.x, home.y, BUTTON, 100)) { PLAY(POP, 70), go_home(0); return; }
    saba_tick(), burst_tick();
    if (scene == PLAY_) play_tick();
    else if (scene == DONE) done_tick();
    else {
        if (tapped && in(voice.x, voice.y, BUTTON, 100)) say("gift", 0);
        for (int i = 0; tapped && i < 3; i++) if (in(BOX_X(i) - 6, BOX_Y - 20, 162, 200)) { unpack(); return; }
        remind("gift");
    }
}
FOIL_OUT(draw) { paint_parts(paint); }
#ifdef PILOT
#include "make/pilot.h"
#endif
