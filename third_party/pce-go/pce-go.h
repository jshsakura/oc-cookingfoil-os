#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

#define LOG_PRINTF(level, x...) ((void)0)

#define MESSAGE_ERROR(x...) LOG_PRINTF(1, "!! " x)
#define MESSAGE_WARN(x...)  LOG_PRINTF(2, " ! " x)
#define MESSAGE_INFO(x...)  LOG_PRINTF(3, " * " x)
#define MESSAGE_TRACE(tag, x...) LOG_PRINTF(4, " & (" tag ") " x)
#if ENABLE_DEBUG
#define MESSAGE_DEBUG(x...) LOG_PRINTF(4, " > " x)
#else
#define MESSAGE_DEBUG(x...) {}
#endif

#if ENABLE_SPR_TRACING
#define TRACE_SPR(x...) MESSAGE_TRACE("SPR", x)
#else
#define TRACE_SPR(x...) {}
#endif

#if ENABLE_GFX_TRACING
#define TRACE_GFX(x...) MESSAGE_TRACE("GFX", x)
#else
#define TRACE_GFX(x...) {}
#endif

#if ENABLE_IO_TRACING
#define TRACE_IO(x...) MESSAGE_TRACE("IO", x)
#else
#define TRACE_IO(x...) {}
#endif

#if ENABLE_CPU_TRACING
#define TRACE_CPU(x...) MESSAGE_TRACE("CPU", x)
#else
#define TRACE_CPU(x...) {}
#endif

#undef MIN
#define MIN(a,b) ({__typeof__(a) _a = (a); __typeof__(b) _b = (b);_a < _b ? _a : _b; })
#undef MAX
#define MAX(a,b) ({__typeof__(a) _a = (a); __typeof__(b) _b = (b);_a > _b ? _a : _b; })

#define JOY_A       0x01
#define JOY_B       0x02
#define JOY_SELECT  0x04
#define JOY_RUN     0x08
#define JOY_UP      0x10
#define JOY_RIGHT   0x20
#define JOY_DOWN    0x40
#define JOY_LEFT    0x80

// The widest and highest picture that is drawn.
#define PCE_MAX_WIDTH  (512)
#define PCE_MAX_HEIGHT (243)
// The line in memory: 32 more bytes than the picture, for what hangs over an edge of it. The first line
// begins 16 bytes into the buffer, and as many are kept free behind the last.
#define XBUF_WIDTH  (PCE_MAX_WIDTH + 32)
#define XBUF_SIZE   (XBUF_WIDTH * (PCE_MAX_HEIGHT + 1) + 32)

void ResetPCE(bool);
void ShutdownPCE(void);
int InitPCE(int samplerate, bool stereo);
/* Takes ownership of `data`, which has room for LoadCardRoom(size) bytes. */
int LoadCard(uint8_t *data, size_t size);
size_t LoadCardRoom(size_t size);
uint32_t PalettePCE(int index);
/* The whole machine as one piece of memory. */
size_t StateSizePCE(void);
void SaveStatePCE(void *data);
bool LoadStatePCE(const void *data, size_t size);

/* From the player. */
extern uint8_t *osd_gfx_framebuffer(int width, int height); /* NULL: this picture is not wanted */
extern void osd_line(int scanline);                         /* after each of the 263 lines */
extern void *osd_alloc(size_t size);                        /* zeroed */
extern void osd_free(void *data);
