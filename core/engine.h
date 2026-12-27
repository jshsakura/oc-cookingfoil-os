/*
 * One interface for everything that can be played.
 *
 * An engine turns a file into frames of RGB565 (native byte order) and 32 kHz stereo
 * sound. It knows nothing about screens, buttons or chips, so the same file runs on the
 * round S3, the 7-inch P4 and the PC build.
 *
 * Only one game is open at a time, and every call must come from the same thread.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define FOIL_RATE 32000
/* The largest picture an engine makes. */
#define FOIL_MAX_W 466
#define FOIL_MAX_H 466
/* The most stereo frames one video frame may produce. */
#define FOIL_MAX_AUDIO 1200

enum {
    FOIL_PAD_UP = 1 << 0,
    FOIL_PAD_DOWN = 1 << 1,
    FOIL_PAD_LEFT = 1 << 2,
    FOIL_PAD_RIGHT = 1 << 3,
    FOIL_PAD_A = 1 << 4,
    FOIL_PAD_B = 1 << 5,
    FOIL_PAD_START = 1 << 6,
    FOIL_PAD_SELECT = 1 << 7,
};

typedef struct {
    uint32_t pad;
    /* A finger on the picture, in game pixels. x < 0 when there is none. */
    int16_t x, y;
} foil_input_t;

typedef struct {
    const char *id;
    const char *label;       /* Korean name shown under a title */
    const char *extensions;  /* space separated, lower case, no dots */
    int width, height;
    int frame_us;
    bool uses_touch;         /* the picture itself can be touched */

    /* `save` is a path without extension; the engine adds its own. */
    bool (*open)(const char *path, const char *save);
    /* Runs one frame. `fb` may be NULL to skip drawing. Returns stereo frames in `audio`,
       or -1 when the game stopped with an error. */
    int (*frame)(const foil_input_t *in, uint16_t *fb, int16_t *audio);
    /* Whether the last frame() drew anything new. NULL: always. */
    bool (*changed)(void);
    /* Writes battery saves, and the exact spot when `spot` is set. */
    bool (*store)(bool spot);
    /* Goes back to the stored spot. False when there is none. */
    bool (*resume)(void);
    void (*close)(void);
} foil_engine_t;

/* NULL when no engine reads this kind of file. */
const foil_engine_t *foil_engine_for(const char *path);

/* Why the last open() or frame() failed, in words a person can read. */
const char *foil_engine_error(void);
void foil_engine_fail(const char *format, ...);

/* Reads a whole file into large memory. Free with foil_big_free(). */
uint8_t *foil_read_file(const char *path, size_t max, size_t *size);
/* Writes beside the target and renames, so a cut in power keeps the old file. */
bool foil_write_file(const char *path, const void *data, size_t size);
bool foil_replace_file(const char *temp, const char *path);
/* For the exact spot, which takes seconds: a write in pieces that fails as soon as
 * foil_spot_give_up is set. The spot stored before stays, and a later pause stores anew. */
bool foil_spot_write(const void *data, size_t size, FILE *file);
extern _Atomic bool foil_spot_give_up;

/* PSRAM on the device, the ordinary heap elsewhere. */
void *foil_big_alloc(size_t size);
void foil_big_free(void *p);

/* The colours a Game Boy game without any of its own is shown in; from any screen, also while one waits. */
enum { FOIL_GB_PALETTES = 8 };
void foil_gb_palette(int which);
/* True when the game that is open takes them. */
bool foil_gb_tinted(void);

void *foil_wasm_malloc(unsigned size);
void *foil_wasm_realloc(void *p, unsigned size);
void foil_wasm_free(void *p);

extern const foil_engine_t foil_engine_gb;
extern const foil_engine_t foil_engine_w4;
extern const foil_engine_t foil_engine_nes;
extern const foil_engine_t foil_engine_app;
