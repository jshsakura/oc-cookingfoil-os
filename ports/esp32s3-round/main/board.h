/* Waveshare ESP32-S3-Touch-AMOLED-1.75C: what main.c needs beyond core/port.h. */
#pragma once

#include <stdbool.h>

void board_start(void);    /* power chip, storage, panel, touch, sound */
void board_display(void);  /* the LVGL display and pointer; call after lv_init */

typedef enum { BOARD_KEY_NONE, BOARD_KEY_HOME, BOARD_KEY_HOME_LONG, BOARD_KEY_POWER, BOARD_KEY_POWER_LONG } board_key_t;
/* The two side keys. Call often from the interface thread. */
board_key_t board_key(void);

/* Takes a screen that comes in one step further. True while it is under way: nothing else is drawn then. */
bool board_come(void);

/* A finger that is not there, for driving the device over the serial line. */
void board_fake_touch(int x, int y, bool down);
/* Microseconds the last game picture took to reach the panel. */
int board_present_us(void);
/* Milliseconds the interface took to draw: the last picture, or the slowest since asked. */
int board_render_ms(bool worst);
/* Starts keeping a copy of everything sent to the panel; the caller then asks the
 * interface to draw itself again. */
void board_shot_start(void);
/* Stops keeping the copy and prints it on the serial line: every row, or the one asked
 * for when `row` is 0 or more. Each row carries its number and a checksum. */
void board_shot_print(int row);
void board_power_note(const char *what);
void board_power_log(bool clear);
/* Every time it went down by itself (fell.c). */
void board_fell_log(void);
/* The SD card (card.c), on the board that has a slot for one. */
void board_card_start(void);
void board_card_tick(void);
void board_card_print(void);
int board_clock_chip(void);
void board_i2c_scan(void);
void board_edge_test(int gap_x, int gap_y);
void board_nap_test(int count);
void board_as_if_out(int seconds);
int board_power_raw(void);
void board_slept_print(void);
void board_clock_print(void);
