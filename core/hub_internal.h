/* What hub.c and hub_store.c share: the one state, its lock, and one request to the hub. */
#pragma once

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "hub.h"
#include "hub_json.h"
#include "port.h"
#include "port_net.h"

/* A network and its password. */
typedef struct {
    char wifi[33];
    char password[65];
} spot_t;

/* What is kept in <data>/config/net.conf. */
typedef struct {
    char wifi[33];
    char password[65];
    char hub[128];
    char device[65]; /* this device's key, made once */
    char secret[65]; /* proves to the hub that the one asking for the token is the one that asked to pair */
    char token[96];  /* "" until the hub approved */
    char platform[12]; /* what the hub was told this device is; "" for one paired before it was asked */
    spot_t others[FOIL_SPOTS - 1]; /* the other networks, the next one to try first; `wifi` is the one in use or being tried */
} saved_t;

typedef struct {
    pthread_mutex_t lock;
    bool started;
    saved_t saved;
    bool unsaved;

    /* wifi */
    bool setup_wanted, setup_open, setup_failed;
    bool rejoin;       /* the saved network changed */
    bool rest_wanted, resting; /* the radio is off so a game has the memory */
    bool join_failed;  /* stays true while trying again, so the screen does not flicker */
    int64_t join_at;
    int64_t tried_at;  /* when the last try began */
    int tried, more;   /* how many others were tried in this round, and how many there are to try */
    bool listened;     /* this round is over the networks that were heard */
    bool nowhere;      /* and none of them was */
    bool held;         /* it was joined since the last try, so it is only lost and not a bad choice */
    bool turned;       /* another one took the place of `saved.wifi` and is not yet written down */
    bool fresh;        /* the one being tried was just asked for by hand */
    char missed[33];   /* one asked for by hand that could not be joined */
    bool dozing;       /* the radio is off because nobody needs it */
    int64_t used_at;   /* when something last did */
    int64_t wake_at;   /* while dozing: when to go online by itself, for the clock and the weather */

    /* hub */
    foil_hub_state_t hub;
    int epoch; /* goes up when the address or the pairing is dropped: older answers are void */
    bool pair_wanted, check_wanted;
    int64_t poll_at, pair_until, check_at;
    int misses;
    char pair_qr[256], pair_code[16], error[160];

    /* store */
    foil_store_state_t store;
    bool list_wanted;
    char shop_system[8], shop_query[64];
    foil_order_t shop_order;
    int total;
    struct foil_entry *entries;
    int count;
    bool look_wanted;          /* the list shown is a kept one that has grown old: ask again behind it */
    struct foil_entry *newer;  /* what that brought, until the interface takes it */
    int newer_count, newer_total;
    int lists_sent, lists_same; /* answers to a question for a list: a new one, or "not changed" */
    int getting; /* index, -1 when nothing is being fetched */
    bool cancel, to_card; /* to_card: where that one goes, settled when it is asked for */
    int progress, arrivals;
    char arrived[112];
} hub_net_t;

extern hub_net_t net;
/* hub_blue.c: Wi-Fi stays off while this is true, and then the step runs. */
bool blue_wants_radio(int64_t now);
void step_blue(int64_t now);
static inline void lock(void) { pthread_mutex_lock(&net.lock); }
static inline void unlock(void) { pthread_mutex_unlock(&net.lock); }

/* Who is asking, as copies taken under the lock. */
typedef struct {
    int epoch;
    char base[160];
    char device[65], secret[65], token[96];
} call_t;

/* A whole answer kept in memory, for the calls that are read as JSON. */
typedef struct {
    int epoch; /* of the call it answers */
    char *text;
    size_t length, room;
} answer_t;

/* What this device is to the hub. A device key keeps what it was first paired as. */
#define PLATFORM "esp32"

/* Homebrew comes from its own list: "m-" or "gh-" and twelve digits, which no id of a retro game looks like. */
#define HOMEBREW "w4"
#define SONGS "music" /* no engine's id: the hub gives them with its homebrew */
/* HOMEBREW is all of what the hub gives with its homebrew, which is what looks for a newer one of each. The store shows it
 * as the cartridges, which are games, and the apps, which are every .foil, by what they are for. */
