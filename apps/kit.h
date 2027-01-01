/* What the small apps in this folder share: the finger, the clock, arcs and thick lines out of triangles.
 *
 * An app has init(), tick() and paint(), and draws on a stage of 466 by 466 whose corners a round glass does not
 * show. On a glass with corners the stage is as large as the short side, and beside or under it stand two cards of
 * CARD by CARD: card(i) draws one, look(i) is any number that changes when the card is to be drawn again, and a
 * press on it comes as card_hit, cx and cy instead of tapped. Nothing of an app may be only on a card. */
#pragma once
#include "foil.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Those of the library reckon in doubles, which the round board does not have: a drawing of arcs spent most of its time
 * there. These are right to the millionth, which is far less than a dot. */
static inline float k_wave(float x) /* the sine, of -pi/2 to pi/2 */
{
    const float y = x * x;
    return x * (1 + y * (-.16666667f + y * (.0083333310f + y * (-.00019840874f + y * 2.7525562e-6f))));
}
static inline float k_sin(float x)
{
    const float turns = floorf(x * .31830989f + .5f);
    const int odd = (int) turns & 1;
    x = (x - turns * 3.140625f) - turns * 9.6765359e-4f;
    return odd ? -k_wave(x) : k_wave(x);
}
#define sinf(x) k_sin(x)
#define cosf(x) k_sin((x) + 1.5707964f)

#define MID (SIDE / 2)
#define LEN(a) ((int) (sizeof(a) / sizeof *(a)))

#define CARD 284

static void init(void), tick(void), paint(void), card(int i);
static int look(int i);

static int small, big, huge;
static int fresh = 1;                           /* nothing of what was drawn is there any more */
static int wide;                                /* the glass has corners, and the cards are there */
static int room = -1;                           /* the colour round a round stage; without one it goes on as fill() left it */
static int card_hit = -1, cx, cy;
static int ms;                                  /* of play */
static int fx, fy, dx, dy, from_x, from_y;      /* the finger, how far it went since the last tick, where it came down */
static int down, tapped, lifted;                /* on the glass; came down just now; left just now */
static int hour, minute, second;

static inline int rnd(int n) { return foil_random() % n; }
static inline int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
static inline float rad(float deg) { return deg * 0.017453293f; }
/* Degrees clockwise from the top. */
static inline int px(float deg, float r) { return (int) lroundf(MID + sinf(rad(deg)) * r); }
static inline int py(float deg, float r) { return (int) lroundf(MID - cosf(rad(deg)) * r); }
static inline float bearing(int x, int y) { const float a = atan2f((float) (x - MID), (float) (MID - y)) * 57.29578f; return a < 0 ? a + 360 : a; }
static inline int near(int x, int y, int r) { return (fx - x) * (fx - x) + (fy - y) * (fy - y) <= r * r; }
/* Colour `a` with `part` of 256 of `b`. */
static inline int blend(int a, int b, int part)
{
    const int r = ((a >> 11) * (256 - part) + (b >> 11) * part) >> 8, g = ((a >> 5 & 63) * (256 - part) + (b >> 5 & 63) * part) >> 8;
    return r << 11 | g << 5 | ((a & 31) * (256 - part) + (b & 31) * part) >> 8;
}

/* ---- where a drawing goes: the stage or a card, each with its own size */
static foil_slot_t glass;
static float zoomed = 1;
static int left_at, top_at, stage, margin = -1, wiped;

static inline int at_x(int x) { return left_at + (int) lroundf((float) x * zoomed); }
static inline int at_y(int y) { return top_at + (int) lroundf((float) y * zoomed); }
static inline int large(int n) { const int v = (int) lroundf((float) n * zoomed); return n > 0 && v < 1 ? 1 : v; }
static void to_stage(void)
{
    const int lies = glass.width > glass.height;
    zoomed = wide ? (float) stage / SIDE : 1, left_at = wide && lies ? glass.safe_left : 0, top_at = wide && !lies ? glass.safe_top : 0;
}
static void to_card(int i)
{
    const int lies = glass.width > glass.height, from = stage + (lies ? glass.safe_left : glass.safe_top), space = (lies ? glass.width : glass.height) - from;
    const int size = space - 20 < stage / 2 - 16 ? space - 20 : stage / 2 - 16, along = from + (space - size) / 2, across = stage / 4 + i * (stage / 2) - size / 2;
    zoomed = (float) size / CARD, left_at = lies ? along : across, top_at = lies ? across : along;
}
/* The whole stage, small, on the card that is being drawn. */
static inline void to_little(void) { zoomed *= (float) CARD / SIDE; }

