/* What each version of the system brought, as the hub says it: a device shows it before it updates, and after. */
#pragma once

#include <stdbool.h>

typedef struct {
    char version[24];
    const char *text; /* a line for each thing; inside what foil_changes_read() gave */
} foil_change_t;

enum { FOIL_CHANGES = 12 };

/* Keeps `list`, the "changes" of this board's firmware in the hub's answer; written only when it says something new.
 * `list` may be NULL: what was kept stays. Network thread. */
void foil_changes_take(const char *list);
/* The newest first, at most FOIL_CHANGES of them. What comes back is freed with foil_big_free(); NULL when there is nothing. */
char *foil_changes_read(foil_change_t *out, int *count);
