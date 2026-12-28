/* Draws once and then never comes back: the system has to end it. */
#include "foil.h"
static volatile int n;
FOIL_OUT(update) { if (foil_ms() > 100) for (;;) n++; }
FOIL_OUT(draw) { foil_box(0, 0, 4000, 4000, 0, RGB(200, 40, 40), 255); }
