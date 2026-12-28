#include "fingers.h"

/* Farther than this no finger gets between two looks, so it is another one. */
enum { REACH = 110 };

void foil_hand_see(foil_hand_t *hand, const port_point_t *points, int count)
{
    foil_hand_t now = {0};
    bool taken[FOIL_FINGERS] = {false}, known[FOIL_FINGERS] = {false};
    if (count > FOIL_FINGERS) count = FOIL_FINGERS;
    now.count = count < 0 ? 0 : count;
    /* The nearest pair first, so that two fingers close together are not taken for each other. */
    for (;;) {
        int from = -1, to = -1, best = REACH * REACH;
        for (int i = 0; i < hand->count; i++) {
            for (int k = 0; k < now.count; k++) {
                const int dx = points[k].x - hand->at[i].x, dy = points[k].y - hand->at[i].y, far = dx * dx + dy * dy;
                if (!taken[i] && !known[k] && far < best) best = far, from = i, to = k;
            }
        }
        if (from < 0) break;
        taken[from] = known[to] = true;
        now.at[to] = (foil_finger_t) {.x = points[to].x, .y = points[to].y, .was_x = hand->at[from].x, .was_y = hand->at[from].y, .id = hand->at[from].id};
    }
    for (int k = 0; k < now.count; k++) {
        if (known[k]) continue;
        uint8_t id = 0;
        for (int i = 0; i < now.count; i++) {
            if (known[i] && now.at[i].id == id) id++, i = -1;
        }
        now.at[k] = (foil_finger_t) {.x = points[k].x, .y = points[k].y, .was_x = points[k].x, .was_y = points[k].y, .id = id, .is_new = true};
        known[k] = true;
    }
    *hand = now;
}
