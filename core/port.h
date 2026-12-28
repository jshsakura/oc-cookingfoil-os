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

/* Updating the system itself. The size of the running one, 0 on a port that cannot. */
uint32_t port_update_size(void);
/* A copy of the running system, read back once written; `sum` is its SHA-256. */
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent));
/* Restarts into the updater. Returns only when that failed. */
bool port_update_go(void);
/* The running system works: the boot loader stops being ready to go back. */
void port_update_good(void);

/* A file that ships inside the firmware. */
const uint8_t *port_asset(const char *name, size_t *size);

/* Fingers on the glass right now, in screen pixels. Safe from any thread. */
int port_touch(port_point_t *points, int max);
/* How the touch chip's answer is corrected: x * trim[0] / 1000 + trim[1], y * trim[2] / 1000 + trim[3]. */
void port_touch_trim(const int trim[4]);

/* The picture of a running game goes straight to the panel, past the interface.
   `zoom` is in twentieths, FOIL_ZOOM being 1x, so that pictures 144, 160 and 240 lines high
   can all be shown equally high. */
enum { FOIL_ZOOM = 20 };
void port_game_window(int x, int y, int src_w, int src_h, int zoom);
void port_game_present(const uint16_t *fb);

/* 32 kHz stereo. The write waits while the speaker is still busy, which paces the game. */
bool port_audio_open(void);
void port_audio_write(const int16_t *stereo, int frames);
void port_audio_close(void);

/* The microphone, 16 kHz mono. Never while the speaker is open. The read waits for what it was
   asked for; anything less means the microphone is gone. */
bool port_mic_open(void);
int port_mic_read(int16_t *mono, int frames);
void port_mic_close(void);

/* How full the battery is in percent, -1 when the board cannot tell. `charging` means the same on every device:
   the cable is in. Whether the charger is resting just then does not matter; every mark for it hangs on this. */
int port_battery(bool *charging);
/* True while the device runs from a cable, so it need not save the battery. */
bool port_external_power(void);
/* Sets the time of day, in seconds since 1970, and keeps it across a restart where the board can. */
void port_clock_set(int64_t seconds);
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
/* Whether the device went down by itself the last time, and how, in a few short lines. Told once. */
bool port_fell(char *out, size_t size);
void port_random(void *out, size_t size);
int64_t port_us(void);
