/*
 * The pictures behind the drawn lock screens. One picture of the whole glass is kept while such a screen is up, and
 * drawn anew some sixteen times a second; at rest once a minute. What they show is true where it can be: the hour and the
 * second by the clock, and the battery on the gauges.
 */
#include <math.h>
#include <string.h>

#include "canvas.h"
#include "engine.h"
#include "../ui/assets/medal.h"
#include "ui_face_art.h"
#include "weather.h"
#include "webp/decode.h"

#define MID (BASE / 2)
#define RGB(r, g, b) (uint16_t) (((r) &0xf8) << 8 | ((g) &0xfc) << 3 | (b) >> 3)
#define WHITE RGB(255, 255, 255)
#define TICK 60
#define PALE 0xf2f1ee
#define QUIET 0xa9a8a3

static struct {
    foil_canvas_t c;
    lv_image_dsc_t picture;
    lv_obj_t *image;
    lv_timer_t *alive;
    int kind, battery;
    uint16_t *lid; /* the medal as it was baked: light is laid over a copy of it */
    uint32_t last;
    float t; /* seconds it has been up */
    struct tm now;
} a;

static uint16_t blend(uint16_t from, uint16_t to, int part)
{
    const int r = ((from >> 11) * (256 - part) + (to >> 11) * part) >> 8, g = ((from >> 5 & 63) * (256 - part) + (to >> 5 & 63) * part) >> 8;
    return (uint16_t) (r << 11 | g << 5 | ((from & 31) * (256 - part) + (to & 31) * part) >> 8);
}
/* Degrees clockwise from the top. */
static float sine(float deg) { return sinf(deg * .017453293f); }
static float cosine(float deg) { return cosf(deg * .017453293f); }
static int px(float deg, float r) { return (int) lroundf(MID + sine(deg) * r); }
static int py(float deg, float r) { return (int) lroundf(MID - cosine(deg) * r); }

static void fill(uint16_t color) { foil_canvas_box(&a.c, 0, 0, BASE, BASE, 0, color, 255); }
static void box(int x, int y, int w, int h, int r, uint16_t color) { foil_canvas_box(&a.c, x, y, w, h, r, color, 255); }
static void disc(int x, int y, int r, uint16_t color) { box(x - r, y - r, r * 2, r * 2, r, color); }
static void ring(int r, int thick, uint16_t color) { foil_canvas_frame(&a.c, MID - r, MID - r, r * 2, r * 2, r, thick, color); }
static void corner(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color) { foil_canvas_triangle(&a.c, x0, y0, x1, y1, x2, y2, color); }

static void bar(float x0, float y0, float x1, float y1, float thick, uint16_t color)
{
    const float lx = x1 - x0, ly = y1 - y0, l = sqrtf(lx * lx + ly * ly);
    if (l < .5f) return;
    const float nx = -ly / l * thick / 2, ny = lx / l * thick / 2;
    const int x[4] = {(int) lroundf(x0 + nx), (int) lroundf(x1 + nx), (int) lroundf(x1 - nx), (int) lroundf(x0 - nx)};
    const int y[4] = {(int) lroundf(y0 + ny), (int) lroundf(y1 + ny), (int) lroundf(y1 - ny), (int) lroundf(y0 - ny)};
    corner(x[0], y[0], x[1], y[1], x[2], y[2], color);
    corner(x[0], y[0], x[2], y[2], x[3], y[3], color);
}
static void spoke(float deg, float r0, float r1, float thick, uint16_t color)
{
    bar(MID + sine(deg) * r0, MID - cosine(deg) * r0, MID + sine(deg) * r1, MID - cosine(deg) * r1, thick, color);
}
/* A part of a ring, dot by dot: in it by the squares of the distances, and by which side of its two ends. */
static void arc(float from, float to, float r0, float r1, uint16_t color)
{
    if (to <= from) return;
    const float sx = sine(from), sy = -cosine(from), ex = sine(to), ey = -cosine(to);
    const bool wide = to - from > 180, all = to - from >= 360;
    const float out = (r1 + .5f) * (r1 + .5f), full = (r1 - .5f) * (r1 - .5f), in = r0 > .5f ? (r0 - .5f) * (r0 - .5f) : -1, from_in = (r0 + .5f) * (r0 + .5f);
    /* Only the box this part lies in is looked at: its four corners, and wherever it passes a quarter. */
    const float in_r = LV_MAX(r0, 0), cx[4] = {sx * in_r, sx * r1, ex * in_r, ex * r1}, cy[4] = {sy * in_r, sy * r1, ey * in_r, ey * r1};
    float x0 = cx[0], x1 = cx[0], y0 = cy[0], y1 = cy[0];
    for (int i = 1; i < 4; i++) x0 = LV_MIN(x0, cx[i]), x1 = LV_MAX(x1, cx[i]), y0 = LV_MIN(y0, cy[i]), y1 = LV_MAX(y1, cy[i]);
    for (int q = (int) ceilf(from / 90); (float) q * 90 <= to; q++) {
        const int side = (q % 4 + 4) % 4;
        if (side == 0) y0 = -r1; else if (side == 1) x1 = r1; else if (side == 2) y1 = r1; else x0 = -r1;
    }
    const int left = LV_MAX(0, (int) (MID + x0 - 2)), right = LV_MIN(BASE, (int) (MID + x1 + 3));
    const int top = LV_MAX(0, (int) (MID + y0 - 2)), foot = LV_MIN(BASE - 1, (int) (MID + y1 + 2));
    for (int y = top; y <= foot; y++) {
        const float dy = (float) y + .5f - MID, half = out - dy * dy;
        if (half <= 0) continue;
        const int reach = (int) sqrtf(half) + 1, skip = in - dy * dy > 0 ? (int) sqrtf(in - dy * dy) - 1 : 0;
        for (int x = LV_MAX(left, MID - reach); x < LV_MIN(right, MID + reach); x++) {
            if (skip > 0 && x > MID - skip && x < MID + skip) x = MID + skip;
            const float dx = (float) x + .5f - MID, d = dx * dx + dy * dy;
            if (d >= out || d <= in) continue;
            const bool after = sx * dy - sy * dx >= 0, before = dx * ey - dy * ex >= 0;
            if (!all && (wide ? !after && !before : !after || !before)) continue;
            uint16_t *px = a.c.px + y * BASE + x;
            if (d <= full && (r0 <= 0 || d >= from_in)) { *px = color; continue; }
            const float far = sqrtf(d), part = LV_MIN(far - r0 + .5f, r1 - far + .5f);
            *px = blend(*px, color, r0 <= 0 && far < r1 - .5f ? 256 : LV_CLAMP(0, (int) (part * 256), 256));
        }
    }
}
static float seconds(void) { return (float) a.now.tm_sec; }
/* 0..1 and still at both ends, for what comes and goes; and a part of a second that runs on between the ticks. */
static float ease(float k) { return k <= 0 ? 0 : k >= 1 ? 1 : k * k * (3 - 2 * k); }
static float every(float period, float from) { return fmodf(a.t + from, period); }
static int noise(int n) { uint32_t v = (uint32_t) n * 2654435761u; v ^= v >> 15; v *= 2246822519u; return (int) (v >> 17); }
static void star(int x, int y, int r, uint16_t color)
{
    corner(x, y - r, x - r * 7 / 8, y + r / 2, x + r * 7 / 8, y + r / 2, color), corner(x, y + r, x - r * 7 / 8, y - r / 2, x + r * 7 / 8, y - r / 2, color);
}

/* Lights that run round a ring, `n` of them evenly apart, each with a tail that thins out over so many degrees.
 * A way of -1 runs against the clock. */
static void comets(float head, int n, int way, float tail, float r0, float r1, uint16_t color, int most)
{
    const float apart = 360.f / (float) n, out = r1 * r1, in = r0 * r0;
    for (int y = LV_MAX(0, (int) (MID - r1)); y <= LV_MIN(BASE - 1, (int) (MID + r1)); y++) {
        const float dy = (float) y + .5f - MID;
        if (dy * dy >= out) continue;
        const int reach = (int) sqrtf(out - dy * dy), skip = in > dy * dy ? (int) sqrtf(in - dy * dy) : 0;
        for (int x = LV_MAX(0, MID - reach); x < LV_MIN(BASE, MID + reach); x++) {
            if (skip && x >= MID - skip && x < MID + skip) x = MID + skip;
            if (x >= BASE) break;
            const float deg = atan2f((float) x + .5f - MID, -dy) * 57.29578f, behind = fmodf((head - deg) * (float) way + 3600, apart);
            if (behind < tail) { uint16_t *px = a.c.px + y * BASE + x; *px = blend(*px, color, (int) ((float) most * (1 - behind / tail))); }
        }
    }
}

/* ------------------------------------------------------------------------------------------------- */

