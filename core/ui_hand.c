/*
 * What several fingers do anywhere on the tablet: three that go sideways turn to the next place of the menu, four or
 * more that close lead home. Games, the painting and the piano want their fingers for themselves.
 */
#ifdef FOIL_TABLET

#include <math.h>

#include "chime.h"
#include "fingers.h"
#include "ui_kit.h"

enum { SIDEWAYS = 90 };

static struct {
    int count; /* the most that were down at once */
    float x, y, wide; /* the middle of them and how far they are from it, when the last one came */
    bool is_done;
} from;

static void measure(const port_point_t *at, int n, float *x, float *y, float *wide)
{
    *x = *y = *wide = 0;
    for (int i = 0; i < n; i++) *x += (float) at[i].x / (float) n, *y += (float) at[i].y / (float) n;
    for (int i = 0; i < n; i++) *wide += hypotf((float) at[i].x - *x, (float) at[i].y - *y) / (float) n;
}

void ui_hand_tick(screen_t now)
{
    port_point_t at[FOIL_FINGERS];
    float x, y, wide;
    const int n = port_touch(at, FOIL_FINGERS);
    if (!n) from.count = 0, from.is_done = false;
    if (n < 3 || from.is_done || !ui_wide() || now == S_PLAY || now == S_TOUCH || now == S_CLOCK || now == S_NONE || (now == S_APP && ui_app_hands())) return;
    measure(at, n, &x, &y, &wide);
    if (n > from.count) {
        from.count = n, from.x = x, from.y = y, from.wide = wide;
        /* From here on none of them presses or pushes anything. */
        for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) lv_indev_wait_release(in);
        return;
    }
    if (n < from.count) return;
    if (n >= 4 && from.wide > 60 && wide < from.wide * 0.62f) {
        from.is_done = true;
        if (now != S_MENU) ui_do(ACT(A_GO, S_MENU));
    } else if (fabsf(x - from.x) > SIDEWAYS && fabsf(x - from.x) > 1.5f * fabsf(y - from.y)) {
        from.is_done = true;
        foil_chime(CHIME_PAGE);
        ui_tab_dock_step(x < from.x ? 1 : -1);
    }
}

#endif
