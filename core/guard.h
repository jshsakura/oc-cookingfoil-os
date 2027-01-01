/* Where a widget may send something, and what it may say there: rust/inkpress/src/guard.rs. */
#pragma once

#include <stdbool.h>

/* http or https, a name, a port, and nothing two readers could take for two places. */
bool foil_guard_url(const char *url);
/* The same scheme, host and port. */
bool foil_guard_same(const char *a, const char *b);
/* The address goes to this host of the outside world, over https. */
bool foil_guard_public(const char *url, const char *host);
/* A sound asked for at `from` may go on at `to`: at the same server or out in the world, never from there into the home. */
bool foil_guard_goes_on(const char *from, const char *to);
/* "Name: value" lines, one per LF, none of them the system's own. `taken` is one more of those, or "".
 * A Cookie line is kept only when `cookie` is set, which is a public https host the app named. */
bool foil_guard_headers(const char *lines, const char *taken, bool cookie);