/* A light without an edge: orange that thins out, and yellow in the middle of a bright one. */
static void shine(int x, int y, int r, bool bright, int part)
{
    const uint16_t orange = RGB(246, 142, 48), yellow = RGB(255, 232, 112);
    for (int v = LV_MAX(0, y - r); v <= LV_MIN(BASE - 1, y + r); v++) for (int u = LV_MAX(0, x - r); u <= LV_MIN(BASE - 1, x + r); u++) {
        const float d = (float) ((u - x) * (u - x) + (v - y) * (v - y)) / (float) (r * r);
        if (d >= 1) continue;
        uint16_t *px = a.c.px + v * BASE + u;
        const float off = 1 - d;
        *px = blend(*px, orange, LV_MIN(256, (int) (off * off * (bright ? 380 : 270)) * part >> 8));
        if (bright && d < .3f) *px = blend(*px, yellow, LV_MIN(256, (int) ((.3f - d) * 1500) * part >> 8));
    }
}
/* A beast of light: a head and a long body behind it that winds as it swims round. */
static void beast(float head, float far, int part)
{
    const uint16_t gold = RGB(255, 214, 80), pale = RGB(255, 250, 214);
    for (int i = 33; i >= 0; i--) {
        const float d = head - (float) i * 6.2f, r = far + sine(a.t * 260 - (float) i * 30) * 20, wide = 13 - (float) i * .33f;
        const int x = px(d, r), y = py(d, r), w = LV_MAX(2, (int) wide);
        foil_canvas_box(&a.c, x - w - 5, y - w - 5, w * 2 + 10, w * 2 + 10, w + 5, gold, part * 70 >> 8);
        foil_canvas_box(&a.c, x - w, y - w, w * 2, w * 2, w, i % 3 ? gold : pale, part * 240 >> 8);
        if (i % 4 == 2 && i < 28 && part > 128) corner(px(d, r + wide + 10), py(d, r + wide + 10), px(d - 3, r + wide - 2), py(d - 3, r + wide - 2), px(d + 3, r + wide - 2), py(d + 3, r + wide - 2), pale);
    }
    if (part < 128) return;
    /* Horns, whiskers and an eye. */
    const float r = far + sine(a.t * 260) * 20;
    bar(MID + sine(head) * (r + 8), MID - cosine(head) * (r + 8), MID + sine(head - 6) * (r + 32), MID - cosine(head - 6) * (r + 32), 5, pale);
    bar(MID + sine(head) * (r - 8), MID - cosine(head) * (r - 8), MID + sine(head - 7) * (r - 30), MID - cosine(head - 7) * (r - 30), 5, pale);
    bar(MID + sine(head + 4) * r, MID - cosine(head + 4) * r, MID + sine(head + 13) * (r + 14), MID - cosine(head + 13) * (r + 14), 3, gold);
    bar(MID + sine(head + 4) * r, MID - cosine(head + 4) * r, MID + sine(head + 13) * (r - 12), MID - cosine(head + 13) * (r - 12), 3, gold);
    disc(px(head + 1, r + 3), py(head + 1, r + 3), 3, RGB(200, 40, 30));
}
/* The whole glass is the screen of it. In eleven seconds: it looks about, looks closer, finds one after another,
 * all seven come together, and what was called comes out. */
static void orbs(void)
{
    const uint16_t green = RGB(84, 110, 73), line = RGB(158, 190, 150), gold = RGB(255, 206, 70), found = RGB(255, 246, 170);
    /* Where they lie from the middle, how far the light goes, and which are near. */
    static const struct { int16_t x, y; uint8_t r, bright; } ORB[7] = {{-40, -64, 34, 1}, {38, -84, 34, 1}, {-186, -20, 27, 0}, {-160, 60, 35, 1}, {118, -160, 30, 0}, {-16, 196, 27, 0}, {168, 44, 27, 0}};
    const float u = every(11, 0), near = ease((u - 1.2f) / .7f) * (1 - ease((u - 5.2f) / .6f)), zoom = 1 + .32f * near;
    const float meet = ease((u - 5.4f) / 1.3f) * (1 - ease((u - 9.7f) / 1.1f)), call = u > 6.7f && u < 10.1f ? LV_MIN(ease((u - 6.7f) / .4f), 1 - ease((u - 9.4f) / .7f)) : 0;
    const float wx = sine(a.t * 33) * 22 * (1 - meet), wy = cosine(a.t * 27) * 18 * (1 - meet);
    const uint16_t glass = blend(green, RGB(58, 40, 14), (int) (call * 236)), grid = blend(line, RGB(140, 96, 34), (int) (call * 220));
    fill(glass);
    if (call > 0) for (int i = 0; i < 12; i++) spoke((float) i * 30 + a.t * 30, 40, 250, 24, blend(glass, gold, (int) (call * (38 + 18 * sine(a.t * 300 + (float) i * 80)))));
    for (int i = -9; i <= 9; i++) {
        const float gap = 34 * zoom, off = (float) i * gap, s = .342f, c = .94f;
        for (int n = 0; n < 2; n++) {
            const float nx = n ? s : c, ny = n ? c : -s, tx = n ? c : s, ty = n ? -s : c, off_n = off + fmodf((wx * nx + wy * ny) * zoom, gap);
            if (fabsf(off_n) > 238) continue;
            foil_canvas_line(&a.c, (int) (MID + nx * off_n - tx * 240), (int) (MID + ny * off_n - ty * 240), (int) (MID + nx * off_n + tx * 240), (int) (MID + ny * off_n + ty * 240), 2, grid);
        }
    }
    /* A wave goes out, over the edge of the glass. What it passes flares up. */
    const float wave = fmodf(a.t, 1.9f) * 170;
    if (wave > 12 && wave < 250 && call < .2f) ring((int) wave, 4, blend(glass, RGB(206, 255, 190), 200 - (int) (wave * .6f))), ring((int) wave - 7, 3, blend(glass, line, 90));
    if (call < .1f) comets(a.t * 150, 1, 1, 70, 6, 236, RGB(190, 250, 170), 74);
    const int aim = u > 1.9f && u < 5.2f ? (int) ((u - 1.9f) / .47f) : -1;
    for (int i = 0; i < 7; i++) {
        const float round = (float) i * 51.4f + a.t * 170, home = 50 + sine(a.t * 200) * 5;
        float x = ((float) ORB[i].x + wx) * zoom, y = ((float) ORB[i].y + wy) * zoom;
        const float far = sqrtf(x * x + y * y);
        if (far > 214) x *= 214 / far, y *= 214 / far;
        const float since = fmodf(wave - LV_MIN(far, 214) + 323, 323) / 170, flare = since < .6f ? 1 - since / .6f : 0;
        x += (sine(round) * home - x) * meet, y += (-cosine(round) * home - 34 * meet - y) * meet;
        const bool seen = aim >= i && aim >= 0;
        shine(MID + (int) x, MID + (int) y, ORB[i].r + (int) (flare * 14 + call * 12), ORB[i].bright || flare > .5f || seen || meet > .2f, a.t > 0 ? LV_MIN(256, 165 + (int) (flare * 90 + meet * 90)) : 256);
        if (aim == i) {
            /* Found: four corners close in on it, and a line from where one stands. */
            const float in = fmodf((u - 1.9f) / .47f, 1);
            const int cx = MID + (int) x, cy = MID + (int) y, r = 24 + (int) ((1 - ease(in * 2)) * 40);
            for (int k = 0; k < 4; k++) { const int ex = k & 1 ? cx + r : cx - r, ey = k & 2 ? cy + r : cy - r; box(k & 1 ? ex - 13 : ex, ey - 1, 14, 4, 0, found), box(ex - 1, k & 2 ? ey - 13 : ey, 4, 14, 0, found); }
            for (float k = .12f; k < .86f; k += .1f) disc(MID + (int) (x * k), MID + (int) (y * k), 2, found);
        }
    }
    if (call > 0) {
        const float burst = (u - 6.7f) * 330;
        if (burst < 250) ring((int) burst, 8, blend(glass, found, 230 - (int) (burst * .7f)));
        beast(a.t * 118, 172, (int) (call * 256));
    } else if (meet < .3f) corner(MID, 222, MID - 12, 244, MID + 12, 244, RGB(214, 40, 34));
}

static void core(void)
{
    const uint16_t back = RGB(4, 10, 18), blue = RGB(70, 190, 255), pale = RGB(225, 248, 255);
    /* Every six seconds it loads up: the light runs faster, then all of it flashes. */
    const float load = every(6, 0), rush = load > 3.4f && load < 5 ? ease((load - 3.4f) / 1.6f) : 0, flash = load >= 5 ? 1 - ease((load - 5) / .9f) : 0;
    const float beat = .5f + .5f * sine(a.t * 140), round = a.t * 5 + rush * 14;
    fill(back);
    for (int i = 0; i < 4; i++) disc(MID, MID, 200 - i * 14 + (int) (flash * 14), blend(back, blue, 8 + i * 10 + (int) (beat * 12 + flash * 70)));
    ring(228, 4, blend(back, blue, 70));
    arc(0, seconds() * 6, 212, 224, blue);
    /* Sparks fall in towards the middle. */
    for (int i = 0; i < 12; i++) {
        const float k = fmodf(a.t * .7f + (float) i * .37f, 1);
        disc(px((float) (i * 137), 226 - k * 82), py((float) (i * 137), 226 - k * 82), 1 + (int) (k * 3), blend(back, pale, (int) (k * 220)));
    }
    for (int i = 0; i < 10; i++) {
        const float turn = fmodf(round - (float) i + 100, 10), grow = ease(a.t * 2.4f - (float) i * .16f);
        const int lit = LV_MIN(256, 90 + (turn < 3 ? (int) (160 - turn * 50) : 0) + (int) (flash * 166));
        arc((float) i * 36 + 4, (float) i * 36 + 32, 146, 190, blend(back, blue, 80));
        arc((float) i * 36 + 8, (float) i * 36 + 28, 155, 181, blend(back, blend(blue, pale, lit), a.t > 0 ? (int) (grow * 256) : 256));
        spoke((float) i * 36, 142, 196, 6, RGB(120, 96, 60));
    }
    ring(136, 6, RGB(150, 170, 184));
    disc(MID, MID, 124, blend(back, blue, 90));
    for (int i = 0; i < 3; i++) arc(fmodf(-a.t * 70, 360) + (float) i * 120, fmodf(-a.t * 70, 360) + (float) i * 120 + 64, 115, 123, blend(blue, pale, 120 + (int) (rush * 130)));
    disc(MID, MID, 112, blend(blue, pale, LV_MIN(256, 130 + (int) (beat * 70 + flash * 60))));
}

