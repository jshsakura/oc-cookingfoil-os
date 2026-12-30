/* Pick a mood and tap: the glass fills like a cup, and the days are kept on a calendar. After the phone app of the
 * same name (jshsakura/mood-clicker), laid out anew for a round glass.
 *
 * A frame is a list of things with their boxes, and the water. Only what differs from the frame before is drawn. */
#include "foil.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phrases.h"

#define LEN(a) ((int) (sizeof(a) / sizeof *(a)))
enum { HAPPY, EXCITED, ANGRY, SAD, ANXIOUS, MOODS };
enum { PICK, TAP, MONTH, DAY };
static const char *const NAME[] = {"행복해요", "설레요", "화나요", "슬퍼요", "불안해요"};
static const int TONE[] = {RGB(255, 209, 102), RGB(255, 150, 194), RGB(255, 132, 112), RGB(122, 180, 255), RGB(184, 160, 255)};
/* Darkened alone they turn to mud, yellow first: far down each has a full colour of its own. */
static const int DEPTH[] = {RGB(84, 48, 0), RGB(72, 8, 48), RGB(76, 14, 8), RGB(6, 32, 84), RGB(38, 18, 88)};
/* It is dark all over: a mood is its own light on black, a little of it or much (tint()). */
#define GROUND RGB(0, 0, 0)
#define SURFACE RGB(30, 30, 34)
#define LINE RGB(46, 46, 52)
#define INK RGB(244, 244, 246)
#define INK2 RGB(204, 204, 212)
#define MUTED RGB(154, 154, 164)
#define FAINT RGB(104, 104, 114)
#define STAMP RGB(255, 112, 92)

/* ---- what is kept: a line for each day, the oldest first */
#define MAGIC 0x4d4f4f44
#define DAYS 1200
typedef struct { uint16_t day, count[MOODS]; uint8_t last, stamp; } day_t; /* last: the mood tapped last, who wins a draw */
static struct { int32_t magic, count; day_t all[DAYS]; } book;
static int unsaved, saved_at;

static foil_slot_t slot;
static int W, H, wide, tall, dial_x, dial_y, month_x, month_y;
static int small, mid, big, huge, faces, icons, label, title; /* label and title are larger on the wide glass */
static int ms, last_ms, screen, mood, since;
static int fx, fy, down, tapped;

#define Z(v) (wide ? (v) * 13 / 10 : (v))
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int rnd(int n) { return (int) ((unsigned) foil_random() % (unsigned) n); }
static int near(int x, int y, int r) { return (fx - x) * (fx - x) + (fy - y) * (fy - y) < r * r; }
static int mix(int a, int b, int part) /* of 100 of b */
{
    const int r = (a >> 11) + ((b >> 11) - (a >> 11)) * part / 100, g = (a >> 5 & 63) + ((b >> 5 & 63) - (a >> 5 & 63)) * part / 100, l = (a & 31) + ((b & 31) - (a & 31)) * part / 100;
    return r << 11 | g << 5 | l;
}

static int tint(int of, int part) { return part < 24 ? mix(GROUND, DEPTH[of], part * 100 / 24) : mix(DEPTH[of], TONE[of], (part - 24) * 100 / 76); }

