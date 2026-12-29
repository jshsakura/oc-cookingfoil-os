/*
 * A shell on another machine, over SSH. One session at a time.
 *
 * Nothing here waits: the connection lives on its own thread and the interface asks how
 * far it has come. What the remote sends is read with foil_shell_read() and goes into a
 * terminal (term.h); what the person types goes out with foil_shell_write().
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FOIL_SHELL_IDLE,         /* nothing open; foil_shell_open() may be called */
    FOIL_SHELL_CONNECTING,
    FOIL_SHELL_ASK_HOST_KEY, /* waiting for foil_shell_trust() */
    FOIL_SHELL_OPEN,
    FOIL_SHELL_CLOSED,       /* the remote ended the session; what it sent can still be read */
    FOIL_SHELL_FAILED,       /* foil_shell_error() says why */
} foil_shell_state_t;

typedef enum {
    FOIL_SHELL_OK,
    FOIL_SHELL_NO_NETWORK, /* no route, or the name is not known */
    FOIL_SHELL_REFUSED,    /* nothing listens on that port */
    FOIL_SHELL_TIMEOUT,
    FOIL_SHELL_AUTH,       /* wrong name or password, or the host takes no passwords */
    FOIL_SHELL_KEYS_ONLY,  /* the host takes no passwords, and does not know the key of this device */
    FOIL_SHELL_HOST_KEY,   /* the person did not trust the key */
    FOIL_SHELL_PROTOCOL,   /* it answered, but not as an SSH server this client can talk to */
} foil_shell_error_t;

/* Starts connecting and returns at once. False while an earlier session is still open or
   still winding down after foil_shell_close(); the state is then not IDLE. */
bool foil_shell_open(const char *host, int port, const char *user, const char *password, int cols, int rows);
foil_shell_state_t foil_shell_state(void);
foil_shell_error_t foil_shell_error(void);

/* While the state is ASK_HOST_KEY: the key of the host as OpenSSH prints it,
   "SHA256:" and 43 characters, the same text `ssh-keygen -lf` shows on the host. */
const char *foil_shell_fingerprint(void);
/* False: this host was never seen. True: it was, with another key, which is what an
   attack in the middle looks like. */
bool foil_shell_key_changed(void);
/* Answers ASK_HOST_KEY. Yes keeps the key in <data>/shell/known and goes on; no fails
   the session with FOIL_SHELL_HOST_KEY. A key that is not in that file never connects
   without this question. */
void foil_shell_trust(bool yes);

/* The key of this device as a line for ~/.ssh/authorized_keys of a host; "" when there is none. It is made the first
   time it is asked for. The secret half stays with the settings, the line is also the file ssh-key.pub in the storage. */
const char *foil_shell_key_line(void);

/* What the remote sent since the last call, at most `max` bytes; 0 when there is nothing. */
int foil_shell_read(uint8_t *out, int max);
/* Queues bytes for the remote. Bytes that do not fit in the queue (1 KB) are dropped. */
void foil_shell_write(const uint8_t *bytes, int count);
/* Tells the remote the terminal has another size. */
void foil_shell_resize(int cols, int rows);
/* Ends the session, or gives up connecting. The state reaches IDLE shortly after. */
void foil_shell_close(void);
