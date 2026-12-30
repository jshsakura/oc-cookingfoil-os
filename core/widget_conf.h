/*
 * What the owner told a widget: addresses, choices, tokens (docs/WIDGETS.md). The questions are the
 * config_schema of its app.json, the answers a file of this system that no program can read.
 *
 * A token never reaches the program. It is only put into a request to the address the owner typed
 * beside it, and it is gone when that address, or what the file says of itself, changes.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct foil_conf foil_conf_t;

/* `file` as in <data>/games, `about` the text of its app.json. NULL without memory. */
foil_conf_t *foil_conf_open(const char *file, const char *about);
void foil_conf_close(foil_conf_t *c);

/* A plain value, "list.#" or "list.0.field". The length, or -1: not there, or a token. */
int foil_conf_get(const foil_conf_t *c, const char *key, char *out, size_t size);
/* There is a token of this name. */
bool foil_conf_has_auth(const foil_conf_t *c, const char *key);
/* The owner's answer; "" takes it away. Written at once. False when nobody asked for it or it is no good. */
bool foil_conf_set(foil_conf_t *c, const char *key, const char *value);
/* The key of the first question that has to be answered and is not, or false. */
bool foil_conf_missing(const foil_conf_t *c, char *key, size_t size);

/* May the program ask for this? `auth` names a token or is "". `line` gets the header that carries it, or "". */
bool foil_conf_may(const foil_conf_t *c, const char *url, const char *auth, const char *headers, char *line, size_t size);
/* It goes to an address the owner answered with. */
bool foil_conf_owns(const foil_conf_t *c, const char *url);
/* "allowed_hosts", each with its NUL and one more behind the last; for foil_big_free(). NULL without memory. */
char *foil_conf_hosts(const foil_conf_t *c);
/* "permissions" of app.json has it. */
bool foil_conf_permits(const foil_conf_t *c, const char *what);

/* The file is gone, and with it what was told to it. */
void foil_conf_forget(const char *file);
