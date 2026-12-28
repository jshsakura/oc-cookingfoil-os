#include "cell.h"

enum {
    DEAD_MV = 2800,    /* lower than any battery that runs this: nothing is on the line */
    CHARGER_MV = 4180, /* a full battery that is not on the charger sinks below this */
    BARE_MV = 4150,    /* with no battery the line was never seen under 4225 */
    STILL_MV = 40,     /* and swung by 55 to 255 within a tenth of a second */
    COMES = 4,         /* looks in a row before one is taken to be there */
    GOES = 12,
};

void foil_cell_saw(foil_cell_t *c, int least, int mean, int most)
{
    if (mean < 0) return;
    const bool speaks = mean > DEAD_MV && (mean < BARE_MV || most - least <= STILL_MV);
    c->streak = speaks == c->there ? 0 : c->streak + 1;
    if (c->streak >= (c->there ? GOES : COMES)) {
        c->there = speaks;
        c->streak = 0;
        c->mv = mean;
    }
    c->mv = c->mv ? c->mv + (mean - c->mv) / 4 : mean;
}

int foil_cell_percent(int mv)
{
    static const struct {
        short mv, percent;
    } AT[] = {{3300, 0}, {3500, 5}, {3600, 11}, {3680, 22}, {3740, 38}, {3800, 52}, {3880, 65}, {3980, 79}, {4080, 91}, {4160, 100}};
    enum { COUNT = sizeof AT / sizeof *AT };
    if (mv <= AT[0].mv) return 0;
    for (int i = 1; i < COUNT; i++) {
        if (mv < AT[i].mv) return AT[i - 1].percent + (mv - AT[i - 1].mv) * (AT[i].percent - AT[i - 1].percent) / (AT[i].mv - AT[i - 1].mv);
    }
    return 100;
}

bool foil_cell_charging(const foil_cell_t *c) { return c->mv >= CHARGER_MV; }