static inline void k_clip(int x, int y, int w, int h) { foil_clip(at_x(x), at_y(y), at_x(x + w) - at_x(x), at_y(y + h) - at_y(y)); }
static inline void k_box(int x, int y, int w, int h, int r, int color, int alpha) { foil_box(at_x(x), at_y(y), at_x(x + w) - at_x(x), at_y(y + h) - at_y(y), large(r), color, alpha); }
static inline void k_frame(int x, int y, int w, int h, int r, int thick, int color) { foil_frame(at_x(x), at_y(y), at_x(x + w) - at_x(x), at_y(y + h) - at_y(y), large(r), large(thick), color); }
static inline void k_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color) { foil_triangle(at_x(x0), at_y(y0), at_x(x1), at_y(y1), at_x(x2), at_y(y2), color); }
static inline void k_line(int x0, int y0, int x1, int y1, int thick, int color) { foil_line(at_x(x0), at_y(y0), at_x(x1), at_y(y1), large(thick), color); }
/* "small+" and the others are the same letters for the larger stage. */
static int plus_small, plus_big, plus_huge;
static inline int fit(int font) { return zoomed < 1.1f ? font : font == small ? plus_small : font == big ? plus_big : plus_huge; }
static inline void k_text(int font, const char *s, int x, int y, int scale, int color) { foil_text(fit(font), s, at_x(x), at_y(y), scale, color); }
static inline void middle(int font, const char *s, int x, int y, int color) { foil_text(fit(font), s, at_x(x) - foil_letters_width(fit(font), s, 1) / 2, at_y(y), 1, color); }
static inline void disc(int x, int y, int r, int color, int alpha) { const int n = large(r); foil_box(at_x(x) - n, at_y(y) - n, n * 2, n * 2, n, color, alpha); }
static inline void ring(int x, int y, int r, int thick, int color) { const int n = large(r); foil_frame(at_x(x) - n, at_y(y) - n, n * 2, n * 2, n, large(thick), color); }

/* The whole stage, and what is round it when that has another colour by now. */
static void fill(int color)
{
    const int round_it = room >= 0 ? room : color;
    if (wide && (fresh || margin != round_it)) {
        margin = round_it, wiped = 1;
        foil_clip(0, 0, glass.width, glass.height);
        foil_box(0, 0, glass.width, glass.height, 0, margin, 255);
        k_clip(0, 0, SIDE, SIDE);
    }
    k_box(0, 0, SIDE, SIDE, 0, color, 255);
}
/* With parts of a dot, so that what is thin and leans stays even. */
static inline void fine(float x0, float y0, float x1, float y1, float x2, float y2, int color)
{
    foil_triangle(left_at + (int) lroundf(x0 * zoomed), top_at + (int) lroundf(y0 * zoomed), left_at + (int) lroundf(x1 * zoomed), top_at + (int) lroundf(y1 * zoomed),
                  left_at + (int) lroundf(x2 * zoomed), top_at + (int) lroundf(y2 * zoomed), color);
}
#define foil_clip k_clip
#define foil_box k_box
#define foil_frame k_frame
#define foil_triangle k_triangle
#define foil_line k_line
#define foil_text k_text

/* The ground of a card. */
static inline void sheet(int color) { foil_box(0, 0, CARD, CARD, 28, color, 255); }
static inline int in_box(int x, int y, int w, int h) { return cx >= x && cx < x + w && cy >= y && cy < y + h; }

