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
    CHECK(foil_axp_charge(0x08, 0x35) == PORT_CHARGE_NONE, "no cable");
    CHECK(foil_axp_charge(0x28, 0x32) == PORT_CHARGE_GOING, "steady current into the battery");
    CHECK(foil_axp_charge(0x28, 0x14) == PORT_CHARGE_FULL, "done");
    CHECK(foil_axp_charge(0x28, 0x15) == PORT_CHARGE_PAUSED, "the charger stands still");
    CHECK(foil_axp_charge(0x28, 0x52) == PORT_CHARGE_PAUSED, "drained with the cable in");
    foil_charge_t g = {0};
    foil_charge_saw(&g, PORT_CHARGE_PAUSED);
    CHECK(g.is == PORT_CHARGE_GOING, "just plugged in it gets a moment");
    for (int i = 0; i < 3; i++) foil_charge_saw(&g, PORT_CHARGE_PAUSED);
    CHECK(g.is == PORT_CHARGE_PAUSED, "then it is told");
    for (int i = 0; i < 9; i++) foil_charge_saw(&g, i % 3 ? PORT_CHARGE_GOING : PORT_CHARGE_PAUSED);
    CHECK(g.is == PORT_CHARGE_PAUSED, "wavering changes nothing");
    foil_charge_saw(&g, PORT_CHARGE_NONE);
    CHECK(g.is == PORT_CHARGE_NONE, "pulled out it shows at once");
    printf("cell: %d wrong\n", failures);
    return failures != 0;
}
