/*
 * Numbers and words of the owner's own: an address on the network, and which value of its answer is shown. Whatever
 * answers with JSON or a line of text can stand on the home that way. Only the tablet has it.
 *
 * What was typed is in <home>/config/own.conf. A token goes only to the address it was typed for: another server
 * there, and it is gone. All of this is for the interface's thread.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

enum { FOIL_OWNS = 12, FOIL_OWN_PAST = 48 };
typedef enum { FOIL_OWN_URL, FOIL_OWN_PATH, FOIL_OWN_NAME, FOIL_OWN_UNIT, FOIL_OWN_TOKEN, FOIL_OWN_FIELDS } foil_own_field_t;
typedef enum { FOIL_OWN_UNSET, FOIL_OWN_WAITING, FOIL_OWN_READY, FOIL_OWN_NO_VALUE, FOIL_OWN_REFUSED, FOIL_OWN_AWAY } foil_own_state_t;

/* "" when it was not given. Of the token only whether there is one: "1". */
const char *foil_own_get(int index, foil_own_field_t field);
/* False when it is no good. "https://" may be left out. */
bool foil_own_set(int index, foil_own_field_t field, const char *text);
void foil_own_clear(int index);

/* What is known to answer without an account: the n-th, NULL past the last. `group` is its heading, NULL when it is
 * the one before it; `from` is the server's name. */
const char *foil_own_ready(int n, const char **group, char *from, size_t from_size);
/* The place shows that from now on, and is called `name`. */
void foil_own_take_ready(int index, int n, const char *name);
/* The place shows the price of this share: six digits for a Korean one, else as Yahoo has it (AAPL, 7203.T). False when
 * that is no code. */
bool foil_own_take_share(int index, const char *code);

/* It is on the glass: it is kept fresh. */
void foil_own_want(int index);
/* Asks now, and keeps the whole answer, to choose from. */
void foil_own_ask(int index);
foil_own_state_t foil_own_state(int index);
/* The value as it is shown, "" before there is one. */
const char *foil_own_value(int index);
/* The last values that were numbers, the newest last. How many. */
int foil_own_past(int index, float *out, int most);
/* The values in the answer that was asked for, one after another: `path` is what FOIL_OWN_PATH takes. False past the last. */
bool foil_own_choice(int index, int n, char *path, size_t path_size, char *value, size_t value_size);
/* Goes up with every change. */
int foil_own_seen(void);
void foil_own_tick(void);

/* ---- the reading of an answer, by itself */
/* "main/temp", "list/0/name", "list/-1/name" for the last, "a,b" for two, one under the other; "" for the whole of a plain value. False when there is none. */
bool foil_own_find(const char *text, const char *path, char *out, size_t size);
bool foil_own_nth(const char *text, int n, char *path, size_t path_size, char *value, size_t value_size);
