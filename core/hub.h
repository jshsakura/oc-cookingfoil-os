/*
 * The network, the hub and the store. All of it runs on its own thread; the interface
 * only reads what is here and asks for things. Nothing in this file waits.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FOIL_WIFI_NONE,    /* no network is saved */
    FOIL_WIFI_SETUP,   /* the device is its own access point and waits for a phone */
    FOIL_WIFI_JOINING,
    FOIL_WIFI_UP,
    FOIL_WIFI_FAILED,  /* a network is saved and cannot be joined */
    FOIL_WIFI_ASLEEP,  /* a network is saved and nobody needs it: foil_net_use() joins it */
    FOIL_WIFI_OFF,     /* the person keeps it off */
} foil_wifi_state_t;

typedef enum {
    FOIL_HUB_NONE,        /* no hub address is known */
    FOIL_HUB_ASKING,      /* talking to the hub */
    FOIL_HUB_WAITING,     /* a pairing is on the screen and waits to be approved */
    FOIL_HUB_READY,       /* paired; the store can be used */
    FOIL_HUB_DENIED,
    FOIL_HUB_UNREACHABLE,
} foil_hub_state_t;

typedef enum { FOIL_STORE_IDLE, FOIL_STORE_LOADING, FOIL_STORE_READY, FOIL_STORE_FAILED } foil_store_state_t;

/* Firmware is only shown: it takes the whole device, so it goes on from a computer. */
typedef enum { FOIL_KIND_GAME, FOIL_KIND_HOMEBREW, FOIL_KIND_SONG } foil_kind_t;

typedef struct {
    char id[48];
    char name[72];
    char system[8];  /* engine id, as in foil_game_t */
    char file[112];  /* the name it gets inside <data>/games, or <data>/music for a song; also what its poster is filed under */
    uint32_t size;
    bool have;       /* already on this device */
    bool newer;      /* an app that is, but the hub has it otherwise by now: getting it again takes the place of the old one */
    uint16_t year;   /* 0 when the hub does not know */
    uint8_t players, rating; /* rating out of 100; 0 for neither known */
    uint8_t kind;    /* foil_kind_t */
    uint8_t shelf;   /* foil_shelf_t: what an app is for */
    uint8_t sha[32]; /* of the file, for homebrew and songs */
} foil_store_item_t;

/* Reads what was saved and starts joining. Call once, after the settings are loaded. */
void foil_net_start(void);

/* Turns the radio off while a game runs, so the game has the memory, and back on after. */
bool foil_net_rest(bool rest); /* what it was before */

/* On battery the radio is off until something needs the network, and goes off again soon after the
 * last of these calls. Call it when a thing that needs it is opened, and for as long as it is.
 * From the first call on the state is JOINING, never ASLEEP. */
void foil_net_use(void);

foil_wifi_state_t foil_wifi_state(void);
/* The network that is joined or saved; "" when none. */
const char *foil_wifi_name(void);
/* Opens the access point and the page a phone fills in (network, password, hub address). */
void foil_wifi_setup_begin(void);
void foil_wifi_setup_end(void);
/* Text for a QR code that makes a phone join the access point, and its plain name. */
const char *foil_wifi_setup_qr(void);
const char *foil_wifi_setup_name(void);
/* The password of that access point, for a phone that cannot read the code. */
const char *foil_wifi_setup_key(void);
/* The address of the page, for a phone that does not open it by itself. */
const char *foil_wifi_setup_page(void);
/* Forgets the one that foil_wifi_name() tells. */
void foil_wifi_forget(void);
/* Looks for networks, to pick one on the device itself. */
typedef enum { FOIL_LOOK_IDLE, FOIL_LOOK_BUSY, FOIL_LOOK_DONE, FOIL_LOOK_FAILED } foil_look_t;
void foil_wifi_look(void);
foil_look_t foil_wifi_looking(void);
int foil_wifi_seen_count(void);
/* False when there is no such one. */
bool foil_wifi_seen(int index, char name[33], int *strength, bool *locked);

/* Up to this many networks are kept, home and a phone's hotspot for one, and whichever can be joined is.
 * The first is the one in use or being tried. foil_net_join() adds one, or picks one that is kept: then the
 * password may be "". A sixth takes the place of the one longest at the end. */