static void cells(void)
{
    const uint16_t hot = a.battery >= 0 && a.battery < 20 ? RGB(255, 50, 40) : RGB(255, 140, 20);
    fill(0);
    /* A wave leaves the clock and runs out over them, and here and there one lights by itself. */
    const float wave = every(3.2f, 0) * 130;
    for (int row = 0; row < 11; row++) for (int col = 0; col < 8; col++) {
        const int x = 2 + col * 66, y = 8 + row * 46 + col % 2 * 23;
        if (y > 128 && y < 338) continue;
        const float far = sqrtf((float) ((x - MID) * (x - MID) + (y - MID) * (y - MID))), behind = wave - far;
        const int own = noise(row * 8 + col + (int) (a.t * 1.6f) * 97) % 11 == 0 ? (int) (150 * (1 - fmodf(a.t * 1.6f, 1))) : 0;
        const int lit = LV_MAX(34, LV_MAX(own, behind > 0 && behind < 110 ? 230 - (int) (behind * 1.8f) : 0));
        const int r = 21 + (behind > 0 && behind < 24 ? 3 : 0), h = r * 222 / 256;
        const uint16_t c = blend(0, hot, lit);
        box(x - r / 2, y - h, r / 2 * 2, h * 2, 0, c), corner(x - r / 2, y - h, x - r / 2, y + h, x - r, y, c), corner(x + r / 2, y - h, x + r / 2, y + h, x + r, y, c);
    }
    box(0, 144, BASE, 4, 0, blend(0, hot, 120)), box(0, 318, BASE, 4, 0, blend(0, hot, 120));
    /* Two lights run along the lines, one each way. */
    const int run = (int) (every(2.6f, 0) * 230) - 60;
    box(run, 143, 90, 6, 3, hot), box(BASE - run - 90, 317, 90, 6, 3, hot);
    const int full = a.battery < 0 ? 260 : 9 + a.battery * 251 / 100, gleam = (int) (every(2, 0) * 200) - 40;
    box(103, 292, 260, 9, 4, blend(0, hot, 60)), box(103, 292, full, 9, 4, hot);
    foil_canvas_clip(&a.c, 103, 292, full, 9), box(103 + gleam, 292, 36, 9, 4, blend(hot, WHITE, 150)), foil_canvas_clip(&a.c, 0, 0, BASE, BASE);
}

static void sweep(float hand, float reach, int steps, float wide, uint16_t back, uint16_t ink, int most)
{
    for (int i = steps; i > 0; i--) arc(hand - (float) i * wide, hand - (float) (i - 1) * wide + .7f, 0, reach, blend(back, ink, (steps + 1 - i) * most / steps));
    spoke(hand, 0, reach, 4, ink);
}
static void sonar(void)
{
    const uint16_t back = RGB(2, 16, 34), line = RGB(18, 84, 110), ink = RGB(90, 240, 210);
    const float hand = fmodf(a.t * 72, 360);
    fill(back);
    /* Bubbles on their way up. */
    for (int i = 0; i < 9; i++) {
        const float k = fmodf(a.t * (.10f + (float) (i % 3) * .03f) + (float) i * .29f, 1);
        const int x = 60 + i * 43 + (int) (sine(a.t * 90 + (float) i * 50) * 7), y = 466 - (int) (k * 480), r = 3 + i % 3 * 2;
        foil_canvas_frame(&a.c, x - r, y - r, r * 2, r * 2, r, 1, blend(back, line, 200));
    }
    sweep(hand, 208, 9, 8, back, RGB(20, 130, 130), 190);
    for (int r = 104; r <= 208; r += 52) ring(r, 2, line);
    for (int i = 0; i < 36; i++) spoke((float) i * 10, i % 3 ? 216 : 210, 226, i % 3 ? 2 : 4, line);
    /* What the hand has just passed answers with a ring of its own. They swim. */
    for (int i = 0; i < 6; i++) {
        const float at = fmodf((float) (i * 137) + a.t * (i & 1 ? 2.4f : -1.8f) + 720, 360), far = (float) (150 + i * 53 % 46), behind = fmodf(hand - at + 720, 360);
        const int x = px(at, far), y = py(at, far), r = 6 + i % 3 * 2;
        if (behind < 80) { const int out = r + (int) (behind * .4f); foil_canvas_frame(&a.c, x - out, y - out, out * 2, out * 2, out, 2, blend(back, ink, 220 - (int) (behind * 2.6f))); }
        disc(x, y, r + (behind < 24 ? 3 : 0), blend(back, behind < 24 ? WHITE : ink, 250 - (int) (behind * .6f)));
    }
    const float ping = every(5, 0) * 90;
    disc(MID, MID, 102, blend(back, line, 60)), ring(102, 2, line);
    if (ping < 110) ring(102 + (int) ping, 3, blend(back, ink, 200 - (int) (ping * 1.7f)));
    arc(0, seconds() * 6, 97, 102, ink);
}
static void glow(void)
{
    /* An old tube: its light trembles, a pale band rolls down it, and now and then the picture jumps. */
    const float jump = every(7, 0), torn = jump > 6.6f ? 1 : 0;
    const uint16_t ink = blend(0, RGB(70, 255, 110), 236 + noise((int) (a.t * 14)) % 20), back = blend(0, ink, 22), dim = blend(back, ink, 80);
    const float hand = fmodf(a.t * 80, 360);
    fill(back);
    sweep(hand, 200, 10, 7, back, ink, 110);
    for (int r = 66; r <= 200; r += 67) ring(r, 2, dim);
    for (int i = 0; i < 8; i++) spoke((float) i * 45, 16, 200, 2, dim);
    for (int i = 0; i < 7; i++) {
        const float at = fmodf((float) (i * 137) + a.t * (i & 1 ? 1.5f : -2) + 720, 360), far = (float) (150 + i * 53 % 46) - fmodf(a.t * 2, 30), behind = fmodf(hand - at + 720, 360);
        const int x = px(at, far), y = py(at, far), r = 6 + i % 3 * 2;
        const uint16_t c = blend(back, ink, 256 - (int) (behind * .62f));
        if (i == 3) { corner(x, y - 11, x - 10, y + 8, x + 10, y + 8, c); if (behind < 150) foil_canvas_frame(&a.c, x - 18, y - 18, 36, 36, 4, 2, c); }
        else disc(x, y, r + (behind < 20 ? 4 : 0), c);
    }
    ring(228, 4, dim);
    arc(0, a.battery < 0 ? 0 : (float) a.battery * 3.6f, 211, 217, ink);
    const int roll = (int) (every(4.4f, 0) * 130) - 60;
    foil_canvas_box(&a.c, 0, roll, BASE, 46, 0, ink, 22), foil_canvas_box(&a.c, 0, roll + 16, BASE, 14, 0, ink, 26);
    for (int y = (int) (a.t * 22) % 5; y < BASE; y += 5) foil_canvas_box(&a.c, 0, y, BASE, 1, 0, 0, 100);
    if (torn) for (int i = 0; i < 5; i++) {
        /* Bands of it slip sideways. */
        const int y = noise((int) (a.t * 12) * 5 + i) % (BASE - 20), by = 8 + noise(i + (int) (a.t * 12)) % 22;
        for (int v = y; v < y + 12; v++) memmove(a.c.px + v * BASE + by, a.c.px + v * BASE, (size_t) (BASE - by) * 2);
    }
}

