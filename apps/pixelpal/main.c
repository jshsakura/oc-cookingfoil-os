/* A small dragon to hatch, feed, wash, play with and put to bed. How it was looked after decides what it grows into.
 *
 * Only what changed is drawn again: a frame is a list of things with their boxes, and where the list differs from
 * the one before, the place is drawn anew and everything that touches it. */
#include "foil.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define LEN(a) ((int) (sizeof(a) / sizeof *(a)))
enum { EGG, BABY, KID, FLOWER, STAR, SUN, FORMS };
enum { FOOD, JOY, CLEAN, REST, NEEDS };
enum { HOME, FEED, WASH, GAMES, CATCH, POP, BOOK };
enum { ROOM, GARDEN, BEACH, SNOW, PLACES };
/* the frames of a form */
enum { F_IDLE, F_BLINK = 3, F_HAPPY, F_EAT = 6, F_CHEW, F_SLEEP = 9, F_SAD = 12 };
/* the small pictures */
enum { P_APPLE, P_CAKE, P_CARROT, P_FISH, P_BALL, P_SOAP, P_MOON, P_HEART, P_STAR, P_RED, P_BLUE, P_YELLOW, P_BERRY, P_ROCK, P_ALBUM, P_HOUSE, P_MUD };
static const char *const SHEET[] = {"egg", "baby", "kid", "flower", "star", "sun"}, *const WHERE[] = {"room", "garden", "beach", "snow"};
static const char *const FORM_NAME[] = {"알", "아기용", "꼬마용", "꽃용", "별용", "해용"}, *const PLACE_NAME[] = {"나무 집", "꽃밭", "바닷가", "눈 언덕"};
static const int PRICE[] = {0, 20, 40, 60}, GROW[] = {8, 30, 100};

static struct { int magic, form, xp, need[NEEDS], care[3], asleep, stars, place, owned, met; int64_t seen; } kept;
#define MAGIC 0x50414c32

static foil_slot_t slot;
static int W, H, wide, tall, art, big_art;      /* art: screen dots to one dot of the place; big_art: of the dragon at home */
static int small, big, sheet, place, icons, minis, thumbs, sheet_of = -1, place_of = -1;
static int ms, last, screen, since;
static int fx, fy, dx, dy, from_x, from_y, down, tapped, lifted;