enum { FOIL_SPOTS = 5 };
int foil_wifi_spots(void);
bool foil_wifi_spot(int index, char name[33]);
void foil_wifi_drop(const char *name);
/* The one last asked for by hand, if it could not be joined and another was taken; else "". */
const char *foil_wifi_missed(void);

foil_hub_state_t foil_hub_state(void);
/* The hub's address as the person typed it; "" when none. */
const char *foil_hub_address(void);
void foil_hub_set_address(const char *address);
/* Asks the hub for a pairing. The state becomes WAITING once there is something to show. */
void foil_hub_pair_begin(void);
/* The link a phone opens to approve this device, and the short code that goes with it. */
const char *foil_hub_pair_qr(void);
const char *foil_hub_pair_code(void);
void foil_hub_forget(void);
/* Why the last thing failed, in words for the person; "" when nothing did. */
const char *foil_hub_error(void);

/* Where a song the store brought lies, on the device or on its card. False when it is not here. */
bool foil_song_path(const char *file, char *out, size_t size);

/*
 * A list that was fetched is kept on the device and shown from there, at once and without a network.
 * Opening one kept for more than half an hour also asks the hub, behind it, whether that is
 * still the newest; mostly it is and nothing is sent again. This asks right away.
 */
void foil_store_refresh(void);
/* Puts what came in behind a kept list in its place. True when the list changed. Only the interface
 * calls it, when nothing on the screen is held by its place in the list. */
bool foil_store_settle(void);
/* Since the start: how often the hub sent a list, and how often it said the kept one still holds. */
void foil_store_asked(int *sent, int *same);
/* Asks for one of the hub's systems ("gb", "gbc", "nes"...), only the names holding `query` when it is not empty. */
void foil_store_open(const char *system, const char *query);
/* The best rated or the newest few of one system, and how many the hub has of it in all. */
typedef enum { FOIL_BY_NAME, FOIL_BY_RATING, FOIL_BY_AGE } foil_order_t;
void foil_store_shelf(const char *system, foil_order_t order);
foil_order_t foil_store_order(void);
/* The hub took this device for another kind when it was paired, and gives homebrew only after it is paired anew. */
bool foil_store_repair(void);
int foil_store_total(void);
/* A game left the device: the list no longer says it is here. */
void foil_store_gone(const char *file);
const char *foil_store_system(void);
const char *foil_store_query(void);
foil_store_state_t foil_store_state(void);
int foil_store_count(void);
const foil_store_item_t *foil_store_item(int index);
/* The place of a file in the list, or -1; and the first one from `from` on that is newer than the one here, or -1. */
int foil_store_find(const char *file);
int foil_store_next_newer(int from);
/* By the list of apps that was kept, whatever the store shows now: for the page of an app in the library. */
bool foil_store_app_newer(const char *file);
/* Starts fetching a game into the library. False when there is no room or one is running. */
bool foil_store_get(int index);
/* The same with a place for this one alone: 1 inside, 2 on the card, 0 where games go. One that is here stays where it is. */
bool foil_store_get_to(int index, int place);
/* Whether games go to the card now, when nothing else is said. */
bool foil_store_to_card(void);
/* The item being fetched, or -1; and how far it is, 0 to 100. */
int foil_store_getting(void);
int foil_store_progress(void);
void foil_store_cancel(void);
/* Counts up each time a fetch has finished and the library has a new game. */
int foil_store_arrivals(void);
/* The file of the last one. */
void foil_store_arrived(char file[112]);

typedef struct {
    char version[32];
    char id[48];
    char sha[65];
    uint32_t size;
    bool checking, ready, available, failed;
    int progress;       /* 0 to 100 while it is fetched and this version is kept; -1 otherwise */
    bool staged;        /* all is on the disk: foil_update_go() */
    const char *error;  /* why it was given up, or NULL */
    bool broken;        /* the way broke off, and is being taken again from there */
    const char *why;    /* why it could not be asked, when `failed` */
} foil_update_t;

void foil_update_check(void);
void foil_update_state(foil_update_t *out);
/* Fetches the new version and puts a copy of this one beside it. Nothing running is touched. */
bool foil_update_start(void);
/* Restarts into the updater (ports/esp32s3-updater). False when there is none. */
bool foil_update_go(void);
/* Once this version has shown that it works: it stays, and the copies go. What became of the
   update, in words to show, or NULL when there is nothing to say. */
const char *foil_update_settle(void);