static void stone(void)
{
    /* Twelve signs of our own, out of a few strokes. */
    static const uint8_t SIGNS[12] = {27, 46, 53, 14, 57, 39, 22, 43, 61, 30, 51, 15};
    const uint16_t back = RGB(14, 20, 30), rock = RGB(34, 42, 54), light = RGB(80, 210, 255), water = RGB(20, 58, 72);
    fill(back);
    disc(MID, MID, 229, rock), ring(227, 3, blend(rock, light, 120));
    /* The light goes round and wakes one after another. When it has been round, all shine once. */
    const float round = every(6, 0), at = round * 72, all = round > 5 ? sine((round - 5) * 180) : 0;
    for (int i = 0; i < 12; i++) {
        const float deg = (float) i * 30, s = sine(deg), c = cosine(deg), up = LV_MAX(all, 0) * 4, x = MID + s * (197 + up), y = MID - c * (197 + up), since = at - deg;
        const bool now = i == a.now.tm_hour % 12;
        const int lit = 60 + (since >= 0 && since < 150 ? (int) (196 - since * 1.3f) : 0);
        const uint16_t ink = now ? WHITE : blend(rock, light, LV_MIN(256, LV_MAX(lit, (int) (all * 256))));
        const float thick = now ? 5 : 3;
        if (now) for (int k = 3; k > 0; k--) foil_canvas_box(&a.c, (int) x - 14 - k * 5, (int) y - 14 - k * 5, 28 + k * 10, 28 + k * 10, 14 + k * 5, light, 16 + (int) (14 * sine(a.t * 120)));
        static const int8_t STROKE[6][4] = {{-9, 12, 9, 12}, {0, 12, 0, -12}, {-9, -12, 9, -12}, {-9, 0, 9, 0}, {-9, 12, -9, 0}, {9, 0, 9, -12}};
        for (int k = 0; k < 6; k++) {
            const int8_t *q = STROKE[k];
            if (SIGNS[i] >> k & 1) bar(x + c * q[0] + s * q[1], y + s * q[0] - c * q[1], x + c * q[2] + s * q[3], y + s * q[2] - c * q[3], thick, ink);
        }
    }
    arc(0, (float) a.now.tm_min * 6 + seconds() * .1f, 164, 172, light);
    disc(MID, MID, 160, water);
    disc(166, 172, 66, RGB(28, 74, 80)), disc(166, 172, 40, RGB(36, 90, 88)), disc(306, 292, 56, RGB(28, 74, 80)), disc(306, 292, 30, RGB(36, 90, 88));
    for (int i = 0; i < 4; i++) arc(fmodf(a.t * 24, 360) + (float) i * 90, fmodf(a.t * 24, 360) + (float) i * 90 + 38, 148, 152, blend(water, light, 150));
    const float wave = every(3, 0) * 50;
    if (wave > 8) ring((int) wave, 2, blend(water, light, 150 - (int) wave));
    /* Motes of light rise from the map. */
    for (int i = 0; i < 10; i++) {
        const float k = fmodf(a.t * .22f + (float) i * .31f, 1);
        const int x = 120 + i * 71 % 230 + (int) (sine(a.t * 70 + (float) i * 40) * 8), y = 350 - (int) (k * 220), r = 2 + i % 2;
        if ((x - MID) * (x - MID) + (y - MID) * (y - MID) < 150 * 150) disc(x, y, r, blend(water, light, (int) (230 * sine(k * 180))));
    }
}

static void capsule(void)
{
    static const uint16_t LIDS[7] = {RGB(236, 56, 52), RGB(60, 150, 240), RGB(255, 160, 30), RGB(70, 190, 120), RGB(170, 110, 230), RGB(240, 100, 160), RGB(40, 170, 190)};
    static const uint16_t STARS[4] = {RGB(255, 206, 60), RGB(255, 120, 140), RGB(110, 190, 255), RGB(140, 220, 130)};
    const uint16_t lid = LIDS[a.now.tm_wday % 7], dark = blend(lid, 0, 90), pale = RGB(246, 246, 248);
    /* It shakes three times, opens a gap full of light, stars fly out, and it shuts. */
    const float turn = every(8, 5.5f), shake = turn < 2.4f && fmodf(turn, .8f) < .5f ? sine(fmodf(turn, .8f) * 1440) * 8 * (1 - fmodf(turn, .8f) * 1.6f) : 0;
    const float open = turn > 2.6f && turn < 5 ? turn < 3 ? ease((turn - 2.6f) / .4f) : ease((5 - turn) / .5f) : 0, gap = open * 34;
    const float c = cosine(shake), n = sine(shake);
    fill(pale);
    if (open > 0) {
        box(0, MID - 60, BASE, 120, 0, RGB(255, 240, 180));
        for (int i = 0; i < 12; i++) spoke((float) i * 30 + a.t * 40, 0, 260, 26, RGB(255, 252, 226));
    }
#define AT(u, v) (int) (MID + c * (u) - n * ((v) - gap)), (int) (MID + n * (u) + c * ((v) - gap))
    corner(AT(-420, 0), AT(420, 0), AT(420, -520), lid), corner(AT(-420, 0), AT(420, -520), AT(-420, -520), lid);
#undef AT
    if (open > 0) box(0, MID + (int) gap, BASE, BASE, 0, pale);
    for (int i = 0; i < 4; i++) disc(px(-50 + (float) i * 34 + shake, 172), py(-50 + (float) i * 34 + shake, 172) - (int) gap, 15 - i * 3, blend(lid, pale, 110));
    if (open > 0) box(0, MID - 10 - (int) gap, BASE, 10, 0, dark), box(0, MID + (int) gap, BASE, 10, 0, dark);
    else spoke(90 + shake, -240, 240, 14, dark);
    const float fly = turn - 2.8f;
    if (fly > 0 && fly < 2) for (int i = 0; i < 14; i++) {
        const float deg = (float) (i * 137 % 360), far = 90 + fly * (float) (90 + i % 4 * 24);
        star(px(deg, far), py(deg, far) + (int) (fly * fly * 34), 15 - (int) (fly * 5), STARS[i % 4]);
    }
    /* A gleam slides over the lid between two openings. */
    if (turn > 5.6f && turn < 6.8f) { const float x = (turn - 5.6f) * 520 - 90; foil_canvas_clip(&a.c, 0, 0, BASE, MID - 7), bar(x, 240, x + 120, 0, 26, blend(lid, WHITE, 90)), bar(x + 42, 240, x + 162, 0, 9, blend(lid, WHITE, 90)), foil_canvas_clip(&a.c, 0, 0, BASE, BASE); }
    box(MID - 104, MID - 58, 208, 116, 38, dark), box(MID - 95, MID - 49, 190, 98, 30, pale);
    ring(233, 7, blend(lid, 0, 60));
}

static void puff(int x, int y, int r, uint16_t color) { box(x - r * 2, y, r * 4, r, r / 2, color), disc(x - r / 2, y, r * 4 / 5, color), disc(x + r * 3 / 5, y - r / 5, r, color); }
static void plane(void)
{
    const uint16_t dark = RGB(20, 22, 26), brass = RGB(196, 150, 70), yellow = RGB(255, 204, 40), sky = RGB(50, 140, 220);
    const float roll = sine(a.t * 26) * 12 + sine(a.t * 61) * 3, s = sine(-roll), c = cosine(-roll), off = 24 + sine(a.t * 17) * 16;
    fill(sky);
    disc(352 - (int) roll, 206 + (int) (off / 3), 19, RGB(255, 232, 130)); /* low, clear of the time */
    for (int i = 0; i < 4; i++) puff((int) fmodf((float) (i * 163) - a.t * (float) (16 + i * 7) + 2000, 600) - 70, (i & 1 ? 184 : 44) + i * 6 + (int) (off / 3), 12 + i * 3, blend(sky, WHITE, 190 + i * 16));
#define FX(u, v) (MID + c * (float) (u) - s * ((float) (v) + off))
#define FY(u, v) (MID + s * (float) (u) + c * ((float) (v) + off))
    const uint16_t earth = RGB(130, 84, 44), field = RGB(150, 104, 58);
    corner((int) FX(-420, 0), (int) FY(-420, 0), (int) FX(420, 0), (int) FY(420, 0), (int) FX(420, 560), (int) FY(420, 560), earth);
    corner((int) FX(-420, 0), (int) FY(-420, 0), (int) FX(420, 560), (int) FY(420, 560), (int) FX(-420, 560), (int) FY(-420, 560), earth);
    /* The fields come nearer. */
    for (int i = 0; i < 5; i++) { const float k = fmodf((float) i / 5 + a.t * .16f, 1), y = 6 + k * k * 250; bar(FX(-420, y), FY(-420, y), FX(420, y), FY(420, y), 2 + k * 9, field); }
    bar(FX(-300, 0), FY(-300, 0), FX(300, 0), FY(300, 0), 4, WHITE);
    for (int i = 1; i <= 2; i++) { const int w = i & 1 ? 24 : 46; bar(FX(-w, i * 26), FY(-w, i * 26), FX(w, i * 26), FY(w, i * 26), 3, WHITE); }
    /* Three birds go by. */
    const float far = every(11, 0) * 74 - 90;
    for (int i = 0; i < 3; i++) { const float x = far - (float) i * 24, y = 190 + (float) (i & 1) * 12, flap = sine(a.t * 700 + (float) i * 90) * 5; bar(x - 9, y - flap, x, y, 3, WHITE), bar(x, y, x + 9, y - flap, 3, WHITE); }
#undef FX
#undef FY
    box(92, MID + 20, 70, 8, 4, yellow), box(304, MID + 20, 70, 8, 4, yellow), disc(MID, MID + 24, 7, yellow);
    ring(234, 40, dark), ring(196, 3, brass);
    corner(px(roll, 190), py(roll, 190), px(roll - 4, 206), py(roll - 4, 206), px(roll + 4, 206), py(roll + 4, 206), yellow);
    for (int i = 0; i < 60; i += 5) spoke((float) i * 6, 208, 216, 3, i * 6 <= seconds() * 6 ? yellow : RGB(80, 84, 92));
    if (fmodf(a.t, 1.4f) < .16f) disc(px(270, 215), py(270, 215), 7, RGB(255, 70, 60)), disc(px(90, 215), py(90, 215), 7, RGB(80, 255, 120));
}

