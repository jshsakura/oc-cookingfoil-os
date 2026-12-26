/* The network commands both ports take on their console, so a phone is not needed to test. */
#pragma once

#include <stdbool.h>

/* What hub.h has no name for, because a screen never needs it: a network typed by hand. */
void foil_net_join(const char *name, const char *password);

/*
 * wifi <name> <password> | hub <address> | pair | setup [off] | store | get <n> | net
 * False when the line is none of these. The reply never repeats a password.
 */
bool foil_net_command(const char *line, char *reply, int size);
