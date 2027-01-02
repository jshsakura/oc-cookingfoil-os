/*
 * What a board gives the rest of the system.
 *
 * Everything above this file is the same on every device. A new board is a new folder
 * under ports/ that implements these functions and creates one LVGL display and pointer.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "engine.h"

/* For something large that starts out as zeroes and is not needed in a hurry: on a device it
 * lives in the far memory. The near memory is short, and without enough of it the radio does not start. */
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define FOIL_FAR EXT_RAM_BSS_ATTR
#else
#define FOIL_FAR
#endif

typedef struct {
    int16_t x, y;
} port_point_t;

/* Folder for games, saves and settings. No trailing slash. */
const char *port_data_dir(void);
/* The folder whose `config` holds the settings. On a board with a card that is never the card: it can be taken
   out, and what gets one onto the Wi-Fi does not belong on it. */
#if defined FOIL_TABLET && FOIL_TABLET == 2
const char *port_home_dir(void);
/* Where pictures and recordings are kept, which take much room: on the card while one is in, else in the device. */
const char *port_bulk_dir(void);
#else
static inline const char *port_bulk_dir(void) { return port_data_dir(); }
static inline const char *port_home_dir(void) { return port_data_dir(); }
#endif
void port_storage_usage(uint64_t *total, uint64_t *free_bytes);

/* A memory card for games. core/card.c answers for a board that has no slot. */
typedef enum { PORT_CARD_NO_SLOT, PORT_CARD_NONE, PORT_CARD_LOOKING, PORT_CARD_UNREADABLE, PORT_CARD_IN } port_card_t;
port_card_t port_card(void);
/* A folder on the card with games/ in it, no trailing slash. NULL unless the card is in. */
const char *port_card_dir(void);
void port_card_usage(uint64_t *total, uint64_t *free_bytes);
/* Looks into the slot again. Returns at once; port_card tells how it went. Only while nothing reads the card. */
void port_card_look(void);
/* Why there is none, as a number to read out to whoever looks into it. 0 for no reason known. */
unsigned port_card_error(void);
/* Whether this device can make a card new. */
bool port_card_formats(void);
/* Empties the card, whatever is on it, and starts the device anew. Up to 32 GB it becomes FAT32, above that exFAT, as cards are sold.
   Takes seconds. Comes back only when it did not work. */
void port_card_format(void);

/* Updating the system itself. The size of the running one, 0 on a port that cannot. */
uint32_t port_update_size(void);
/* A copy of the running system, read back once written; `sum` is its SHA-256. */
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent));
/* What is free where both files of an update go: the storage of the device itself, never a card, for the updater
   reads nothing else. */
uint64_t port_update_room(void);
/* Restarts into the updater. Returns only when that failed. */
bool port_update_go(void);
/* The running system works: the boot loader stops being ready to go back. */
void port_update_good(void);

/* A file that ships inside the firmware. port_asset_done() when it is not looked at any more: here or there it is a copy. */
const uint8_t *port_asset(const char *name, size_t *size);
void port_asset_done(const uint8_t *data);
/* A piece of one. False when it is not there, or not that long. */
bool port_asset_read(const char *name, size_t at, void *to, size_t size);

/* Fingers on the glass right now, in screen pixels. Safe from any thread. */
int port_touch(port_point_t *points, int max);
/* How many fingers have come down so far, and where the last of them did. A quick tap can come and go while a game draws
 * one picture: whoever asks sees that there was one. */
unsigned port_touch_came(port_point_t *at);
/* How the touch chip's answer is corrected: x * trim[0] / 1000 + trim[1], y * trim[2] / 1000 + trim[3]. */
void port_touch_trim(const int trim[4]);

/* The picture of a running game goes straight to the panel, past the interface.
   `zoom` is in twentieths, FOIL_ZOOM being 1x, so that pictures 144, 160 and 240 lines high
   can all be shown equally high. */
