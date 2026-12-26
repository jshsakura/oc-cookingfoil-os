/*
 * Where main.c meets file transfer over USB (../mtp). In a build made without
 * -DFOIL_MTP these are empty and nothing of it is in the firmware.
 *
 *   mtp        on the serial line: the USB port becomes the file device. The serial line
 *              ends with the answer and comes back at the next start.
 */
#pragma once

#include <stdbool.h>

#ifdef FOIL_MTP
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mtp.h"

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
#ifdef FOIL_MTP_AT_BOOT
    static bool asked;
    if (!asked) foil_mtp_start();
    asked = true;
#endif
    if (foil_mtp_changed()) foil_library_scan();
}
#else
static inline bool mtp_hook_command(const char *line)
{
    (void) line;
    return false;
}
static inline void mtp_hook_tick(void) {}
#endif