static void compass(void)
{
    const uint16_t brass = RGB(196, 150, 70), face = RGB(28, 24, 20), pale = RGB(250, 240, 214);
    fill(face);
    ring(233, 16, brass), ring(214, 3, blend(face, brass, 150));
    /* A gleam runs round the brass. */
    const float gleam = fmodf(a.t * 80, 360);
    for (int i = 0; i < 5; i++) arc(gleam + (float) (i * 5), gleam + 50 - (float) (i * 5), 217, 233, blend(brass, WHITE, 40 + i * 40));
    for (int i = 0; i < 60; i++) spoke((float) i * 6, i % 5 ? 198 : 186, 210, i % 5 ? 2 : 5, i == a.now.tm_sec ? RGB(255, 110, 90) : i % 15 ? brass : pale);
    /* A rose of eight points that turns under the hands. */
    const float slow = a.t * 6;
    for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
        const float d = slow + (float) (i * 90 + (k ? 0 : 45)), far = (k ? 150 : 104) + sine(a.t * 60) * 4;
        corner(px(d, far), py(d, far), px(d - 45, 26), py(d - 45, 26), MID, MID, blend(face, brass, k ? 120 : 70));
        corner(px(d, far), py(d, far), px(d + 45, 26), py(d + 45, 26), MID, MID, blend(face, brass, k ? 70 : 40));
    }
    /* It swings until it has settled, and is knocked again now and then. */
    const float knock = every(9, 0), swing = a.t > 0 ? expf(-knock * 1.1f) * sine(knock * 420 + 90) * (a.t < 9 ? 70 : 16) : 0;
    const float minute = (float) a.now.tm_min * 6 + seconds() * .1f - swing * .4f, hour = (float) (a.now.tm_hour % 12) * 30 + (float) a.now.tm_min * .5f + sine(a.t * 260) * .8f + swing;
    spoke(minute, -30, 178, 8, blend(brass, WHITE, 90));
    corner(px(hour, 122), py(hour, 122), px(hour - 90, 16), py(hour - 90, 16), px(hour + 90, 16), py(hour + 90, 16), RGB(230, 60, 50));
    corner(px(hour + 180, 76), py(hour + 180, 76), px(hour - 90, 16), py(hour - 90, 16), px(hour + 90, 16), py(hour + 90, 16), pale);
    disc(MID, MID, 15, brass), disc(MID, MID, 6, face);
}

static void scope(void)
{
    const uint16_t red = RGB(255, 60, 50), back = RGB(10, 8, 12), grid = RGB(44, 24, 30), steel = RGB(200, 204, 214), green = RGB(90, 255, 140);
    /* The drone runs, the frame closes in on it, holds, and a net goes out. Then the next one comes. */
    const float turn = every(7, 0), lock = ease((turn - 1.6f) / 1.8f), shot = turn - 5.2f;
    const float free = 1 - lock * .85f, wx = (sine(a.t * 47) * 96 + sine(a.t * 113) * 30) * free, wy = (sine(a.t * 71) * 60 + sine(a.t * 139) * 18) * free;
    const float in = turn < .9f ? (1 - ease(turn / .9f)) * 300 : 0;
    const int x = MID + (int) (wx + in), y = MID - (int) (wy + 30 * free) - (shot > .35f ? -(int) ((shot - .35f) * 260) : 0), dx = (int) (a.t * 26 + wx) % 90, dy = (int) (wy + 900) % 90;
    const bool held = lock >= 1;
    fill(back);
    for (int i = 0; i <= 6; i++) box(i * 90 - dx, 0, 2, BASE, 0, grid), box(0, i * 90 - dy, BASE, 2, 0, grid);
    if (shot < 1.4f) {
        const int spin = (int) (sine(a.t * 1800) * 9);
        bar((float) x - 24, (float) y - 12, (float) x + 24, (float) y + 12, 3, steel), bar((float) x - 24, (float) y + 12, (float) x + 24, (float) y - 12, 3, steel);
        box(x - 14, y - 7, 28, 14, 7, steel), disc(x, y, 3, (int) (a.t * 6) & 1 ? red : back);
        for (int k = 0; k < 4; k++) box(x + (k & 1 ? 24 : -24) - LV_ABS(spin) - 2, y + (k & 2 ? 12 : -12) - 2, LV_ABS(spin) * 2 + 4, 4, 2, blend(back, steel, 210));
    }
    /* Four corners of the frame. */
    if (turn > .9f && shot < .35f) {
        const int far = 40 + (int) ((1 - lock) * 80), leg = 16;
        const uint16_t c = held ? green : (int) (a.t * 8) & 1 ? RGB(255, 190, 60) : RGB(150, 110, 40);
        for (int k = 0; k < 4; k++) { const int cx = x + (k & 1 ? far : -far), cy = y + (k & 2 ? far * 3 / 4 : -far * 3 / 4); box(k & 1 ? cx - leg : cx, cy - 1, leg, 3, 0, c), box(cx - 1, k & 2 ? cy - leg : cy, 3, leg, 0, c); }
    }
    if (shot > 0 && shot < .7f) {
        const int out = 12 + (int) (shot * 90);
        foil_canvas_frame(&a.c, MID - out, MID - out, out * 2, out * 2, out, 4, green);
        for (int k = 0; k < 8; k++) spoke((float) k * 45, 0, (float) out, 2, green);
    }
    const uint16_t cross = held && shot < .7f ? green : red;
    ring(122, 2, cross), ring(222, 2, blend(back, red, 90));
    for (int i = 0; i < 4; i++) arc(fmodf(a.t * (held ? 0 : 60), 360) + (float) i * 90 - 12, fmodf(a.t * (held ? 0 : 60), 360) + (float) i * 90 + 12, 124, 131, cross);
    box(MID - 1, 34, 2, 156, 0, cross), box(34, MID - 1, 150, 2, 0, cross), box(282, MID - 1, 150, 2, 0, cross);
    for (int i = 1; i < 8; i++) box(MID - 6, 188 - i * 20, 12, 2, 0, cross), box(MID + 48 + i * 18, MID - 6, 2, 12, 0, cross), box(MID - 50 - i * 18, MID - 6, 2, 12, 0, cross);
    arc(0, seconds() * 6, 226, 232, RGB(255, 190, 60));
}

static void map(void)
{
    const uint16_t land = RGB(62, 68, 78), street = RGB(150, 156, 166), rim = RGB(16, 18, 22);
    const int along = (int) (a.t * 22), block = 120, road = 34;
    fill(land);
    for (int i = -1; i < 5; i++) for (int j = 0; j < 5; j++) {
        const int kind = ((along / block - i + 900) * 7 + j * 13) % 9, x = 16 + j * block - 60, y = i * block + along % block;
        const uint16_t c = kind == 0 ? RGB(70, 120, 76) : kind == 1 ? RGB(60, 110, 150) : RGB(92, 84, 78);
        if (kind < 3) box(x + road - 120, y + road, block - road, block - road, 10, c);
    }
    for (int j = 0; j < 5; j++) box(216 + (j - 2) * block, 0, road, BASE, 0, street);
    for (int i = -1; i < 5; i++) box(0, i * block + along % block, BASE, road, 0, street);
    /* Others on the road: the slow ones fall behind, some come the other way, some cross. */
    static const uint16_t CARS[5] = {RGB(230, 80, 70), RGB(250, 200, 60), RGB(70, 130, 220), RGB(240, 240, 244), RGB(110, 190, 110)};
    for (int i = 0; i < 6; i++) {
        const bool cross = i > 3, up = i & 1;
        const int run = (int) fmodf(a.t * (float) (cross ? 46 : up ? 60 : 16) + (float) (i * 211), 640) - 80;
        const int x = cross ? (up ? run : BASE - run) : 216 + (i / 2 ? 120 : -120) + (up ? 5 : 18), y = cross ? (i - 4) * block + along % block + (up ? 18 : 5) : run;
        const int w = cross ? 20 : 11, h = cross ? 11 : 20;
        box(x, y, w, h, 4, CARS[i % 5]), box(x + (cross ? 6 : 2), y + (cross ? 2 : 6), cross ? 7 : 7, 7, 1, RGB(40, 46, 56));
    }
    /* The place to go to lies ahead, off the edge: its mark beats there, and the way to it is drawn. */
    const float beat = every(1.2f, 0);
    for (int i = 0; i < 5; i++) { const int y = 180 - i * 30 + (int) (a.t * 40) % 30; if (y > 66) corner(MID, y - 8, MID - 8, y + 4, MID + 8, y + 4, RGB(170, 110, 250)); }
    foil_canvas_frame(&a.c, MID - 12 - (int) (beat * 16), 46 - (int) (beat * 16), 24 + (int) (beat * 32), 24 + (int) (beat * 32), 12 + (int) (beat * 16), 3, blend(street, RGB(255, 200, 40), 256 - (int) (beat * 200)));
    disc(MID, 58, 12, RGB(255, 200, 40)), disc(MID, 58, 5, rim);
    for (int k = 0; k < 2; k++) {
        const int r = k ? 15 : 21, y = MID - 40;
        const uint16_t c = k ? WHITE : 0;
        corner(MID, y - r, MID - r * 3 / 4, y + r, MID, y + r / 2, c), corner(MID, y - r, MID + r * 3 / 4, y + r, MID, y + r / 2, c);
    }
    ring(234, 24, rim);
    /* Health is the battery, and the armour is the minute filling up. */
    arc(184, 356, 214, 226, RGB(30, 60, 36)), arc(184, 184 + (float) (a.battery < 0 ? 100 : a.battery) * 1.72f, 214, 226, a.battery >= 0 && a.battery < 20 ? RGB(230, 70, 60) : RGB(90, 210, 100));
    arc(4, 176, 214, 226, RGB(24, 48, 80)), arc(4, 4 + seconds() * 2.9f, 214, 226, RGB(80, 160, 250));
    box(MID - 118, 288, 236, 112, 38, rim);
}

