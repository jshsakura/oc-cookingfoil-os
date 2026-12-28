/* What the small apps in this folder share: the finger, the clock, arcs and thick lines out of triangles. An app has init(), tick() and paint(). */
#pragma once
#include "foil.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MID (SIDE / 2)
#define LEN(a) ((int) (sizeof(a) / sizeof *(a)))

static void init(void), tick(void), paint(void);

static int small, big, huge;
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

static inline void fill(int color) { foil_box(0, 0, SIDE, SIDE, 0, color, 255); }
static inline void disc(int x, int y, int r, int color, int alpha) { foil_box(x - r, y - r, r * 2, r * 2, r, color, alpha); }
static inline void ring(int x, int y, int r, int thick, int color) { foil_frame(x - r, y - r, r * 2, r * 2, r, thick, color); }

static void bar(float x0, float y0, float x1, float y1, float thick, int color)
{
    const float lx = x1 - x0, ly = y1 - y0, l = sqrtf(lx * lx + ly * ly);
    if (l < .5f) return;
    const float nx = -ly / l * thick / 2, ny = lx / l * thick / 2;
    const int ax = (int) lroundf(x0 + nx), ay = (int) lroundf(y0 + ny), bx = (int) lroundf(x1 + nx), by = (int) lroundf(y1 + ny);
    const int cx = (int) lroundf(x1 - nx), cy = (int) lroundf(y1 - ny), ex = (int) lroundf(x0 - nx), ey = (int) lroundf(y0 - ny);
    foil_triangle(ax, ay, bx, by, cx, cy, color);
    foil_triangle(ax, ay, cx, cy, ex, ey, color);
}
static inline void spoke(float deg, float r0, float r1, float thick, int color)
{
    const float s = sinf(rad(deg)), c = cosf(rad(deg));
    bar(MID + s * r0, MID - c * r0, MID + s * r1, MID - c * r1, thick, color);
}
/* A part of a ring round the middle, from r0 to r1; r0 = 0 is a slice. */
static void arc(float from, float to, float r0, float r1, int color)
{
    if (to <= from) return;
    /* The pieces lie over one another a little, or their soft edges would show as seams. */
    const int n = (int) ((to - from) / (r1 > 150 ? 5 : 8)) + 1;
    for (int i = 0; i < n; i++) {
        const float s = from + (to - from) * (float) i / (float) n, e = from + (to - from) * (float) (i + 1) / (float) n + (i + 1 < n ? .7f : 0);
        const int x0 = px(s, r0), y0 = py(s, r0), x1 = px(s, r1), y1 = py(s, r1), x2 = px(e, r1), y2 = py(e, r1), x3 = px(e, r0), y3 = py(e, r0);
        foil_triangle(x0, y0, x1, y1, x2, y2, color);
        if (r0 > 0) foil_triangle(x0, y0, x2, y2, x3, y3, color), foil_triangle(x0, y0, x1, y1, x3, y3, color);
    }
}
static inline void middle(int font, const char *s, int x, int y, int color) { foil_text(font, s, x - foil_letters_width(font, s, 1) / 2, y, 1, color); }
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

FOIL_OUT(start)
{
    small = foil_letters_open("small"), big = foil_letters_open("big"), huge = foil_letters_open("huge");
    init();
}
FOIL_OUT(update)
{
    const int at = foil_touch(), now = (int) (foil_now() % 86400);
    hour = now / 3600, minute = now / 60 % 60, second = now % 60;
    ms = foil_ms();
    tapped = lifted = dx = dy = 0;
    if (at >= 0) {
        const int x = at & 0xffff, y = at >> 16;
        if (down) dx = x - fx, dy = y - fy;
        else tapped = 1, from_x = x, from_y = y;
        fx = x, fy = y, down = 1;
    } else if (down) down = 0, lifted = 1;
    if (tune.count && ms >= tune.next) {
        if (*tune.notes) foil_tone(*tune.notes, tune.step + 40, 45, tune.shape);
        tune.notes++, tune.count--, tune.next += tune.step;
    }
    tick();
}
FOIL_OUT(draw) { paint(); }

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
