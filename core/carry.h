/*
 * A game from the device to its card, or back. The one that is here goes only when the other has been read back whole,
 * so a card that is pulled or a cut in power leaves it where it was. Its saves stay in the device either way.
 */
#pragma once

#include <stdbool.h>

#include "app.h"

typedef enum { FOIL_CARRY_NONE, FOIL_CARRY_DONE, FOIL_CARRY_FAILED } foil_carry_end_t;

/* Why it cannot be moved now, in English, or NULL when it is on its way. */
const char *foil_carry_start(const foil_game_t *game);
/* How far it is, 0 to 100, or -1 when nothing is moved. */
int foil_carry_percent(void);
/* Whether it is this one that is being moved. */
bool foil_carry_is(const char *file);
/* How the last one ended: said once, and not before the thread has let go of everything. */
foil_carry_end_t foil_carry_end(void);