static void reel(int x, int y, int r, float turn)
{
    disc(x, y, r, RGB(58, 40, 30)), disc(x, y, 34, RGB(236, 232, 220));
    for (int i = 0; i < 6; i++) disc(x + (int) (sine(turn + (float) i * 60) * 21), y - (int) (cosine(turn + (float) i * 60) * 21), 6, RGB(40, 40, 48));
    disc(x, y, 9, RGB(40, 40, 48));
}
/* How loud a band of the music is just now: made up, but it keeps time. */
static float loud(int band)
{
    const float beat = fmodf(a.t * 2.1f, 1), kick = (band < 3 ? 1.f : .4f) * (1 - beat);
    return LV_CLAMP(.12f, .3f + .28f * sine(a.t * (float) (170 + band * 53) + (float) (band * 71)) + kick * .5f, 1);
}
static void note(int x, int y, uint16_t color) { disc(x, y, 7, color), box(x + 4, y - 26, 3, 26, 1, color), bar((float) x + 5, (float) y - 25, (float) x + 16, (float) y - 18, 5, color); }
static void tape(void)
{
    const uint16_t ink = RGB(255, 120, 90), dark = RGB(32, 32, 40), room = blend(RGB(255, 120, 90), 0, 170);
    const float part = (float) a.now.tm_min + seconds() / 60; /* an hour a side */
    fill(room);
    /* Notes come up from behind it. */
    for (int i = 0; i < 6; i++) { const float k = fmodf(a.t * .3f + (float) i / 6, 1); if (k < .92f) note(96 + i * 54 + (int) (sine(a.t * 110 + (float) i * 60) * 9), 120 - (int) (k * 110), blend(room, i & 1 ? RGB(255, 220, 130) : WHITE, (int) (200 * (1 - k)))); }
    const int up = fmodf(a.t * 2.1f, 1) < .22f ? -2 : 0;
    box(28, 88 + up, 410, 288, 28, RGB(44, 44, 54)), box(48, 106 + up, 370, 192, 16, ink), box(64, 118 + up, 338, 84, 10, RGB(246, 240, 224));
    box(108, 212 + up, 250, 76, 38, RGB(30, 30, 38));
    reel(150, 250 + up, 37 - (int) (part / 20), a.t * 130), reel(316, 250 + up, 34 + (int) (part / 20), a.t * 130);
    for (int i = 0; i < 7; i++) { const int h = (int) (loud(i) * 46); box(194 + i * 12, 274 + up - h, 8, h, 2, h > 36 ? RGB(255, 90, 80) : h > 24 ? RGB(255, 206, 80) : RGB(110, 220, 130)); }
    corner(116, 376 + up, 148, 314 + up, 318, 314 + up, dark), corner(116, 376 + up, 318, 314 + up, 350, 376 + up, dark);
    disc(168, 350 + up, 8, RGB(90, 90, 100)), disc(298, 350 + up, 8, RGB(90, 90, 100));
}
static void record(void)
{
    const uint16_t vinyl = RGB(16, 16, 19), label = RGB(255, 178, 60);
    fill(RGB(6, 6, 8));
    disc(MID, MID, 230, vinyl);
    for (int r = 124; r < 228; r += 7) ring(r, 2, r > 170 && r < 180 ? RGB(6, 6, 8) : RGB(30, 30, 35));
    /* The gleam sways, as a record that is not quite flat makes it. */
    const float sway = sine(a.t * 200) * 5;
    for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) arc((float) (34 + k * 180 + i * 5) + sway, (float) (39 + k * 180 + i * 5) + sway, 122, 227, blend(vinyl, WHITE, i == 1 || i == 2 ? 44 : 22));
    /* The music stands round the label. */
    for (int i = 0; i < 36; i++) { const float up = loud(i % 9) * 26; spoke((float) i * 10, 120, 122 + up, 5, blend(vinyl, label, 110 + (int) (up * 5))); }
    disc(MID, MID, 116, label);
    for (int i = 0; i < 12; i++) spoke(a.t * 100 + (float) i * 30, 98, 110, 5, blend(label, 0, i ? 40 : 170));
    disc(MID, MID, 92, blend(label, WHITE, 210));
    /* The arm comes down on the outer groove and rides there. */
    const float down = a.t > 0 ? ease(a.t / 1.4f) : 1, tx = 420 - down * 34, ty = 40 + down * 142 + sine(a.t * 200) * 1.5f;
    const uint16_t steel = RGB(190, 194, 204);
    disc(424, 60, 26, RGB(60, 62, 72)), bar(424, 60, tx + 22, ty - 40, 9, steel), bar(tx + 22, ty - 40, tx, ty, 9, steel), bar(tx + 5, ty - 9, tx - 6, ty + 12, 16, RGB(230, 90, 70)), disc(424, 60, 11, steel);
}

/* The lid of a silver watch. The picture lies still, and light passes over it: a gleam across the metal, one round
 * the rim, and now and then blue sparks that run along the edge and leave the beast glowing for a moment. */
static bool lid_ready(void)
{
    if (a.lid) return true;
    a.lid = foil_big_alloc(BASE * BASE * 2);
    uint8_t *rgb = a.lid ? foil_big_alloc(BASE * BASE * 3) : NULL;
    const bool good = rgb && WebPDecodeRGBInto(foil_medal, foil_medal_size, rgb, BASE * BASE * 3, BASE * 3) != NULL;
    for (int i = 0; good && i < BASE * BASE; i++) a.lid[i] = (uint16_t) ((rgb[i * 3] * 31 + 127) / 255 << 11 | (rgb[i * 3 + 1] * 63 + 127) / 255 << 5 | (rgb[i * 3 + 2] * 31 + 127) / 255);
    foil_big_free(rgb);
    if (!good) foil_big_free(a.lid), a.lid = NULL;
    return good;
}
/* One bolt, in a few crooked steps from place to place. */
static void bolt(float x0, float y0, float x1, float y1, int seed, uint16_t color)
{
    float x = x0, y = y0;
    for (int k = 1; k <= 6; k++) {
        const float to = (float) k / 6, off = k < 6 ? 15 : 0;
        const float nx = x0 + (x1 - x0) * to + ((float) (noise(seed * 7 + k) % 200) / 100 - 1) * off, ny = y0 + (y1 - y0) * to + ((float) (noise(seed * 11 + k) % 200) / 100 - 1) * off;
        bar(x, y, nx, ny, 5, color), bar(x, y, nx, ny, 2, WHITE);
        x = nx, y = ny;
    }
}
/* Seven seconds: the circle draws itself all the way round, its two rings turn against each other, it goes off with
 * bolts on every side, and a gleam crosses the metal. */
