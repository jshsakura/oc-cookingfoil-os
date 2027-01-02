#include "round_glass.h"

#include <math.h>
#include <string.h>

#include "engine.h"
#include "lvgl_private.h"

enum { BAND = FOIL_ROUND_ROWS, ROWS = 466, SPARE = 1 << 20 /* of large memory that has to be left besides */ };

/* The box that is held: its rows stand in `dots` from `first` on, and go on at the beginning. */
static struct {
    const foil_round_panel_t *panel;
    int side;
    bool plain;
    uint16_t *dots;
    int x, y, w, h, first;
    bool ready;       /* all of it is what the glass shows */
    bool has[ROWS];
    int from, to;     /* the rows that go out with this picture, none when to < from */
} held;

/* How far the glass reaches to either side of the middle anywhere in these rows, a dot more than it has. */
static int reach(int side, int top, int foot)
{
    const float half = (float) side / 2;
    const float off = (float) top > half ? (float) top - half : (float) (foot + 1) < half ? half - (float) (foot + 1) : 0;
    return off >= half ? 0 : (int) ceilf(sqrtf(half * half - off * off)) + 1;
}

/* The areas are joined and about to be drawn. Panels take even places only, and the bands keep to them. */
static void cut(lv_event_t *e)
{
    lv_display_t *d = lv_event_get_current_target(e);
    const int side = lv_display_get_horizontal_resolution(d);
    lv_area_t out[LV_INV_BUF_SIZE];
    uint32_t count = 0, left = 0;
    for (uint32_t i = 0; i < d->inv_p; i++) left += !d->inv_area_joined[i];
    for (uint32_t i = 0; i < d->inv_p; i++) {
        if (d->inv_area_joined[i]) continue;
        lv_area_t a = d->inv_areas[i];
        /* Whoever changed it last: one of a single row would never be done with. */
        a.x1 &= ~1, a.y1 &= ~1, a.x2 |= 1, a.y2 |= 1;
        const uint32_t began = count;
        left--;
        /* A row of the list may come to where the glass is wider: it is wanted whole. */
        bool fits = !held.dots || a.x1 >= held.x + held.w || a.x2 < held.x || a.y1 >= held.y + held.h || a.y2 < held.y;
        for (int y = a.y1; y <= a.y2 && fits; y += BAND) {
            const int foot = LV_MIN(a.y2, y + BAND - 1), far = reach(side, y, foot);
            const lv_area_t band = {LV_MAX(a.x1, (side / 2 - far) & ~1), y, LV_MIN(a.x2, (side / 2 + far) | 1), foot};
            if (band.x1 > band.x2 || !far) continue;
            /* A narrow one that lies well inside stays in one piece. */
            lv_area_t *last = count > began ? &out[count - 1] : NULL;
            if (last && last->x1 == band.x1 && last->x2 == band.x2 && last->y2 + 1 == band.y1) last->y2 = band.y2;
            else if (count + left < LV_INV_BUF_SIZE) out[count++] = band;
            else fits = false;
        }
        if (!fits) count = began, out[count++] = a;
    }
    memcpy(d->inv_areas, out, count * sizeof *out);
    memset(d->inv_area_joined, 0, sizeof d->inv_area_joined);
    d->inv_p = count;
}

static uint16_t *row_of(int y) { return held.dots + (size_t) ((held.first + y) % held.h) * (size_t) held.w; }

bool foil_round_take(const lv_area_t *area, const uint16_t *dots)
{
    if (!held.dots) return false;
    const int w = lv_area_get_width(area), x0 = LV_MAX(area->x1, held.x), x1 = LV_MIN(area->x2, held.x + held.w - 1);
    const int y0 = LV_MAX(area->y1, held.y), y1 = LV_MIN(area->y2, held.y + held.h - 1);
    if (x0 > x1 || y0 > y1) return false;
    for (int y = y0; y <= y1; y++) {
        memcpy(row_of(y - held.y) + (x0 - held.x), dots + (size_t) (y - area->y1) * (size_t) w + (x0 - area->x1), (size_t) (x1 - x0 + 1) * 2);
        if (x1 - x0 + 1 == held.w) held.has[y - held.y] = true;
    }
    const bool all = x0 == area->x1 && x1 == area->x2 && y0 == area->y1 && y1 == area->y2;
    if (!held.ready || !all) return false;
    held.from = LV_MIN(held.from, y0 - held.y), held.to = LV_MAX(held.to, y1 - held.y);
    return true;
}

/* The picture is drawn: what of the list changed goes out in one go, so no step of it is seen. */
static void send(lv_event_t *e)
{
    (void) e;
    if (!held.dots) return;
    if (!held.ready) {
        held.ready = true;
        for (int y = 0; y < held.h; y++) held.ready &= held.has[y];
    } else if (held.from <= held.to) {
        /* Panels take even rows only. */
        const int end = LV_MIN(held.h, (held.to + 2) & ~1);
        held.panel->begin();
        for (int y = held.from & ~1; y < end; y += BAND) {
            const int rows = LV_MIN(BAND, end - y), far = reach(held.side, held.y + y, held.y + y + rows - 1);
            const int x0 = LV_MAX(held.x, (held.side / 2 - far) & ~1), x1 = LV_MIN(held.x + held.w - 1, (held.side / 2 + far) | 1);
            if (x0 > x1) continue;
            uint16_t *to = held.panel->room();
            for (int r = 0; r < rows; r++) memcpy(to + r * (x1 - x0 + 1), row_of(y + r) + (x0 - held.x), (size_t) (x1 - x0 + 1) * 2);
            held.panel->send(x0, held.y + y, x1 - x0 + 1, rows, to);
        }
        held.panel->end();
    }
    held.from = held.h, held.to = -1;
}

bool foil_round_shift(int x, int y, int w, int h, int by)
{
    if (!held.panel || held.plain || (x | y | w | h) & 1 || h > ROWS) return false;
    if (held.dots && (held.x != x || held.y != y || held.w != w || held.h != h)) foil_round_let_go();
    if (!held.dots) {
        const size_t size = (size_t) w * (size_t) h * 2;
        if (foil_big_left() < size + SPARE || !(held.dots = foil_big_alloc(size))) return false;
        held.x = x, held.y = y, held.w = w, held.h = h, held.first = 0, held.ready = false;
        memset(held.has, 0, sizeof held.has);
        held.from = h, held.to = -1;
        return false;
    }
    if (!held.ready || LV_ABS(by) >= h) return false;
    held.first = (held.first + h - by) % h;
    held.from = 0, held.to = h - 1;
    return true;
}

void foil_round_let_go(void)
{
    /* Moved and not sent yet: then the glass is behind, and the next picture is drawn whole. */
    if (held.dots && held.ready && held.from <= held.to) lv_obj_invalidate(lv_screen_active());
    foil_big_free(held.dots);
    held.dots = NULL, held.ready = false;
}

void foil_round_plain(bool plain)
{
    foil_round_let_go();
    held.plain = plain;
}

void foil_round_glass(lv_display_t *display, const foil_round_panel_t *panel)
{
    held.panel = panel;
    held.side = lv_display_get_horizontal_resolution(display);
    lv_display_add_event_cb(display, cut, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(display, send, LV_EVENT_RENDER_READY, NULL);
}
