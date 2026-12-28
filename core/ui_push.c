/*
 * Pushing a tall page up and down. Drawing all of it anew for every step takes a tenth of a second on the tablet,
 * so what is on the glass already is moved there, and only the strip that came into sight is drawn.
 */
#ifdef FOIL_TABLET

#include <string.h>

#include "port.h"
#include "ui_kit.h"

enum { REST_MS = 120 };

static struct {
    lv_obj_t *page;
    int top, foot;     /* the rows it is seen in */
    int at;            /* how far it is pushed on the glass */
    int above, below;  /* rows at either end that are not drawn yet */
    bool swallow;      /* the page is about to ask for all of itself */
    bool stained;      /* something asked to be drawn while it moved, and may lie where it was */
    uint32_t moved;
} push;

static bool strip(lv_area_t *a, int from, int rows)
{
    lv_obj_get_coords(push.page, a);
    a->y1 = from;
    a->y2 = from + rows - 1;
    return rows > 0;
}

static void on_scroll(lv_event_t *e)
{
    (void) e;
    const int now = lv_obj_get_scroll_y(push.page), by = now - push.at, all = push.foot - push.top;
    lv_area_t a;
    push.at = now;
    push.moved = lv_tick_get();
    lv_obj_get_coords(push.page, &a);
    if (!by || LV_ABS(by) >= all || !port_glass_shift(a.x1, push.top, lv_area_get_width(&a), all, -by)) {
        push.above = push.below = 0;
        return;
    }
    push.above = LV_CLAMP(0, push.above - by, all);
    push.below = LV_CLAMP(0, push.below + by, all);
    push.swallow = true;
}

static void on_ask(lv_event_t *e)
{
    lv_area_t *a = lv_event_get_param(e), page, other;
    if (!push.page) return;
    if (!push.swallow) {
        lv_obj_get_coords(push.page, &page);
        if (push.moved && a->x2 >= page.x1 && a->y1 < push.foot && a->y2 >= push.top) push.stained = true;
        return;
    }
    push.swallow = false;
    const bool stained = push.stained;
    if (strip(&other, push.top, push.above) && push.below) lv_obj_invalidate_area(push.page, &other);
    push.stained = stained;
    if (push.below) strip(a, push.foot - push.below, push.below);
    else if (push.above) *a = other;
    else strip(a, push.top, 1);
}

static void on_drawn(lv_event_t *e) { (void) e, push.above = push.below = 0; }
static void on_gone(lv_event_t *e) { if (lv_event_get_target(e) == push.page) push.page = NULL, push.swallow = false; }

void ui_push_watch(lv_obj_t *page, int top, int foot)
{
    static bool known;
    lv_display_t *d = lv_display_get_default();
    if (!known) {
        known = true;
        lv_display_add_event_cb(d, on_ask, LV_EVENT_INVALIDATE_AREA, NULL);
        lv_display_add_event_cb(d, on_drawn, LV_EVENT_REFR_READY, NULL);
    }
    memset(&push, 0, sizeof push);
    push.page = page;
    push.top = top;
    push.foot = foot;
    push.at = lv_obj_get_scroll_y(page);
    lv_obj_add_event_cb(page, on_scroll, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(page, on_gone, LV_EVENT_DELETE, NULL);
}

void ui_push_tick(void)
{
    if (!push.page || !push.moved || lv_tick_elaps(push.moved) < REST_MS) return;
    push.moved = 0;
    if (push.stained) lv_obj_invalidate(push.page);
    push.stained = false;
}

#endif
