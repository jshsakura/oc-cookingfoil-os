/* Shows what a widget is told of its place: its rim, the part that is safe, the time and a dot under the finger. */
#include <stdio.h>
#include "foil.h"

static foil_slot_t slot;
static int big, small, shown = -1, x = -1, y, sizes;
static struct { int count; } kept;

FOIL_OUT(start)
{
    foil_slot_info(&slot, sizeof slot);
    foil_kept(&kept, sizeof kept);
    big = foil_letters_open("big");
    small = foil_letters_open("small");
}

FOIL_OUT(resized)
{
    foil_slot_info(&slot, sizeof slot);
    sizes++;
    shown = -1;
}

FOIL_OUT(update)
{
    const int at = foil_touch();
    if (at >= 0) {
        if (x < 0) kept.count++;
        x = at & 0xffff, y = at >> 16;
        shown = -1;
    } else if (x >= 0) x = -1, shown = -1, foil_keep(&kept, sizeof kept);
}

static void middle(int font, const char *text, int cy, int color)
{
    foil_text(font, text, (slot.width - foil_letters_width(font, text, 1)) / 2, cy, 1, color);
}

FOIL_OUT(draw)
{
    const int second = (int) (foil_now() % 86400);
    char text[80];
    if (second == shown) return;
    shown = second;
    const int w = slot.width, h = slot.height;
    foil_box(0, 0, w, h, 0, RGB(31, 106, 88), 255);
    if (slot.shape == FOIL_SHAPE_ROUND) foil_frame(w / 2 - slot.safe_radius, h / 2 - slot.safe_radius, slot.safe_radius * 2, slot.safe_radius * 2, slot.safe_radius, 4, RGB(255, 201, 60));
    else foil_frame(slot.safe_left + 6, slot.safe_top + 6, w - slot.safe_left - slot.safe_right - 12, h - slot.safe_top - slot.safe_bottom - 12, 18, 4, RGB(255, 201, 60));
    snprintf(text, sizeof text, "%02d:%02d", second / 3600, second / 60 % 60);
    middle(big, text, h / 2 - 50, RGB(255, 255, 255));
    snprintf(text, sizeof text, "%dx%d", w, h);
    middle(small, text, h / 2 + 6, RGB(201, 227, 220));
    snprintf(text, sizeof text, "%d / %d", kept.count, sizes);
    middle(small, text, h / 2 + 32, RGB(201, 227, 220));
    if (x >= 0) foil_box(x - 20, y - 20, 40, 40, 20, RGB(255, 201, 60), 255);
    if (slot.view == FOIL_VIEW_COMPACT) {
        foil_request_refresh(60 - second % 60);
        foil_done();
    }
}

FOIL_OUT(leave) { foil_keep(&kept, sizeof kept); }
