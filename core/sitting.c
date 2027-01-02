#include "sitting.h"
#include <stdio.h>
#include <unistd.h>

static char live[300], was[300];
static bool is_aside; /* a new spot has been written since the game was opened */

static bool is_there(const char *path) { return access(path, F_OK) == 0; }

void foil_sitting_begin(const char *save)
{
    snprintf(live, sizeof live, "%s.spot", save);
    snprintf(was, sizeof was, "%s.spot.was", save);
    is_aside = false;
    if (is_there(live)) remove(was);
    else rename(was, live);
}

void foil_sitting_store(void)
{
    if (is_aside) return;
    rename(live, was); /* there may be none yet: then there is none to go back to */
    is_aside = true;
}

void foil_sitting_stored(void)
{
    if (is_there(live)) return;
    rename(was, live);
    is_aside = false;
}

void foil_sitting_end(bool keep)
{
    if (is_aside && !keep) {
        remove(live);
        rename(was, live);
    }
    if (keep) remove(was);
    is_aside = false;
}
