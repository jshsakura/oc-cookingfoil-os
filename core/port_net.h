/*
 * The part of the network that differs per board. core/hub.c holds every decision; a
 * port only carries it out. Nothing here may be called before foil_net_start().
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Starts the one network thread, placed where it cannot disturb a game. */
bool port_net_spawn(void *(*run)(void *));

/* A name when the network is the machine's own and nothing has to be joined; else NULL. */
const char *port_wifi_fixed_name(void);

typedef enum { PORT_WIFI_OFF, PORT_WIFI_JOINING, PORT_WIFI_UP, PORT_WIFI_FAILED } port_wifi_state_t;

void port_wifi_join(const char *name, const char *password);
void port_wifi_leave(void);
/* Listens once for these networks, after port_wifi_leave() or a join that failed: `signal` becomes how strong each one
 * is in dBm, 0 for one that is not heard. `veiled` tells of a network nearby that hides its name. port_wifi_join() then
 * starts where the network was heard. False when the radio does not answer. */
typedef enum {
    PORT_LISTEN_THERE, /* only where the first one was last heard: a tenth of a second */
    PORT_LISTEN_ROUND, /* everywhere: a second */
    PORT_LISTEN_LONG,  /* everywhere, waiting longer for each: two or three seconds */
} port_listen_t;
bool port_wifi_listen(const char names[][33], int count, int8_t *signal, bool *veiled, port_listen_t how);
/* Safe from any thread. */
port_wifi_state_t port_wifi_state(void);

typedef struct {
    char name[33];
    int8_t strength; /* 1 to 3 */
    bool locked;     /* asks for a password */
} port_wifi_seen_t;
/* The networks in reach, the strongest first and each name once; -1 when the radio does not answer. Takes some
 * seconds, and breaks off an attempt to join. */
int port_wifi_look(port_wifi_seen_t *out, int max);
#ifdef FOIL_TABLET
/* Tells the serial line how far this device gets: the router, the world, a name. */
void port_net_reach(void);
#endif

/* ---- setup: an access point and one page a phone fills in */
typedef struct {
    char wifi[33];
    char password[65];
    char hub[128];
} port_setup_form_t;

/* `hub` is shown in the page as the address already known, and `wifi` as the network that may stay: a form without a
 * network then changes only the hub. */
/* False when the radio or the page could not be started: there is then nothing for a phone to join. */
bool port_setup_begin(const char *hub, const char *wifi);
void port_setup_end(void);
/* True once for every form a phone has sent. */
bool port_setup_submitted(port_setup_form_t *form);
/* Both are safe from any thread, also before the access point is up. */
const char *port_setup_name(void);
/* The password of the access point, new each time setup begins. */
const char *port_setup_key(void);
const char *port_setup_page(void);

/* ---- one HTTP exchange; redirects are not followed */
typedef struct {
    const char *method;         /* "GET", "POST", "PUT", "PATCH" or "DELETE" */
    const char *url;
    const char *const *headers; /* "Name: value" lines, NULL at the end */
    const char *body;           /* NULL for none */
    size_t size;                /* of a body that is not text; 0 for one that ends in a NUL */
    int wait_ms;                /* how long an answer may take to begin; 0 for the usual */
    /* Gets the body of a 200 answer, or of a 206 when a part was asked for, piece by piece; false gives up.
     * The status is known by then. */
    bool (*sink)(void *ctx, const uint8_t *data, size_t size);
    /* Gets the body of an answer of 400 and above the same way, for whoever wants to say why. NULL: nobody does. */
    void (*refused)(void *ctx, const uint8_t *data, size_t size);
    /* Asked while waiting; true gives up. */
    bool (*stop)(void *ctx);
    void *ctx;
} port_http_request_t;

typedef struct {
    int status;
    int error;     /* why no status ever came, in the numbers of the port: below 0 those of the encryption; 0 when it did or nobody knows */
    char date[40]; /* the Date header, "" when there was none */
    char etag[80]; /* the ETag header, "" when there was none or it is longer than this */
#ifdef FOIL_TABLET
    char location[300]; /* where it says to ask instead, "" when it does not or that is longer than this */
#endif
    char *moved;   /* the same for whoever has room for a longer one: set before asking, with the size of it */
    size_t moved_size;
    char cookies[96]; /* the names of those it sets, with commas, and never what is in them */
    int64_t size;  /* the Content-Length header, 0 when it did not say; set before the first of it comes */
    bool lines;    /* the answer is written line by line, and each piece goes to the sink the moment it comes */
} port_http_response_t;

/* For the ports: takes the name from the value of a Set-Cookie header. */
static inline void port_cookie_named(port_http_response_t *r, const char *value, size_t size)
{
    size_t at = strlen(r->cookies), n = 0;
    while (n < size && value[n] != '=' && value[n] != ';') n++;
    if (!n || n == size || value[n] != '=' || at + n + 2 > sizeof r->cookies) return;
    if (at) r->cookies[at++] = ',';
    for (size_t i = 0; i < n; i++) r->cookies[at + i] = value[i] > ' ' && value[i] < 0x7f ? value[i] : '?';
    r->cookies[at + n] = 0;
}

/* False when there was no whole answer: unreachable, broken off or given up. */
bool port_http(const port_http_request_t *request, port_http_response_t *response);
/* How many lines were made since the start, and how many questions went out on one that was still open. */
void port_http_told(int *made, int *reused);

/* Between the two calls the radio does not nap, for what waits on every answer: a file server, a shell. They add up. */
void port_net_awake(bool on);

/* Sends the call that wakes a computer to everyone in this network. */
bool port_wake(const uint8_t mac[6]);
