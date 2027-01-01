#include "sketch.h"

#include <stdatomic.h>
#include <string.h>

#include "port.h"

enum {
    ROOM = 48 * 1024 / 4,  /* words; when it is full what is there is drawn */
    STRIP = 24,            /* rows: two of them, on the larger glass too, lie in the cache at once */
    WORTH = 24 * 1024,     /* the places from which on the other core is woken */
};
enum { BOX, FRAME, TRIANGLE, LINE, PICTURE, TEXT, ARC };

/* Followed by its numbers. */
typedef struct {
    int32_t kind;
    int16_t x0, y0, x1, y1; /* where it may land */
} note_t;
enum { HEAD = sizeof(note_t) / 4 };

void (*foil_sketch_both)(void (*work)(void *), void *ctx);
void (*foil_sketch_before)(void);

static FOIL_FAR int32_t notes[ROOM];
static int used;
static foil_canvas_t all;
/* What lies in each strip, one behind the other: most are small, and a strip asks for no more than its own. */
enum { STRIPS = 1024 / STRIP + 1, LINKS = 8 * 1024, NONE = 0xffff };
static FOIL_FAR struct { uint16_t note, next; } links[LINKS];
static int linked;
static uint16_t first[STRIPS], last[STRIPS];
static long places;       /* about how many they cover */
static _Atomic int strips;

static void draw(const foil_canvas_t *c, const note_t *n, const int32_t *a)
{
    switch (n->kind) {
    case BOX: foil_canvas_box(c, a[0], a[1], a[2], a[3], a[4], (uint16_t) a[5], a[6]); break;
    case FRAME: foil_canvas_frame(c, a[0], a[1], a[2], a[3], a[4], a[5], (uint16_t) a[6]); break;
    case TRIANGLE: foil_canvas_triangle(c, a[0], a[1], a[2], a[3], a[4], a[5], (uint16_t) a[6]); break;
    case LINE: foil_canvas_line(c, a[0], a[1], a[2], a[3], a[4], (uint16_t) a[5]); break;
    case ARC: {
        foil_arc_t arc;
        memcpy(&arc, a + 1, sizeof arc);
        foil_canvas_arc(c, &arc, (uint16_t) a[0]);
        break;
    }
    case PICTURE: {
        const foil_picture_t *p;
        memcpy(&p, a + 6, sizeof p);
        foil_canvas_picture(c, p, a[0], a[1], a[2], a[3], a[4] != 0, a[5]);
        break;
    }
    case TEXT: {
        const foil_letters_t *f;
        memcpy(&f, a + 4, sizeof f);
        foil_canvas_text(c, f, (const char *) (a + 4 + sizeof f / 4), a[0], a[1], a[2], (uint16_t) a[3]);
        break;
    }
    }
}

static void strip(int which)
{
    const int y0 = which * STRIP, y1 = y0 + STRIP;
    for (unsigned at = first[which]; at != NONE; at = links[at].next) {
        note_t n;
        memcpy(&n, notes + links[at].note, sizeof n);
        const foil_canvas_t c = {all.px, all.w, all.h, n.x0, n.y0 > y0 ? n.y0 : y0, n.x1, n.y1 < y1 ? n.y1 : y1};
        draw(&c, &n, notes + links[at].note + HEAD);
    }
}

static void take_strips(void *unused)
{
    (void) unused;
    for (int i; (i = atomic_fetch_add(&strips, 1)) * STRIP < all.h;) strip(i);
}

void foil_sketch_settle(void)
{
    if (all.px && used) {
        if (foil_sketch_before) foil_sketch_before();
        atomic_store(&strips, 0);
        if (foil_sketch_both && places >= WORTH) foil_sketch_both(take_strips, NULL);
        else take_strips(NULL);
    }
    used = linked = 0, places = 0;
    memset(first, 0xff, sizeof first);
}

void foil_sketch_begin(uint16_t *px, int w, int h)
{
    all = (foil_canvas_t) {h <= STRIPS * STRIP ? px : NULL, w, h, 0, 0, w, h};
    used = 0;
    foil_sketch_settle();
}

void foil_sketch_end(void)
{
    foil_sketch_settle();
    all.px = NULL;
}

