/*
 * What a console's core is to CookingFoil OS, whoever wrote it and in whatever language (docs/PLUGINS.md).
 *
 * A core is the machine alone. It opens no file, asks for no memory, starts no thread and knows no clock:
 * the system reads the game, hands over zeroed memory, writes the saves and keeps the pace. So the same core
 * is built into the firmware, runs in a test on a PC, or comes from the store as a file.
 *
 * It keeps nothing in variables of its own (no writable statics): everything lies in the memory it was given.
 * All calls come from one thread, with 16 KB of stack to spare. This header needs nothing but the compiler's.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Another number is another contract, and such a core is not started. */
#define FOIL_CORE_ABI 1

/* The bits of `keys`. Each core maps them to its own machine. */
enum {
    FOIL_KEY_UP = 1 << 0, FOIL_KEY_DOWN = 1 << 1, FOIL_KEY_LEFT = 1 << 2, FOIL_KEY_RIGHT = 1 << 3,
    FOIL_KEY_A = 1 << 4, FOIL_KEY_B = 1 << 5, FOIL_KEY_START = 1 << 6, FOIL_KEY_SELECT = 1 << 7,
    FOIL_KEY_L = 1 << 8, FOIL_KEY_R = 1 << 9, FOIL_KEY_X = 1 << 10, FOIL_KEY_Y = 1 << 11,
};

/* The game wanted whole in memory: foil_core_run_t.rom. Without it the core reads by pieces, with read(). */
#define FOIL_CORE_WHOLE 1u

/* One game that runs. The system fills it in before start(), and it stays the same until stop(). */
typedef struct foil_core_run foil_core_run_t;
struct foil_core_run {
    uint32_t size;          /* of this struct: a later system may add to its end */
    uint32_t rom_size;
    const uint8_t *rom;     /* NULL without FOIL_CORE_WHOLE */
    const char *extension;  /* of the file, lower case: "gbc" */
    void *quick, *big;      /* foil_core_t.quick and .big bytes of zeros, on 16 */
    void *system;           /* not the core's */
    /* Bytes read; fewer at the end of the game or when the card failed. */
    uint32_t (*read)(const foil_core_run_t *run, uint32_t at, void *out, uint32_t bytes);
    /* Why start() or frame() failed: one English sentence for a person. */
    void (*fail)(const foil_core_run_t *run, const char *words);
};

typedef struct {
    uint32_t abi, size;       /* FOIL_CORE_ABI and sizeof(foil_core_t) */
    const char *id;           /* "gb": at most 7 of a-z 0-9. Saves carry it, so it never changes */
    const char *label;        /* "Game Boy" */
    const char *extensions;   /* "gb gbc": space between, lower case, no dots */
    uint16_t width, height;   /* the largest picture, up to 466 x 466 */
    uint16_t keys;            /* what it reads beside the cross, A and B */
    uint16_t flags;           /* FOIL_CORE_* */
    uint32_t frame_us;        /* how long one frame() is in the machine's time */
    uint32_t rom_most;        /* the largest game */
    uint32_t quick;           /* bytes wanted in the chip's own memory, which is short: registers, work RAM. It may come from the large one all the same */
    uint32_t big;             /* bytes wanted in the large, slower memory */
    uint32_t spot;            /* goes up when what save() writes changes: older spots are then not loaded */

    bool (*start)(foil_core_run_t *run);
    /* One frame. `picture` is width x height of RGB565 in the chip's byte order, or NULL: then nothing is drawn, but
       the machine goes on all the same. What was drawn before is still in it. `is_new` is set when it changed.
       `sound` takes up to 1200 pairs of 16 bit at 32000 Hz. Returns how many, or -1 when the game cannot go on. */
    int32_t (*frame)(foil_core_run_t *run, uint32_t keys, uint16_t *picture, int16_t *sound, bool *is_new);
    /* The memory a cartridge keeps with its battery, inside quick or big. The system fills it after start() and
       writes it to disk when it has changed. *bytes = 0: it has none. */
    void *(*battery)(foil_core_run_t *run, uint32_t *bytes);
    /* The exact spot, without pointers in it. save(NULL) only tells the size, which is the same until stop(). */
    uint32_t (*save)(foil_core_run_t *run, void *out);
    /* False leaves the machine as it was. */
    bool (*load)(foil_core_run_t *run, const void *data, uint32_t bytes);
    /* Before the memory is taken back. May be NULL. */
    void (*stop)(foil_core_run_t *run);
} foil_core_t;

/* The same numbers stand in rust/foilcore/src/abi.rs: the two cannot drift apart unseen. */
#ifdef __cplusplus
#define FOIL_CORE_IS static_assert
#else
#define FOIL_CORE_IS _Static_assert
#endif
FOIL_CORE_IS(sizeof(foil_core_t) == (sizeof(void *) == 8 ? 112 : 72), "foil_core_t has another shape");
FOIL_CORE_IS(sizeof(foil_core_run_t) == (sizeof(void *) == 8 ? 64 : 36), "foil_core_run_t has another shape");
FOIL_CORE_IS(offsetof(foil_core_t, start) == (sizeof(void *) == 8 ? 64 : 48), "foil_core_t has another shape");
#undef FOIL_CORE_IS
