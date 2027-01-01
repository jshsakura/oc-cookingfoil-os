/*
 * The speaker of the radio on the round glass, which moves with what is heard. How it looks at each of a few places on its
 * way is drawn once and kept, for as long as it stands there: to draw it anew every time would take too long.
 */
#include <string.h>

#include "app.h"
#include "music.h"
#include "port.h"
#include "radio.h"
#include "ui_kit.h"

#ifdef FOIL_MUSIC
/* rust/inkpress/src/moving.rs */
void foil_speaker_paint(uint16_t *out, uint32_t w, uint32_t h, float x, float y, float r, uint32_t body, float glow, float beat, bool bare);

enum { STILLS = 9, FRAME_MS = 40 };
static struct {
    lv_obj_t *image;
    uint16_t *plate, *still[STILLS];
    int side, r, shown;
    uint32_t body, drawn_at;
    float beat;
} s;

static void gone(lv_event_t *e)
{
    if (lv_event_get_target(e) != s.image) return;
    for (int i = 0; i < STILLS; i++) foil_big_free(s.still[i]);
    memset(&s, 0, sizeof s);
}

lv_obj_t *ui_speaker(lv_obj_t *on, int x, int y, int r)
{
    const int side = (P(2 * r) + P(44)) & ~3;
    uint16_t *plate;
    lv_obj_t *image = ui_sheet(on, side, side, &plate);
    if (!image) return NULL;
    lv_obj_add_event_cb(image, gone, LV_EVENT_DELETE, NULL);
    if (s.image) for (int i = 0; i < STILLS; i++) foil_big_free(s.still[i]); /* the page before it, on its way out */
    memset(&s, 0, sizeof s);
    s.image = image, s.plate = plate, s.side = side, s.r = P(r), s.body = BUTTER;
    foil_radio_now_t n;
    foil_radio_now(&n);
    foil_speaker_paint(plate, (uint32_t) side, (uint32_t) side, (float) side / 2, (float) side / 2, (float) s.r, s.body, n.playing ? 1 : 0, 0, true);
    lv_obj_set_pos(image, P(x) - side / 2, P(y) - side / 2);
    return image;
}

void ui_speaker_tick(void)
{
    if (!s.image || ui_dark || port_revealing() || lv_tick_elaps(s.drawn_at) < ui_frame_ms(FRAME_MS, 0)) return;
    s.drawn_at = lv_tick_get();
    foil_radio_now_t n;
    foil_radio_now(&n);
    const float to = n.playing && !n.waiting ? (float) n.level / 70 : 0;
    s.beat += ((to < 1 ? to : 1) - s.beat) * .55f;
    const int at = (int) (s.beat * (STILLS - 1) + .5f);
    if (at == s.shown) return;
    const size_t size = (size_t) s.side * (size_t) s.side * 2;
    if (!s.still[at]) {
        uint16_t *still = foil_big_alloc(size);
        if (!still) return;
        /* Over the one that is there: the hollow round it stays as it is. */
        memcpy(still, s.plate, size);
        foil_speaker_paint(still, (uint32_t) s.side, (uint32_t) s.side, (float) s.side / 2, (float) s.side / 2, (float) s.r, s.body, 1, (float) at / (STILLS - 1), false);
        s.still[at] = still;
    }
    /* Only the cone moves, and by a few dots: what is as it was is neither copied nor sent. */
    int top = s.side, foot = -1, left = s.side, right = -1;
    for (int y = 0; y < s.side; y++) {
        uint16_t *to = s.plate + y * s.side;
        const uint16_t *from = s.still[at] + y * s.side;
        if (!memcmp(to, from, (size_t) s.side * 2)) continue;
        int x0 = 0, x1 = s.side - 1;
        while (to[x0] == from[x0]) x0++;
        while (to[x1] == from[x1]) x1--;
        memcpy(to + x0, from + x0, (size_t) (x1 - x0 + 1) * 2);
        top = LV_MIN(top, y), foot = y, left = LV_MIN(left, x0), right = LV_MAX(right, x1);
    }
    s.shown = at;
    if (foot < 0) return;
    lv_area_t area;
    lv_obj_get_coords(s.image, &area);
    area = (lv_area_t) {area.x1 + left, area.y1 + top, area.x1 + right, area.y1 + foot};
    lv_obj_invalidate_area(s.image, &area);
}
#else
lv_obj_t *ui_speaker(lv_obj_t *on, int x, int y, int r)
{
    lv_obj_t *o = ui_box(on, 0, 0, 2 * r, 2 * r, INK, R_PILL);
    lv_obj_set_pos(o, P(x - r), P(y - r));
    return o;
}
void ui_speaker_tick(void) {}
#endif
