#include "canvas.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

#include "engine.h"
#include "port.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define FAST IRAM_ATTR
#else
#define FAST
#endif

/* Far enough outside any glass, near enough that sums of a few never overflow. */
#define FAR_OUT 8192

static int within(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static inline uint16_t mix(uint16_t under, uint16_t over, int alpha)
{
    const uint32_t m = 0x07e0f81f, u = (under | (uint32_t) under << 16) & m, o = (over | (uint32_t) over << 16) & m;
    const uint32_t r = (u + (((o - u) * (uint32_t) ((alpha + 4) >> 3)) >> 5)) & m;
    return (uint16_t) (r | r >> 16);
}

void foil_canvas_clip(foil_canvas_t *c, int x, int y, int w, int h)
{
    x = within(x, 0, c->w), y = within(y, 0, c->h);
    c->x0 = x, c->y0 = y;
    c->x1 = x + within(w, 0, c->w - x), c->y1 = y + within(h, 0, c->h - y);
}

/* ---------------------------------------------------------------------- shapes */

static inline void dot(const foil_canvas_t *c, int x, int y, uint16_t color, int alpha)
{
    if (x < c->x0 || x >= c->x1 || alpha <= 0) return;
    uint16_t *d = c->px + y * c->w + x;
    *d = alpha >= 252 ? color : mix(*d, color, alpha);
}

/* One row from `left` to `right`, in 256ths of a pixel; the two ends are covered in part. */
static void span(const foil_canvas_t *c, int y, int left, int right, uint16_t color, int alpha)
{
    if (y < c->y0 || y >= c->y1 || right <= left) return;
    const int from = left >> 8, to = right >> 8;
    if (from == to) {
        dot(c, from, y, color, (right - left) * alpha >> 8);
        return;
    }
    int a = from, b = to;
    if (left & 255) dot(c, a++, y, color, (256 - (left & 255)) * alpha >> 8);
    if (right & 255) dot(c, b, y, color, (right & 255) * alpha >> 8);
    a = a < c->x0 ? c->x0 : a;
    b = b > c->x1 ? c->x1 : b;
    uint16_t *d = c->px + y * c->w + a;
    if (alpha >= 252) {
        /* Two at a time. */
        typedef uint32_t __attribute__((may_alias)) pair_t;
        int n = b - a;
        if (n > 0 && ((uintptr_t) d & 2)) *d++ = color, n--;
        pair_t *two = (pair_t *) (void *) d;
        const uint32_t pair = color | (uint32_t) color << 16;
        for (int i = n >> 1; i > 0; i--) *two++ = pair;
        if (n > 0 && (n & 1)) *(uint16_t *) (void *) two = color;
    }
    else for (int i = b - a; i > 0; i--, d++) *d = mix(*d, color, alpha);
}

/* How far a corner of radius r pushes the edge in on this row, in 256ths. */
static int inset(int row, int h, int r)
{
    const int from_end = row < h - 1 - row ? row : h - 1 - row;
    if (from_end >= r) return 0;
    /* The round board takes long over a root, and there is one for each row of each disc: they are worked out once.
     * Two threads may do that at the same time; both write the same. */
    enum { KNOWN = 256 };
    static FOIL_FAR uint16_t known[KNOWN * (KNOWN - 1) / 2];
    static _Atomic bool is_known[KNOWN];
    if (r < KNOWN) {
        uint16_t *of = known + r * (r - 1) / 2;
        if (!atomic_load_explicit(&is_known[r], memory_order_acquire)) {
            for (int i = 0; i < r; i++) {
                const float up = (float) (r - i) - .5f;
                of[i] = (uint16_t) (((float) r - sqrtf((float) (r * r) - up * up)) * 256);
            }
            atomic_store_explicit(&is_known[r], true, memory_order_release);
        }
        return of[from_end];
    }
    const float up = (float) (r - from_end) - .5f;
    return (int) (((float) r - sqrtf((float) (r * r) - up * up)) * 256);
}

static bool fits(const foil_canvas_t *c, int *x, int *y, int *w, int *h, int *r)
{
    if (!c->px || *w <= 0 || *h <= 0) return false;
    *x = within(*x, -FAR_OUT, FAR_OUT), *y = within(*y, -FAR_OUT, FAR_OUT);
    *w = within(*w, 1, FAR_OUT * 2), *h = within(*h, 1, FAR_OUT * 2);
    *r = within(*r, 0, (*w < *h ? *w : *h) / 2);
    return true;
}

void foil_canvas_box(const foil_canvas_t *c, int x, int y, int w, int h, int r, uint16_t color, int alpha)
{
    if (!fits(c, &x, &y, &w, &h, &r) || alpha <= 0) return;
    if (alpha > 255) alpha = 255;
    const int last = y + h < c->y1 ? y + h : c->y1;
    for (int row = y < c->y0 ? c->y0 : y; row < last; row++) {
        const int in = r ? inset(row - y, h, r) : 0;
        span(c, row, x * 256 + in, (x + w) * 256 - in, color, alpha);
    }
}

void foil_canvas_frame(const foil_canvas_t *c, int x, int y, int w, int h, int r, int t, uint16_t color)
{
    if (!fits(c, &x, &y, &w, &h, &r) || t <= 0) return;
    t = within(t, 1, (w < h ? w : h) / 2 + 1);
    const int last = y + h < c->y1 ? y + h : c->y1;
    for (int row = y < c->y0 ? c->y0 : y; row < last; row++) {
        const int in = r ? inset(row - y, h, r) : 0, left = x * 256 + in, right = (x + w) * 256 - in;
        const int deep = row - y - t, high = h - t * 2;
        if (deep < 0 || deep >= high || w <= t * 2) {
            span(c, row, left, right, color, 255);
            continue;
        }
        const int more = r > t ? inset(deep, high, r - t) : 0;
        span(c, row, left, (x + t) * 256 + more, color, 255);
        span(c, row, (x + w - t) * 256 - more, right, color, 255);
    }
}

void foil_canvas_triangle(const foil_canvas_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color)
{
    if (!c->px) return;
    int p[3][2] = {{x0, y0}, {x1, y1}, {x2, y2}};
    int top = FAR_OUT, bottom = -FAR_OUT;
    for (int i = 0; i < 3; i++) {
        p[i][0] = within(p[i][0], -FAR_OUT, FAR_OUT), p[i][1] = within(p[i][1], -FAR_OUT, FAR_OUT);
        if (p[i][1] < top) top = p[i][1];
        if (p[i][1] > bottom) bottom = p[i][1];
    }
    /* The round board has no division of 64 bits; on a glass nothing is so large that it takes one. */
    bool is_small = true;
    for (int i = 0; i < 3; i++) is_small = is_small && p[i][0] > -1024 && p[i][0] < 2048 && p[i][1] > -1024 && p[i][1] < 1024;
    if (is_small) {
        for (int y = top < c->y0 ? c->y0 : top; y < bottom && y < c->y1; y++) {
            int left = INT32_MAX, right = INT32_MIN;
            for (int i = 0; i < 3; i++) {
                const int *a = p[i], *b = p[(i + 1) % 3];
                if ((a[1] <= y) == (b[1] <= y)) continue;
                const int x = a[0] * 256 + (b[0] - a[0]) * ((y - a[1]) * 256 + 128) / (b[1] - a[1]);
                if (x < left) left = x;
                if (x > right) right = x;
            }
            if (left < right) span(c, y, left, right, color, 255);
        }
        return;
    }
    for (int y = top < c->y0 ? c->y0 : top; y < bottom && y < c->y1; y++) {
        /* Where the middle of this row crosses the sides. */
        int64_t left = INT32_MAX, right = INT32_MIN;
        for (int i = 0; i < 3; i++) {
            const int *a = p[i], *b = p[(i + 1) % 3];
            if ((a[1] <= y) == (b[1] <= y)) continue;
            const int64_t x = a[0] * 256 + (int64_t) (b[0] - a[0]) * ((y - a[1]) * 256 + 128) / (b[1] - a[1]);
            if (x < left) left = x;
            if (x > right) right = x;
        }
        if (left < right) span(c, y, (int) left, (int) right, color, 255);
    }
}

bool foil_arc(foil_arc_t *a, int x, int y, int r0, int r1, int from, int to)
{
    enum { ROUND = 360 * 64, FAR = FAR_OUT * 16 };
    if (to <= from || r1 <= 0 || r0 >= r1) return false;
    const float part = 3.14159265f / 180 / 64, f = (float) (from % ROUND) * part, t = (float) (to % ROUND) * part;
    const int64_t wide = (int64_t) to - from;
    *a = (foil_arc_t) {.x = (float) within(x, -FAR, FAR) / 16, .y = (float) within(y, -FAR, FAR) / 16, .r0 = (float) (r0 > 0 ? within(r0, 0, FAR) : 0) / 16, .r1 = (float) within(r1, 0, FAR) / 16,
                       .from_s = sinf(f), .from_c = cosf(f), .to_s = sinf(t), .to_c = cosf(t), .is_whole = wide >= ROUND, .is_over = wide > ROUND / 2};
    return true;
}

/* Of the row `down` under the middle, what lies clockwise of the ray (s, c), or with `other` the other way: *low..*high is cut. */
static void side(float s, float c, float down, bool other, float *low, float *high)
{
    if (other) s = -s, c = -c;
    if (c > 1e-5f) {
        const float at = -s * down / c;
        if (at > *low) *low = at;
    } else if (c < -1e-5f) {
        const float at = -s * down / c;
        if (at < *high) *high = at;
    } else if (s * down < 0) *high = *low;
}

static void between(const foil_canvas_t *c, int y, float x, float from, float to, float low, float high, uint16_t color)
{
    if (from < low) from = low;
    if (to > high) to = high;
    if (to > from) span(c, y, (int) ((x + from) * 256), (int) ((x + to) * 256), color, 255);
}

void foil_canvas_arc(const foil_canvas_t *c, const foil_arc_t *a, uint16_t color)
{
    if (!c->px) return;
    const float most = a->r1 * a->r1, least = a->r0 * a->r0;
    int y = (int) floorf(a->y - a->r1), last = (int) ceilf(a->y + a->r1);
    if (y < c->y0) y = c->y0;
    if (last > c->y1) last = c->y1;
    for (; y < last; y++) {
        const float down = (float) y + .5f - a->y, square = down * down;
        if (square >= most) continue;
        const float out = sqrtf(most - square), in = square < least ? sqrtf(least - square) : 0;
        /* Of more than half a ring it is easier to say what is not there. */
        float low = -out - 1, high = out + 1;
        if (!a->is_whole) side(a->from_s, a->from_c, down, a->is_over, &low, &high), side(a->to_s, a->to_c, down, !a->is_over, &low, &high);
        for (int half = in > 0 ? 0 : 1; half < 2; half++) {
            const float from = half && in > 0 ? in : -out, to = half ? out : -in;
            if (a->is_whole || !a->is_over) between(c, y, a->x, from, to, low, high, color);
            else if (low >= high) between(c, y, a->x, from, to, from, to, color);
            else between(c, y, a->x, from, to, from, low, color), between(c, y, a->x, from, to, high, to, color);
        }
    }
}

void foil_canvas_line(const foil_canvas_t *c, int x0, int y0, int x1, int y1, int t, uint16_t color)
{
    if (!c->px || t <= 0) return;
    x0 = within(x0, -FAR_OUT, FAR_OUT), y0 = within(y0, -FAR_OUT, FAR_OUT);
    x1 = within(x1, -FAR_OUT, FAR_OUT), y1 = within(y1, -FAR_OUT, FAR_OUT);
    t = within(t, 1, 64);
    const int dx = x1 - x0, dy = y1 - y0, half = t / 2;
    if (!dx || !dy) {
        const int x = dx < 0 ? x1 : x0, y = dy < 0 ? y1 : y0;
        foil_canvas_box(c, x - half, y - half, (dx < 0 ? -dx : dx) + t, (dy < 0 ? -dy : dy) + t, 0, color, 255);
        return;
    }
    /* Round pens along the longer way: a line is short and seldom, so this is quick enough. */
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, n = ax > ay ? ax : ay;
    /* Only the pens that may reach into the clip. */
    int from = 0, to = n;
    const int low = c->y0 - t - 2, high = c->y1 + t + 2;
    const int64_t a = (int64_t) ((dy > 0 ? low : high) - y0) * n / dy - 1, b = (int64_t) ((dy > 0 ? high : low) - y0) * n / dy + 1;
    if (a > from) from = a > n ? n + 1 : (int) a;
    if (b < to) to = b < 0 ? -1 : (int) b;
    enum { FINE = 8 };
    if (t <= FINE) {
        /* The pen of a fine line, reckoned once: how much of each of its dots is covered, as span() would say. */
        uint8_t pen[FINE][FINE] = {{0}};
        for (int r = 0; r < t; r++) {
            const int left = half ? inset(r, t, half) : 0, right = t * 256 - left, a0 = left >> 8, b0 = right >> 8;
            if (right <= left) continue;
            if (a0 == b0) {
                pen[r][a0] = (uint8_t) ((right - left) * 255 >> 8);
                continue;
            }
            for (int k = a0; k < b0; k++) pen[r][k] = 255;
            if (left & 255) pen[r][a0] = (uint8_t) ((256 - (left & 255)) * 255 >> 8);
            if (right & 255) pen[r][b0] = (uint8_t) ((right & 255) * 255 >> 8);
        }
        for (int i = from; i <= to; i++) {
            const int x = x0 + dx * i / n - half, y = y0 + dy * i / n - half;
            const int k0 = x < c->x0 ? c->x0 - x : 0, k1 = x + t > c->x1 ? c->x1 - x : t, r1 = y + t > c->y1 ? c->y1 - y : t;
            if (k0 >= k1) continue;
            for (int r = y < c->y0 ? c->y0 - y : 0; r < r1; r++) {
                uint16_t *d = c->px + (y + r) * c->w + x;
                for (int k = k0; k < k1; k++) if (pen[r][k]) d[k] = pen[r][k] >= 252 ? color : mix(d[k], color, pen[r][k]);
            }
        }
        return;
    }
    for (int i = from; i <= to; i++) {
        const int x = x0 + dx * i / n, y = y0 + dy * i / n;
        if (x + t < c->x0 || y + t < c->y0 || x - t > c->x1 || y - t > c->y1) continue;
        foil_canvas_box(c, x - half, y - half, t, t, half, color, 255);
    }
}

/* -------------------------------------------------------------------- pictures */

typedef struct {
    uint32_t at;
    uint16_t x, y, w, h;
} sheet_frame_t;

typedef struct {
    uint16_t color;
    uint8_t alpha, none;
} ink_t;

struct foil_picture {
    uint8_t *data;
    int frames, w, h;
    const ink_t *inks;
    const sheet_frame_t *frame;
    uint32_t *rows; /* where each row of each frame begins, one more than there are rows */
    uint32_t first[]; /* per frame, into rows */
};

/* A row is commands: 0..63 skip n+1, 64..127 one colour n-63 times, 128.. n-127 colours. */
static bool row_is_sound(const uint8_t *p, const uint8_t *end, int w, int colors)
{
    while (p < end) {
        int n = *p++;
        if (n < 64) w -= n + 1;
        else if (n < 128) {
            if (p >= end || *p++ >= colors) return false;
            w -= n - 63;
        } else {
            n -= 127;
            if (end - p < n) return false;
            for (int i = 0; i < n; i++) if (*p++ >= colors) return false;
            w -= n;
        }
        if (w < 0) return false;
    }
    return true;
}

/* Everything is checked here, once, so drawing can trust it. */
static bool sheet_is_sound(foil_picture_t *p, size_t size, int colors)
{
    uint32_t *row = p->rows;
    for (int i = 0; i < p->frames; i++) {
        const sheet_frame_t *f = &p->frame[i];
        if (f->x + f->w > p->w || f->y + f->h > p->h || f->at > size || (f->at & 1) || size - f->at < f->h * 2u) return false;
        const uint16_t *length = (const uint16_t *) (const void *) (p->data + f->at);
        uint32_t at = f->at + f->h * 2u;
        p->first[i] = (uint32_t) (row - p->rows);
        for (int y = 0; y < f->h; y++) {
            *row++ = at;
            if (size - at < length[y] || !row_is_sound(p->data + at, p->data + at + length[y], f->w, colors)) return false;
            at += length[y];
        }
        *row++ = at;
    }
    return true;
}

foil_picture_t *foil_picture_open(uint8_t *data, size_t size)
{
    uint16_t head[4];
    foil_picture_t *p = NULL;
    if (size >= 20 && memcmp(data, "TPR2", 4) == 0) {
        memcpy(head, data + 4, sizeof head);
        const size_t frames_at = 20 + head[3] * sizeof(ink_t), body = frames_at + head[0] * sizeof(sheet_frame_t);
        if (head[0] && head[0] <= 1024 && head[3] && head[3] <= 256 && body <= size) {
            const sheet_frame_t *frame = (const void *) (data + frames_at);
            size_t rows = 0;
            for (int i = 0; i < head[0]; i++) rows += frame[i].h + 1u;
            p = foil_big_alloc(sizeof *p + head[0] * sizeof *p->first + rows * sizeof *p->rows);
            if (p) {
                p->data = data, p->frames = head[0], p->w = head[1], p->h = head[2];
                p->inks = (const void *) (data + 20), p->frame = frame;
                p->rows = p->first + head[0];
                if (sheet_is_sound(p, size, head[3])) return p;
            }
        }
    }
    foil_big_free(p);
    foil_big_free(data);
    return NULL;
}

void foil_picture_close(foil_picture_t *p)
{
    if (!p) return;
    foil_big_free(p->data);
    foil_big_free(p);
}

int foil_picture_frames(const foil_picture_t *p) { return p->frames; }
void foil_picture_size(const foil_picture_t *p, int *w, int *h) { *w = p->w, *h = p->h; }

/* The common case: actual size and all of it on the canvas. */
static void FAST whole(const foil_canvas_t *c, const foil_picture_t *p, const sheet_frame_t *f, const uint32_t *row, const ink_t *inks, int x, int y)
{
    for (int r = 0; r < f->h; r++) {
        const uint8_t *s = p->data + row[r], *end = p->data + row[r + 1];
        uint16_t *d = c->px + (y + r) * c->w + x;
        while (s < end) {
            int n = *s++;
            if (n < 64) d += n + 1;
            else if (n < 128) {
                const ink_t k = inks[*s++];
                n -= 63;
                if (k.alpha > 247) for (; n; n--) *d++ = k.color;
                else for (; n; n--, d++) *d = mix(*d, k.color, k.alpha);
            } else {
                for (n -= 127; n; n--, d++) {
                    const ink_t k = inks[*s++];
                    *d = k.alpha > 247 ? k.color : mix(*d, k.color, k.alpha);
                }
            }
        }
    }
}

static void FAST patch(const foil_canvas_t *c, int x, int y, int w, int h, ink_t k)
{
    const int x1 = x + w < c->x1 ? x + w : c->x1, y1 = y + h < c->y1 ? y + h : c->y1;
    if (x < c->x0) x = c->x0;
    if (y < c->y0) y = c->y0;
    for (; y < y1; y++) {
        uint16_t *d = c->px + y * c->w + x;
        if (k.alpha > 247) for (int i = x1 - x; i > 0; i--) *d++ = k.color;
        else for (int i = x1 - x; i > 0; i--, d++) *d = mix(*d, k.color, k.alpha);
    }
}

/* Actual size, but the clip cuts it or it is mirrored: a large ground of which only the part behind a figure is drawn
 * again. Every run is cut once; no dot asks where the clip is. */
static void FAST part(const foil_canvas_t *c, const foil_picture_t *p, const sheet_frame_t *f, const uint32_t *row, const ink_t *inks, int x, int y, bool flip)
{
    const int first = c->y0 > y + f->y ? c->y0 - y - f->y : 0, last = c->y1 - y - f->y < f->h ? c->y1 - y - f->y : f->h;
    /* The columns of the picture that are seen; mirrored, column 0 is the last dot. */
    const int from = flip ? x + p->w - c->x1 : c->x0 - x, to = flip ? x + p->w - c->x0 : c->x1 - x, step = flip ? -1 : 1;
    for (int r = first; r < last; r++) {
        const uint8_t *s = p->data + row[r], *end = p->data + row[r + 1];
        uint16_t *line = c->px + (y + f->y + r) * c->w + (flip ? x + p->w - 1 : x);
        for (int col = f->x; s < end && col < to;) {
            int n = *s++;
            if (n < 64) { col += n + 1; continue; }
            const bool same = n < 128;
            n -= same ? 63 : 127;
            const uint8_t *k = s;
            s += same ? 1 : n;
            int i = col < from ? from - col : 0;
            const int stop = col + n > to ? to - col : n;
            uint16_t *d = line + (col + i) * step;
            col += n;
            if (same) {
                const ink_t ink = inks[*k];
                if (ink.alpha > 247) for (; i < stop; i++, d += step) *d = ink.color;
                else for (; i < stop; i++, d += step) *d = mix(*d, ink.color, ink.alpha);
            } else for (; i < stop; i++, d += step) {
                const ink_t ink = inks[k[i]];
                *d = ink.alpha > 247 ? ink.color : mix(*d, ink.color, ink.alpha);
            }
        }
    }
}

void foil_canvas_picture(const foil_canvas_t *c, const foil_picture_t *p, int frame, int x, int y, int scale, bool flip, int tint)
{
    if (!c->px || !p || frame < 0 || frame >= p->frames || scale < 1 || scale > 16) return;
    x = within(x, -FAR_OUT, FAR_OUT), y = within(y, -FAR_OUT, FAR_OUT);
    const sheet_frame_t *f = &p->frame[frame];
    const uint32_t *row = p->rows + p->first[frame];
    ink_t inks[256];
    const int colors = (int) (((const uint8_t *) p->frame - (const uint8_t *) p->inks) / sizeof(ink_t));
    memcpy(inks, p->inks, (size_t) colors * sizeof *inks);
    if (tint >= 0) for (int i = 0; i < colors; i++) inks[i].color = (uint16_t) tint;
    const int left = x + f->x, top = y + f->y;
    if (scale == 1 && !flip && left >= c->x0 && top >= c->y0 && left + f->w <= c->x1 && top + f->h <= c->y1) {
        whole(c, p, f, row, inks, left, top);
        return;
    }
    if (scale == 1) {
        part(c, p, f, row, inks, x, y, flip);
        return;
    }
    for (int r = 0; r < f->h; r++) {
        const int at = y + (f->y + r) * scale;
        if (at >= c->y1 || at + scale <= c->y0) continue;
        const uint8_t *s = p->data + row[r], *end = p->data + row[r + 1];
        for (int col = f->x; s < end;) {
            const int b = *s++, n = b < 64 ? b + 1 : b < 128 ? b - 63 : 1;
            int more = b < 128 ? 1 : b - 127;
            for (; more; more--, col += n) {
                if (b < 64) continue;
                patch(c, x + (flip ? p->w - col - n : col) * scale, at, n * scale, scale, inks[*s++]);
            }
        }
    }
}

/* --------------------------------------------------------------------- letters */

typedef struct {
    uint32_t code, at;
    uint8_t w, h;
    int8_t x, y;
    uint8_t step, none[3];
} letter_t;

struct foil_letters {
    uint8_t *data;
    const letter_t *letter;
    int count, height, over, under;
    bool is_fine; /* sixteen steps of ink instead of four */
};

foil_letters_t *foil_letters_open(uint8_t *data, size_t size)
{
    foil_letters_t *f = NULL;
    uint16_t head[2];
    const bool is_fine = size >= 8 && memcmp(data, "TFN2", 4) == 0;
    if (is_fine || (size >= 8 && memcmp(data, "TFN1", 4) == 0)) {
        memcpy(head, data + 4, sizeof head);
        const letter_t *l = (const void *) (data + 8);
        bool sound = head[0] && 8 + head[0] * sizeof *l <= size;
        for (int i = 0; sound && i < head[0]; i++) {
            const size_t dots = l[i].w * l[i].h, bytes = is_fine ? (dots + 1) / 2 : (dots + 3) / 4;
            sound = l[i].at <= size && bytes <= size - l[i].at && (!i || l[i].code > l[i - 1].code);
        }
        if (sound && (f = foil_big_alloc(sizeof *f)) != NULL) {
            *f = (foil_letters_t){.data = data, .letter = l, .count = head[0], .height = head[1], .is_fine = is_fine};
            for (int i = 0; i < f->count; i++) {
                if (l[i].y < f->over) f->over = l[i].y;
                if (l[i].y + l[i].h > f->under) f->under = l[i].y + l[i].h;
            }
            return f;
        }
    }
    foil_big_free(data);
    return NULL;
}

void foil_letters_close(foil_letters_t *f)
{
    if (!f) return;
    foil_big_free(f->data);
    foil_big_free(f);
}

int foil_letters_height(const foil_letters_t *f) { return f->height; }
void foil_letters_reach(const foil_letters_t *f, int *over, int *under) { *over = f->over, *under = f->under; }

static uint32_t next_code(const char **text)
{
    const uint8_t *s = (const uint8_t *) *text;
    uint32_t code = *s++;
    int more = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : code >= 0xc0 ? 1 : 0;
    if (more) code &= 0x3fu >> more;
    for (; more && (*s & 0xc0) == 0x80; more--) code = code << 6 | (*s++ & 0x3f);
    *text = (const char *) s;
    return code;
}

/* A letter that was not baked is skipped as a blank half as wide as the line is high. */
static const letter_t *find(const foil_letters_t *f, uint32_t code)
{
    int low = 0, high = f->count - 1;
    while (low <= high) {
        const int mid = (low + high) / 2;
        const uint32_t at = f->letter[mid].code;
        if (at == code) return &f->letter[mid];
        if (at < code) low = mid + 1;
        else high = mid - 1;
    }
    return NULL;
}

int foil_letters_width(const foil_letters_t *f, const char *text, int scale)
{
    int w = 0;
    while (*text && *text != '\n') {
        const letter_t *l = find(f, next_code(&text));
        w += l ? l->step : f->height / 2;
    }
    return w * scale;
}

/* One letter as large as it was baked. Most of the time goes here when words move about, so only what may land is looked
   at, and the blank of a letter is passed over a byte at a time. */
static void letter(const foil_canvas_t *c, const foil_letters_t *f, const letter_t *l, int x, int y, uint16_t color)
{
    static const uint8_t alpha[4] = {0, 85, 170, 255};
    const uint8_t *bits = f->data + l->at;
    const int shift = f->is_fine ? 1 : 2, mask = (1 << shift) - 1, wide = f->is_fine ? 4 : 2;
    const int from = x < c->x0 ? c->x0 - x : 0, to = x + l->w > c->x1 ? c->x1 - x : l->w;
    const int last = y + l->h > c->y1 ? c->y1 - y : l->h;
    for (int row = y < c->y0 ? c->y0 - y : 0; row < last; row++) {
        uint16_t *d = c->px + (y + row) * c->w + x;
        const int base = row * l->w, end = base + to;
        for (int i = base + from; i < end; i++) {
            const uint8_t byte = bits[i >> shift];
            if (!byte) {
                i |= mask;
                continue;
            }
            const int v = byte >> ((i & mask) * wide) & (f->is_fine ? 15 : 3), a = f->is_fine ? v * 17 : alpha[v];
            if (a >= 252) d[i - base] = color;
            else if (a) d[i - base] = mix(d[i - base], color, a);
        }
    }
}

void foil_canvas_text(const foil_canvas_t *c, const foil_letters_t *f, const char *text, int x, int y, int scale, uint16_t color)
{
    if (!c->px || !f || scale < 1 || scale > 16) return;
    x = within(x, -FAR_OUT, FAR_OUT), y = within(y, -FAR_OUT, FAR_OUT);
    static const uint8_t alpha[4] = {0, 85, 170, 255};
    for (int at = x; *text;) {
        const uint32_t code = next_code(&text);
        if (code == '\n') {
            at = x, y += f->height * scale;
            continue;
        }
        const letter_t *l = find(f, code);
        if (l && at < c->x1 && y < c->y1) {
            if (scale == 1) {
                letter(c, f, l, at + l->x, y + l->y, color);
                at += l->step;
                if (at > FAR_OUT * 2) return;
                continue;
            }
            const uint8_t *bits = f->data + l->at;
            for (int i = 0, n = l->w * l->h; i < n; i++) {
                const int a = f->is_fine ? (bits[i >> 1] >> ((i & 1) * 4) & 15) * 17 : alpha[bits[i >> 2] >> ((i & 3) * 2) & 3];
                if (a) patch(c, at + (l->x + i % l->w) * scale, y + (l->y + i / l->w) * scale, scale, scale, (ink_t){color, (uint8_t) a, 0});
            }
        }
        at += (l ? l->step : f->height / 2) * scale;
        if (at > FAR_OUT * 2) return;
    }
}