static void medal(void)
{
    if (!lid_ready()) return fill(RGB(120, 126, 136));
    memcpy(a.c.px, a.lid, BASE * BASE * 2);
    if (a.t <= 0) return;
    const uint16_t blue = RGB(70, 190, 255), pale = RGB(200, 244, 255);
    const float u = every(7, 0), drawn = ease(u / 1.3f), gone = 1 - ease((u - 4.6f) / .9f), circle = LV_MIN(drawn, 1) * gone;
    const float power = u > 1.5f && u < 4.4f ? LV_MIN(ease((u - 1.5f) / .4f), 1 - ease((u - 3.6f) / .8f)) * (.78f + .22f * sine(a.t * 1300)) : 0;
    if (power > .04f) for (int i = 0; i < BASE * BASE; i++) {
        /* Only what is bright takes the light, so the lines stay dark. */
        const int light = a.c.px[i] >> 6 & 31;
        a.c.px[i] = blend(a.c.px[i], blue, (int) (power * (float) light * 4.6f));
    }
    if (circle > 0) {
        const int lit = (int) (circle * 230);
        const uint16_t metal = RGB(150, 160, 174), on = blend(metal, blue, lit), bright = blend(metal, pale, lit);
        /* It grows from the top down both sides until it closes at the foot. */
        const float half = drawn * 180;
        arc(-half, half, 224, 229, on), arc(-half, half, 205, 208, on);
        for (int i = 0; i < 24; i++) {
            const float d = fmodf((float) i * 15 + a.t * 46, 360), off = d > 180 ? 360 - d : d;
            if (off < half) spoke(d, 210, i % 3 ? 216 : 223, i % 3 ? 3 : 6, i % 3 ? on : bright);
        }
        for (int i = 0; i < 6; i++) {
            /* Six small seals that go the other way. */
            const float d = fmodf(360 + (float) i * 60 - fmodf(a.t * 34, 360), 360), off = d > 180 ? 360 - d : d;
            if (off >= half) continue;
            const int x = px(d, 196), y = py(d, 196);
            foil_canvas_frame(&a.c, x - 13, y - 13, 26, 26, 13, 3, bright);
            for (int k = 0; k < 3; k++) {
                const float e = d * 2 + (float) k * 120, g = e + 120;
                bar((float) x + sine(e) * 10, (float) y - cosine(e) * 10, (float) x + sine(g) * 10, (float) y - cosine(g) * 10, 2, on);
            }
        }
    }
    comets(a.t * 170, 3, 1, 84, 212, 228, circle > .3f ? pale : WHITE, 235);
    if (power > .1f) {
        const float wave = (u - 1.5f) * 420;
        if (wave < 240) ring((int) wave, 7, blend(blue, WHITE, 150));
        const int seed = (int) (a.t * 13) * 9;
        for (int i = 0; i < 8; i++) {
            const float from = (float) (i * 45 + noise(seed + i) % 40), to = from + (float) (20 + noise(seed + i + 50) % 30);
            if (noise(seed + i + 90) % 3) bolt(MID + sine(from) * 220, MID - cosine(from) * 220, MID + sine(to) * (float) (150 + noise(seed + i) % 66), MID - cosine(to) * (float) (150 + noise(seed + i) % 66), seed + i, blue);
        }
    }
    /* The gleam: a slanting band, and a narrow one behind it. */
    const float at = (u - 4.7f) * 460 - 100;
    for (int y = 0; u > 4.7f && at < 960 && y < BASE; y++) {
        const int from = (int) at - y * 6 / 10;
        for (int k = 0; k < 2; k++) for (int x = LV_MAX(0, from + k * 74), end = LV_MIN(BASE, from + k * 74 + (k ? 14 : 56)); x < end; x++) {
            const int in = LV_MIN(x - from - k * 74, end - x), part = LV_MIN(150, in * (k ? 14 : 6));
            uint16_t *px = a.c.px + y * BASE + x;
            *px = blend(*px, WHITE, part);
        }
    }
}

/* ------------------------------------------------------------------------------------------------- the sky outside */