static int rnd(int n) { return foil_random() % n; }
static int clamp(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
/* A length of the round glass, on this one. */
static int u(int n) { return wide ? n * 13 / 10 : n; }
static int in_circle(int x, int y, int r) { return (fx - x) * (fx - x) + (fy - y) * (fy - y) <= r * r; }

/* ---- the things of a frame */
enum { T_NONE, T_PICTURE, T_BOX, T_WORDS, T_FRAME, T_SHADE };
typedef struct { short kind, x, y, w, h; int a, b, c, d; char words[40]; } thing_t;
#define MOST 110
static thing_t now_[MOST], was[MOST];
static int count, was_count, everything = 1;

static thing_t *put(int kind, int x, int y, int w, int h)
{
    if (count == MOST) return &now_[MOST - 1];
    thing_t *t = &now_[count++];
    memset(t, 0, sizeof *t);
    t->kind = (short) kind, t->x = (short) x, t->y = (short) y, t->w = (short) w, t->h = (short) h;
    return t;
}
static void picture(int of, int frame, int cx, int cy, int scale, int tint)
{
    const int size = foil_picture_size(of), w = (size & 0xffff) * scale, h = (size >> 16) * scale;
    thing_t *t = put(T_PICTURE, cx - w / 2, cy - h / 2, w, h);
    t->a = of, t->b = frame, t->c = scale, t->d = tint;
}
static void box(int x, int y, int w, int h, int r, int color, int alpha) { thing_t *t = put(T_BOX, x, y, w, h); t->a = r, t->b = color, t->c = alpha; }
static void disc(int x, int y, int r, int color, int alpha) { box(x - r, y - r, r * 2, r * 2, r, color, alpha); }
static void rim(int x, int y, int r, int thick, int color) { thing_t *t = put(T_FRAME, x - r, y - r, r * 2, r * 2); t->a = r, t->b = color, t->c = thick; }
static void words(int font, const char *s, int cx, int y, int color)
{
    const int w = foil_letters_width(font, s, 1);
    thing_t *t = put(T_WORDS, cx - w / 2, y, w, foil_letters_height(font));
    t->a = font, t->b = color;
    snprintf(t->words, sizeof t->words, "%s", s);
}
static void draw_thing(const thing_t *t)
{
    if (t->kind == T_PICTURE) foil_picture(t->a, t->b, t->x, t->y, t->c, 0, t->d);
    else if (t->kind == T_BOX) foil_box(t->x, t->y, t->w, t->h, t->a, t->b, t->c);
    else if (t->kind == T_FRAME) foil_frame(t->x, t->y, t->w, t->h, t->a, t->c, t->b);
    else if (t->kind == T_WORDS) foil_text(t->a, t->words, t->x, t->y, 1, t->b);
    else if (t->kind == T_SHADE) foil_box(0, 0, W, H, 0, t->a, t->b);
}
typedef struct { int x0, y0, x1, y1; } area_t;
static area_t dirty[24];
static int dirty_count;
static void spoil(const thing_t *t)
{
    if (t->kind == T_NONE) return;
    if (t->kind == T_SHADE) { everything = 1; return; }
    area_t a = {clamp(t->x - 1, 0, W), clamp(t->y - 1, 0, H), clamp(t->x + t->w + 1, 0, W), clamp(t->y + t->h + 1, 0, H)};
    if (a.x0 >= a.x1 || a.y0 >= a.y1) return;
    /* What overlaps becomes one, over and over until nothing does. */
    for (int i = 0; i < dirty_count; i++) {
        const area_t *d = &dirty[i];
        if (a.x0 > d->x1 || a.x1 < d->x0 || a.y0 > d->y1 || a.y1 < d->y0) continue;
        if (d->x0 < a.x0) a.x0 = d->x0;
        if (d->y0 < a.y0) a.y0 = d->y0;
        if (d->x1 > a.x1) a.x1 = d->x1;
        if (d->y1 > a.y1) a.y1 = d->y1;
        dirty[i] = dirty[--dirty_count], i = -1;
    }
    if (dirty_count == LEN(dirty)) { everything = 1; return; }
    dirty[dirty_count++] = a;
}
static void show(void)
{
    dirty_count = 0;
    for (int i = 0; i < count || i < was_count; i++) {
        const thing_t none = {0}, *a = i < count ? &now_[i] : &none, *b = i < was_count ? &was[i] : &none;
        if (!memcmp(a, b, sizeof *a)) continue;
        spoil(a), spoil(b);
    }
    if (everything) dirty[0] = (area_t) {0, 0, W, H}, dirty_count = 1, everything = 0;
    for (int k = 0; k < dirty_count; k++) {
        const area_t *d = &dirty[k];
        foil_clip(d->x0, d->y0, d->x1 - d->x0, d->y1 - d->y0);
        foil_picture(place, 0, 0, 0, art, 0, -1);
        for (int i = 0; i < count; i++) {
            const thing_t *t = &now_[i];
            if (t->kind == T_SHADE || (t->x <= d->x1 && t->x + t->w >= d->x0 && t->y <= d->y1 && t->y + t->h >= d->y0)) draw_thing(t);
        }
    }
    memcpy(was, now_, sizeof was), was_count = count;
}

/* ---- voices wait for one another, and small tunes */
static const char *line[3];
static int lines;
static void say(const char *what) { if (lines < 3) line[lines++] = what; }
static void say_now(const char *what) { foil_sound_stop(SOUND_VOICE), lines = 0, say(what); }
static const short *tune;
static int notes, step, next_note;
static void play(const short *t, int n, int pace) { tune = t, notes = n, step = pace, next_note = ms; }
#define PLAY(t, pace) play(t, LEN(t), pace)
static const short YUM[] = {660, 784, 988}, SPARK[] = {1319, 1568, 2093}, SAD[] = {440, 392, 330}, LULL[] = {659, 587, 523, 587, 523, 440, 392},
    GROWN[] = {523, 659, 784, 1047, 784, 1047, 1319, 1568}, COIN[] = {1319, 1760}, OPEN[] = {523, 784};
static void sounds(void)
{
    if (lines && !foil_sound_on(SOUND_VOICE)) {
        foil_sound(SOUND_VOICE, line[0], 100, 0);
        for (int i = 1; i < lines; i++) line[i - 1] = line[i];
        lines--;
    }
    if (notes && ms >= next_note) { if (*tune) foil_tone(*tune, step + 90, 40, TONE_SOFT); tune++, notes--, next_note += step; }
}

/* ---- little things that fly: hearts, bubbles, crumbs, sparks */
static struct { float x, y, vx, vy; int icon, until, color, r; } bit[26];
static void fly(int icon, int color, int x, int y, float vx, float vy, int life, int r)
{
    for (int i = 0; i < LEN(bit); i++) if (bit[i].until < ms) {
        bit[i].x = (float) x, bit[i].y = (float) y, bit[i].vx = vx, bit[i].vy = vy, bit[i].icon = icon, bit[i].color = color, bit[i].until = ms + life, bit[i].r = r;
        return;
    }
}
static void burst(int icon, int x, int y, int n)
{
    static const int INK[] = {RGB(255, 214, 80), RGB(255, 130, 160), RGB(130, 210, 255), RGB(160, 230, 130)};
    for (int i = 0; i < n; i++) { const float a = (float) i * 6.2832f / (float) n + (float) rnd(40) / 60; fly(i % 3 && icon >= 0 ? -1 : icon, INK[i % 4], x, y, cosf(a) * (float) (3 + rnd(4)), sinf(a) * (float) (3 + rnd(4)) - 2, 700 + rnd(400), u(4 + rnd(4))); }
}

/* ---- the dragon */
static int doing, doing_at, doing_for, bites, asked, rubbed;
static float hop;          /* above the ground */
static int pet_x, pet_y;   /* the middle of the feet */
static int mud[4][2], mud_left[4];
static int look(int frame, int at) { doing = frame, doing_at = ms, doing_for = at; return 0; }
static void save(void) { kept.seen = foil_now(); foil_keep(&kept, sizeof kept); }
static int grown(void) { return kept.form >= FLOWER; }

static void open_art(void)
{
    if (sheet_of != kept.form) { if (sheet) foil_picture_close(sheet); sheet = foil_picture_open(SHEET[kept.form]), sheet_of = kept.form; }
    const int want = kept.place * 4 + wide + tall;
    if (place_of != want) {
        char name[20];
        if (place) foil_picture_close(place);
        snprintf(name, sizeof name, "%s_%s", WHERE[kept.place], tall ? "tall" : wide ? "wide" : "round");
        place = foil_picture_open(name), place_of = want, everything = 1;
    }
}
static void measure(void)
{
    foil_slot_info(&slot, sizeof slot);
    W = slot.width, H = slot.height, wide = slot.shape == FOIL_SHAPE_RECT, tall = wide && H > W;
    art = 2, big_art = wide ? 3 : 2;
    pet_x = W / 2, pet_y = tall ? 740 : wide ? 492 : 352;
    if (wide && !tall) pet_x = 500;
    everything = 1, was_count = 0;
    open_art();
}
static void enter(int to) { screen = to, since = ms; }

static void hatch_new(void)
{
    const int stars = kept.stars, owned = kept.owned, met = kept.met, where = kept.place;
    memset(&kept, 0, sizeof kept);
    kept.magic = MAGIC, kept.stars = stars, kept.owned = owned | 1, kept.met = met | 1, kept.place = where;
    kept.need[FOOD] = 60, kept.need[JOY] = 70, kept.need[CLEAN] = 90, kept.need[REST] = 80;
}
FOIL_OUT(start)
{
    ms = last = foil_ms();
    if (!foil_kept(&kept, sizeof kept) || kept.magic != MAGIC) { memset(&kept, 0, sizeof kept); hatch_new(); }
    small = foil_letters_open("small"), big = foil_letters_open("big");
    icons = foil_picture_open("icons"), minis = foil_picture_open("minis"), thumbs = foil_picture_open("thumbs");
    /* While nobody looked: hungry little by little, never starving; and one that slept is rested. */
    const int hours = clamp((int) ((foil_now() - kept.seen) / 3600), 0, 48);
    if (kept.seen && kept.form != EGG) {
        kept.need[FOOD] = clamp(kept.need[FOOD] - hours * 6, 15, 100), kept.need[JOY] = clamp(kept.need[JOY] - hours * 5, 20, 100);
        kept.need[CLEAN] = clamp(kept.need[CLEAN] - hours * 4, 20, 100), kept.need[REST] = clamp(kept.need[REST] + (kept.asleep ? hours * 20 : -hours * 3), 15, 100);
    }
    measure();
    say(kept.form == EGG ? "knock" : kept.asleep ? "night" : "hello");
}
FOIL_OUT(resized) { measure(); }

static int growing;        /* the moment it began */
static int next_form(void)
{
    if (kept.form < KID) return kept.form + 1;
    const int *c = kept.care;
    return c[0] >= c[1] && c[0] >= c[2] ? FLOWER : c[1] >= c[2] ? STAR : SUN;
}
static void earn(int xp)
{
    kept.xp += xp;
    if (!growing && !grown() && kept.xp >= GROW[kept.form]) growing = ms, enter(HOME), PLAY(GROWN, 170);
    save();
}
static void feel(int need, int by) { kept.need[need] = clamp(kept.need[need] + by, 0, 100); }

/* ---- where the keys are */
enum { K_FEED, K_PLAY, K_WASH, K_BED, K_BOOK, KEYS };
static const int KEY_ICON[] = {P_APPLE, P_BALL, P_SOAP, P_MOON, P_ALBUM};
static void key_at(int i, int *x, int *y)
{
    if (tall) *x = W / 2 + (i - 2) * 112, *y = 940;
    else if (wide) *x = 940, *y = 68 + i * 116;
    else { static const short AT[][2] = {{76, 334}, {140, 396}, {233, 420}, {326, 396}, {390, 334}}; *x = AT[i][0], *y = AT[i][1]; }
}
static int key_r(void) { return wide ? 48 : 34; }
static int key_hit(void) { for (int i = 0; i < KEYS; i++) { int x, y; key_at(i, &x, &y); if (in_circle(x, y, key_r() + 6)) return i; } return -1; }
/* The way back from a game or a tray. */
static void back_at(int *x, int *y) { if (tall) *x = W - 60, *y = 60; else if (wide) *x = W - 60, *y = 60; else *x = 233, *y = 36; }
static int back_hit(void) { int x, y; back_at(&x, &y); return in_circle(x, y, u(34)); }

/* ---- feeding: a thing from the tray goes to the mouth under the finger */
static const int MEAL[] = {P_APPLE, P_CARROT, P_FISH, P_CAKE};
static int held = -1, meal_x, meal_y;
static void tray_at(int i, int *x, int *y) { if (wide && !tall) *x = 940, *y = 170 + i * 104; else *x = W / 2 + (i * 2 - 3) * (tall ? 60 : 42), *y = tall ? 930 : i == 0 || i == 3 ? 368 : 404; }
static int mouth_y(void) { return pet_y - 50 * big_art; }
static void feeding(void)
{
    if (tapped && back_hit()) { enter(HOME); return; }
    if (tapped && !doing) for (int i = 0; i < 4; i++) { int x, y; tray_at(i, &x, &y); if (in_circle(x, y, u(42))) held = i, foil_tone(620 + i * 60, 60, 35, TONE_SOFT); }
    if (held < 0) return;
    if (down) meal_x = fx, meal_y = fy;
    const int near = (meal_x - pet_x) * (meal_x - pet_x) + (meal_y - mouth_y()) * (meal_y - mouth_y()) < u(74) * u(74);
    if (!lifted && !(near && down)) return;
    const int what = held;
    held = -1;
    if (!near) return;
    if (kept.need[FOOD] > 95) { say_now("full"); look(F_SAD, 900); return; }
    look(F_CHEW, 1700), bites = 3;
    for (int i = 0; i < 7; i++) fly(-1, what == 1 ? RGB(255, 170, 80) : what == 3 ? RGB(255, 226, 230) : RGB(250, 226, 170), pet_x + (i % 2 ? 22 : -22) * big_art, mouth_y() + 4 * big_art, (float) (i % 2 ? 1 + rnd(3) : -1 - rnd(3)), (float) -rnd(3), 500, 2 * big_art);
    say_now("yum");
    PLAY(YUM, 120);
    feel(FOOD, what == 3 ? 18 : 26);
    if (what == 3) feel(JOY, 10);
    kept.care[2]++;
    earn(3);
}

/* ---- washing: the finger rubs the mud away */
static void start_wash(void)
{
    enter(WASH), rubbed = 0;
    static const signed char ON[4][2] = {{-20, -82}, {22, -60}, {-14, -28}, {16, -14}};
    for (int i = 0; i < 4; i++) mud[i][0] = pet_x + ON[i][0] * big_art, mud[i][1] = pet_y + ON[i][1] * big_art, mud_left[i] = 26;
    say_now("wash");
}
static void washing(void)
{
    if (tapped && back_hit()) { enter(HOME); return; }
    if (!down || !(dx || dy)) return;
    if (rnd(2)) fly(-2, 0, fx + rnd(40) - 20, fy + rnd(40) - 20, (float) (rnd(5) - 2) / 2, -1.5f, 700, u(6 + rnd(9)));
    if (ms / 120 != last / 120) foil_tone(1800 + rnd(900), 30, 14, TONE_NOISE);
    int left = 0;
    for (int i = 0; i < 4; i++) {
        if (mud_left[i] > 0 && in_circle(mud[i][0], mud[i][1], u(44)) && !--mud_left[i]) foil_tone(1200 + i * 150, 90, 40, TONE_SOFT), burst(-1, mud[i][0], mud[i][1], 6);
        left += mud_left[i] > 0;
    }
    if (left) return;
    enter(HOME), look(F_HAPPY, 1800), say_now("clean"), PLAY(SPARK, 100), burst(P_STAR, pet_x, pet_y - 60 * big_art, 12);
    kept.need[CLEAN] = 100;
    earn(3);
}

/* ---- the two games */
static int ends, score, spawn;
static struct { float x, y, v; int what, on; } fall[9];
static float runner;
static void over(void)
{
    const int won = clamp(score / 3 + 1, 1, 20);
    kept.stars += won, feel(JOY, 34), feel(REST, -8), feel(CLEAN, -10), feel(FOOD, -6), kept.care[0]++;
    enter(HOME), look(F_HAPPY, 2200), say_now("good"), PLAY(GROWN, 110);
    for (int i = 0; i < clamp(won, 3, 10); i++) fly(P_STAR, 0, pet_x + rnd(160) - 80, pet_y - 40 * big_art, (float) (rnd(7) - 3), (float) -(5 + rnd(4)), 1200, 0);
    earn(6);
}
static void start_game(int which)
{
    enter(which), score = 0, ends = ms + 30000, spawn = ms + 900, runner = (float) W / 2;
    memset(fall, 0, sizeof fall);
    asked = P_RED + rnd(3);
    say_now(which == CATCH ? "catch" : asked == P_RED ? "red" : asked == P_BLUE ? "blue" : "yellow");
}
static int ground(void) { return tall ? 860 : wide ? 560 : 392; }
static void catching(void)
{
    if (tapped && back_hit()) { over(); return; }
    if (down) runner += ((float) fx - runner) * .35f;
    const int side = wide ? 90 : 96;
    if (runner < (float) side) runner = (float) side;
    if (runner > (float) (W - side)) runner = (float) (W - side);
    if (ms > spawn && ms < ends - 1500) for (int i = 0; i < LEN(fall); i++) if (!fall[i].on) {
        static const int KIND[] = {P_APPLE, P_BERRY, P_CARROT, P_STAR, P_ROCK, P_APPLE, P_BERRY};
        const int room = wide ? 100 : 110;
        fall[i].on = 1, fall[i].what = KIND[rnd(LEN(KIND))], fall[i].x = (float) (room + rnd(W - room * 2)), fall[i].y = (float) -u(20), fall[i].v = (float) u(4 + rnd(3)) * (tall ? 1.4f : 1) + (float) (30000 - (ends - ms)) / 9000;
        spawn = ms + 380 + rnd(420) - (30000 - (ends - ms)) / 150;
        break;
    }
    const int mouth = ground() - u(80);
    for (int i = 0; i < LEN(fall); i++) if (fall[i].on) {
        fall[i].y += fall[i].v;
        if (fall[i].y > (float) (mouth - u(26)) && fall[i].y < (float) (mouth + u(40)) && fabsf(fall[i].x - runner) < (float) u(54)) {
            fall[i].on = 0;
            if (fall[i].what == P_ROCK) score = clamp(score - 2, 0, 999), look(F_SAD, 700), foil_tone(150, 200, 50, TONE_SQUARE);
            else score += fall[i].what == P_STAR ? 3 : 1, look(F_CHEW, 260), foil_tone(fall[i].what == P_STAR ? 1568 : 880 + rnd(3) * 110, 80, 42, TONE_SOFT), burst(-1, (int) fall[i].x, (int) fall[i].y, fall[i].what == P_STAR ? 7 : 4);
        } else if (fall[i].y > (float) (ground() + u(10))) fall[i].on = 0;
    }
    if (ms > ends) over();
}
static void popping(void)
{
    if (tapped && back_hit()) { over(); return; }
    if (ms > spawn && ms < ends - 1200) for (int i = 0; i < LEN(fall); i++) if (!fall[i].on) {
        const int room = wide ? 110 : 120;
        fall[i].on = 1, fall[i].what = rnd(5) < 2 ? asked : P_RED + rnd(3), fall[i].x = (float) (room + rnd(W - room * 2)), fall[i].y = (float) (H + u(40)), fall[i].v = (float) u(2 + rnd(3)) * (tall ? 1.5f : 1);
        spawn = ms + 420 + rnd(300);
        break;
    }
    for (int i = LEN(fall) - 1; i >= 0; i--) if (fall[i].on) {
        fall[i].y -= fall[i].v;
        if (fall[i].y < (float) -u(50)) { fall[i].on = 0; continue; }
        if (!tapped || !in_circle((int) (fall[i].x + sinf((float) ms / 400 + (float) i) * 9), (int) fall[i].y, u(48))) continue;
        tapped = 0;
        if (fall[i].what != asked) { foil_tone(180, 160, 45, TONE_SQUARE), fall[i].v += 2; continue; }
        fall[i].on = 0, score += 2, foil_tone(500, 40, 60, TONE_NOISE), PLAY(COIN, 60), burst(-1, (int) fall[i].x, (int) fall[i].y, 9);
        if (score % 10 == 0) { const int old = asked; while ((asked = P_RED + rnd(3)) == old) {} say_now(asked == P_RED ? "red" : asked == P_BLUE ? "blue" : "yellow"); }
    }
    if (ms > ends) over();
}

/* ---- the book: whom one met, and where to live */
static void form_at(int i, int *x, int *y)
{
    if (wide && !tall) { *x = W / 2 + (i * 2 - 5) * 66, *y = 200; return; }
    *x = W / 2 + (i % 3 - 1) * (tall ? 150 : 84), *y = tall ? 300 + i / 3 * 160 : 112 + i / 3 * 78;
}
static void home_at(int i, int *x, int *y) { if (wide) *x = W / 2 + (i * 2 - 3) * 68, *y = tall ? 660 : 400; else *x = W / 2 + (i * 2 - 3) * 44, *y = 300; }
static void booking(void)
{
    if (!tapped) return;
    if (back_hit()) { enter(HOME); return; }
    for (int i = 0; i < PLACES; i++) {
        int x, y;
        home_at(i, &x, &y);
        if (!in_circle(x, y, u(44))) continue;
        if (!(kept.owned >> i & 1)) {
            if (kept.stars < PRICE[i]) { say_now("poor"), PLAY(SAD, 110); return; }
            kept.stars -= PRICE[i], kept.owned |= 1 << i, say_now("buy"), PLAY(GROWN, 90);
        } else foil_tone(740, 70, 40, TONE_SOFT);
        kept.place = i, open_art(), save();
        return;
    }
    if (grown() && in_circle(W / 2, tall ? 820 : wide ? 530 : 402, u(46))) { hatch_new(), open_art(), enter(HOME), say_now("again"), say("knock"), PLAY(OPEN, 140), save(); }
}

static void home(void)
{
    if (growing) {
        if (ms - growing > 2600) {
            kept.form = next_form(), kept.met |= 1 << kept.form, growing = 0, open_art();
            if (kept.form == BABY) kept.xp = 0, say_now("hatch"); else say_now("grow");
            look(F_HAPPY, 2600), burst(P_STAR, pet_x, pet_y - 60 * big_art, 22), PLAY(SPARK, 130), save();
        }
        return;
    }
    const int on_pet = fx > pet_x - 56 * big_art && fx < pet_x + 56 * big_art && fy > pet_y - 124 * big_art && fy < pet_y;
    if (tapped) {
        const int key = key_hit();
        if (kept.form == EGG) {
            if (key == K_BOOK) enter(BOOK), PLAY(OPEN, 80);
            else if (on_pet) look(1, 300), foil_tone(392 + kept.xp * 60, 90, 45, TONE_SOFT), burst(-1, fx, fy, 4), earn(1);
            return;
        }
        if (kept.asleep) {
            if (on_pet || key == K_BED) kept.asleep = 0, look(F_HAPPY, 1500), say_now(kept.need[REST] > 60 ? "morning" : "sleepy"), PLAY(OPEN, 140), save();
            return;
        }
        if (key >= 0) {
            foil_tone(660 + key * 70, 60, 35, TONE_SOFT);
            if (key == K_FEED) enter(FEED), held = -1;
            else if (key == K_PLAY) enter(GAMES);
            else if (key == K_WASH) start_wash();
            else if (key == K_BOOK) enter(BOOK);
            else kept.asleep = 1, kept.care[1]++, say_now("night"), PLAY(LULL, 330), earn(2);
            return;
        }
        if (on_pet) look(F_HAPPY, 900), hop = 1, foil_tone(880, 70, 35, TONE_SOFT), fly(P_HEART, 0, fx, fy - 20, 0, -2.4f, 1000, 0);
    }
    /* Stroking it. */
    if (down && !tapped && on_pet && !kept.asleep && kept.form != EGG && (dx * dx + dy * dy > 9) && ++rubbed % 9 == 0) {
        look(F_HAPPY, 500), fly(P_HEART, 0, fx + rnd(30) - 15, fy - 20, (float) (rnd(3) - 1), -2.4f, 1000, 0);
        if (rubbed % 45 == 0) feel(JOY, 3), foil_sound_on(SOUND_VOICE) ? (void) 0 : say("love");
    }
    /* Now and then it says what it would like. */
    static int asked_at;
    if (kept.form != EGG && !kept.asleep && ms - asked_at > 25000) {
        asked_at = ms;
        static const char *const WISH[] = {"hungry", NULL, "dirty", "sleepy"};
        int worst = 0;
        for (int i = 1; i < NEEDS; i++) if (kept.need[i] < kept.need[worst]) worst = i;
        if (kept.need[worst] < 40 && WISH[worst]) say(WISH[worst]), look(F_SAD, 2200);
    }
}

FOIL_OUT(update)
{
    static int turn;
    const int at = foil_touch();
    ms = foil_ms();
    tapped = lifted = dx = dy = 0;
    if (at >= 0) {
        const int x = at & 0xffff, y = at >> 16;
        if (down) dx = x - fx, dy = y - fy; else tapped = 1, from_x = x, from_y = y;
        fx = x, fy = y, down = 1;
    } else if (down) down = 0, lifted = 1;
    if (doing && ms - doing_at > doing_for) doing = 0;
    if (hop > 0) hop = hop > 14 ? 0 : hop + 1;
    for (int i = 0; i < LEN(bit); i++) if (bit[i].until >= ms) bit[i].x += bit[i].vx, bit[i].y += bit[i].vy, bit[i].vy += bit[i].icon == -1 || bit[i].icon == P_STAR ? .28f : 0;
    /* A quarter of a minute costs a little. */
    if (ms - turn > 15000 && kept.form != EGG) {
        turn = ms;
        if (kept.asleep) feel(REST, 6); else feel(REST, -1);
        feel(FOOD, -1), feel(JOY, -1), feel(CLEAN, -1), save();
    }
    switch (screen) {
    case HOME: home(); break;
    case FEED: feeding(); break;
    case WASH: washing(); break;
    case GAMES:
        if (tapped) { if (back_hit()) enter(HOME); else if (in_circle(W / 2 - u(76), H / 2, u(68))) start_game(CATCH); else if (in_circle(W / 2 + u(76), H / 2, u(68))) start_game(POP); }
        break;
    case CATCH: catching(); break;
    case POP: popping(); break;
    default: booking();
    }
    sounds();
    last = ms;
}

/* ---- drawing */
#define INK RGB(62, 48, 60)
#define CREAM RGB(255, 248, 230)
static void key(int x, int y, int r, int icon, int level)
{
    disc(x, y + 4, r, RGB(120, 92, 84), 150), disc(x, y, r, INK, 255), disc(x, y, r - 3, CREAM, 255);
    /* The dish fills with how well that is. */
    if (level >= 0) {
        const int color = level < 35 ? RGB(255, 128, 110) : level < 65 ? RGB(255, 208, 96) : RGB(150, 220, 130), h = (r - 5) * 2 * level / 100;
        for (int k = 0; k < 8; k++) {
            /* A disc cut flat, out of eight bands that keep to its round. */
            const int y0 = y + r - 5 - h * (k + 1) / 8, y1 = y + r - 5 - h * k / 8, d = (y0 + y1) / 2 - y, half = (int) sqrtf((float) ((r - 5) * (r - 5) - d * d));
            if (y1 > y0) box(x - half, y0, half * 2, y1 - y0, 0, color, 255);
        }
    }
    picture(wide ? minis : icons, icon, x, y, wide ? 2 : 1, -1);
}
static void back_key(void) { int x, y; back_at(&x, &y); const int r = u(24); disc(x, y, r, INK, 255), disc(x, y, r - 3, CREAM, 255); box(x - r / 3, y - 2, r * 2 / 3, 5, 2, INK, 255); for (int i = 0; i < 4; i++) box(x - r / 3 + i * 2, y - 2 - i * 2, 4, 5 + i * 4, 1, INK, 255); }
static void purse(int cx, int y)
{
    char s[16];
    snprintf(s, sizeof s, "%d", kept.stars);
    const int w = foil_letters_width(small, s, 1) + u(52);
    box(cx - w / 2, y, w, u(36), u(18), INK, 210), picture(minis, P_STAR, cx - w / 2 + u(20), y + u(18), 1, -1), words(small, s, cx + u(12), y + (u(36) - foil_letters_height(small)) / 2, RGB(255, 236, 170));
}
static void pet(int x, int y, int scale)
{
    const int size = foil_picture_size(sheet), h = (size >> 16) * scale;
    int f;
    if (kept.form == EGG) {
        f = growing ? 4 : doing ? 1 + (ms / 90) % 2 : kept.xp >= 5 ? 3 : 0;
        if (kept.xp >= 5 && doing && !growing) f = 3, x += ms / 60 % 2 * 6 - 3;
    } else if (kept.asleep) f = F_SLEEP + (int) (1.5f + 1.49f * sinf((float) ms / 900));
    else if (doing == F_HAPPY) f = F_HAPPY + (ms - doing_at) / 170 % 2, y -= (ms - doing_at) / 170 % 2 * u(14);
    else if (doing == F_CHEW) f = F_CHEW + (ms - doing_at) / 150 % 2;
    else if (doing == F_SAD) f = F_SAD + (ms - doing_at) / 500 % 2;
    else if (screen == FEED && held >= 0) f = F_EAT;
    else if (screen == WASH && down) f = F_HAPPY;
    else f = ms % 3700 < 150 ? F_BLINK : F_IDLE + (int) (1.5f + 1.49f * sinf((float) ms / 620));
    static const signed char WIDE[] = {30, 27, 36, 36, 36, 36};
    const int half = (kept.asleep ? 46 : WIDE[kept.form]) * scale;
    static const signed char ROUND[] = {60, 86, 100, 100, 86, 60};
    for (int i = 0; i < LEN(ROUND); i++) { const int part = half * ROUND[i] / 100 / scale * scale; box(x - part, y + (i * 2 - 6) * scale, part * 2, 2 * scale, 0, RGB(30, 40, 30), 70); }
    /* The change: it flickers white, faster and faster. */
    const int age = ms - growing, white = growing && (age > 2000 || age % (400 - age / 7) < (400 - age / 7) / 2) ? 0xffff : -1;
    picture(sheet, clamp(f, 0, foil_picture_frames(sheet) - 1), x, y - h / 2 + 4 * scale, scale, white);
}
static void bits(void)
{
    for (int i = 0; i < LEN(bit); i++) {
        if (bit[i].until < ms) continue;
        const int x = (int) bit[i].x, y = (int) bit[i].y;
        if (bit[i].icon >= 0) picture(minis, bit[i].icon, x, y, wide ? 2 : 1, -1);
        else if (bit[i].icon == -2) disc(x, y, bit[i].r, RGB(240, 250, 255), 170), disc(x - bit[i].r / 3, y - bit[i].r / 3, bit[i].r / 4 + 1, 0xffff, 255);
        else box(x - bit[i].r / 2, y - bit[i].r / 2, bit[i].r, bit[i].r, 1, bit[i].color, 255);
    }
}
static void bubble(const char *s, int cx, int y) { const int w = foil_letters_width(small, s, 1) + u(36), h = u(42); box(cx - w / 2, y, w, h, h / 2, INK, 255), box(cx - w / 2 + 3, y + 3, w - 6, h - 6, h / 2 - 3, CREAM, 255), words(small, s, cx, y + (h - foil_letters_height(small)) / 2, INK); }

FOIL_OUT(draw)
{
    char s[40];
    count = 0;
    if (screen == CATCH || screen == POP) {
        if (screen == CATCH) pet((int) runner, ground(), wide ? 2 : 1);
        for (int i = 0; i < LEN(fall); i++) if (fall[i].on) picture(icons, fall[i].what, (int) (fall[i].x + (screen == POP ? sinf((float) ms / 400 + (float) i) * 9 : 0)), (int) fall[i].y, screen == POP || wide ? 2 : 1, -1);
        bits();
        /* How long, and how many. */
        const int bw = u(180), left = clamp(ends - ms, 0, 30000), bx = W / 2 - bw / 2, by = wide ? 34 : 70;
        box(bx - 3, by - 3, bw + 6, u(16) + 6, u(8) + 3, INK, 255), box(bx, by, u(16) + (bw - u(16)) * left / 30000, u(16), u(8), left < 6000 ? RGB(255, 120, 100) : RGB(150, 220, 130), 255);
        snprintf(s, sizeof s, "%d", score), words(big, s, W / 2, by + u(18), INK), words(big, s, W / 2 - 2, by + u(18) - 2, 0xffff);
        if (screen == POP) picture(icons, asked, W / 2 + bw / 2 + u(32), by + u(16), 1, -1);
        back_key();
        show();
        return;
    }
    if (screen == BOOK) {
        thing_t *t = put(T_SHADE, 0, 0, W, H);
        t->a = RGB(48, 36, 60), t->b = 190;
        for (int i = 0; i < FORMS; i++) {
            int x, y;
            form_at(i, &x, &y);
            const int met = kept.met >> i & 1;
            disc(x, y, u(36), met ? CREAM : RGB(90, 76, 100), 255);
            picture(thumbs, i, x, y, 1, met ? -1 : RGB(56, 44, 66));
            if (i == kept.form) rim(x, y, u(38), 4, RGB(255, 208, 96));
        }
        if (wide) for (int i = 0; i < FORMS; i++) { int x, y; form_at(i, &x, &y); words(small, kept.met >> i & 1 ? FORM_NAME[i] : "???", x, y + 52, CREAM); }
        for (int i = 0; i < PLACES; i++) {
            int x, y;
            home_at(i, &x, &y);
            const int own = kept.owned >> i & 1;
            box(x - u(40), y - u(32), u(80), u(64), u(16), i == kept.place ? RGB(255, 208, 96) : INK, 255);
            picture(thumbs, FORMS + i, x, y, 1, -1);
            if (!own) { box(x - u(36), y - u(28), u(72), u(56), u(12), RGB(30, 24, 40), 150); snprintf(s, sizeof s, "%d", PRICE[i]); picture(minis, P_STAR, x - u(14), y, 1, -1), words(small, s, x + u(14), y - foil_letters_height(small) / 2, 0xffff); }
            else if (wide) words(small, PLACE_NAME[i], x, y + 48, CREAM);
        }
        purse(W / 2, tall ? 140 : wide ? 60 : 342);
        if (grown()) bubble("새 알 받기", W / 2, (tall ? 820 : wide ? 530 : 402) - u(21));
        back_key();
        show();
        return;
    }
    if (kept.asleep) { pet(pet_x, pet_y, big_art); thing_t *t = put(T_SHADE, 0, 0, W, H); t->a = RGB(20, 20, 70), t->b = 130; }
    else if (screen != GAMES) {
        const float t = hop > 0 ? sinf(hop / 14 * 3.1416f) : 0;
        pet(pet_x, pet_y - (int) (t * (float) u(26)), big_art);
    }
    if (kept.asleep) for (int i = 0; i < 3; i++) { const int age = (ms / 14 + i * 60) % 180; words(age > 100 ? big : small, "z", pet_x + u(66) + age / 4, pet_y - 84 * big_art - age / 2, RGB(230, 236, 255)); }
    if (kept.need[CLEAN] < 45 && screen == HOME && kept.form != EGG && !kept.asleep) picture(icons, P_MUD, pet_x - 26 * big_art, pet_y - 34 * big_art, wide ? 2 : 1, -1), picture(icons, P_MUD, pet_x + 18 * big_art, pet_y - 16 * big_art, 1, -1);
    if (screen == WASH) for (int i = 0; i < 4; i++) if (mud_left[i] > 0) picture(icons, P_MUD, mud[i][0], mud[i][1], mud_left[i] > 13 && wide ? 2 : 1, -1);
    if (screen == WASH && down) picture(icons, P_SOAP, fx, fy, wide ? 2 : 1, -1);
    if (screen == FEED) {
        for (int i = 0; i < 4; i++) { int x, y; tray_at(i, &x, &y); disc(x, y, u(39), INK, 255), disc(x, y, u(39) - 3, CREAM, 255); if (held != i) picture(wide ? minis : icons, MEAL[i], x, y, wide ? 3 : 1, -1); }
        if (held >= 0) picture(icons, MEAL[held], meal_x, meal_y, 2, -1);
    }
    if (screen == GAMES) for (int i = 0; i < 2; i++) {
        const int x = W / 2 + (i ? 1 : -1) * u(76), y = H / 2;
        disc(x, y + 5, u(66), RGB(60, 40, 50), 150), disc(x, y, u(66), INK, 255), disc(x, y, u(66) - 4, i ? RGB(190, 226, 255) : RGB(255, 226, 170), 255);
        picture(icons, i ? P_RED : P_APPLE, x - (i ? u(16) : 0), y - u(18), 2, -1);
        if (i) picture(icons, P_BLUE, x + u(20), y - u(12), 2, -1);
        words(small, i ? "풍선 팡" : "과일 받기", x, y + u(22), INK);
    }
    bits();
    if (screen == HOME && !growing) {
        for (int i = 0; i < KEYS; i++) {
            int x, y;
            key_at(i, &x, &y);
            if (kept.form == EGG && i != K_BOOK) continue;
            static const int OF[] = {FOOD, JOY, CLEAN, REST};
            if (!kept.asleep || i == K_BED) key(x, y, key_r(), KEY_ICON[i], i < K_BOOK ? kept.need[OF[i]] : -1);
        }
        /* The name, how far it is to the next form, and the stars. */
        const int top = tall ? 96 : wide ? 24 : 24, cx = wide && !tall ? 500 : W / 2;
        if (kept.form == EGG) bubble("톡톡 두드려요", cx, top + u(8));
        else if (!kept.asleep) {
            purse(cx, top);
            if (wide) {
                bubble(FORM_NAME[kept.form], cx - 190, top);
                const int from = kept.form == BABY ? 0 : GROW[kept.form == KID ? 1 : 2], to = grown() ? from : GROW[kept.form], part = grown() ? 100 : clamp((kept.xp - from) * 100 / (to - from), 0, 100);
                box(cx + 92, top + 14, 186, 22, 11, INK, 255), box(cx + 95, top + 17, 16 + 164 * part / 100, 16, 8, RGB(255, 170, 190), 255);
            }
        }
    }
    if (screen != HOME) back_key();
    show();
}
