/* Fingers told apart. */
#include <stdio.h>

#include "fingers.h"

static int failures;
#define CHECK(good, words) ((good) ? (void) 0 : (void) (failures++, printf("WRONG %s\n", words)))

static const foil_finger_t *of(const foil_hand_t *h, int id)
{
    for (int i = 0; i < h->count; i++) if (h->at[i].id == id) return &h->at[i];
    return NULL;
}

int main(void)
{
    foil_hand_t h = {0};
    foil_hand_see(&h, (port_point_t[]){{100, 100}, {300, 100}}, 2);
    CHECK(h.count == 2 && h.at[0].is_new && h.at[0].id == 0 && h.at[1].id == 1, "two come down");
    foil_hand_see(&h, (port_point_t[]){{310, 105}, {110, 100}}, 2);
    CHECK(of(&h, 0)->x == 110 && of(&h, 0)->was_x == 100 && of(&h, 1)->x == 310 && !h.at[0].is_new, "told in another order they stay who they are");
    foil_hand_see(&h, (port_point_t[]){{320, 105}}, 1);
    CHECK(h.count == 1 && h.at[0].id == 1, "one lifts, the other keeps its number");
    foil_hand_see(&h, (port_point_t[]){{320, 105}, {600, 400}, {20, 20}}, 3);
    CHECK(of(&h, 0)->is_new && of(&h, 2)->is_new && !of(&h, 1)->is_new, "new ones take the free numbers");
    foil_hand_see(&h, (port_point_t[]){{321, 105}, {601, 400}, {21, 20}, {200, 300}, {900, 90}, {901, 91}}, 6);
    CHECK(h.count == 5 && of(&h, 3) && of(&h, 4), "never more than five");
    foil_hand_see(&h, NULL, 0);
    CHECK(h.count == 0, "all gone");
    foil_hand_see(&h, (port_point_t[]){{500, 500}}, 1);
    foil_hand_see(&h, (port_point_t[]){{800, 100}}, 1);
    CHECK(h.at[0].is_new && h.at[0].was_x == 800, "a jump is another finger, and draws no line");
    printf("fingers: %d wrong\n", failures);
    return failures != 0;
}
