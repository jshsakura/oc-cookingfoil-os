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

/*
 * The other thing a phone is asked for: where Home Assistant is, and a token for it. The page is only at an address with
 * a number nobody can guess, which is in foil_share_address(); no pictures are taken meanwhile. It can look for the
 * server on this network by itself.
 */
enum { FOIL_SHARE_ADDRESS = 200, FOIL_SHARE_TOKEN = 400 };
bool foil_share_ask(void);
/* What was typed, once. */
bool foil_share_told(char address[FOIL_SHARE_ADDRESS], char token[FOIL_SHARE_TOKEN]);
/* What the phone gets to read about it: 'w' for wait, 'y' it works, 'n' the token is refused, 'a' nobody answers there,
   'x' that is no address or token. */
void foil_share_reply(char how);