/* ---- days */
static int today(void) { return (int) (foil_now() / 86400); }
static void date_of(int day, int *y, int *m, int *d)
{
    const int z = day + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1, *m = mp < 10 ? mp + 3 : mp - 9, *y = yoe + era * 400 + (*m <= 2);
}
static int day_of(int y, int m, int d)
{
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static int weekday(int day) { return (day + 4) % 7; } /* 0: Sunday */
static day_t *find(int day) { for (int i = book.count; i--;) if (book.all[i].day == day) return &book.all[i]; return NULL; }
static day_t *of_today(void)
{
    const int day = today();
    day_t *d = find(day);
    if (d) return d;
    if (book.count == DAYS) memmove(book.all, book.all + 1, sizeof *book.all * (size_t) --book.count);
    /* The clock may have been wrong before: they stay in their order. */
    int at = book.count++;
    while (at && book.all[at - 1].day > day) book.all[at] = book.all[at - 1], at--;
    memset(&book.all[at], 0, sizeof *book.all);
    book.all[at].day = (uint16_t) day;
    return &book.all[at];
}
static int total(const day_t *d) { int n = 0; for (int i = 0; d && i < MOODS; i++) n += d->count[i]; return n; }
static int most(const day_t *d) { int m = d->last; for (int i = 0; i < MOODS; i++) if (d->count[i] > d->count[m]) m = i; return m; }
static void save(void) { if (unsaved) foil_keep(&book, 8 + (uint32_t) book.count * sizeof(day_t)), unsaved = 0; saved_at = ms; }

/* ---- the things of a frame */
enum { T_NONE, T_PICTURE, T_BOX, T_WORDS, T_FRAME, T_LINE };
typedef struct { int a, b, c, d; short kind, x, y, w, h, none; char words[44]; } thing_t;
#define MOST 170
static thing_t now_[MOST], was[MOST];
static int count, was_count, everything = 1;
/* By whole numbers, not by bytes: the program is interpreted, so every step of a loop counts. */
enum { NUMBERS = sizeof(thing_t) / sizeof(int) };
_Static_assert(sizeof(thing_t) % sizeof(int) == 0, "it is copied by whole numbers");
static int is_same(const thing_t *a, const thing_t *b)
{
    const int *p = (const int *) a, *q = (const int *) b;
    for (int i = 0; i < NUMBERS; i++) if (p[i] != q[i]) return 0;
    return 1;
}
static void copy(thing_t *to, const thing_t *from)
{
    int *p = (int *) to;
    const int *q = (const int *) from;
    for (int i = 0; i < NUMBERS; i++) p[i] = q[i];
}

static thing_t *put(int kind, int x, int y, int w, int h)
{
    thing_t *t = &now_[count < MOST ? count++ : MOST - 1];
    for (int i = 0; i < NUMBERS; i++) ((int *) t)[i] = 0;
    t->kind = (short) kind, t->x = (short) x, t->y = (short) y, t->w = (short) w, t->h = (short) h;
    return t;
}
static void picture(int of, int frame, int cx, int cy, int tint)
{
    const int size = foil_picture_size(of), w = size & 0xffff, h = size >> 16;
    thing_t *t = put(T_PICTURE, cx - w / 2, cy - h / 2, w, h);
    t->a = of, t->b = frame, t->d = tint;
}
static void box(int x, int y, int w, int h, int r, int color, int alpha) { thing_t *t = put(T_BOX, x, y, w, h); t->a = r, t->b = color, t->c = alpha; }
static void disc(int x, int y, int r, int color) { box(x - r, y - r, r * 2, r * 2, r, color, 255); }
static void rim(int x, int y, int r, int thick, int color) { thing_t *t = put(T_FRAME, x - r, y - r, r * 2, r * 2); t->a = r, t->b = color, t->c = thick; }
static void stroke(int x0, int y0, int x1, int y1, int thick, int color)
{
    const int x = x0 < x1 ? x0 : x1, y = y0 < y1 ? y0 : y1;
    thing_t *t = put(T_LINE, x - thick, y - thick, (x0 < x1 ? x1 - x0 : x0 - x1) + thick * 2, (y0 < y1 ? y1 - y0 : y0 - y1) + thick * 2);
    t->a = x0 << 16 | y0, t->b = x1 << 16 | y1, t->c = thick, t->d = color;
}
static void words(int font, const char *s, int cx, int cy, int color)
{
    const int w = foil_letters_width(font, s, 1), h = foil_letters_height(font);
    thing_t *t = put(T_WORDS, cx - w / 2, cy - h / 2, w, h);
    t->a = font, t->b = color;
    snprintf(t->words, sizeof t->words, "%s", s);
}
static int shake, was_shaken; /* aside, for the moment it is full */
static void draw_thing(const thing_t *of)
{
    thing_t moved;
    const thing_t *t = of;
    if (shake) {
        moved = *of, moved.x += (short) shake, t = &moved;
        if (moved.kind == T_LINE) moved.a += shake * 65536, moved.b += shake * 65536;
    }
    if (t->kind == T_PICTURE) foil_picture(t->a, t->b, t->x, t->y, 1, 0, t->d);
    else if (t->kind == T_BOX) foil_box(t->x, t->y, t->w, t->h, t->a, t->b, t->c);
    else if (t->kind == T_FRAME) foil_frame(t->x, t->y, t->w, t->h, t->a, t->c, t->b);
    else if (t->kind == T_WORDS) foil_text(t->a, t->words, t->x, t->y, 1, t->b);
    else if (t->kind == T_LINE) foil_line(t->a >> 16, t->a & 0xffff, t->b >> 16, t->b & 0xffff, t->c, t->d);
}

/* ---- the water: a row of springs over a level */
#define SPRINGS 48
static float swing[SPRINGS + 1], speed[SPRINGS + 1], level, seen;
static short surface[SPRINGS + 1], surface_was[SPRINGS + 1], behind[SPRINGS + 1], behind_was[SPRINGS + 1]; /* behind: a second wave, a little higher and later */
static int is_wet, was_wet, wet_mood;
static void flow(void)
{
    /* Three small steps, or the stiff ones run away. */
    for (int s = 0; s < 3; s++) {
        for (int i = 0; i <= SPRINGS; i++) {
            const float l = swing[i ? i - 1 : 0], r = swing[i < SPRINGS ? i + 1 : SPRINGS];
            speed[i] += (-8 * swing[i] + 1100 * (l + r - 2 * swing[i]) - 1.5f * speed[i]) / 90;
        }
        for (int i = 0; i <= SPRINGS; i++) swing[i] += speed[i] / 90;
    }
}
static void push(int x, float by)
{
    const float at = (float) x * SPRINGS / (float) W;
    static float bell[13];
    if (!bell[0]) for (int i = 0; i < LEN(bell); i++) bell[i] = expf(-(float) (i * i) / 18);
    const int mid_ = (int) (at + .5f);
    for (int i = clamp(mid_ - 12, 0, SPRINGS); i <= SPRINGS && i <= mid_ + 12; i++) speed[i] += by * bell[abs(i - mid_)];
    /* What goes down there comes up elsewhere. */
    float mean = 0;
    for (int i = 0; i <= SPRINGS; i++) mean += speed[i];
    mean /= SPRINGS + 1;
    for (int i = 0; i <= SPRINGS; i++) speed[i] -= mean;
}
static int over(const short *of, int x) /* the height of that wave over this dot */
{
    const int p = x * SPRINGS, i = clamp(p / W, 0, SPRINGS - 1), f = p - i * W;
    return of[i] + (of[i + 1] - of[i]) * f / W;
}
static int height_at(int x) { return over(surface, x); }

typedef struct { int x0, y0, x1, y1; } area_t;
static area_t dirty[20];
static int dirty_count;
static void spoil(int x, int y, int w, int h)
{
    area_t a = {clamp(x - 1, 0, W), clamp(y - 1, 0, H), clamp(x + w + 1, 0, W), clamp(y + h + 1, 0, H)};
    if (a.x0 >= a.x1 || a.y0 >= a.y1) return;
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
static short front_y[1024 / 4 + 3], back_y[1024 / 4 + 3];
static int top_y, foot_y;
enum { GLOWS = 36 }; /* how deep the light goes */
static void water(const area_t *d)
{
    /* The light is at the top of the water and goes out on the way down. */
    static const struct { int down, part; } GLOW[] = {{0, 50}, {13, 27}};
    int lit[LEN(GLOW)];
    for (int i = 0; i < LEN(GLOW); i++) lit[i] = tint(wet_mood, GLOW[i].part);
    const int body = tint(wet_mood, 12), far = tint(wet_mood, 9);
    int top = top_y, foot = foot_y;
    if (d->y1 <= top - 2) return;
    foot += GLOWS;
    if (foot < d->y1) foil_box(d->x0, foot, d->x1 - d->x0, d->y1 - foot, 0, body, 255);
    if (d->y0 > foot + 3) return;
    for (int x = d->x0 & ~7; x < d->x1; x += 8) {
        const int c = x >> 2, low = (front_y[c] + front_y[c + 1]) >> 1;
        for (int k = 0; k < 2; k++) {
            const int y = front_y[c + k], b = back_y[c + k];
            if (b < y) foil_box(x + k * 4, b, 4, y - b, 0, far, 255);
            foil_box(x + k * 4, y, 4, GLOW[1].down + 8, 0, lit[0], 255);
        }
        /* Further down the steps are not seen, so they are twice as wide. */
        for (int i = 1; i < LEN(GLOW); i++) foil_box(x, low + GLOW[i].down, 8, (i + 1 < LEN(GLOW) ? GLOW[i + 1].down : GLOWS) - GLOW[i].down, 0, lit[i], 255);
        if (low + GLOWS < foot) foil_box(x, low + GLOWS, 8, foot - low - GLOWS, 0, body, 255);
    }
    for (int i = d->x0 * SPRINGS / W; i < SPRINGS && i * W / SPRINGS < d->x1; i++) foil_line(i * W / SPRINGS, surface[i], (i + 1) * W / SPRINGS, surface[i + 1], 3, TONE[wet_mood]);
}
static void measure_water(void)
{
    top_y = H, foot_y = 0;
    for (int i = 0; i <= SPRINGS; i++) {
        if (surface[i] < top_y) top_y = surface[i];
        if (behind[i] < top_y) top_y = behind[i];
        if (surface[i] > foot_y) foot_y = surface[i];
    }
    for (int i = 0; i < W / 4 + 3; i++) front_y[i] = (short) height_at(i * 4 + 2), back_y[i] = (short) over(behind, i * 4 + 2);
}
static void show(void)
{
    dirty_count = 0;
    if (is_wet) measure_water();
    for (int i = 0; i < count || i < was_count; i++) {
        const thing_t none = {0}, *a = i < count ? &now_[i] : &none, *b = i < was_count ? &was[i] : &none;
        if (is_same(a, b)) continue;
        spoil(a->x, a->y, a->w, a->h), spoil(b->x, b->y, b->w, b->h);
    }
    if (is_wet != was_wet || shake || was_shaken) everything = 1;
    was_shaken = shake;
    /* Of the water in strips, so that a small wave does not draw all of its width. */
    if (is_wet && !everything) for (int from = 0; from < SPRINGS; from += 8) {
        int lo = H, hi = 0, moved = 0;
        for (int i = from; i <= from + 8; i++) {
            const int four[] = {surface[i], surface_was[i], behind[i], behind_was[i]};
            moved |= four[0] != four[1] || four[2] != four[3];
            for (int k = 0; k < 4; k++) { if (four[k] < lo) lo = four[k]; if (four[k] > hi) hi = four[k]; }
        }
        if (!moved) continue;
        spoil(from * W / SPRINGS - 2, lo - 4, 8 * W / SPRINGS + 4, hi - lo + 9 + GLOWS);
    }
    if (everything) dirty[0] = (area_t) {0, 0, W, H}, dirty_count = 1, everything = 0;
    for (int k = 0; k < dirty_count; k++) {
        const area_t *d = &dirty[k];
        foil_clip(d->x0, d->y0, d->x1 - d->x0, d->y1 - d->y0);
        foil_box(d->x0, d->y0, d->x1 - d->x0, d->y1 - d->y0, 0, GROUND, 255);
        if (is_wet) water(d);
        for (int i = 0; i < count; i++) { const thing_t *t = &now_[i]; if (t->x <= d->x1 && t->x + t->w >= d->x0 && t->y <= d->y1 && t->y + t->h >= d->y0) draw_thing(t); }
    }
    for (int i = 0; i < count; i++) copy(&was[i], &now_[i]);
    was_count = count;
    if (is_wet) for (int i = 0; i <= SPRINGS; i++) surface_was[i] = surface[i], behind_was[i] = behind[i];
    was_wet = is_wet;
}

/* ---- the words that come up under the finger */
static struct { const char *s; float x, y; int from, until, font; } pop[3];
static unsigned char lately[24];
static int lately_at;
static void say(int x, int y, int stage)
{
    int which = rnd(stage == 2 ? 18 : 44);
    for (int tries = 0; stage < 2 && tries < 12 && memchr(lately, which + stage * 44 + 1, sizeof lately); tries++) which = rnd(44);
    lately[lately_at++ % LEN(lately)] = (unsigned char) (which + stage * 44 + 1);
    const char *s = PHRASE[mood][stage][which];
    if (!s) return;
    int at = 0;
    for (int i = 0; i < LEN(pop); i++) { if (pop[i].until > ms + 420 && stage < 2) pop[i].until = ms + 420; if (pop[i].until < pop[at].until) at = i; }
    const int font = wide && level > .5f ? big : stage || level > .3f || wide ? mid : small, half = foil_letters_width(font, s, 1) / 2, step = foil_letters_height(font) + 4;
    const int top = wide ? 130 : 128, foot = H - (wide ? 230 : 160);
    int cx = W / 2, cy = 0;
    /* The nearest line that is free. On the round glass there is less room toward the top. */
    for (int k = 0; k < 11; k++) {
        cy = clamp(y - 56, top, foot) + (k % 2 ? -1 : 1) * ((k + 1) / 2) * step;
        if (cy < top || cy > foot) continue;
        const int off = cy - H / 2, room = (wide ? W / 2 - 30 : (int) sqrtf((float) (214 * 214 - off * off))) - half;
        cx = room > 0 ? clamp(x, W / 2 - room, W / 2 + room) : W / 2;
        int is_free = 1;
        for (int i = 0; i < LEN(pop); i++) if (i != at && pop[i].until > ms && fabsf(pop[i].y - (float) cy) < (float) step - 6 && fabsf(pop[i].x - (float) cx) < (float) (half + foil_letters_width(pop[i].font, pop[i].s, 1) / 2 + 8)) is_free = 0;
        if (is_free) break;
    }
    cy = clamp(cy, top, foot);
    if (stage == 2) cx = W / 2, cy = y;
    /* No line was free: who stands there makes way. */
    for (int i = 0; i < LEN(pop); i++) if (i != at && pop[i].until > ms && fabsf(pop[i].y - (float) cy) < (float) step - 6 && fabsf(pop[i].x - (float) cx) < (float) (half + foil_letters_width(pop[i].font, pop[i].s, 1) / 2 + 8)) pop[i].until = 0;
    pop[at].s = s, pop[at].font = font, pop[at].x = (float) cx, pop[at].y = (float) cy, pop[at].from = ms, pop[at].until = ms + (stage == 2 ? 2800 : 950);
}
static struct { float x, y, v; int until, r; } bubble[12];
static void fizz(int x, int y, int n)
{
    for (int i = 0; i < LEN(bubble) && n; i++) if (bubble[i].until < ms) bubble[i].x = (float) (x + rnd(50) - 25), bubble[i].y = (float) (y + rnd(30)), bubble[i].v = 1.5f + (float) rnd(20) / 10, bubble[i].r = 3 + rnd(5), bubble[i].until = ms + 700 + rnd(700), n--;
}

/* Drops fly up from where one taps near the surface, and make a wave of their own where they fall. */
static struct { float x, y, vx, vy; int r; } drop[18];
static void splash(int x, int n, float power)
{
    const int y = height_at(clamp(x, 0, W - 1));
    if (y > H - 6) return;
    for (int i = 0; i < LEN(drop) && n; i++) if (!drop[i].r)
        drop[i].x = (float) (x + rnd(24) - 12), drop[i].y = (float) (y - 4), drop[i].vx = (float) (rnd(180) - 90), drop[i].vy = -(float) (220 + rnd(240)) * power, drop[i].r = 2 + rnd(4), n--;
}
static void falling(float dt)
{
    for (int i = 0; i < LEN(drop); i++) if (drop[i].r) {
        drop[i].x += drop[i].vx * dt, drop[i].y += drop[i].vy * dt, drop[i].vy += 1400 * dt;
        const int x = (int) drop[i].x;
        if (x < 0 || x >= W || drop[i].y > (float) H) { drop[i].r = 0; continue; }
        if (drop[i].vy > 0 && drop[i].y > (float) height_at(x)) push(x, (float) (40 + drop[i].r * 10)), drop[i].r = 0;
    }
}

/* ---- tapping */
static int tapped_at, run, full_at, breath_at, is_armed = 1;
static float beat;
enum { LATE = 6 };
static short late[LATE][SPRINGS + 1]; /* what the second wave follows */
enum { FULL_MS = 3200, BREATH_MS = 8000, BREATHS = 3 };
static void enter(int to)
{
    if (screen == TAP && to != TAP) save();
    screen = to, since = ms, everything = 1;
    memset(pop, 0, sizeof pop), memset(bubble, 0, sizeof bubble), memset(drop, 0, sizeof drop), shake = 0;
    for (int i = 0; i <= SPRINGS; i++) surface[i] = behind[i] = (short) (H + 6);
    foil_sound_stop(SOUND_MUSIC);
}
static void begin(int which)
{
    mood = wet_mood = which, level = seen = 0, full_at = breath_at = run = 0, is_armed = 1, beat = 0;
    memset(swing, 0, sizeof swing), memset(speed, 0, sizeof speed);
    for (int k = 0; k < LATE; k++) for (int i = 0; i <= SPRINGS; i++) late[k][i] = surface[i] = behind[i] = (short) (H + 6);
    enter(TAP);
    foil_tone(660 + which * 60, 90, 40, TONE_SOFT);
}
static void top_key(int *x, int *y) { *x = wide ? 60 : 20, *y = wide ? 60 : 233; }
static int back_hit(void) { int x, y; top_key(&x, &y); return wide ? near(x, y, 46) : fx < 64 && fy > 180 && fy < 286; }

static void hit(void)
{
    /* A thumb piano. The bright ones climb its scale while one keeps on, the others stay low and never sound quite the same. */
    char name[4];
    run = ms - tapped_at < 800 ? run + 1 : 0;
    tapped_at = ms;
    int key = run % 6 + 5, loud = 62 + rnd(12);
    if (mood == EXCITED) key = run % 6 + 7;
    else if (mood == SAD) key = rnd(3);
    else if (mood == ANXIOUS) key = 2 + rnd(3);
    snprintf(name, sizeof name, mood == ANGRY ? "a%d" : "k%d", mood == ANGRY ? rnd(3) : key);
    foil_sound(SOUND_VOICE, name, loud, 0);
    day_t *d = of_today();
    if (d->count[mood] < 65535) d->count[mood]++;
    d->last = (uint8_t) mood, unsaved = 1, beat = 1;
    const int in_water = fy > height_at(fx);
    push(fx, (in_water ? -330 : 330) * (full_at ? .3f : 1));
    if (abs(fy - height_at(fx)) < 200) splash(fx, 2 + rnd(3), 1);
    fizz(fx, fy, in_water ? 4 : 2);
    /* A few taps too many, still on the run that filled it, do not call the breathing off. */
    if (full_at || (breath_at && run)) return;
    breath_at = 0;
    level += 1.f / 60;
    if (level >= .999f) {
        level = 1;
        if (is_armed) {
            full_at = ms, is_armed = 0, d->stamp = 1, unsaved = 1;
            memset(pop, 0, sizeof pop);
            push(W / 4, -700), push(W * 3 / 4, 700), splash(W / 3, 5, 1.3f), splash(W * 2 / 3, 5, 1.3f);
            if (mood >= ANGRY) {
                /* The heavy ones are not cheered: they are let go, breath by breath. */
                full_at = 0, breath_at = ms, foil_sound(SOUND_MUSIC, "cleanse", 80, 0);
                return;
            }
            say(W / 2, H / 2 - Z(112), 2);
            foil_sound(SOUND_MUSIC, "chime", 100, 0);
            return;
        }
    }
    if (rnd(40)) say(fx, fy, level > .5f); else say(W / 2, H / 2 - Z(70), 2); /* now and then a big one */
}
static void tapping(void)
{
    const float dt = (float) clamp(ms - last_ms, 0, 100) / 1000;
    if (tapped) { if (back_hit()) { enter(PICK); return; } hit(); }
    if (full_at && ms - full_at > FULL_MS) {
        full_at = 0, tapped_at = ms;
    }
    const float before = level;
    if (breath_at) {
        const int age = ms - breath_at;
        level = 1 - (float) age / (BREATH_MS * BREATHS) * .9f;
        if (age > BREATH_MS * BREATHS) breath_at = 0, tapped_at = ms, say(W / 2, H / 2 - Z(30), 2);
    } else if (!full_at && ms - tapped_at > 1000 && level > 0) level = level > .07f * dt ? level - .07f * dt : 0;
    if (level < .5f) is_armed = 1;
    seen += (level - seen) * (1 - expf(-dt / .3f));
    if (rnd(15) == 0) push(rnd(W), (float) (rnd(120) - 60));
    /* It ripples while it runs out. */
    if (level < before) push(rnd(W), (float) (rnd(80) - 40));
    falling(dt), flow();
    shake = full_at && ms - full_at < 420 ? (int) (sinf((float) (ms - full_at) / 22) * 7 * (1 - (float) (ms - full_at) / 420)) : 0;
    beat *= .8f;
    if (beat < .02f) beat = 0;
    for (int i = 0; i <= SPRINGS; i++) surface[i] = (short) clamp((int) ((float) H + 6 - seen * (float) (H + 46) + swing[i] * (seen < .1f ? seen * 10 : 1)), -40, H + 6);
    memmove(late + 1, late, sizeof *late * (LATE - 1)), memcpy(late[0], surface, sizeof surface);
    for (int i = 0; i <= SPRINGS; i++) {
        const int rest = clamp((int) ((float) H + 6 - seen * (float) (H + 46)), -40, H + 6), from = late[LATE - 1][abs(i - 5)];
        behind[i] = (short) clamp(rest + (from - rest) * 3 / 4 - (seen > .02f ? 9 : 0), -40, H + 6);
    }
    /* Two dots now and then look like one all the time, and the letters, which cost the most, are drawn a third as often. */
    static int beats;
    if (++beats % 3 == 0) for (int i = 0; i < LEN(pop); i++) if (pop[i].until > ms && !full_at) pop[i].y -= 2;
    for (int i = 0; i < LEN(bubble); i++) if (bubble[i].until > ms) bubble[i].y -= bubble[i].v;
    if (unsaved && ms - saved_at > 2000) save();
}

/* ---- picking, on the hours of the glass */
static void mood_at(int i, int *x, int *y) /* the sixth is the calendar, at the foot */
{
    static const signed char AT[][2] = {{0, -100}, {87, -50}, {87, 50}, {-87, 50}, {-87, -50}, {0, 100}};
    *x = dial_x + AT[i][0] * Z(148) / 100, *y = dial_y + AT[i][1] * Z(148) / 100;
}
static int year, month, chosen;
static void to_month(int day) { int d; date_of(day, &year, &month, &d); }
static void turn_month(int by)
{
    month += by;
    if (month < 1) month = 12, year--;
    if (month > 12) month = 1, year++;
    foil_tone(by > 0 ? 740 : 620, 50, 30, TONE_SOFT);
}
static void picking(void)
{
    if (!tapped) return;
    for (int i = 0; i < 6; i++) {
        int x, y;
        mood_at(i, &x, &y);
        if (!near(x, y, Z(62)) || (i == 5 && wide)) continue;
        if (i < MOODS) begin(i); else to_month(today()), enter(MONTH), foil_tone(740, 60, 35, TONE_SOFT);
        return;
    }
}
static void cell_at(int day, int *x, int *y)
{
    int yy, m, d;
    date_of(day, &yy, &m, &d);
    const int first = weekday(day - d + 1), at = first + d - 1;
    *x = month_x + (at % 7 - 3) * (wide ? 62 : 46), *y = month_y - (wide ? 112 : 82) + at / 7 * (wide ? 58 : 43);
}
static void in_month(void)
{
    if (!tapped) return;
    if (chosen) { chosen = 0; foil_tone(560, 50, 30, TONE_SOFT); return; }
    if (!wide && back_hit()) { enter(PICK); return; }
    if (near(month_x - Z(108), month_y - Z(160), Z(34))) { turn_month(-1); return; }
    if (near(month_x + Z(108), month_y - Z(160), Z(34))) { turn_month(1); return; }
    const int from = day_of(year, month, 1);
    for (int day = from; day < from + 31; day++) {
        int x, y, yy, m, d;
        date_of(day, &yy, &m, &d);
        if (m != month) break;
        cell_at(day, &x, &y);
        if (near(x, y, Z(23)) && total(find(day))) { chosen = day, foil_tone(880, 60, 35, TONE_SOFT); return; }
    }
}

/* ---- drawing */
static void back_key(void) /* on the round glass the tab every page of the system has */
{
    int x, y;
    top_key(&x, &y);
    if (wide) disc(x, y, 32, SURFACE);
    else box(-40, 189, 92, 88, 44, GROUND, 255), box(-34, 195, 80, 76, 38, LINE, 255);
    stroke(x + 4, y - 9, x - 5, y, 3, INK), stroke(x - 5, y, x + 4, y + 9, 3, INK);
}
static void draw_pick(void)
{
    char s[44];
    int y, m, d;
    const int day = today();
    const day_t *t = find(day);
    date_of(day, &y, &m, &d);
    static const char *const WEEK[] = {"일", "월", "화", "수", "목", "금", "토"};
    snprintf(s, sizeof s, "%d월 %d일 %s", m, d, WEEK[weekday(day)]), words(label, s, dial_x, dial_y - Z(38), MUTED);
    words(title, "오늘 기분은", dial_x, dial_y, INK);
    if (total(t)) snprintf(s, sizeof s, "%d번 두드림", total(t)), words(label, s, dial_x, dial_y + Z(38), TONE[most(t)]);
    else words(label, "콕 눌러 봐요", dial_x, dial_y + Z(38), FAINT);
    for (int i = 0; i < (wide ? 5 : 6); i++) {
        int cx, cy;
        mood_at(i, &cx, &cy);
        disc(cx, cy, Z(62), i < MOODS ? tint(i, 17) : SURFACE);
        rim(cx, cy, Z(62), 3, i < MOODS ? tint(i, 70) : FAINT);
        picture(faces, i, cx, cy - Z(18), i < MOODS ? TONE[i] : INK2);
        words(label, i < MOODS ? NAME[i] : "달력", cx, cy + Z(27), INK);
    }
}
static void draw_day(int cx, int cy)
{
    char s[44];
    int y, m, d, top = 1;
    const day_t *t = find(chosen);
    if (!t) return;
    const int who = most(t);
    date_of(chosen, &y, &m, &d);
    snprintf(s, sizeof s, "%d월 %d일", m, d), words(label, s, cx, cy - (wide ? 244 : 162), MUTED);
    picture(icons, who, cx - foil_letters_width(title, NAME[who], 1) / 2 - 8, cy - (wide ? 195 : 132), TONE[who]), words(title, NAME[who], cx + 20, cy - (wide ? 195 : 132), INK);
    for (int i = 0; i < MOODS; i++) if (t->count[i] > top) top = t->count[i];
    for (int i = 0; i < MOODS; i++) {
        const int x = cx + (i - 2) * Z(64), h = t->count[i] ? 26 + Z(110) * t->count[i] / top : 8;
        box(x - 18, cy + Z(60) - h, 36, h, t->count[i] ? 12 : 4, t->count[i] ? TONE[i] : LINE, 255);
        snprintf(s, sizeof s, "%d", t->count[i]);
        if (t->count[i]) words(label, s, x, cy + Z(60) - h - 16, INK2);
        picture(icons, i, x, cy + Z(84), t->count[i] ? TONE[i] : FAINT);
    }
    snprintf(s, sizeof s, "행복 쪽 %d", t->count[HAPPY] + t->count[EXCITED]), words(label, s, cx - Z(76), cy + Z(130), INK2);
    snprintf(s, sizeof s, "슬픔 쪽 %d", t->count[ANGRY] + t->count[SAD] + t->count[ANXIOUS]), words(label, s, cx + Z(76), cy + Z(130), INK2);
    if (t->stamp) words(label, "끝까지 채운 날", cx, cy + Z(164), STAMP);
}
static void draw_month(void)
{
    char s[44];
    if (chosen) { draw_day(month_x, month_y); return; }
    const int x = month_x, y = month_y - Z(160);
    snprintf(s, sizeof s, "%d월", month), words(title, s, x, y, INK);
    snprintf(s, sizeof s, "%d", year), words(label, s, x, y + Z(30), FAINT);
    for (int k = -1; k <= 1; k += 2) stroke(x + k * Z(105), y - 8, x + k * Z(113), y, 3, INK2), stroke(x + k * Z(113), y, x + k * Z(105), y + 8, 3, INK2);
    const int from = day_of(year, month, 1), is_now = today();
    int kept = 0, stamps = 0;
    for (int day = from; day < from + 31; day++) {
        int yy, m, d, cx, cy;
        date_of(day, &yy, &m, &d);
        if (m != month) break;
        cell_at(day, &cx, &cy);
        const day_t *t = find(day);
        const int n = total(t);
        const int much = clamp(40 + n / 2, 0, 92);
        if (n) disc(cx, cy, Z(20), tint(most(t), much)), kept++;
        if (day == is_now) rim(cx, cy, Z(21), 2, INK);
        snprintf(s, sizeof s, "%d", d), words(label, s, cx, cy, !n ? FAINT : much > 62 ? RGB(20, 20, 24) : INK);
        if (n && t->stamp) disc(cx + Z(14), cy - Z(14), Z(6), STAMP), stamps++;
    }
    if (kept) snprintf(s, sizeof s, "기록 %d일, 도장 %d번", kept, stamps), words(label, s, x, month_y + (wide ? 236 : 172), MUTED);
    else words(label, "아직 기록이 없어요", x, month_y + (wide ? 236 : 172), FAINT);
}
static void draw_tap(void)
{
    char s[44];
    const int cx = W / 2, cy = H / 2;
    const day_t *t = find(today());
    for (int i = 0; i < LEN(bubble); i++) if (bubble[i].until > ms && bubble[i].y > (float) height_at(clamp((int) bubble[i].x, 0, W - 1))) rim((int) bubble[i].x, (int) bubble[i].y, bubble[i].r, 2, tint(mood, 85));
    for (int i = 0; i < LEN(drop); i++) if (drop[i].r) disc((int) drop[i].x, (int) drop[i].y, drop[i].r, tint(mood, 80));
    if (breath_at) {
        /* Four seconds in, four seconds out. */
        const int age = (ms - breath_at) % BREATH_MS, is_in = age < BREATH_MS / 2;
        const float part = .5f - .5f * cosf((float) age / BREATH_MS * 6.2832f);
        const int r = 84 + (int) (part * (wide ? 80 : 46));
        rim(cx, cy, r, 4, TONE[mood]);
        words(mid, is_in ? "들이쉬고" : "내쉬고", cx, cy, INK);
    } else if (full_at) {
        /* The stamp of the day comes down on it. */
        const int age = ms - full_at, y = cy + 66 - (age < 160 ? (160 - age) / 3 : 0);
        for (int i = 0; i < 12 && age > 160; i++) {
            const float a = (float) i * .5236f, r0 = 94 + (float) clamp(age - 160, 0, 200) / 20, r1 = r0 + 14;
            stroke(cx + (int) (cosf(a) * r0), y + (int) (sinf(a) * r0), cx + (int) (cosf(a) * r1), y + (int) (sinf(a) * r1), 4, i % 2 ? TONE[mood] : INK);
        }
        disc(cx, y, 74, GROUND), rim(cx, y, 74, 5, STAMP), rim(cx, y, 64, 2, STAMP);
        words(mid, "참 잘", cx, y - 17, STAMP), words(mid, "했어요", cx, y + 19, STAMP);
    } else {
        snprintf(s, sizeof s, "%d", t ? t->count[mood] : 0);
        words(huge, s, cx, H - Z(94) - (int) (beat * 10), INK);
        words(label, "오늘 두드린 수", cx, H - Z(40), INK2);
    }
    for (int i = 0; i < LEN(pop); i++) if (pop[i].until > ms) {
        const int left = pop[i].until - ms;
        words(pop[i].font, pop[i].s, (int) pop[i].x, (int) pop[i].y + (ms - pop[i].from < 90 ? 10 : 0), left > 380 ? INK : left > 190 ? INK2 : MUTED);
    }
    if (!full_at) picture(icons, mood, cx - foil_letters_width(small, NAME[mood], 1) / 2 - 4, wide ? 60 : 82, TONE[mood]), words(small, NAME[mood], cx + 18, wide ? 60 : 82, INK);
    back_key();
}

static void measure(void)
{
    foil_slot_info(&slot, sizeof slot);
    W = slot.width, H = slot.height, wide = slot.shape == FOIL_SHAPE_RECT, tall = wide && H > W;
    dial_x = wide && !tall ? 262 : W / 2, dial_y = tall ? 290 : wide ? 336 : H / 2;
    month_x = wide && !tall ? 762 : W / 2, month_y = tall ? 744 : wide ? 296 : 245;
    label = wide ? mid : small, title = wide ? big : mid;
    everything = 1, was_count = 0;
}
FOIL_OUT(start)
{
    ms = last_ms = foil_ms();
    const int got = foil_kept(&book, sizeof book);
    if (got < 8 || book.magic != MAGIC || book.count < 0 || book.count > DAYS || got < 8 + book.count * (int) sizeof(day_t)) memset(&book, 0, sizeof book);
    book.magic = MAGIC;
    small = foil_letters_open("small"), mid = foil_letters_open("mid"), big = foil_letters_open("big"), huge = foil_letters_open("huge");
    foil_slot_info(&slot, sizeof slot);
    faces = foil_picture_open(slot.shape == FOIL_SHAPE_RECT ? "large" : "faces"), icons = foil_picture_open("icons");
    measure(), to_month(today());
}
FOIL_OUT(resized) { measure(); }
FOIL_OUT(leave) { save(); }
FOIL_OUT(update)
{
    const int at = foil_touch();
    ms = foil_ms();
    tapped = 0;
    if (at >= 0) { fx = at & 0xffff, fy = at >> 16; tapped = !down, down = 1; } else down = 0;
    if (screen == TAP) tapping();
    else {
        if (screen == PICK) picking();
        if (screen == MONTH || (wide && screen == PICK)) in_month();
    }
    last_ms = ms;
}
FOIL_OUT(draw)
{
    count = 0, is_wet = screen == TAP;
    if (screen == TAP) draw_tap();
    else {
        if (screen == PICK) draw_pick();
        if (screen == MONTH || wide) draw_month();
        if (screen == MONTH && !wide) { back_key(); }
    }
    show();
}