static void bar(float x0, float y0, float x1, float y1, float thick, int color)
{
    const float lx = x1 - x0, ly = y1 - y0, l = sqrtf(lx * lx + ly * ly);
    if (l < .5f) return;
    const float nx = -ly / l * thick / 2, ny = lx / l * thick / 2;
    fine(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, color);
    fine(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, color);
}
static inline void spoke(float deg, float r0, float r1, float thick, int color)
{
    const float s = sinf(rad(deg)), c = cosf(rad(deg));
    bar(MID + s * r0, MID - c * r0, MID + s * r1, MID - c * r1, thick, color);
}
static int arcs; /* the system draws them itself */
/* A part of a ring round the middle, from r0 to r1; r0 = 0 is a slice. */
static void arc(float from, float to, float r0, float r1, int color)
{
    if (to <= from) return;
    if (arcs) {
        const float mid = (MID * zoomed) * 16;
        foil_arc(left_at * 16 + (int) lroundf(mid), top_at * 16 + (int) lroundf(mid), (int) lroundf(r0 * zoomed * 16), (int) lroundf(r1 * zoomed * 16), (int) lroundf(from * 64), (int) lroundf(to * 64), color);
        return;
    }
    /* The pieces lie over one another a little, or their soft edges would show as seams. */
    const int n = (int) ((to - from) / (r1 > 150 ? 5 : 8)) + 1;
    for (int i = 0; i < n; i++) {
        const float s = from + (to - from) * (float) i / (float) n, e = from + (to - from) * (float) (i + 1) / (float) n + (i + 1 < n ? 1.6f : 0);
        const float s0 = sinf(rad(s)), c0 = cosf(rad(s)), s1 = sinf(rad(e)), c1 = cosf(rad(e));
        const float x0 = MID + s0 * r0, y0 = MID - c0 * r0, x1 = MID + s0 * r1, y1 = MID - c0 * r1, x2 = MID + s1 * r1, y2 = MID - c1 * r1, x3 = MID + s1 * r0, y3 = MID - c1 * r0;
        fine(x0, y0, x1, y1, x2, y2, color);
        if (r0 > 0) fine(x0, y0, x2, y2, x3, y3, color), fine(x0, y0, x1, y1, x3, y3, color);
    }
}
static void number(int font, int n, int x, int y, int color)
{
    char s[12];
    snprintf(s, sizeof s, "%d", n);
    middle(font, s, x, y, color);
}
static void clock_at(int font, int x, int y, int color)
{
    char s[8];
    snprintf(s, sizeof s, "%d:%02d", hour, minute);
    middle(font, s, x, y, color);
}
/* The month, the day and the day of the week (0 is Sunday) of now. */
static inline void today(int *month, int *day, int *week)
{
    const int days = (int) (foil_now() / 86400), z = days + 719468, era = z / 146097, e = z - era * 146097;
    const int y = (e - e / 1460 + e / 36524 - e / 146096) / 365, n = e - (365 * y + y / 4 - y / 100), m = (5 * n + 2) / 153;
    *day = n - (153 * m + 2) / 5 + 1, *month = m < 10 ? m + 3 : m - 9, *week = (days + 4) % 7;
}
/* A picture of letters: '.' is nothing, others are found in `inks` ("a" is colors[0]...). Runs of one colour are one box. */
static void pixels(const char *const *rows, int count, int x, int y, int size, const int *colors, int flip)
{
    for (int r = 0; r < count; r++) {
        const int w = (int) strlen(rows[r]);
        for (int i = 0, n; i < w; i += n) {
            const char c = rows[r][i];
            for (n = 1; i + n < w && rows[r][i + n] == c; n++) {}
            if (c != '.') foil_box(x + (flip ? w - i - n : i) * size, y + r * size, n * size, size, 0, colors[c - 'a'], 255);
        }
    }
}
/* A few notes, one after another: hertz, 0 is silence. */
static struct { const short *notes; int count, step, next, shape; } tune;
static void play(const short *notes, int count, int step, int shape) { tune.notes = notes, tune.count = count, tune.step = step, tune.next = ms, tune.shape = shape; }
#define PLAY(notes, step) play(notes, LEN(notes), step, TONE_SOFT)

