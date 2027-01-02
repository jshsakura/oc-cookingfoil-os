/*
 * Pushing a tall page up and down. Drawing all of it anew for every step takes a tenth of a second on the tablet,
 * so what is on the glass already is moved there, and only the strip that came into sight is drawn.
 */
#if defined FOIL_TABLET || defined FOIL_MUSIC

#include <string.h>

#include "port.h"
#include "round_glass.h"
#include "ui_kit.h"

enum { REST_MS = 120, HELD_MS = 2500 /* how long the round board keeps the picture of a list that stands */ };

static struct {
    lv_obj_t *page;
    int top, foot;     /* the rows it is seen in */
    int at;            /* how far it is pushed on the glass */
    int above, below;  /* rows at either end that are not drawn yet */
    bool swallow;      /* the page is about to ask for all of itself */
    bool stained;      /* something asked to be drawn while it moved, and may lie where it was */
    uint32_t moved;
} push;

static bool shift(int x, int y, int w, int h, int by)
{
    if (!ui_wide()) return foil_round_shift(x, y, w, h, by);
#ifdef FOIL_TABLET
    return port_glass_shift(x, y, w, h, by);
#else
    return false;
#endif
}

/* The round panel takes even rows only. LVGL has the area made even before it comes here, and of a single row that is
 * left over it never gets done: it asks for no rows at all, for ever. */
static bool strip(lv_area_t *a, int from, int rows)
{
    lv_obj_get_coords(push.page, a);
    a->x1 &= ~1, a->x2 |= 1;
    a->y1 = from & ~1;
    a->y2 = (from + rows - 1) | 1;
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
    if (!by || LV_ABS(by) >= all || !shift(a.x1, push.top, lv_area_get_width(&a), all, -by)) {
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
static void on_gone(lv_event_t *e)
{
    if (lv_event_get_target(e) != push.page) return;
    push.page = NULL, push.swallow = false;
    if (!ui_wide()) foil_round_let_go();
}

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

/* A list of the round glass is pushed. What stands on it, a foot with its keys, is where it ends. */
static void on_first(lv_event_t *e)
{
    lv_obj_t *page = lv_event_get_target(e), *on = lv_obj_get_parent(page);
    lv_area_t a, b;
    lv_obj_get_coords(page, &a);
    int top = a.y1 + (int) (intptr_t) lv_event_get_user_data(e), foot = a.y2 + 1;
    for (int i = lv_obj_get_index(page) + 1; i < (int) lv_obj_get_child_count(on); i++) {
        lv_obj_t *o = lv_obj_get_child(on, i);
        lv_obj_get_coords(o, &b);
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) || b.x1 > a.x2 || b.x2 < a.x1 || b.y1 >= foot || b.y2 < top) continue;
        if (b.y1 > (top + foot) / 2) foot = b.y1;
        else return;
    }
    foot = (foot - top) & ~1, foot += top;
    if (push.page != page) ui_push_watch(page, top, foot);
    else push.top = top, push.foot = foot;
}

void ui_push_list(lv_obj_t *list, int top) { lv_obj_add_event_cb(list, on_first, LV_EVENT_SCROLL_BEGIN, (void *) (intptr_t) top); }

void ui_push_tick(void)
{
    static uint32_t rested;
    if (push.moved) rested = push.moved;
    if (push.page && !ui_wide() && rested && lv_tick_elaps(rested) > HELD_MS) foil_round_let_go(), rested = 0;
    if (!push.page || !push.moved || lv_tick_elaps(push.moved) < REST_MS) return;
    push.moved = 0;
    if (push.stained) lv_obj_invalidate(push.page);
    push.stained = false;
}

#endif
