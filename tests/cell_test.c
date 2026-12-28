/* The battery told from its voltage alone. */
#include <stdio.h>

#include "cell.h"

static int failures;
#define CHECK(good, words) ((good) ? (void) 0 : (void) (failures++, printf("WRONG %s\n", words)))

int main(void)
{
    /* As measured on the tablet with nothing in its socket. */
    static const int BARE[][3] = {{4180, 4231, 4290}, {4100, 4225, 4355}, {4205, 4239, 4260}, {4170, 4228, 4300}};
    foil_cell_t c = {0};
    for (int i = 0; i < 400; i++) foil_cell_saw(&c, BARE[i % 4][0], BARE[i % 4][1], BARE[i % 4][2]);
    CHECK(!c.there, "an empty socket shows no battery");
    foil_cell_saw(&c, 3790, 3800, 3812);
    foil_cell_saw(&c, 4180, 4231, 4290);
    CHECK(!c.there, "one odd look is no battery");
    for (int i = 0; i < 4; i++) foil_cell_saw(&c, 3700, 3800, 3830);
    CHECK(c.there && foil_cell_percent(c.mv) == 52 && !foil_cell_charging(&c), "one that runs down is there");
    for (int i = 0; i < 40; i++) foil_cell_saw(&c, 4190, 4205, 4215);
    CHECK(c.there && foil_cell_charging(&c) && foil_cell_percent(c.mv) == 100, "full on the charger, still there");
    for (int i = 0; i < 11; i++) foil_cell_saw(&c, 4170, 4228, 4300);
    CHECK(c.there, "a while of swinging takes nothing away");
    foil_cell_saw(&c, 4170, 4228, 4300);
    CHECK(!c.there, "taken out it goes");
    foil_cell_saw(&c, -1, -1, -1);
    for (int i = 0; i < 20; i++) foil_cell_saw(&c, 0, 3, 9);
    CHECK(!c.there, "a dead line is no battery");
    int was = -1;
    for (int mv = 3000; mv < 4400; mv += 7) {
        const int now = foil_cell_percent(mv);
        CHECK(now >= was && now >= 0 && now <= 100, "more volts, never less charge");
        was = now;
    }
    printf("cell: %d wrong\n", failures);
    return failures != 0;
}
