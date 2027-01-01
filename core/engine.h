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
    FOIL_PAD_L = 1 << 8,
    FOIL_PAD_R = 1 << 9,
    FOIL_PAD_X = 1 << 10,
    FOIL_PAD_Y = 1 << 11,
};

typedef struct {
    uint32_t pad;
    /* A finger on the picture, in game pixels. x < 0 when there is none. */
    int16_t x, y;
} foil_input_t;

typedef struct {
    const char *id;
    const char *label;       /* English name shown under a title; ui_word() gives the Korean */
    const char *extensions;  /* space separated, lower case, no dots */
    int width, height;
    int frame_us;
    bool uses_touch;         /* the picture itself can be touched */
    uint16_t keys;           /* the FOIL_PAD_* it reads beside the cross, A and B */

    /* Only for one that takes whatever glass there is: before open(), and again when that turns.
       width and height are then this. NULL: they never change. */
    void (*fit)(int width, int height);

    /* `save` is a path without extension; the engine adds its own. */
    bool (*open)(const char *path, const char *save);
    /* Runs one frame. `fb` may be NULL to skip drawing. Returns stereo frames in `audio`,
       or -1 when the game stopped with an error. */
    int (*frame)(const foil_input_t *in, uint16_t *fb, int16_t *audio);
    /* For one whose sound does not come out of its frames: writes the next `frames` of it at any time, also from another
       thread while frame() runs, but not while open() or close() do. Then frame() is called without `audio` and returns 0. */
    void (*mix)(int16_t *stereo, int frames);
    /* Whether the last frame() drew anything new. NULL: always. */
    bool (*changed)(void);
    /* Writes battery saves, and the exact spot when `spot` is set. */
    bool (*store)(bool spot);
    /* Goes back to the stored spot. False when there is none. */
    bool (*resume)(void);
    /* Puts what store() wrote since open() back to what it was, just before a close() that is to keep nothing.
       NULL: nothing of it is put back but the spot. */
    void (*forget)(void);
    void (*close)(void);
} foil_engine_t;

/* Whether it reads files that end so. */
bool foil_engine_reads(const foil_engine_t *engine, const char *path);
/* NULL when no engine reads this kind of file. */
const foil_engine_t *foil_engine_for(const char *path);

/* The same for the file itself: some kinds hold programs for one glass and for another. */
const foil_engine_t *foil_engine_of(const char *path);

/* Why the last open() or frame() failed, in words a person can read. */
const char *foil_engine_error(void);
void foil_engine_fail(const char *format, ...);

/* Reads a whole file into large memory. Free with foil_big_free(). */
uint8_t *foil_read_file(const char *path, size_t max, size_t *size);
/* Writes beside the target and renames, so a cut in power keeps the old file. */
bool foil_write_file(const char *path, const void *data, size_t size);
/* The same by a thread of its own: flash can take a second, and nothing on the glass should wait for it. They come to lie
   there in the order they were asked for. From one thread only. */
void foil_write_apart(const char *path, const void *data, size_t size);
bool foil_replace_file(const char *temp, const char *path);
/* For the exact spot, which takes seconds: a write in pieces that fails as soon as
 * foil_spot_give_up is set. The spot stored before stays, and a later pause stores anew. */
bool foil_spot_write(const void *data, size_t size, FILE *file);
extern _Atomic bool foil_spot_give_up;

/* PSRAM on the device, the ordinary heap elsewhere. */
void *foil_big_alloc(size_t size);
void *foil_big_realloc(void *p, size_t size);
void foil_big_free(void *p);
/* How much of it is free; plenty where nobody counts. */
size_t foil_big_left(void);

/* The colours a Game Boy game without any of its own is shown in; from any screen, also while one waits. */
enum { FOIL_GB_PALETTES = 8 };
void foil_gb_palette(int which);
/* True when the game that is open takes them. */
bool foil_gb_tinted(void);

void *foil_wasm_malloc(unsigned size);
void *foil_wasm_realloc(void *p, unsigned size);
void foil_wasm_free(void *p);

/* Where the picture that frame() just drew may differ from the one before: for each row the first place and the
 * one after the last, nothing when that is not more. NULL: anywhere. Whoever sends the picture out need not look
 * at the rest. Of the game's thread alone. */
#if defined ESP_PLATFORM && !defined FOIL_TABLET
#define FOIL_ROWS_MAX 480
#else
#define FOIL_ROWS_MAX 1024
#endif
typedef struct { uint16_t from[FOIL_ROWS_MAX], to[FOIL_ROWS_MAX]; } foil_rows_t;
extern const foil_rows_t *foil_engine_rows;

extern const foil_engine_t foil_engine_gb;
extern const foil_engine_t foil_engine_w4;
extern const foil_engine_t foil_engine_nes;
extern const foil_engine_t foil_engine_app;
/* Only where there is room for them (FOIL_CORES): the tablet and the PC build. */
extern const foil_engine_t foil_engine_gba;
/* And these only where their own checkout is: see ports/cores.cmake. */
#if __has_include("../third_party/private/engine_snes.c")
#define FOIL_SNES 1
extern const foil_engine_t foil_engine_snes;
#endif
#if __has_include("../third_party/private/engine_sms.c")
#define FOIL_SMS 1
extern const foil_engine_t foil_engine_sms;
extern const foil_engine_t foil_engine_gg;
#endif
extern const foil_engine_t foil_engine_pce;
extern const foil_engine_t foil_engine_lynx;
