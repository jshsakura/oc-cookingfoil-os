/*
 * The pictures behind the drawn lock screens. One picture of the whole glass is kept while such a screen is up, and
 * drawn anew eleven times a second; at rest once a minute. What they show is true where it can be: the hour and the
 * second by the clock, and the battery on the gauges.
 */
#include <math.h>
#include <string.h>

#include "canvas.h"
#include "engine.h"
#include "ui_face_art.h"

#define MID (BASE / 2)
#define RGB(r, g, b) (uint16_t) (((r) &0xf8) << 8 | ((g) &0xfc) << 3 | (b) >> 3)
#define WHITE RGB(255, 255, 255)
#define TICK 90
#define QUICK 55 /* the radar, whose light has to flow */

static struct {
    foil_canvas_t c;
    lv_image_dsc_t picture;
    lv_obj_t *image;
    lv_timer_t *alive;
    int kind, battery;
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
    const int top = LV_MAX(0, (int) (MID - r1 - 1)), foot = LV_MIN(BASE - 1, (int) (MID + r1 + 1));
    for (int y = top; y <= foot; y++) {
        const float dy = (float) y + .5f - MID, half = out - dy * dy;
        if (half <= 0) continue;
        const int reach = (int) sqrtf(half) + 1, skip = in - dy * dy > 0 ? (int) sqrtf(in - dy * dy) - 1 : 0;
        for (int x = LV_MAX(0, MID - reach); x < LV_MIN(BASE, MID + reach); x++) {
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
static void orbs(void)
{
    const uint16_t glass = RGB(84, 110, 73), line = RGB(158, 190, 150), ink = RGB(48, 48, 40), metal = RGB(208, 210, 196), shade = RGB(158, 156, 142);
    /* Where they lie from the middle, how far the light goes, and which are near. */
    static const struct { int16_t x, y; uint8_t r, bright; } ORB[7] = {{-20, -40, 34, 1}, {20, -45, 34, 1}, {-172, -14, 26, 0}, {-166, 34, 35, 1}, {100, -152, 29, 0}, {-12, 176, 26, 0}, {138, 62, 26, 0}};
    fill(glass);
    /* Now and then the knob goes down and it looks closer, or out again; and the one who carries it walks on. */
    const float turn = fmodf(a.t + 5, 14), into = turn < 7 ? turn / .8f : (turn - 7) / .8f, k = into < 1 ? into * into * (3 - 2 * into) : 1;
    const float zoom = 1 + .5f * (turn < 7 ? 1 - k : k), wx = sine(a.t * 13) * 26, wy = cosine(a.t * 9) * 20;
    const bool pressed = into < .45f && a.t > 1;
    for (int i = -8; i <= 8; i++) {
        const float step = 34 * zoom, off = (float) i * step, s = .342f, c = .94f;
        for (int n = 0; n < 2; n++) {
            const float nx = n ? s : c, ny = n ? c : -s, tx = n ? c : s, ty = n ? -s : c, off_n = off + fmodf((wx * nx + wy * ny) * zoom, step);
            if (fabsf(off_n) > 222) continue;
            foil_canvas_line(&a.c, (int) (MID + nx * off_n - tx * 224), (int) (MID + ny * off_n - ty * 224), (int) (MID + nx * off_n + tx * 224), (int) (MID + ny * off_n + ty * 224), 2, line);
        }
    }
    /* A wave goes out every other second and a bit. What it passes flares up and fades until the next. */
    const float wave = fmodf(a.t, 2.4f) * 130;
    if (wave > 12 && wave < 206) ring((int) wave, 4, blend(glass, RGB(206, 255, 190), 190 - (int) (wave * .7f))), ring((int) wave - 6, 3, blend(glass, line, 90));
    for (int i = 0; i < 7; i++) {
        float x = ((float) ORB[i].x + wx) * zoom, y = ((float) ORB[i].y + wy) * zoom;
        const float far = sqrtf(x * x + y * y);
        if (far > 184) x *= 184 / far, y *= 184 / far;
        const float since = fmodf(wave - LV_MIN(far, 184) + 312, 312) / 130, flare = since < .7f ? 1 - since / .7f : 0;
        shine(MID + (int) x, MID + (int) y, ORB[i].r + (int) (flare * 14), ORB[i].bright || flare > .5f, a.alive || a.t > 0 ? 150 + (int) (flare * 106) : 256);
    }
    corner(MID, 228, MID - 12, 250, MID + 12, 250, RGB(214, 40, 34));
    /* The case, inked as it is drawn by hand: light from above, a shadow below, and a few scratches. */
    arc(0, 360, 207, 234, metal);
    arc(118, 236, 221, 234, shade);
    arc(20, 100, 206, 211, RGB(58, 74, 52));
    ring(220, 2, blend(metal, ink, 150)), ring(209, 3, ink), ring(233, 2, ink);
    static const uint16_t NICK[6] = {62, 134, 152, 209, 247, 292};
    for (int i = 0; i < 6; i++) spoke(NICK[i], 224, 230, 2, ink), spoke((float) NICK[i] + 2, 225, 229, 2, ink);
    /* The knob on top. */
    const int low = pressed ? 9 : 0;
    box(MID - 46, -8, 92, 36 - low, 9, ink), box(MID - 43, -8, 86, 33 - low, 7, pressed ? RGB(150, 150, 140) : RGB(128, 128, 120));
    for (int i = -3; i <= 3; i++) box(MID + i * 12 - 1, 0, 3, 21 - low, 1, RGB(70, 70, 64));
}

static void core(void)
{
    const uint16_t back = RGB(4, 10, 18), blue = RGB(70, 190, 255), pale = RGB(225, 248, 255);
    const float beat = .5f + .5f * sine(a.t * 140);
    fill(back);
    for (int i = 0; i < 4; i++) disc(MID, MID, 200 - i * 14, blend(back, blue, 8 + i * 10 + (int) (beat * 12)));
    ring(228, 4, blend(back, blue, 70));
    arc(0, seconds() * 6, 212, 224, blue);
    for (int i = 0; i < 10; i++) {
        /* The light runs round them. */
        const float turn = fmodf(a.t * 5 - (float) i + 10, 10);
        const int lit = 90 + (turn < 3 ? (int) (160 - turn * 50) : 0);
        arc((float) i * 36 + 4, (float) i * 36 + 32, 146, 190, blend(back, blue, 80));
        arc((float) i * 36 + 8, (float) i * 36 + 28, 155, 181, blend(blue, pale, lit));
        spoke((float) i * 36, 142, 196, 6, RGB(120, 96, 60));
    }
    ring(136, 6, RGB(150, 170, 184));
    disc(MID, MID, 122, blend(back, blue, 90)), disc(MID, MID, 112, blend(blue, pale, 130 + (int) (beat * 70)));
}

static void cells(void)
{
    const uint16_t hot = a.battery >= 0 && a.battery < 20 ? RGB(255, 50, 40) : RGB(255, 140, 20);
    fill(0);
    for (int row = 0; row < 11; row++) for (int col = 0; col < 8; col++) {
        const int x = 2 + col * 66, y = 8 + row * 46 + col % 2 * 23, r = 21, h = 18;
        if (y > 128 && y < 338) continue;
        const float glow = sine((float) (x + y * 2) + a.t * 90);
        const uint16_t c = blend(0, hot, glow > .8f ? 200 : glow > .5f ? 90 : 34);
        box(x - r / 2, y - h, r - 1, h * 2, 0, c), corner(x - r / 2, y - h, x - r / 2, y + h, x - r, y, c), corner(x + r / 2, y - h, x + r / 2, y + h, x + r, y, c);
    }
    box(0, 144, BASE, 4, 0, hot), box(0, 318, BASE, 4, 0, hot);
    /* What is left in the battery. */
    box(103, 292, 260, 9, 4, blend(0, hot, 60)), box(103, 292, a.battery < 0 ? 260 : 9 + a.battery * 251 / 100, 9, 4, hot);
}

static void sweep(float hand, float reach, int steps, float wide, uint16_t back, uint16_t ink, int most)
{
    for (int i = steps; i > 0; i--) arc(hand - (float) i * wide, hand - (float) (i - 1) * wide + .7f, 0, reach, blend(back, ink, (steps + 1 - i) * most / steps));
    spoke(hand, 0, reach, 4, ink);
}
static void echoes(float hand, uint16_t back, uint16_t ink, int count)
{
    for (int i = 0; i < count; i++) {
        const float at = (float) (i * 137 % 360), behind = fmodf(hand - at + 720, 360);
        disc(px(at, (float) (150 + i * 53 % 46)), py(at, (float) (150 + i * 53 % 46)), 6 + i % 3 * 2, blend(back, ink, 250 - (int) (behind * .6f)));
    }
}
static void sonar(void)
{
    const uint16_t back = RGB(2, 16, 34), line = RGB(18, 84, 110), ink = RGB(90, 240, 210);
    const float hand = seconds() * 6;
    fill(back);
    sweep(hand, 208, 9, 8, back, RGB(20, 130, 130), 190);
    for (int r = 104; r <= 208; r += 52) ring(r, 2, line);
    for (int i = 0; i < 36; i++) spoke((float) i * 10, i % 3 ? 216 : 210, 226, i % 3 ? 2 : 4, line);
    echoes(hand, back, ink, 6);
    disc(MID, MID, 102, blend(back, line, 60)), ring(102, 2, line);
}
static void glow(void)
{
    const uint16_t ink = RGB(70, 255, 110), back = blend(0, ink, 22), dim = blend(back, ink, 80);
    const float hand = fmodf(a.t * 60, 360);
    fill(back);
    sweep(hand, 200, 10, 7, back, ink, 100);
    for (int r = 66; r <= 200; r += 67) ring(r, 2, dim);
    for (int i = 0; i < 8; i++) spoke((float) i * 45, 16, 200, 2, dim);
    echoes(hand, back, ink, 7);
    ring(228, 4, dim);
    arc(0, a.battery < 0 ? 0 : (float) a.battery * 3.6f, 211, 217, ink);
    for (int y = (int) (a.t * 11) % 5; y < BASE; y += 5) foil_canvas_box(&a.c, 0, y, BASE, 1, 0, 0, 100);
}

static void stone(void)
{
    /* Twelve signs of our own, out of a few strokes. */
    static const uint8_t SIGNS[12] = {27, 46, 53, 14, 57, 39, 22, 43, 61, 30, 51, 15};
    const uint16_t back = RGB(14, 20, 30), rock = RGB(34, 42, 54), light = RGB(80, 210, 255), water = RGB(20, 58, 72);
    fill(back);
    disc(MID, MID, 229, rock), ring(227, 3, blend(rock, light, 120));
    for (int i = 0; i < 12; i++) {
        const float deg = (float) i * 30, s = sine(deg), c = cosine(deg), x = MID + s * 197, y = MID - c * 197;
        const uint16_t ink = i == a.now.tm_hour % 12 ? WHITE : blend(rock, light, 90 + (int) (50 * sine(a.t * 60 - deg)));
        const float thick = i == a.now.tm_hour % 12 ? 5 : 3;
        static const int8_t STROKE[6][4] = {{-9, 12, 9, 12}, {0, 12, 0, -12}, {-9, -12, 9, -12}, {-9, 0, 9, 0}, {-9, 12, -9, 0}, {9, 0, 9, -12}};
        for (int k = 0; k < 6; k++) {
            const int8_t *q = STROKE[k];
            if (SIGNS[i] >> k & 1) bar(x + c * q[0] + s * q[1], y + s * q[0] - c * q[1], x + c * q[2] + s * q[3], y + s * q[2] - c * q[3], thick, ink);
        }
    }
    arc(0, (float) a.now.tm_min * 6 + seconds() * .1f, 164, 172, light);
    disc(MID, MID, 160, water);
    disc(166, 172, 66, RGB(28, 74, 80)), disc(166, 172, 40, RGB(36, 90, 88)), disc(306, 292, 56, RGB(28, 74, 80)), disc(306, 292, 30, RGB(36, 90, 88));
    const float wave = fmodf(a.t, 3) * 50;
    if (wave > 8) ring((int) wave, 2, blend(water, light, 150 - (int) wave));
}

static void capsule(void)
{
    static const uint16_t LIDS[7] = {RGB(236, 56, 52), RGB(60, 150, 240), RGB(255, 160, 30), RGB(70, 190, 120), RGB(170, 110, 230), RGB(240, 100, 160), RGB(40, 170, 190)};
    const uint16_t lid = LIDS[a.now.tm_wday % 7], dark = blend(lid, 0, 90), pale = RGB(246, 246, 248);
    const float tilt = fmodf(a.t, 7) < .8f ? sine(a.t * 900) * 6 : 0, c = cosine(tilt), n = sine(tilt);
    fill(pale);
#define AT(u, v) (int) (MID + c * (u) - n * (v)), (int) (MID + n * (u) + c * (v))
    corner(AT(-420, 0), AT(420, 0), AT(420, -520), lid), corner(AT(-420, 0), AT(420, -520), AT(-420, -520), lid);
#undef AT
    for (int i = 0; i < 4; i++) disc(px(-50 + (float) i * 34 + tilt, 172), py(-50 + (float) i * 34 + tilt, 172), 15 - i * 3, blend(lid, pale, 110));
    spoke(90 + tilt, -240, 240, 14, dark);
    box(MID - 104, MID - 58, 208, 116, 38, dark), box(MID - 95, MID - 49, 190, 98, 30, pale);
    ring(233, 7, blend(lid, 0, 60));
}

static void plane(void)
{
    const uint16_t dark = RGB(20, 22, 26), brass = RGB(196, 150, 70), yellow = RGB(255, 204, 40);
    const float roll = sine(a.t * 24) * 9, s = sine(-roll), c = cosine(-roll), off = 24 + sine(a.t * 17) * 10;
    fill(RGB(50, 140, 220));
#define FX(u, v) (MID + c * (float) (u) - s * ((float) (v) + off))
#define FY(u, v) (MID + s * (float) (u) + c * ((float) (v) + off))
    corner((int) FX(-420, 0), (int) FY(-420, 0), (int) FX(420, 0), (int) FY(420, 0), (int) FX(420, 560), (int) FY(420, 560), RGB(130, 84, 44));
    corner((int) FX(-420, 0), (int) FY(-420, 0), (int) FX(420, 560), (int) FY(420, 560), (int) FX(-420, 560), (int) FY(-420, 560), RGB(130, 84, 44));
    bar(FX(-300, 0), FY(-300, 0), FX(300, 0), FY(300, 0), 4, WHITE);
    for (int i = 1; i <= 2; i++) { const int w = i & 1 ? 24 : 46; bar(FX(-w, i * 26), FY(-w, i * 26), FX(w, i * 26), FY(w, i * 26), 3, WHITE); }
#undef FX
#undef FY
    box(92, MID + 20, 70, 8, 4, yellow), box(304, MID + 20, 70, 8, 4, yellow), disc(MID, MID + 24, 7, yellow);
    ring(234, 40, dark), ring(196, 3, brass);
    for (int i = 0; i < 60; i += 5) spoke((float) i * 6, 200, 208, 3, i * 6 <= seconds() * 6 ? yellow : RGB(80, 84, 92));
}

static void compass(void)
{
    const uint16_t brass = RGB(196, 150, 70), face = RGB(28, 24, 20), pale = RGB(250, 240, 214);
    fill(face);
    ring(233, 16, brass), ring(214, 3, blend(face, brass, 150));
    for (int i = 0; i < 60; i++) spoke((float) i * 6, i % 5 ? 198 : 186, 210, i % 5 ? 2 : 5, i % 15 ? brass : pale);
    /* A rose of eight points, and on it the needle: its red end is the hour. The brass hand is the minute. */
    for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) {
        const float d = (float) (i * 90 + (k ? 0 : 45)), far = k ? 150 : 104;
        corner(px(d, far), py(d, far), px(d - 45, 26), py(d - 45, 26), MID, MID, blend(face, brass, k ? 120 : 70));
        corner(px(d, far), py(d, far), px(d + 45, 26), py(d + 45, 26), MID, MID, blend(face, brass, k ? 70 : 40));
    }
    const float minute = (float) a.now.tm_min * 6 + seconds() * .1f, hour = (float) (a.now.tm_hour % 12) * 30 + (float) a.now.tm_min * .5f + sine(a.t * 260) * .8f;
    spoke(minute, -30, 178, 8, blend(brass, WHITE, 90));
    corner(px(hour, 122), py(hour, 122), px(hour - 90, 16), py(hour - 90, 16), px(hour + 90, 16), py(hour + 90, 16), RGB(230, 60, 50));
    corner(px(hour + 180, 76), py(hour + 180, 76), px(hour - 90, 16), py(hour - 90, 16), px(hour + 90, 16), py(hour + 90, 16), pale);
    disc(MID, MID, 15, brass), disc(MID, MID, 6, face);
}

static void scope(void)
{
    const uint16_t red = RGB(255, 60, 50), back = RGB(10, 8, 12), grid = RGB(44, 24, 30), steel = RGB(200, 204, 214);
    fill(back);
    const int dx = (int) (a.t * 14) % 90, x = MID + (int) (sine(a.t * 31) * 84), y = MID - 56 + (int) (sine(a.t * 47) * 44);
    for (int i = 0; i <= 6; i++) box(i * 90 - dx, 0, 2, BASE, 0, grid), box(0, i * 90, BASE, 2, 0, grid);
    /* A small drone that is being followed. */
    bar((float) x - 24, (float) y - 12, (float) x + 24, (float) y + 12, 3, steel), bar((float) x - 24, (float) y + 12, (float) x + 24, (float) y - 12, 3, steel);
    box(x - 14, y - 7, 28, 14, 7, steel);
    for (int k = 0; k < 4; k++) disc(x + (k & 1 ? 24 : -24), y + (k & 2 ? 12 : -12), 6, blend(back, steel, 150));
    foil_canvas_frame(&a.c, x - 40, y - 30, 80, 60, 8, 3, RGB(90, 255, 140));
    ring(122, 2, red), ring(222, 2, blend(back, red, 90));
    box(MID - 1, 34, 2, 156, 0, red), box(34, MID - 1, 150, 2, 0, red), box(282, MID - 1, 150, 2, 0, red);
    for (int i = 1; i < 8; i++) box(MID - 6, 188 - i * 20, 12, 2, 0, red), box(MID + 48 + i * 18, MID - 6, 2, 12, 0, red), box(MID - 50 - i * 18, MID - 6, 2, 12, 0, red);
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
    for (int k = 0; k < 2; k++) {
        const int r = k ? 15 : 21, y = MID - 40;
        const uint16_t c = k ? WHITE : 0;
        corner(MID, y - r, MID - r * 3 / 4, y + r, MID, y + r / 2, c), corner(MID, y - r, MID + r * 3 / 4, y + r, MID, y + r / 2, c);
    }
    ring(234, 24, rim);
    /* Health is the battery, and the armour is the minute filling up. */
    arc(184, 356, 214, 226, RGB(30, 60, 36)), arc(184, 184 + (float) (a.battery < 0 ? 100 : a.battery) * 1.72f, 214, 226, a.battery >= 0 && a.battery < 20 ? RGB(230, 70, 60) : RGB(90, 210, 100));
    arc(4, 176, 214, 226, RGB(24, 48, 80)), arc(4, 4 + seconds() * 2.9f, 214, 226, RGB(80, 160, 250));
    box(MID - 104, 288, 208, 112, 34, rim);
}

static void reel(int x, int y, int r, float turn)
{
    disc(x, y, r, RGB(58, 40, 30)), disc(x, y, 34, RGB(236, 232, 220));
    for (int i = 0; i < 6; i++) disc(x + (int) (sine(turn + (float) i * 60) * 21), y - (int) (cosine(turn + (float) i * 60) * 21), 6, RGB(40, 40, 48));
    disc(x, y, 9, RGB(40, 40, 48));
}
static void tape(void)
{
    const uint16_t ink = RGB(255, 120, 90), dark = RGB(32, 32, 40);
    const float part = (float) a.now.tm_min + seconds() / 60; /* an hour a side */
    fill(blend(ink, 0, 170));
    box(28, 88, 410, 288, 28, RGB(44, 44, 54)), box(48, 106, 370, 192, 16, ink), box(64, 118, 338, 84, 10, RGB(246, 240, 224));
    box(108, 212, 250, 76, 38, RGB(30, 30, 38));
    reel(150, 250, 37 - (int) (part / 20), a.t * 90), reel(316, 250, 34 + (int) (part / 20), a.t * 90);
    corner(116, 376, 148, 314, 318, 314, dark), corner(116, 376, 318, 314, 350, 376, dark);
    disc(168, 350, 8, RGB(90, 90, 100)), disc(298, 350, 8, RGB(90, 90, 100));
}
static void record(void)
{
    const uint16_t vinyl = RGB(16, 16, 19), label = RGB(255, 178, 60);
    fill(RGB(6, 6, 8));
    disc(MID, MID, 230, vinyl);
    for (int r = 124; r < 228; r += 7) ring(r, 2, r > 170 && r < 180 ? RGB(6, 6, 8) : RGB(30, 30, 35));
    for (int k = 0; k < 2; k++) for (int i = 0; i < 4; i++) arc((float) (34 + k * 180 + i * 5), (float) (39 + k * 180 + i * 5), 122, 227, blend(vinyl, WHITE, i == 1 || i == 2 ? 44 : 22));
    disc(MID, MID, 116, label);
    for (int i = 0; i < 12; i++) spoke(a.t * 40 + (float) i * 30, 98, 110, 5, blend(label, 0, i ? 40 : 170));
    disc(MID, MID, 92, blend(label, WHITE, 210));
}

static void (*const DRAW[ART_COUNT])(void) = {orbs, core, cells, sonar, glow, stone, capsule, plane, compass, scope, map, tape, record};

static void draw(void)
{
    if (!a.c.px) return;
    a.now = ui_time();
    bool charging;
    a.battery = ui_battery_now(&charging);
    foil_canvas_clip(&a.c, 0, 0, BASE, BASE);
    DRAW[a.kind]();
    lv_obj_invalidate(a.image);
}

static void step(lv_timer_t *t)
{
    LV_UNUSED(t);
    a.t += (float) LV_MIN(lv_tick_elaps(a.last), 200) / 1000.f; /* by the clock, however long a picture takes */
    a.last = lv_tick_get();
    draw();
}

static void drop(void)
{
    if (a.alive) lv_timer_delete(a.alive);
    foil_big_free(a.c.px);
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
    a.picture = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = BASE, .h = BASE, .stride = BASE * 2}, .data_size = BASE * BASE * 2, .data = (const uint8_t *) px};
    a.image = lv_image_create(on);
    lv_obj_add_event_cb(a.image, gone, LV_EVENT_DELETE, NULL);
    lv_image_set_src(a.image, &a.picture);
    lv_image_set_pivot(a.image, 0, 0);
    if (ui.stage != BASE) lv_image_set_scale(a.image, (uint32_t) (ui.stage * 256 / BASE));
    draw();
    if (!still && !ui_frozen()) a.last = lv_tick_get(), a.alive = lv_timer_create(step, kind == ART_ORBS ? QUICK : TICK, NULL);
    return a.image;
}

void ui_art_minute(void) { draw(); }
