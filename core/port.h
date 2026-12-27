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
/* The folder whose `config` holds the settings. On a board with a card that is never the card: it can be taken
   out, and what gets one onto the Wi-Fi does not belong on it. */
#if defined FOIL_TABLET && FOIL_TABLET == 2
const char *port_home_dir(void);
/* True while games are kept on a card. What is there was put there by someone, for other devices too, so it stays as it is. */
bool port_on_card(void);
#else
static inline bool port_on_card(void) { return false; }
static inline const char *port_home_dir(void) { return port_data_dir(); }
#endif
void port_storage_usage(uint64_t *total, uint64_t *free_bytes);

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

/* The next picture of the interface is drawn unseen and then opens over the one before, from (x, y) on;
   `closing` turns it round: the old one draws together there. What is left of `side` changes at once.
   Only a tablet has it, as all that follows. */
void port_reveal(int x, int y, int side, bool closing);
bool port_revealing(void);
/* The panel's own memory at our pixel (x, y), for a picture that is drawn too often to go through LVGL.
   The pixels to the right lie before it, the next row too. NULL where there is none; else it is given back
   with the rows that were drawn. */
uint16_t *port_glass_hold(int x, int y);
void port_glass_free(int y, int h);
/* Runs it on both cores at once and returns when both are done. */
void port_both(void (*work)(void *), void *ctx);

/* 32 kHz stereo. The write waits while the speaker is still busy, which paces the game. */
bool port_audio_open(void);
/* The same at another rate, for music. Only a tablet has it. */
bool port_audio_open_at(int rate);
void port_audio_write(const int16_t *stereo, int frames);
void port_audio_close(void);

/* The microphone, 16 kHz mono. Never while the speaker is open. The read waits for what it was
   asked for; anything less means the microphone is gone. */
bool port_mic_open(void);
int port_mic_read(int16_t *mono, int frames);
void port_mic_close(void);

/* -1 when the board cannot tell. */
int port_battery(bool *charging);
/* True while the device runs from a cable, so it need not save the battery. */
bool port_external_power(void);
/* Sets the time of day, in seconds since 1970, and keeps it across a restart where the board can. */
void port_clock_set(int64_t seconds);
void port_brightness(int percent);
/* Screen off and the chip asleep until a key or a touch. Returns once awake. */
void port_sleep(void);
/* The next sleep also ends by itself at this moment on port_us's clock. 0 for no such moment. */
void port_wake_at(int64_t us);
/* Turns the device off. Does not return on a board that can. */
void port_power_off(void);
void port_random(void *out, size_t size);
int64_t port_us(void);
