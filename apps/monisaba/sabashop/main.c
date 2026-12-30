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
enum { SHADE = RGB(146, 92, 46) };

static struct { int magic, days, coins; unsigned char present[PRESENTS]; } kept;
#define MAGIC 0x53484f31
static int ground, buttons, moni, monibig, saba, foods, presents, boxes, bell, opener;
static int big_present, moni_dance, saba_dance;               /* open only at the end of a day */
static int cloth, plates, stones, crate, forked;
static int text_mid, text_word, text_tile, text_huge;
static enum { HOME, PLAY_, GIFT, DONE } scene;
static int scene_at;

/* ---- where things stand */
static struct { int x, y; } friend_, home, voice, next, basket, open_;
static int BX, BY, SIDE_;                                     /* where a number is written */
#define BUTTON 96
#define SABA_W 184
#define SABA_H 223
#define FOOD 72
/* The counter: its far edge, the middle of the guest, what is on it. */
static struct { int gx, bubble_x, bubble_y, plate_x, plate_y, food_x, food_y, step, row, stars_x, stars_y; } shop;
static int edge;                                              /* nobody is seen below it: the far edge of the counter, or the end of the glass */
#define BUBBLE_W 206
#define BUBBLE_H 226
static int at_counter(void), has_guest(void), in_yard(void), scene_kind(void);
static void place(void)                                       /* what stands elsewhere in every play */
{
    const int k = scene_kind();
    edge = at_counter() ? lies ? 400 : 520 : H;
    friend_.x = at_counter() ? lies ? 236 : 0 : in_yard() ? lies ? 60 : 10 : lies ? 838 : 408;
    friend_.y = at_counter() ? edge - 176 : in_yard() ? lies ? 350 : 560 : lies ? 370 : 796;
    shop.bubble_x = k == 2 && lies ? 118 : lies ? 806 : 386, shop.bubble_y = lies ? 92 : 112;
}
static void arrange(void)
{
    foil_slot_info(&glass, sizeof glass);
    W = glass.width, H = glass.height, lies = W > H;
    SIDE_ = lies ? 500 : 540, BX = lies ? 262 : 30, BY = lies ? 18 : 250;
    basket.x = lies ? 878 : 96, basket.y = lies ? 10 : 24;
    home.x = lies ? 4 : 488, home.y = lies ? 96 : 2;
    voice.x = lies ? 4 : 380, voice.y = lies ? 206 : 2;
    next.x = lies ? 904 : 252, next.y = lies ? 476 : 908;
    open_.x = lies ? 417 : 205, open_.y = lies ? 330 : 800;
    shop.gx = lies ? 612 : 284;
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
/* The first two at the counter, the third in the yard: there the guest is seen itself. */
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
/* The guest itself: where it stands, and where it is going to. */
static int gx, feet, to_x, to_feet;
static void touch_bubble(void) { touch(shop.bubble_x - 40, shop.bubble_y - 6, BUBBLE_W + 46, BUBBLE_H + 16); }
enum { F_WALK = 0, F_STAND = 10, F_CHEER = 16, F_OOPS = 28 };
static void won(void)
{
    if (won_at) return;
    won_at = ms, kept.coins++, PLAY(WON, 90), touch(basket.x - 6, basket.y - 6, 156, 74), touch(shop.stars_x - 130, shop.stars_y - 30, 260, 66), touch_bubble();
    if (has_guest()) burst(gx, feet - 320 < 130 ? 130 : feet - 320); else burst(shop.bubble_x + BUBBLE_W / 2, shop.bubble_y + BUBBLE_H / 2);
    say(named('t', who * 3 + foil_random() % 3, ""), guest_no % 2 ? joke() : 0), cheer_at = ms;
}

/* The guest at the counter. Its pictures: breathing 0-3, eyes shut 4, waving 5-7, mouth open 8-9, eating 10-13, joy 14-16, walking 17-20. */
static enum { COMES, WAITS, GLAD, BITES, NO, EATS, JOY, GOES } act;
static int act_at, sheet, eaten, guest_x, guest_y, guest_frame = -1;
#define GUEST_W 300
#define GUEST_H 400
#define UNDER 60                                              /* so much of it is behind the counter */
#define WALK_MS (in_yard() ? 1300 : 700)                      /* until it is there; behind the counter it only pops up */
#define BITE_MS (want > 5 ? 640 : 800)
static int scene_kind(void) { return scene == PLAY_ ? kind : -1; }
static int at_counter(void) { return scene == PLAY_ && kind <= COUNT; }
static int in_yard(void) { return scene == PLAY_ && kind == THROW; }
static int has_guest(void) { return scene == PLAY_ && kind <= THROW; }
static int bite_x, bite_y;                                    /* the snack on its way to the mouth */
static void acts(int a) { act = a, act_at = ms; }
static void feed(void) { acts(EATS), eaten = 0, bite_x = -999, touch_bubble(); }
static int coming, coming_is = -1;                            /* the one after this one waits at the door */
static void call_guest(int i)
{
    later(&sheet, 0);
    if (i < 0) return;
    if (coming_is != i) later(&coming, named('g', i, ""));
    sheet = have(&coming), coming = 0, coming_is = -1;
}
static void expect(int i) { if (coming_is != i) coming_is = i, later(&coming, i < 0 ? 0 : named('g', i, "")); }
#define MOUTH_AT (feet - 212)
/* Only as wide as it is: the arms are out when it waves and when it cheers, and close to it when it comes up and goes down. */
#define SIDE_AIR (guest_frame == 4 || guest_frame == 9 ? 44 : guest_frame >= 5 && guest_frame <= 7 ? 0 : guest_frame >= 14 && guest_frame <= 16 ? 0 : 24)
#define HEAD_AIR 16
static void touch_guest(void) { touch(guest_x + SIDE_AIR, guest_y + HEAD_AIR, GUEST_W - 2 * SIDE_AIR, (guest_y + GUEST_H < edge ? guest_y + GUEST_H : edge) - guest_y - HEAD_AIR); }
static int bubble_on(void) { return !has_guest() || (!won_at && act != COMES && act != GOES); }
#define SPOT(x, y) (to_x = (x), to_feet = (y))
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
static int mouth_open(void);
static void guest_tick(void)
{
    /* Fifteen times a second is enough for so large a figure; what flies to its mouth goes at every picture. */
    static int turn;
    turn++;
    const int t = ms - act_at, beat = ms / 130;
    int x = 0, y = 0, f;
    /* To its new place with quick small steps. */
    const int dx = to_x - gx, dy = to_feet - feet, far = abs(dx) + abs(dy) > 6;
    if (far) gx += dx / 6 + (dx > 0) - (dx < 0), feet += dy / 6 + (dy > 0) - (dy < 0);
    else gx = to_x, feet = to_feet;
    if (act == COMES || act == GOES) {
        /* In the yard from the right and out to the right, by even steps: a wide leap would be much to draw. At the
         * counter up from behind it, a little too high at first, and down again. */
        float k = fminf((float) t / WALK_MS, 1);
        if (act == COMES) k = 1 - k;
        if (in_yard()) x = (int) (k * (float) (W - gx + GUEST_W / 2)), y = -abs((int) (sinf((float) t * .0126f) * 10)), f = 17 + t / 110 % 4;
        else y = (int) ((k * k - sinf(k * 3.1416f) * .06f) * (GUEST_H - UNDER)), f = act == COMES ? 9 : 4;
        if (act == COMES && t >= WALK_MS) acts(WAITS), touch_bubble(), PLAY(POP, 60);
    } else if (act == WAITS) {
        static const unsigned char REST[] = {0, 1, 2, 3, 2, 1};
        static const unsigned char HAND[] = {5, 6, 7, 6};
        if (far) f = 17 + t / 90 % 4;
        else if ((taken >= 0 && moved) || mouth_open()) f = 8 + beat % 2;
        else if (t < 1300) f = HAND[beat % 4];
        else f = beat % 24 == 0 ? 4 : REST[beat / 2 % 6];
    } else if (act == GLAD) {
        y = -(int) (sinf((float) t * .0105f) * 26), f = t < 60 ? 14 : 15;
        if (t > 300) acts(WAITS), act_at -= 1300, y = 0;
    } else if (act == BITES) {
        f = 10 + t / 90 % 4;
        if (t > 700) acts(WAITS), act_at -= 1300;
    } else if (act == NO) {
        x = (int) (sinf((float) t * .025f) * 14), f = 4;
        if (t > 760) acts(WAITS), act_at -= 1300, x = 0;
    } else if (act == EATS) {
        const int into = t % BITE_MS;
        f = into < 300 ? 8 + into / 150 : 10 + into / 90 % 4;
        if (t / BITE_MS >= want) acts(JOY), won(), y = 0, f = 14;
        else {
            int one = 0;
            while (one < things && thing[one].mark != t / BITE_MS + 1) one++;
            if (eaten < t / BITE_MS + 1) eaten++, say(named('c', eaten, ""), 0), speech.wait = ms, touch(thing[one].x - 4, thing[one].y - 16, FOOD + 28, FOOD + 20);
            touch(bite_x, bite_y, FOOD, FOOD);
            const float k = (float) into / 300;
            if (k < 1) {
                bite_x = (int) ((float) thing[one].x + (float) (gx - FOOD / 2 - thing[one].x) * k);
                bite_y = (int) ((float) thing[one].y + (float) (MOUTH_AT - FOOD / 2 - thing[one].y) * k - sinf(k * 3.14f) * 60);
                touch(bite_x, bite_y, FOOD, FOOD);
            } else if (bite_x > -500) bite_x = -999, foil_tone(240, 70, 34, TONE_NOISE);
        }
    } else y = -abs((int) (sinf((float) t * .0078f) * 34)), f = y > -6 ? 14 : 15 + beat % 2;
    x += gx - GUEST_W / 2, y += feet - GUEST_H;
    /* Coming up and going down is a quick way: every picture, as long as not much of it is to be seen. */
    const int quick = (act == COMES || act == GOES) && !in_yard() && edge - y < 270;
    if (turn & 1 && !quick) return;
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
            if (n == want) feed(); else acts(NO), say(n < want ? "less" : "more", 0);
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
    const int over = (cx > TRAY_X - 24 && cx < TRAY_X + TRAY_W + 24 && cy > TRAY_Y - 30 && cy < TRAY_Y + TRAY_H + 24) || (cy < edge && abs(cx - gx) < 150);
    touch(thing[i].x, thing[i].y, FOOD, FOOD), lay(i, moved ? over : !was), taken = -1;
    const int n = in_tray();
    if ((thing[i].mark != 0) != was) { PLAY(POP, 60); if (!was) acts(GLAD); if (n) say(named('c', n, ""), 0); }
}
static const char *const WORD[] = {"하나", "둘", "셋", "넷", "다섯", "여섯", "일곱", "여덟", "아홉", "열"};
static void paint_guest(void)                                 /* with Saba, down to the edge */
{
    const int above = hole_y + hole_h > edge ? edge - hole_y : hole_h;
    if (above <= 0) return;
    foil_clip(hole_x, hole_y, hole_w, above);
    show(saba, saba_frame, friend_.x, friend_.y, 0);
    show(sheet, guest_frame < 0 ? 0 : guest_frame, guest_x, guest_y, 0);
    foil_clip(hole_x, hole_y, hole_w, hole_h);
}
static void paint_bubble(void)                                /* the number, of what, and the word */
{
    const int bx = shop.bubble_x, by = shop.bubble_y, mid = bx + BUBBLE_W / 2, secret = kind == COUNT && act != EATS, food = has_guest();
    if (!bubble_on() || !seen(bx - 40, by - 6, BUBBLE_W + 46, BUBBLE_H + 16)) return;
    if (at_counter()) foil_triangle(bx - 34, by + 150, bx + 14, by + 96, bx + 14, by + 140, INK);
    plate(bx, by, BUBBLE_W, BUBBLE_H, 40, WHITE);
    if (at_counter()) foil_triangle(bx - 22, by + 143, bx + 8, by + 106, bx + 8, by + 134, WHITE);
    if (secret) words(text_huge, "?", bx + 58, by + 32, WALKED); else digits(text_huge, want, food ? bx + 60 : mid, by + 32, WALKED);
    if (food) show(foods, who, bx + 114, by + 44, 0);
    if (!secret) words(text_word, WORD[want - 1], mid, by + 146, INK);
}
static void paint_serve(void)
{
    paint_guest();
    show(cloth, 0, lies ? 10 : 18, lies ? 418 : 802, 0);
    show(plates, 0, TRAY_X, TRAY_Y, 0);
    show(bell, 0, BELL_X, BELL_Y, 0);
    /* Those farther away first. */
    for (int far = 1; far >= 0; far--) for (int i = 0; i < things; i++) {
        const int m = thing[i].mark, behind = m && thing[i].y < TRAY_Y + 50;
        if (i != taken && behind == far && !(act >= EATS && m && m <= eaten)) show(foods, who, thing[i].x, thing[i].y, 0);
    }
    paint_bubble();
    if (act == EATS) show(foods, who, bite_x, bite_y, 0);
    if (taken >= 0) show(foods, who, thing[taken].x, thing[taken].y, 0);
}

/* COUNT: every snack gets its number, then the number of all of them is found among three */
#define CHOICE_W (lies ? 94 : 150)
#define CHOICE_X(i) (lies ? 704 + (i) * 106 : 50 + (i) * 175)
#define CHOICE_Y (lies ? 452 : 880)
static void count_tick(void)
{
    guest_tick();
    if (!tapped || won_at || act == COMES || act >= EATS) return;
    if (!choosing) {
        for (int i = 0; i < things; i++) if (!thing[i].mark && in(thing[i].x - 14, thing[i].y - 14, FOOD + 28, FOOD + 28)) {
            thing[i].mark = ++got, touch(thing[i].x - 4, thing[i].y - 14, FOOD + 26, FOOD + 18), PLAY(POP, 60);
            if (got == want) choosing = 1, touch(CHOICE_X(0) - 8, CHOICE_Y - 8, CHOICE_X(2) + CHOICE_W + 16 - CHOICE_X(0), 126);
            acts(GLAD), say(named('c', got, ""), choosing ? "howmany" : 0);
            return;
        }
        return;
    }
    for (int i = 0; i < 3; i++) if (choice[i] && in(CHOICE_X(i), CHOICE_Y - 8, CHOICE_W, 120)) {
        if (choice[i] == want) { touch(CHOICE_X(0) - 8, CHOICE_Y - 8, CHOICE_X(2) + CHOICE_W + 16 - CHOICE_X(0), 126), feed(); return; }
        acts(NO), PLAY(SLIP, 90), say(named('c', choice[i], ""), "howmany"), choice[i] = 0, touch(CHOICE_X(i) - 6, CHOICE_Y - 6, CHOICE_W + 12, 122);
    }
}
static void paint_count(void)
{
    static const int TINT[] = {PINK, YELLOW, BLUE};
    paint_guest();
    for (int i = 0; i < things; i++) {
        if (act >= EATS && thing[i].mark <= eaten) continue;
        show(foods, who, thing[i].x, thing[i].y, 0);
        if (!thing[i].mark) continue;
        const int x = thing[i].x + FOOD - 6, y = thing[i].y + 8;
        dot((float) x, (float) y, 22, INK), dot((float) x, (float) y, 18, WHITE);
        digits(text_mid, thing[i].mark, x, y - foil_letters_height(text_mid) / 2, INK);
    }
    if (choosing) for (int i = 0; i < 3; i++) if (choice[i] && (act < EATS || choice[i] == want)) {
        plate(CHOICE_X(i), CHOICE_Y, CHOICE_W, 100, 28, TINT[i]);
        digits(text_huge, choice[i], CHOICE_X(i) + CHOICE_W / 2, CHOICE_Y + 50 - foil_letters_height(text_huge) / 2, INK);
    }
    paint_bubble();
    if (act == EATS) show(foods, who, bite_x, bite_y, 0);
}

/* THROW: pulled back and let go, it flies the way the dots show, into the mouth of the guest in the yard */
#define SLING_X (lies ? 318 : 140)
#define SLING_Y (lies ? 404 : 800)
#define GROUND (lies ? 566 : 984)
#define CRATE_X (lies ? 838 : 484)                            /* its middle */
#define CRATE_H 104
static int flies, misses;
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
    if (flies) x0 = x1 = x, y0 = y1 = y;
    if (taken >= 0) for (int i = 0; i < 24; i++) fly_step(&x, &y, &vy), x0 = fminf(x0, x), y0 = fminf(y0, y), x1 = fmaxf(x1, x), y1 = fmaxf(y1, y);
    aim_x0 = (int) fmaxf(x0 - 46, 0), aim_y0 = (int) fmaxf(y0 - 46, 0), aim_x1 = (int) fminf(x1 + 46, (float) W), aim_y1 = (int) fminf(y1 + 46, (float) H);
    if (aim_x1 <= aim_x0 || aim_y1 <= aim_y0) aim_x0 = aim_y0 = aim_x1 = aim_y1 = 0;
    else touch(aim_x0, aim_y0, aim_x1 - aim_x0, aim_y1 - aim_y0);
}
static void reload(void)
{
    /* On the grass, or up on the crate. */
    static const short WIDE[] = {660, 838, 590, 838, 690}, TALL[] = {380, 484, 340, 484, 400};
    const int up = got % 5 % 2;
    SPOT(lies ? WIDE[got % 5] : TALL[got % 5], GROUND - (up ? CRATE_H - 8 : 0));
    flies = 0, taken = -1, sling(SLING_X, SLING_Y), touch_aim();
}
static int mouth_open(void) { return in_yard() && (taken >= 0 || flies); }
static int hits(float x, float y) { return hypotf(x - (float) to_x, y - (float) (to_feet - 205)) < 88; }
static void throw_tick(void)
{
    guest_tick();
    if (won_at || act == COMES) return;
    if (flies) {
        fly_step(&fly_x, &fly_y, &fly_vy), touch_aim(), asleep_at = ms;
        if (hits(fly_x, fly_y)) {
            got++, foil_tone(240, 70, 34, TONE_NOISE);
            if (got == want) { flies = 0, sling(SLING_X, SLING_Y), touch_aim(), acts(JOY), won(); return; }
            burst(gx, feet - 205), acts(BITES), PLAY(STROKE, 70), say(named('c', got, ""), got % 2 ? 0 : cheer()), reload();
        } else if (fly_x > (float) (W - 20) || fly_y > (float) (GROUND + 10)) {
            PLAY(SLIP, 100), misses++, acts(NO), reload();
            if (misses % 2) say("miss", 0);
        }
        return;
    }
    if (tapped && in(SLING_X - 95, SLING_Y - 95, 190, 210)) taken = 0, foil_tone(500, 60, 24, TONE_SOFT);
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
static void band(int x0, int y0, int x1, int y1) { foil_line(x0, y0, x1, y1, 13, INK), foil_line(x0, y0, x1, y1, 7, PINK); }
static void paint_throw(void)
{
    show(crate, 0, CRATE_X - 85, GROUND - CRATE_H, 0);
    paint_guest(), paint_bubble();
    const int near = seen(SLING_X - 140, SLING_Y - 140, 280, 280), fx_ = (int) fly_x, fy_ = (int) fly_y;
    const int held_ = !won_at && !flies;
    if (near && held_) band(SLING_X + 40, SLING_Y, fx_, fy_);
    if (held_) show(foods, who, fx_ - FOOD / 2, fy_ - FOOD / 2, 0);
    show(forked, 0, SLING_X - 65, SLING_Y - 34, 0);
    if (near && held_) band(SLING_X - 40, SLING_Y, fx_, fy_);
    if (taken >= 0 && hypotf(fly_vx, fly_vy) > 5) {
        float x = fly_x, y = fly_y, vy = fly_vy;
        for (int i = 0; i < 24; i++) { fly_step(&x, &y, &vy); if (i % 3 == 2) dot(x, y, 10, INK), dot(x, y, 7, YELLOW); }
    }
    if (flies) show(foods, who, fx_ - FOOD / 2, fy_ - FOOD / 2, 0);
}

/* STONES: over the water from one to the last */
#define STONE_W 128
#define STONE_H 100
static int on_stone, hop_at, hop_from;                        /* thing 0 is the bank */
static void stand(int i, float share, int frame)
{
    const float x = (float) thing[hop_from].x + (float) (thing[i].x - thing[hop_from].x) * share, y = (float) thing[hop_from].y + (float) (thing[i].y - thing[hop_from].y) * share - sinf(share * 3.1416f) * 50;
    put_moni((int) x - 46, (int) y - 130, frame, thing[i].x < thing[hop_from].x);
}
#define STONE_TOUCH(i) touch(thing[i].x - STONE_W / 2, thing[i].y - STONE_H / 2, STONE_W, STONE_H + 12)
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
    show(saba, saba_frame, friend_.x, friend_.y, 0), paint_bubble();
    for (int i = 0; i < things; i++) {
        const int x = thing[i].x - STONE_W / 2, y = thing[i].y - STONE_H / 2 + (thing[i].at ? 12 : 0);
        if (!seen(x, y, STONE_W, STONE_H)) continue;
        show(stones, !i ? 0 : thing[i].mark <= got - (hop_at != 0) ? 2 : 1, x, y, 0);
        if (i) digits(text_tile, thing[i].mark, thing[i].x, y + STONE_H / 2 - 6 - foil_letters_height(text_tile) / 2, INK);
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
    show(saba, saba_frame, friend_.x, friend_.y, 0), paint_bubble();
    const int all = first[strokes], done = first[stroke] + at_point + 1, end = first[stroke + 1] - 1, r = calm % 2 ? 15 : 19;
    trail(0, all, ROAD_R + 5, ROAD_RIM), trail(0, all, ROAD_R, ROAD);
    for (int i = first[stroke] + (done - first[stroke]) / 9 * 9; i < end - 5; i += 9) dot(rx[i], ry[i], 5, WHITE);
    trail(0, done, ROAD_R - 6, WALKED);
    if (!won_at) star((int) rx[end], (int) ry[end], r + 5, INK), star((int) rx[end], (int) ry[end], r, YELLOW);
    show(moni, moni_frame, moni_x, moni_y, moni_flip);
}

/* ---- a guest comes in */
static void open_ground(void);
static void enter(int to) { scene = to, place(), open_ground(), scene_at = ms, burst_at = cheer_at = 0, touch_all(); }
static void begin_play(void)
{
    unsigned char cell[12];
    shuffle(cell, 12);
    got = won_at = choosing = things = hop_at = 0, taken = -1, moni_x = -999, moni_frame = -1;
    memset(thing, 0, sizeof thing);
    if (at_counter()) SPOT(shop.gx, edge + UNDER);
    if (kind == SERVE) {
        things = want + 3 > THINGS ? THINGS : want + 3;
        for (int i = 0; i < things; i++) lay(i, 0);
    } else if (kind == COUNT) {
        things = want;
        for (int i = 0; i < things; i++) if (lies) thing[i].x = 30 + cell[i] % 6 * 108 + foil_random() % 18, thing[i].y = 420 + cell[i] / 6 * 88 + foil_random() % 6;
            else thing[i].x = 30 + cell[i] % 4 * 140 + foil_random() % 24, thing[i].y = 560 + cell[i] / 4 * 100 + foil_random() % 14;
        /* The right one and two beside it. */
        const int at = foil_random() % 3, low = want - at < 1 ? 1 : want - at > 8 ? 8 : want - at;
        for (int i = 0; i < 3; i++) choice[i] = low + i;
    } else if (kind == THROW) misses = 0, aim_x0 = aim_x1 = 0, reload();
    else if (kind == STONES) {
        things = want + 1, on_stone = hop_from = 0;
        for (int i = 0, c = 0; i < things; i++) {
            int at = 8;                                       /* the bank is at the lower left */
            if (i) { if (cell[c] == 8) c++; at = cell[c++]; }
            thing[i].x = (lies ? 186 : 92) + at % 4 * (lies ? 184 : 138), thing[i].y = (lies ? 176 : 430) + at / 4 * (lies ? 160 : 170) + (at % 2 ? 14 : 0), thing[i].mark = i;
        }
        stand(0, 0, F_STAND);
    } else lay_number(want), stroke = at_point = held = facing = slip_at = 0, place_moni();
    if (has_guest()) acts(COMES), gx = to_x, feet = to_feet, guest_x = W, guest_y = feet - GUEST_H, guest_frame = 17;
    touch_all();
}
static void ask(void)
{
    const char *const order = named('o', who * 10 + want - 1, "");
    if (kind == SERVE || kind == THROW) say(order, SAY[kind]);
    else say(kind == WRITE ? named('s', want, "") : SAY[kind], kind == WRITE ? SAY[kind] : 0);
}
static unsigned char kinds[KINDS], line_up[GUESTS];
static int place_of(int k) { return k <= COUNT ? 1 : k == THROW ? 2 : k == STONES ? 3 : 4; } /* in PLACE of open_ground() */
static void next_guest(void)
{
    /* Three at first; a shop that has been open for some days counts to ten. */
    static int before;
    const int most = kept.days < 1 ? 3 : kept.days < 3 ? 5 : kept.days < 5 ? 7 : 10;
    who = line_up[guest_no], kind = kinds[guest_no];
    const int low = kind == STONES ? 3 : kind == WRITE || (kind == SERVE && kept.days < 1) ? 1 : 2, high = kind == THROW && most > 5 ? 5 : most;
    do want = low + foil_random() % (high - low + 1); while (want == before && high > low);
    before = want;
    call_guest(kind <= THROW ? who : -1), enter(PLAY_), begin_play(), ask();
    expect(guest_no + 1 < KINDS && kinds[guest_no + 1] <= THROW ? line_up[guest_no + 1] : -1);
}
static void plan_day(void)                                    /* who comes, and for what */
{
    shuffle(kinds, KINDS), shuffle(line_up, GUESTS);
    /* The first day begins with what is easiest to understand. */
    if (!kept.days) for (int i = 1; i < KINDS; i++) if (kinds[i] == SERVE) kinds[i] = kinds[0], kinds[0] = SERVE;
    if (coming) {
        /* Whose picture is at hand comes first. */
        for (int i = 1; i < GUESTS; i++) if (line_up[i] == coming_is) line_up[i] = line_up[0], line_up[0] = (unsigned char) coming_is;
        for (int i = 1; i < KINDS && kinds[0] > THROW; i++) if (kinds[i] <= THROW) { const unsigned char k = kinds[0]; kinds[0] = kinds[i], kinds[i] = k; }
    }
    expect(kinds[0] <= THROW ? line_up[0] : -1);
}
static void put_away(void) { later(&big_present, 0), later(&moni_dance, 0), later(&saba_dance, 0); }
static void begin_day(void) { put_away(), guest_no = 0, next_guest(); }
static void go_home(int greet)
{
    put_away();
    if (sheet && !coming) later(&coming, 0), coming = sheet, coming_is = who, sheet = 0;
    call_guest(-1), plan_day(), enter(HOME), soon(grounds + place_of(kinds[0]));
    if (greet) say("hello", "open"); else say("open", 0);
    speech.wait = ms + 800;                                   /* time to unpack what comes first */
}

/* ---- the present, and the dance */
#define DANCES 4
#define DANCE_STEPS 15
#define BOX_W 190
#define BOX_H 190
#define BOX_X(i) (W / 2 - BOX_W / 2 + ((i) - 1) * (lies ? 236 : 196))
#define BOX_Y (lies ? 318 : 590)
#define BIG_AT (lies ? 96 : 250)                              /* the present, unpacked */
#define FLOOR (lies ? 584 : 880)
static int dance_step;
static void go_gift(void)
{
    static char m[] = "md0", s[] = "sd0";
    m[2] = (char) ('0' + kept.days % DANCES), s[2] = (char) ('0' + (kept.days + kept.days / DANCES) % DANCES);
    later(&moni_dance, m), later(&saba_dance, s);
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
    later(&big_present, named('z', which, "")), have(&big_present), have(&moni_dance), have(&saba_dance), plan_day();
    enter(DONE), dance_step = 0, PLAY(WON, 90), burst(W / 2, BIG_AT + 115), say("got", joke());
}
static int dance_x(int cat, int *w, int *h)
{
    const int size = foil_picture_size(cat ? saba_dance : moni_dance);
    *w = size & 0xffff, *h = size >> 16;
    return W / 2 + (cat ? 1 : -1) * (lies ? 210 : 150) - *w / 2;
}

/* ---- the pictures of the scenes */
static int big_frame(void) { return (ms - scene_at) / 133 % 14; }
#define BIG_X (lies ? -8 : 14)
#define BIG_Y (lies ? 316 : 730)
#define PAL_X (lies ? 846 : 408)
#define PAL_Y (lies ? 368 : 784)
/* On the shelves in the windows of the shop. */
static int shelf_x(int i) { return lies ? (i % 4 < 2 ? 190 : 656) + i % 4 % 2 * 112 : 104 + i % 4 * 112; }
static int shelf_y(int i) { return lies ? 187 + i / 4 * 71 : 366 + i / 4 * 92; }
#define SHELF_X(i) shelf_x(i)
#define SHELF_Y(i) shelf_y(i)
static void paint_coins(void)
{
    plate(basket.x, basket.y, 138, 54, 27, WHITE);
    dot((float) basket.x + 32, (float) basket.y + 27, 20, INK), dot((float) basket.x + 32, (float) basket.y + 27, 16, YELLOW), dot((float) basket.x + 32, (float) basket.y + 27, 8, WALKED);
    digits(text_mid, kept.coins, basket.x + 88, basket.y + (54 - foil_letters_height(text_mid)) / 2, INK);
}
static void paint_home(void)
{
    for (int i = 0; i < PRESENTS; i++) {
        if (kept.present[i]) show(presents, i, SHELF_X(i), SHELF_Y(i), 0);
        else words(text_tile, "?", SHELF_X(i) + 30, SHELF_Y(i) + 31 - foil_letters_height(text_tile) / 2, SHADE);
    }
    show(opener, 0, open_.x, open_.y - (big_frame() % 4 < 2 ? 8 : 0), 0);
    show(monibig, big_frame(), BIG_X, BIG_Y, 0);
    show(saba, 18 + (big_frame() + 5) % 14, PAL_X, PAL_Y, 0);
    PAINT_DOOR(home);
}
static void paint_stars(int x, int y)                         /* one for every guest of the day */
{
    const int served = scene != PLAY_ ? A_DAY : guest_no + (won_at != 0);
    for (int i = 0; i < A_DAY; i++) star(x + (i - 2) * 48, y, 18, INK), star(x + (i - 2) * 48, y, 14, i < served ? YELLOW : WHITE);
}
static void paint_party(void)
{
    if (scene == GIFT) {
        show(saba, saba_frame, friend_.x, friend_.y, 0);
        for (int i = 0; i < 3; i++) show(boxes, i, BOX_X(i), BOX_Y - (calm % 3 == i ? 14 : 0), 0);
        return;
    }
    show(big_present, 0, W / 2 - 115, BIG_AT - (dance_step % 8 < 4 ? 10 : 0), 0);
    for (int cat = 0; cat < 2; cat++) {
        int w, h, i = (dance_step + cat * 7) % (DANCE_STEPS * 2 - 2);
        const int x = dance_x(cat, &w, &h);
        show(cat ? saba_dance : moni_dance, i < DANCE_STEPS ? i : DANCE_STEPS * 2 - 2 - i, x, FLOOR - h, 0);
    }
    show(buttons, 2, next.x, next.y - (dance_step % 6 < 3 ? 8 : 0), 0);
}
static void paint(void)
{
    static void (*const PLAYS[])(void) = {paint_serve, paint_count, paint_throw, paint_stones, paint_write};
    foil_picture(ground, 0, 0, 0, 1, 0, -1);
    if (scene == HOME) paint_home();
    else {
        if (scene == PLAY_) PLAYS[kind](); else paint_party();
        show(buttons, 0, home.x, home.y, 0), show(buttons, 1, voice.x, voice.y, 0);
        plate(shop.stars_x - 124, shop.stars_y - 24, 248, 48, 24, WHITE), paint_stars(shop.stars_x, shop.stars_y);
    }
    paint_coins(), paint_burst();
}

/* ---- what the system calls */
static void open_ground(void)                                 /* every scene has a place of its own */
{
    static const char *const PLACE[][2] = {{"frontt", "frontw"}, {"tall", "wide"}, {"yardt", "yardw"}, {"pondt", "pondw"}, {"kitchent", "kitchenw"}, {"partyt", "partyw"}};
    ground = ground_of(PLACE, LEN(PLACE), scene == HOME ? 0 : scene != PLAY_ ? 5 : place_of(kind));
    static int way = -1;
    if (way != lies) way = lies, foil_picture_close(cloth), cloth = foil_picture_open(lies ? "clothw" : "clotht");
}
FOIL_OUT(start)
{
    foil_kept(&kept, sizeof kept);
    if (kept.magic != MAGIC) memset(&kept, 0, sizeof kept), kept.magic = MAGIC;
    text_mid = foil_letters_open("mid"), text_word = foil_letters_open("word"), text_tile = foil_letters_open("tile"), text_huge = foil_letters_open("huge");
    buttons = foil_picture_open("button"), moni = foil_picture_open("moni"), monibig = foil_picture_open("monibig"), saba = foil_picture_open("saba");
    foods = foil_picture_open("food"), presents = foil_picture_open("present"), boxes = foil_picture_open("box"), bell = foil_picture_open("bell"), plates = foil_picture_open("plate"), stones = foil_picture_open("stone"), crate = foil_picture_open("crate"), forked = foil_picture_open("fork"), opener = foil_picture_open("door");
    arrange();
    ms = foil_ms();
    go_home(1);
    have(&coming);                                            /* while the app opens anyway */
}
FOIL_OUT(resized)
{
    arrange(), open_ground(), burst_at = 0;
    if (scene == PLAY_ && !won_at) begin_play();               /* its things lie elsewhere now */
    else if (scene == PLAY_) { const int then = won_at; begin_play(), won_at = then; }
    touch_all();
}
#ifdef PART
FOIL_OUT(again) { go_home(0); }
#endif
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
        for (int i = 0; i < PRESENTS; i++) if (in(SHELF_X(i) - 12, SHELF_Y(i) - 4, 84, 68)) {
            if (kept.present[i]) PLAY(STROKE, 70), burst(SHELF_X(i) + 30, SHELF_Y(i) + 30), say(joke(), 0);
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
        if (scene == GIFT) touch(BOX_X(0), BOX_Y - 14, BOX_X(2) + BOX_W - BOX_X(0), BOX_H + 14);
        if (scene == PLAY_ && kind == WRITE && !won_at) touch((int) rx[first[stroke + 1] - 1] - 26, (int) ry[first[stroke + 1] - 1] - 26, 52, 52);
    }
    if (!cheer_at || scene == DONE) return;
    const int on = ms - cheer_at < 1000, f = on ? 6 + (ms - cheer_at) / 100 % 12 : calm % 6;
    if (!on) cheer_at = 0;
    if (saba_frame != f) saba_frame = f, touch(friend_.x, friend_.y, SABA_W, SABA_H);
}
static void play_tick(void)
{
    if (tapped && !won_at && (in(voice.x, voice.y, BUTTON, 100) || (bubble_on() && in(shop.bubble_x, shop.bubble_y, BUBBLE_W, BUBBLE_H)))) ask();
    if (kind == SERVE) serve_tick();
    else if (kind == COUNT) count_tick();
    else if (kind == THROW) throw_tick();
    else if (kind == STONES) stones_tick();
    else write_tick();
    if (has_guest() && !won_at && act == EATS) return;
    if (!won_at) remind(choosing ? "howmany" : SAY[kind]);
    else if (ms - won_at > 1100 && !talking()) {
        if (has_guest() && act != GOES) { acts(GOES); return; }
        if (has_guest() && ms - act_at < WALK_MS) return;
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
    if (step % 4 == 0) touch(W / 2 - 115, BIG_AT - 10, 230, 236);
    dance_step = step;
    for (int cat = 0; cat < 2; cat++) {
        int w, h;
        const int x = dance_x(cat, &w, &h);
        touch(x, FLOOR - h, w, h);
        /* While they dance one calls out now and then, and then lets it be. */
        if (cat && step > 60 && step < 190 && step % 40 == 0 && !talking()) say(joke(), 0), burst(x + w / 2, FLOOR - h + 60);
    }
}
FOIL_OUT(update)
{
    begin_update();
    if (scene == HOME) { if (!DOOR_TAPPED(home)) home_tick(); return; }
    if (tapped && in(home.x, home.y, BUTTON, 100)) { PLAY(POP, 70), go_home(0); return; }
    saba_tick(), burst_tick();
    if (scene == PLAY_) play_tick();
    else if (scene == DONE) done_tick();
    else {
        if (tapped && in(voice.x, voice.y, BUTTON, 100)) say("gift", 0);
        for (int i = 0; tapped && i < 3; i++) if (in(BOX_X(i), BOX_Y - 20, BOX_W, BOX_H + 30)) { unpack(); return; }
        remind("gift");
    }
}
FOIL_OUT(draw) { paint_parts(paint); }
#ifdef PILOT
#include "make/pilot.h"
#endif