static int32_t *note(int kind, int words, int64_t y0, int64_t y1, int64_t wide)
{
    if (!all.px) return NULL;
    if (y0 < -8000) y1 = all.y1; /* the canvas moves what is so far out */
    if (y0 < all.y0) y0 = all.y0;
    if (y1 > all.y1) y1 = all.y1;
    if (y0 >= y1 || all.x0 >= all.x1) return NULL;
    words += HEAD;
    if (used + words > ROOM || linked + STRIPS > LINKS) foil_sketch_settle();
    const note_t n = {kind, (int16_t) all.x0, (int16_t) all.y0, (int16_t) all.x1, (int16_t) all.y1};
    int32_t *to = notes + used;
    memcpy(to, &n, sizeof n);
    for (int i = (int) y0 / STRIP; i * STRIP < y1; i++) {
        links[linked].note = (uint16_t) used, links[linked].next = NONE;
        if (first[i] == NONE) first[i] = (uint16_t) linked; else links[last[i]].next = (uint16_t) linked;
        last[i] = (uint16_t) linked++;
    }
    used += words;
    if (wide > all.x1 - all.x0) wide = all.x1 - all.x0;
    places += (long) ((y1 - y0) * wide);
    return to + HEAD;
}

void foil_sketch_clip(int x, int y, int w, int h) { foil_canvas_clip(&all, x, y, w, h); }

void foil_sketch_box(int x, int y, int w, int h, int r, uint16_t color, int alpha)
{
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    int32_t *a = note(BOX, 7, y, (int64_t) y + h, w);
    if (a) a[0] = x, a[1] = y, a[2] = w, a[3] = h, a[4] = r, a[5] = color, a[6] = alpha;
}

void foil_sketch_frame(int x, int y, int w, int h, int r, int t, uint16_t color)
{
    if (w <= 0 || h <= 0 || t <= 0) return;
    int32_t *a = note(FRAME, 7, y, (int64_t) y + h, t * 2);
    if (a) a[0] = x, a[1] = y, a[2] = w, a[3] = h, a[4] = r, a[5] = t, a[6] = color;
}

static int least(int a, int b) { return a < b ? a : b; }
static int most(int a, int b) { return a > b ? a : b; }

void foil_sketch_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color)
{
    int32_t *a = note(TRIANGLE, 7, least(y0, least(y1, y2)), most(y0, most(y1, y2)), ((int64_t) most(x0, most(x1, x2)) - least(x0, least(x1, x2))) / 2);
    if (a) a[0] = x0, a[1] = y0, a[2] = x1, a[3] = y1, a[4] = x2, a[5] = y2, a[6] = color;
}

void foil_sketch_arc(const foil_arc_t *arc, uint16_t color)
{
    int32_t *a = note(ARC, 1 + (int) (sizeof *arc / 4), (int64_t) (arc->y - arc->r1) - 1, (int64_t) (arc->y + arc->r1) + 2, (int64_t) ((arc->r1 - arc->r0) * 3) + 1);
    if (a) a[0] = color, memcpy(a + 1, arc, sizeof *arc);
}

void foil_sketch_line(int x0, int y0, int x1, int y1, int t, uint16_t color)
{
    if (t <= 0) return;
    int32_t *a = note(LINE, 6, (int64_t) least(y0, y1) - 65, (int64_t) most(y0, y1) + 65, 64);
    if (a) a[0] = x0, a[1] = y0, a[2] = x1, a[3] = y1, a[4] = t, a[5] = color;
}

void foil_sketch_picture(const foil_picture_t *p, int frame, int x, int y, int scale, bool flip, int tint)
{
    if (!p || scale < 1 || scale > 16) return;
    int w, h;
    foil_picture_size(p, &w, &h);
    int32_t *a = note(PICTURE, 6 + (int) (sizeof p / 4), y, (int64_t) y + (int64_t) h * scale, (int64_t) w * scale);
    if (!a) return;
    a[0] = frame, a[1] = x, a[2] = y, a[3] = scale, a[4] = flip, a[5] = tint;
    memcpy(a + 6, &p, sizeof p);
}

void foil_sketch_text(const foil_letters_t *f, const char *text, int x, int y, int scale, uint16_t color)
{
    if (!f || !text[0] || scale < 1 || scale > 16) return;
    int lines = 1, over, under;
    for (const char *s = text; *s; s++) lines += *s == '\n';
    foil_letters_reach(f, &over, &under);
    const size_t size = strlen(text) + 1;
    const int words = 4 + (int) (sizeof f / 4) + (int) ((size + 3) / 4);
    if (words > ROOM / 2) {
        /* Nobody writes so much; it is drawn at once. */
        foil_sketch_settle();
        if (!all.px) return;
        if (foil_sketch_before) foil_sketch_before();
        foil_canvas_text(&all, f, text, x, y, scale, color);
        return;
    }
    int32_t *a = note(TEXT, words, (int64_t) y + (int64_t) over * scale, (int64_t) y + ((int64_t) (lines - 1) * foil_letters_height(f) + under) * scale, (int64_t) size * foil_letters_height(f) / 4 * scale);
    if (!a) return;
    a[0] = x, a[1] = y, a[2] = scale, a[3] = color;
    memcpy(a + 4, &f, sizeof f);
    memcpy(a + 4 + sizeof f / 4, text, size);
}
