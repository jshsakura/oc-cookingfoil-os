/*
 * Pictures from a phone: while this is open, a page on the same network takes photos and GIFs into the photos folder.
 * It is closed again as soon as the person leaves it, for it asks nobody who they are.
 */
#pragma once

#include <stdbool.h>

/* False without a network. */
bool foil_share_open(void);
void foil_share_close(void);
bool foil_share_is_open(void);
/* What a phone opens, or "" where it goes another way. */
const char *foil_share_address(void);
/* How many came since it was opened. */
int foil_share_count(void);
const char *foil_share_last(void); /* the name of the one that came last */