#define PLAYS "brew" /* the WASM-4 cartridges */
#define GAMES "games" /* every game this device can run, the cartridges with them: the one shelf of games */
#define APPS "apps"  /* every .foil, whatever it is for: the one shelf the store shows */
static const char *const APP_SHELVES[FOIL_SHELVES] = {"alearn", "apet", "aseek", "amedia", "alife"};
static inline int app_shelf(const char *system)
{
    for (int i = 0; i < FOIL_SHELVES; i++) if (!strcmp(system, APP_SHELVES[i])) return i;
    return -1;
}
static inline bool of_apps(const char *system) { return !strcmp(system, HOMEBREW) || !strcmp(system, SONGS) || !strcmp(system, PLAYS) || !strcmp(system, APPS) || app_shelf(system) >= 0; }
static inline bool is_homebrew(const char *id) { return (!strncmp(id, "m-", 2) && strlen(id) == 14) || (!strncmp(id, "gh-", 3) && strlen(id) == 15); }
/* The hub's last answer about homebrew, whole: the pages of the apps are read from it. */
static inline void homebrew_path(char *out, size_t size) { snprintf(out, size, "%s/config/homebrew.json", port_home_dir()); }

#define SAY_UNREACHABLE "Cannot reach the hub. Check its address and the network."
#define SAY_DENIED "The hub refused this device. Check its state on the hub."
#define SAY_BUSY "The hub is busy. Try again in a moment."
#define SAY_OFFLINE "Wi-Fi is not connected."
#define SAY_BROKEN "The hub's answer is not right. Check the address."


/* In hub.c. */
void keep(char *out, size_t size, const char *value);
call_t call_now(void);
bool collect(void *ctx, const uint8_t *data, size_t size);
bool stop_stale(void *ctx);
/* One request with this device's headers. The HTTP status, or 0 when there was no answer. */
int hub_call(const call_t *c, const char *method, const char *path, const char *body,
             bool (*sink)(void *, const uint8_t *, size_t), bool (*stop)(void *), void *ctx);
/* A GET that need not be answered twice: `etag` is what the answer already here came with ("" for none), and 304
 * says that one still holds. On 200 it becomes the new answer's. */
#define ETAG_MAX 80
int hub_get_newer(const call_t *c, const char *path, char etag[ETAG_MAX], bool (*sink)(void *, const uint8_t *, size_t),
                  bool (*stop)(void *), void *ctx);
/* A GET of what comes after the first `from` bytes: 206, or 200 with all of it from one that cannot. `said` is the status
 * even if the answer broke off. */
int hub_get_from(const call_t *c, const char *path, uint32_t from, char *etag, int *said, bool (*sink)(void *, const uint8_t *, size_t),
                 bool (*stop)(void *), void *ctx);
/* The same with a body that is not JSON. */
typedef struct {
    const void *data;
    size_t size;
    const char *type;
    int wait_ms; /* 0 for the usual */
} hub_body_t;
int hub_send(const call_t *c, const char *method, const char *path, const hub_body_t *body,
             bool (*sink)(void *, const uint8_t *, size_t), bool (*stop)(void *), void *ctx);
/* For something asked at `since` (port_us): true while the network or the hub is still coming up,
 * as after a start or a sleep, and is worth waiting for. Otherwise `why` is NULL when the hub is
 * there, and what to say when it is not. */
bool hub_coming(int64_t since, const char **why);
/* These three are called with the lock held. */
void say(const char *message);
void hub_fails(foil_hub_state_t state, const char *message);
void refused(int status);

/* A query as part of a URL, and text as the inside of a JSON string. */
void url_words(const char *in, char *out, size_t size);
void json_quote(const char *in, char *out, size_t size);

/* In hub_weather.c. */
void step_weather(void);

/* In hub_store.c. */
void step_store(void);
void step_update(void);
/* The kept lists belong to one hub and go with it. */
void forget_lists(void);
#ifdef FOIL_TABLET
/* The games of an answer this device can run. How many there were, `most` at the most. */
int hub_games(const char *json, foil_store_item_t *out, int most);
/* Makes `items` the store's list. False while a game is on its way: the list must not move under it. */
bool hub_store_lay(const foil_store_item_t *items, int count);

/* In hub_feed.c and hub_rows.c. */
void step_feed(void);
void step_rows(void);
#endif
/* Lock held. Whatever is being fetched for the old state gives up. */
void interrupt(void);