static void cloud(int x, int y, int r, uint16_t color, int part)
{
    foil_canvas_box(&a.c, x - r * 2, y, r * 4, r, r / 2, color, part);
    foil_canvas_box(&a.c, x - r * 3 / 2, y - r * 2 / 3, r * 3 / 2, r * 3 / 2, r * 3 / 4, color, part);
    foil_canvas_box(&a.c, x - r * 2 / 5, y - r * 7 / 5, r * 2, r * 2, r, color, part);
}
static void tree(int x, int y, int h, float lean, uint16_t color)
{
    bar((float) x, (float) y, (float) x + lean / 3, (float) (y - h / 3), 5, RGB(74, 54, 44));
    for (int i = 0; i < 3; i++) { const int foot = y - h / 4 - i * h / 5, w = h / 3 - i * h / 14; corner(x - w + (int) (lean * (float) i / 4), foot, x + w + (int) (lean * (float) i / 4), foot, x + (int) (lean * (float) (i + 2) / 3), foot - h * 2 / 5, color); }
}
/* The weather there is now, as a view from a window: sun or stars, clouds as fast as the wind, rain, snow, fog, lightning. */
static void sky(void)
{
    foil_weather_t w;
    if (!foil_weather(&w)) memset(&w, 0, sizeof w), w.sky = SKY_PARTLY, w.wind = 8;
    const int minute = a.now.tm_hour * 60 + a.now.tm_min;
    const bool night = w.sky == SKY_NIGHT || (w.sunset > w.sunrise ? minute < w.sunrise || minute >= w.sunset : a.now.tm_hour < 6 || a.now.tm_hour >= 19);
    const bool low = !night && w.sunset > w.sunrise && (LV_ABS(minute - w.sunrise) < 45 || LV_ABS(minute - w.sunset) < 60);
    const bool wet = w.sky == SKY_RAIN || w.sky == SKY_STORM, snow = w.sky == SKY_SNOW, grey = wet || snow || w.sky == SKY_CLOUDY || w.sky == SKY_FOG;
    const bool open = !grey;
    uint16_t top = night ? RGB(8, 12, 40) : low ? RGB(66, 60, 130) : RGB(30, 110, 210), foot = night ? RGB(38, 48, 104) : low ? RGB(255, 150, 96) : RGB(140, 205, 248);
    if (grey && !night) top = wet ? RGB(40, 54, 78) : snow ? RGB(92, 112, 146) : RGB(84, 104, 130), foot = wet ? RGB(92, 112, 136) : RGB(158, 176, 198);
    if (grey && night) top = RGB(12, 16, 32), foot = RGB(50, 60, 88);
    /* Lightning lights all of it, twice in quick succession. */
    const float storm = every(3.6f, 1.8f);
    const bool flash = w.sky == SKY_STORM && a.t > 0 && (storm < .12f || (storm > .2f && storm < .3f));
    if (flash) top = blend(top, WHITE, 110), foot = blend(foot, WHITE, 150);
    for (int y = 0; y < BASE; y++) {
        /* Sixteen bits hold too few shades for a soft sky: a fine grain takes the bands out. */
        static const uint8_t GRAIN[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        const int part = LV_MIN(256, y * 256 / 380);
        const int r = (top >> 11) * (256 - part) + (foot >> 11) * part, g = (top >> 5 & 63) * (256 - part) + (foot >> 5 & 63) * part, b = (top & 31) * (256 - part) + (foot & 31) * part;
        uint16_t four[4], *row = a.c.px + y * BASE;
        for (int x = 0; x < 4; x++) { const int up = GRAIN[y & 3][x] * 16; four[x] = (uint16_t) (LV_MIN(31, (r + up) >> 8) << 11 | LV_MIN(63, (g + up) >> 8) << 5 | LV_MIN(31, (b + up) >> 8)); }
        for (int x = 0; x < BASE; x++) row[x] = four[x & 3];
    }
    if (open && night) {
        for (int i = 0; i < 46; i++) {
            const int x = noise(i * 3) % BASE, y = noise(i * 5 + 1) % 330, lit = 130 + (int) (120 * sine(a.t * (float) (90 + i * 17 % 160) + (float) (i * 67)));
            disc(x, y, i % 7 ? 1 : 2, blend(blend(top, foot, y * 256 / 380), WHITE, LV_CLAMP(20, lit, 256)));
        }
        disc(338, 92, 34, RGB(255, 240, 196)), disc(322, 82, 30, blend(top, foot, 60));
        const float fall = every(3.4f, 2.6f);
        if (fall < .7f) { const float x = 60 + fall * 420, y = 50 + fall * 170; for (int i = 5; i >= 0; i--) bar(x - (float) i * 13, y - (float) i * 5.3f, x - (float) (i + 1) * 13, y - (float) (i + 1) * 5.3f, 3, blend(top, WHITE, 240 - i * 38)); }
    } else if (open) {
        const int x = 344, y = low ? 250 : 92;
        for (int k = 4; k > 0; k--) foil_canvas_box(&a.c, x - 34 - k * 14, y - 34 - k * 14, 68 + k * 28, 68 + k * 28, 34 + k * 14, RGB(255, 230, 120), 22 + (int) (8 * sine(a.t * 110 + (float) k * 60)));
        for (int i = 0; i < 12; i++) {
            const float d = (float) i * 30 + a.t * 22, far = 60 + (float) (i & 1) * 9 + sine(a.t * 160 + (float) i * 60) * 5;
            bar((float) x + sine(d) * 43, (float) y - cosine(d) * 43, (float) x + sine(d) * far, (float) y - cosine(d) * far, 6, RGB(255, 220, 90));
        }
        disc(x, y, 34, RGB(255, 214, 70)), disc(x - 5, y - 5, 25, RGB(255, 228, 110));
    }
    if (open && !night) {
        const float far = every(9, 3) * 78 - 60;
        for (int i = 0; i < 4; i++) { const float x = far - (float) i * 25, y = 142 - (float) (i & 1) * 13 + sine(a.t * 80 + (float) i * 50) * 5, flap = sine(a.t * 640 + (float) i * 90) * 7; bar(x - 10, y - flap, x, y, 3, RGB(40, 60, 96)), bar(x, y, x + 10, y - flap, 3, RGB(40, 60, 96)); }
    }
    const int clouds = w.sky == SKY_CLEAR || w.sky == SKY_NIGHT ? 2 : w.sky == SKY_PARTLY ? 4 : 7;
    const float speed = 10 + (float) LV_MIN(w.wind, 50) * .9f;
    const uint16_t white = night ? RGB(120, 130, 164) : wet ? RGB(126, 140, 162) : low ? RGB(255, 214, 196) : RGB(248, 251, 255);
    for (int i = 0; i < clouds; i++) {
        const int r = 20 + i * 11 % 19, x = (int) fmodf((float) (i * 157) + a.t * speed * (.7f + (float) (i % 3) * .3f), 640) - 88, y = (i * 47) % 88 + (clouds > 4 ? 34 : 76);
        cloud(x, y, r, flash ? WHITE : white, grey ? 200 : 235);
    }
    if (w.sky == SKY_STORM && a.t > 0 && storm < .34f) { const int seed = (int) ((a.t + 1.8f) / 3.6f), x = 110 + noise(seed) % 250; bolt((float) x, 90, (float) (x + noise(seed + 3) % 90 - 45), 340, seed, RGB(255, 236, 130)); }
    /* Two hills, a house with a light, and trees that lean with the wind. */
    const float lean = sine(a.t * (float) (70 + w.wind * 3)) * (2 + (float) LV_MIN(w.wind, 40) * .3f) + (float) LV_MIN(w.wind, 40) * .2f;
    const uint16_t back = snow ? RGB(196, 210, 230) : night ? RGB(26, 44, 66) : RGB(86, 160, 104), front = snow ? RGB(238, 244, 252) : night ? RGB(18, 34, 48) : wet ? RGB(48, 104, 82) : RGB(62, 138, 82), leaf = snow ? RGB(70, 118, 112) : night ? RGB(14, 46, 48) : RGB(34, 100, 66);
    disc(350, 640, 270, night && snow ? blend(back, 0, 110) : back);
    tree(392, 384, 58, lean, leaf), tree(330, 378, 46, lean, leaf);
    disc(110, 690, 310, night && snow ? blend(front, 0, 100) : front);
    tree(66, 396, 66, lean, leaf), tree(196, 398, 52, lean, leaf);
    box(112, 366, 44, 32, 0, night ? RGB(96, 72, 74) : RGB(240, 222, 196)), corner(104, 368, 164, 368, 134, 342, snow ? WHITE : RGB(196, 84, 70));
    box(127, 376, 14, 14, 2, night || wet ? RGB(255, 214, 100) : RGB(110, 160, 190));
    for (int i = 0; i < 3; i++) { const float k = fmodf(a.t * .35f + (float) i / 3, 1); foil_canvas_box(&a.c, 146 + (int) (k * (8 + (float) w.wind)) - (int) (4 + k * 6), 340 - (int) (k * 44) - (int) (4 + k * 6), 8 + (int) (k * 12), 8 + (int) (k * 12), 4 + (int) (k * 6), WHITE, (int) (120 * (1 - k))); }
    if (wet) {
        const float slant = 4 + (float) LV_MIN(w.wind, 40) * .3f;
        for (int i = 0; i < 64; i++) {
            const float k = fmodf(a.t * (1.5f + (float) (i % 4) * .22f) + (float) (noise(i) % 1000) / 1000, 1), x = (float) (noise(i * 3 + 1) % 540) - 30 + k * slant * 8, y = 80 + k * 360;
            if (k > .93f) { const int r = (int) ((k - .93f) * 150); bar(x - (float) r, y, x + (float) r, y, 2, RGB(190, 220, 244)); }
            else bar(x, y, x + slant, y + 19, i % 3 ? 2 : 3, blend(foot, RGB(170, 214, 255), i % 3 ? 150 : 230));
        }
    }
    if (snow) for (int i = 0; i < 70; i++) {
        const float k = fmodf(a.t * (.16f + (float) (i % 5) * .035f) + (float) (noise(i) % 1000) / 1000, 1);
        disc((int) ((float) (noise(i * 3 + 1) % BASE) + sine(a.t * 80 + (float) (i * 41)) * 14 + k * (float) w.wind), (int) (k * 480) - 8, 2 + i % 4, i % 3 ? WHITE : RGB(216, 230, 248));
    }
    if (w.sky == SKY_FOG) for (int i = 0; i < 7; i++) {
        const int x = (int) (sine(a.t * (float) (14 + i * 3) + (float) (i * 70)) * 80), y = 96 + i * 46;
        foil_canvas_box(&a.c, x - 60 + i * 23 % 90, y, 420, 30, 15, WHITE, 62), foil_canvas_box(&a.c, x + 60 - i * 31 % 90, y + 14, 360, 22, 11, WHITE, 52);
    }
}

static void (*const DRAW[ART_COUNT])(void) = {orbs, core, cells, sonar, glow, stone, capsule, plane, compass, scope, map, tape, record, medal, sky};

static void paint(void)
{
    a.now = ui_time();
    bool charging;
    a.battery = ui_battery_now(&charging);
    foil_canvas_clip(&a.c, 0, 0, BASE, BASE);
    DRAW[a.kind]();
}

static void draw(void)
{
    if (!a.c.px) return;
    paint();
    lv_obj_invalidate(a.image);
}

static void step(lv_timer_t *t)
{
    a.t += (float) LV_MIN(lv_tick_elaps(a.last), 400) / 1000.f; /* by the clock, however long a picture takes */
    a.last = lv_tick_get();
    draw();
    /* A chip that is slow at it gets as much time again for the finger and the rest. */
    lv_timer_set_period(t, LV_CLAMP(TICK, lv_tick_elaps(a.last) * 5 / 2, 250));
}

/* Drawn anew, as when the battery says another number, the same picture goes on where it was. */
static struct { int kind; float t; uint32_t at; } kept = {.kind = -1};
static void drop(void)
{
    if (a.alive) kept.kind = a.kind, kept.t = a.t, kept.at = lv_tick_get();
    if (a.alive) lv_timer_delete(a.alive);
    foil_big_free(a.c.px);
    foil_big_free(a.lid);
    memset(&a, 0, sizeof a);
}

static void gone(lv_event_t *e)
{
    /* The next screen may already hold a picture of its own. */
    if (lv_event_get_target(e) == a.image) drop();
}

lv_obj_t *ui_art_begin(lv_obj_t *on, int kind, bool still)
{
    drop();
    uint16_t *px = foil_big_alloc(BASE * BASE * 2);
    if (!px || kind < 0 || kind >= ART_COUNT) { foil_big_free(px); return NULL; }
    a.c = (foil_canvas_t) {.px = px, .w = BASE, .h = BASE};
    a.kind = kind;
    if (!still && !ui_frozen() && kept.kind == kind && lv_tick_elaps(kept.at) < 700) a.t = kept.t;
    kept.kind = -1;
    a.picture = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = BASE, .h = BASE, .stride = BASE * 2}, .data_size = BASE * BASE * 2, .data = (const uint8_t *) px};
    a.image = lv_image_create(on);
    lv_obj_add_event_cb(a.image, gone, LV_EVENT_DELETE, NULL);
    lv_image_set_src(a.image, &a.picture);
    lv_image_set_pivot(a.image, 0, 0);
    if (ui.stage != BASE) lv_image_set_scale(a.image, (uint32_t) (ui.stage * 256 / BASE));
    draw();
    if (!still && !ui_frozen()) a.last = lv_tick_get(), a.alive = lv_timer_create(step, TICK, NULL);
    return a.image;
}

void ui_art_minute(void) { draw(); }

const ui_art_words_t *ui_art_words(int kind)
{
    static const ui_art_words_t ON[ART_COUNT] = {
        [ART_ORBS] = {40, 96, 134, 0xffffff, 0xffe27a, 0xf0f8e8}, [ART_CORE] = {74, -8, 46, 0x08406e, 0x0a5c9c, 0x08406e},
        [ART_CELLS] = {112, 2, -70, 0xffa028, 0xffa028, 0xffa028}, [ART_SONAR] = {74, -8, 48, PALE, 0x6cf4d8, 0x9fd8d8},
        [ART_GLOW] = {96, -8, 60, 0x7dffa0, 0x7dffa0, 0x5fd880}, [ART_STONE] = {96, -10, 62, 0xe8fbff, 0x74dcff, 0xb4e4f0},
        [ART_CAPSULE] = {62, 0, 118, INK, INK, 0x55555c}, [ART_PLANE] = {74, -86, 126, 0xffffff, 0xffe27a, 0xffffff},
        [ART_COMPASS] = {40, 92, 134, PALE, 0xffd98a, 0xd8c8a0}, [ART_SCOPE] = {84, 84, 146, PALE, 0xffbe4a, QUIET},
        [ART_MAP] = {62, 100, 144, PALE, 0x7cc4ff, QUIET}, [ART_TAPE] = {74, -72, 174, 0x32323c, 0xd8583c, PALE},
        [ART_RECORD] = {62, -10, 38, 0x32323c, 0xc86a10, 0x55555c}, [ART_MEDAL] = {40, 134, 170, 0xffffff, 0xffffff, 0xf0f2f6},
        [ART_SKY] = {96, 6, -62, 0xffffff, 0xffe27a, 0xffffff}};
    return &ON[kind];
}

void ui_art_paint(int kind, uint16_t *dots, float seconds)
{
    if (a.image) return;
    a.c = (foil_canvas_t) {.px = dots, .w = BASE, .h = BASE};
    a.kind = kind;
    a.t = seconds;
    paint();
    a.c.px = NULL;
}
