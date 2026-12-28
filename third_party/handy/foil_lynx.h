/* The Lynx core as C sees it. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { LYNX_W = 160, LYNX_H = 102, LYNX_HZ = 16000000 };
/* Stereo frames of sound a buffer of the player holds. */
#define LYNX_SOUND 8000
enum { LYNX_A = 0x01, LYNX_B = 0x02, LYNX_OPT2 = 0x04, LYNX_OPT1 = 0x08, LYNX_LEFT = 0x10, LYNX_RIGHT = 0x20, LYNX_UP = 0x40, LYNX_DOWN = 0x80, LYNX_PAUSE = 0x100 };

/* From the player. Memory comes zeroed. */
void *lynx_alloc(size_t size);
void lynx_free(void *data);
uint32_t lynx_crc32(const void *data, size_t size);

bool lynx_open(const uint8_t *data, size_t size);
void lynx_close(void);
/* Runs for about `cycles`; how many it was. `sound` holds `have` frames already, and `*made` are put behind them. */
uint32_t lynx_run(uint32_t cycles, uint32_t buttons, int16_t *sound, int have, int *made);
/* The last whole picture. True when it is a new one since it was last asked for. */
bool lynx_picture(uint16_t *out);
/* The memory of the cart, 0 bytes when it has none. */
void *lynx_memory(size_t *size);
/* way: 0 how large it is, 1 into `data`, 2 out of it */
size_t lynx_state(int way, void *data);

#ifdef __cplusplus
}
#endif