enum { FOIL_ZOOM = 20 };
void port_game_window(int x, int y, int src_w, int src_h, int zoom);
/* `drawn` is where it may differ from the one before, NULL for anywhere. It may be called from another thread than the
   game's, one picture at a time. */
void port_game_present(const uint16_t *fb, const foil_rows_t *drawn);

/* The next picture of the interface is drawn unseen and then grows over the one before, out of the box `from`
   until it fills `to`; `closing` turns it round: the old one draws together there. What lies outside `to` changes
   at once. Only a tablet has it, as all that follows. */
typedef struct { int x1, y1, x2, y2; } port_box_t;
void port_reveal(const port_box_t *from, const port_box_t *to, bool closing);
bool port_revealing(void);
/* The device is held so many quarter turns to the right from here on; 0 as it was built, 1 and 3 on a short side.
   LVGL's display, the fingers and all that is said here in pixels change with it. What was shown stays as it lies until it is drawn over. */
void port_turn(int quarters);
/* The panel's own memory at our pixel (x, y), for a picture that is drawn too often to go through LVGL.
   The pixels to the right lie before it, the next row too. NULL where there is none; else it is given back
   with the rows that were drawn. */
uint16_t *port_glass_hold(int x, int y);
void port_glass_free(int y, int h);
/* Moves what the glass shows in this box down by `by` rows, up when it is less than nothing. What comes into
 * sight is left as it was. False when it cannot be done now. A board with the tablet's screens has it. */
bool port_glass_shift(int x, int y, int w, int h, int by);
/* Runs it on both cores at once and returns when both are done. */
void port_both(void (*work)(void *), void *ctx);
/* The game's thread does not need it for now: what the other core kept for it may go. */
void port_both_done(void);

/* 32 kHz stereo. The write waits while the speaker is still busy, which paces the game. */
bool port_audio_open(void);
/* The same at another rate, for music. */
bool port_audio_open_at(int rate);
void port_audio_write(const int16_t *stereo, int frames);
void port_audio_close(void);

/* The microphone, 16 kHz mono. Never while the speaker is open. The read waits for what it was
   asked for; anything less means the microphone is gone. */
bool port_mic_open(void);
int port_mic_read(int16_t *mono, int frames);
void port_mic_close(void);

/* How full the battery is in percent, -1 when the board cannot tell. `charging` means the same on every device:
   the cable is in. Whether the charger is resting just then is what port_charge() tells. */
int port_battery(bool *charging);
/* What the charger does with the cable in. A board that cannot tell says GOING. */
typedef enum { PORT_CHARGE_NONE, PORT_CHARGE_GOING, PORT_CHARGE_FULL, PORT_CHARGE_PAUSED } port_charge_t;
port_charge_t port_charge(void);
/* Why it paused, as the chip says it: for whoever mends it. */
uint32_t port_charge_code(void);
/* True while the device runs from a cable, so it need not save the battery. */
bool port_external_power(void);
/* Sets the time of day, in seconds since 1970, and keeps it across a restart where the board can. */
void port_clock_set(int64_t seconds);
#ifdef FOIL_TABLET
/* Asks a time server now, when there is a network. port_us() of when one last answered, 0 for never. */
void port_clock_ask(void);
int64_t port_clock_came(void);
#endif
void port_brightness(int percent);
/* Screen off and the chip asleep until a key or a touch. Returns once awake. */
void port_sleep(void);
/* Asked by port_sleep again and again while the glass is dark, on the same thread. True: something is being written
   that a sleeping chip would leave half done. May restart the device, when a new version waits to be put in. */
bool foil_asleep_tick(void);
/* The next sleep also ends by itself at this moment on port_us's clock. 0 for no such moment. */
void port_wake_at(int64_t us);
/* Turns the device off. Does not return on a board that can. */
void port_power_off(void);
/* Starts it anew. Does not return on a board. */
void port_restart(void);
/* Whether the device went down by itself the last time, and how, in a few short lines. Told once. */
bool port_fell(char *out, size_t size);
void port_random(void *out, size_t size);
int64_t port_us(void);
