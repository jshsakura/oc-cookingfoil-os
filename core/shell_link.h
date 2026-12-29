/*
 * What carries a shell session: an SSH library on a board, or a recording where there is
 * no network to use. core/shell.c holds every decision and calls these from its own
 * thread, one at a time; a link keeps the one session it has in its own variables.
 */
#pragma once

#include "shell.h"

typedef enum {
    FOIL_SHELL_KEY_KEPT, /* checked against <data>/shell/known and, once trusted, kept there */
    FOIL_SHELL_KEY_NONE, /* there is no host to tell apart from another */
    FOIL_SHELL_KEY_ASK,  /* asked about every time and never kept, for pictures of the question */
} foil_shell_key_rule_t;

typedef struct {
    /* Reaches the host and agrees on keys. Fills in the SHA-256 of the host's public key.
       `stop` is asked while waiting; when it says true the link gives up. */
    foil_shell_error_t (*connect)(const char *host, int port, uint8_t key_hash[32], bool (*stop)(void));
    /* Logs in and starts a shell on a terminal of that size. */
    foil_shell_error_t (*login)(const char *user, const char *password, int cols, int rows,
                                bool (*stop)(void));
    /* Neither waits. Bytes moved, 0 for none right now, -1 once the session is over. */
    int (*read)(uint8_t *out, int max);
    int (*write)(const uint8_t *bytes, int count);
    /* Returns when the remote has something to read, or after `ms`. */
    void (*wait)(int ms);
    void (*resize)(int cols, int rows);
    /* Lets go of everything. Safe after any of the above failed. */
    void (*close)(void);
    foil_shell_key_rule_t key;
} foil_shell_link_t;

/* The key of this device for a link that logs in with it: the public half as SSH writes it, and its signature. */
enum { FOIL_SHELL_KEY_BLOB = 51 };
bool foil_shell_key_blob(uint8_t out[FOIL_SHELL_KEY_BLOB]);
void foil_shell_key_sign(const uint8_t *text, size_t size, uint8_t out[64]);

/* ---- what a port gives */

/* The link to use for the session that is about to start. */
const foil_shell_link_t *port_shell_link(void);
/* Starts the session's thread; its stack has to hold a key exchange. */
bool port_shell_spawn(void *(*run)(void *));

/* ---- links a port can pick from */

/* SSH through libssh2 (ports/shell_libssh2.c). */
extern const foil_shell_link_t foil_shell_libssh2;
/* A fixed session without any network (ports/shell_canned.c). The second one puts the
   host key question first, as on a first visit. */
extern const foil_shell_link_t foil_shell_canned;
extern const foil_shell_link_t foil_shell_canned_first_visit;
