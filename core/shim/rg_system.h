/* The little of retro-go that gnuboy and nofrendo ask for. */
#pragma once
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define RG_LOG_PRINTF 0
static inline void rg_system_log(int level, const char *context, const char *format, ...)
{
    (void) level, (void) context, (void) format;
}
static inline int rg_input_read_gamepad(void) { return 0; }
/* The usual zip CRC32: nofrendo looks a cartridge up by it to mend wrong headers. */
static inline uint32_t rg_crc32(uint32_t crc, const uint8_t *data, size_t size)
{
    crc = ~crc;
    while (size--) {
        crc ^= *data++;
        for (int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
