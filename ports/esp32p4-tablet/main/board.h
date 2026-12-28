/* Waveshare ESP32-P4-WIFI6-Touch-LCD-7B: what main.c needs beyond core/port.h. */
#pragma once

#include <stdbool.h>

#include "port.h"
#include <stdint.h>

void board_start(void);    /* panel, touch, sound */
/* The next step of one screen opening over another. Call from the interface's loop. True while one runs. */
bool board_reveal(void);
/* How many steps the last one took, and the longest of them in microseconds. */
void board_reveal_stat(int *steps, int *worst_us);
void board_live_stat(int *frames, int *mean_us, int *worst_us);
void board_display(void);  /* the LVGL display and pointer; call after lv_init */

typedef enum { BOARD_KEY_NONE, BOARD_KEY_HOME, BOARD_KEY_HOME_LONG } board_key_t;
/* The BOOT key. Call often from the interface thread. */
board_key_t board_key(void);

/* A finger that is not there, for driving the device over the serial line. */
void board_touch_print(void);
void board_fake_touch(int x, int y, bool down);
void board_fake_hand(const port_point_t *points, int count);
/* Microseconds the last game picture took to reach the panel. */
int board_present_us(void);
/* Milliseconds the interface took to draw: the last picture, or the slowest since asked. */
int board_flush_ms(void); /* how much of the last picture went into handing it to the panel */
int board_render_ms(bool worst);
/* Pictures the panel has shown since the start. */
unsigned board_refreshes(void);
/* Prints what is on the panel on the serial line: every row, or the one asked for when
 * `row` is 0 or more. Each row carries its number and a checksum. */
void board_shot_print(int row);
void board_i2c_scan(void);
/* What stands on the battery's line, in millivolts: the least, the mean and the most of a tenth of a second. */
void board_battery_mv(int *least, int *mean, int *most);

/* ---- store.c */
/* The flash chip, and the SD card when there is one and the build may write to it. */
void store_start(void);
/* The card alone, for reading and writing or, in a build without CONFIG_FOIL_SD_CARD, for reading only. */
bool store_card_mount(void);
void store_card_print(void);
/* True when games and saves are on a card. */
bool store_on_card(void);
/* Asks the card now and then whether it is still there, and takes it in again when it is
 * back. True once for every time it went away. Call from the interface thread. */
bool store_card_lost(void);

/* pad.c: says what is known of game pads. */
void pad_tell(void);