static void measure(void)
{
    foil_slot_info(&glass, sizeof glass);
    wide = glass.shape == FOIL_SHAPE_RECT, stage = glass.width < glass.height ? glass.width : glass.height, fresh = 1;
    to_stage();
}
FOIL_OUT(start)
{
    arcs = foil_data_size("#api") >= 5;
    measure();
    small = foil_letters_open("small"), big = foil_letters_open("big"), huge = foil_letters_open("huge");
    if (wide) plus_small = foil_letters_open("small+"), plus_big = foil_letters_open("big+"), plus_huge = foil_letters_open("huge+");
    init();
}
FOIL_OUT(resized) { measure(); }
FOIL_OUT(update)
{
    static int away;
    const int at = foil_touch(), now = (int) (foil_now() % 86400);
    hour = now / 3600, minute = now / 60 % 60, second = now % 60;
    ms = foil_ms();
    tapped = lifted = dx = dy = 0, card_hit = -1;
    if (at >= 0) {
        const int x = at & 0xffff, y = at >> 16;
        for (int i = 0; wide && i < 2 && !down && !away; i++) {
            to_card(i);
            cx = (int) ((float) (x - left_at) / zoomed), cy = (int) ((float) (y - top_at) / zoomed);
            if (in_box(0, 0, CARD, CARD)) card_hit = i, away = 1;
        }
        to_stage();
        /* A finger that came down on a card is the card's until it leaves. */
        if (!away) {
            const int sx = (int) lroundf((float) (x - left_at) / zoomed), sy = (int) lroundf((float) (y - top_at) / zoomed);
            if (down) dx = sx - fx, dy = sy - fy;
            else tapped = 1, from_x = sx, from_y = sy;
            fx = sx, fy = sy, down = 1;
        }
    } else {
        away = 0;
        if (down) down = 0, lifted = 1;
    }
    if (tune.count && ms >= tune.next) {
        if (*tune.notes) foil_tone(*tune.notes, tune.step + 40, 45, tune.shape);
        tune.notes++, tune.count--, tune.next += tune.step;
    }
    tick();
}
FOIL_OUT(draw)
{
    static int seen[2], drawn[2];
    if (!wide) { paint(); fresh = 0; return; }
    wiped = 0;
    to_stage();
    foil_clip(0, 0, SIDE, SIDE);
    paint();
    /* What a round glass would not show is covered. */
    if (room >= 0) ring(MID, MID, 334, 101, room);
    for (int i = 0; i < 2; i++) {
        const int now = look(i);
        /* A card that moves is drawn ten times a second, so that the stage keeps its pace. */
        if (!wiped && !fresh && (now == seen[i] || (card_hit < 0 && ms - drawn[i] < 90))) continue;
        seen[i] = now, drawn[i] = ms;
        to_card(i);
        foil_clip(0, 0, CARD, CARD);
        foil_box(0, 0, CARD, CARD, 0, margin, 255);
        card(i);
    }
    to_stage();
    fresh = 0;
}

/* ---- for the ones that talk: recordings wait their turn */
static struct { const char *list[6]; int count, at, busy; } speech;
static void say(const char *a, const char *b, const char *c)
{
    foil_sound_stop(SOUND_VOICE);
    speech.count = 0, speech.at = 0, speech.busy = 0;
    if (a) speech.list[speech.count++] = a;
    if (b) speech.list[speech.count++] = b;
    if (c) speech.list[speech.count++] = c;
}
static void talk(void)
{
    if (speech.at >= speech.count || foil_sound_on(SOUND_VOICE)) return;
    if (!speech.busy) { speech.busy = 1; return; } /* a breath between two */
    speech.busy = 0;
    foil_sound(SOUND_VOICE, speech.list[speech.at++], 100, 0);
}
static inline int talking(void) { return speech.at < speech.count || foil_sound_on(SOUND_VOICE); }
/* Stars that fly out from the middle after a right answer, for a second. */
static void stars(int age)
{
    static const int INK[] = {RGB(255, 200, 40), RGB(255, 110, 120), RGB(90, 180, 255), RGB(120, 210, 110)};
    if (age < 0 || age > 1100) return;
    for (int i = 0; i < 14; i++) {
        const float a = (float) (i * 26 + age / 12), r = 60 + (float) age * .16f;
        const int x = px(a, r), y = py(a, r), s = 15 - age / 90;
        foil_triangle(x, y - s, x - s * 7 / 8, y + s / 2, x + s * 7 / 8, y + s / 2, INK[i % 4]);
        foil_triangle(x, y + s, x - s * 7 / 8, y - s / 2, x + s * 7 / 8, y - s / 2, INK[i % 4]);
    }
}
