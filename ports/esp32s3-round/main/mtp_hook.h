/*
 * Where main.c meets file transfer over USB (../mtp). In a build made with -DFOIL_MTP=0
 * these are empty and nothing of it is in the firmware.
 *
 * The port wakes as the serial line, which flashing needs. When a computer, and not a mere
 * charger, has been on the cable for a while and has said nothing on that line, the port
 * becomes the file device; when the cable goes it is the serial line again. One command on
 * the line keeps it a serial line until the next start, so tools are never cut off.
 *
 *   mtp        on the serial line: become the file device now
 */
#pragma once

#include <stdbool.h>

#ifdef FOIL_MTP
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mtp.h"
#include "port.h"

#define MTP_AFTER_US 8000000 /* a tool that resets the board and speaks to it is well within this */
#define MTP_LOOK_US 1000000
#define MTP_OUT_LOOKS 3 /* so many looks without the cable before it counts as gone */

static volatile bool mtp_spoken;
/* From the serial task, for every line it hears. */
static inline void mtp_hook_heard(void) { mtp_spoken = true; }

static inline bool mtp_hook_command(const char *line)
{
    if (strcmp(line, "mtp") != 0) return false;
    puts("OK mtp");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(100)); /* the answer leaves before the line goes */
    foil_mtp_start();
    return true;
}

/* Once a turn of the interface thread, which is the one that may read the library. */
static inline void mtp_hook_tick(void)
{
    static int64_t looked, since;
    static int out;
    const int64_t now = esp_timer_get_time();
    if (foil_mtp_changed()) foil_ui_rescan();
    if (now - looked < MTP_LOOK_US) return;
    looked = now;
    if (foil_mtp_active()) {
        since = 0;
        out = port_external_power() ? 0 : out + 1;
        if (out >= MTP_OUT_LOOKS) foil_mtp_stop(), out = 0;
    } else if (mtp_spoken || !usb_serial_jtag_is_connected()) {
        since = 0;
    } else if (!since) {
        since = now;
    } else if (now - since >= MTP_AFTER_US) {
        since = 0;
        foil_mtp_start();
    }
}
#else
static inline void mtp_hook_heard(void) {}
static inline bool mtp_hook_command(const char *line)
{
    (void) line;
    return false;
}
static inline void mtp_hook_tick(void) {}
#endif
