/*
 * Posters: the square box art of a game, kept on the device as the WebP the hub sent and
 * unpacked into memory when a screen first shows it. A tenth of the room plain pixels take.
 *
 * Threads. The interface's thread calls foil_art(); the network thread calls
 * foil_art_store(). One lock covers the cache's bookkeeping and the moment a file is
 * swapped in, removed or read. The slow parts of storing (decoding, writing the
 * temporary file) run outside it, so the interface waits for a rename at most.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

#define FOIL_ART_SIDE 144
#define FOIL_ART_BYTES (FOIL_ART_SIDE * FOIL_ART_SIDE * 2)
/* Posters kept decoded in memory, and so the most one screen may show at a time. */
#define FOIL_ART_CACHE 12
/* A picture wider or taller than this is refused: decoding needs four bytes a pixel. */
#define FOIL_ART_SOURCE_MAX 512
/* And a file larger than this. */
#define FOIL_ART_FILE_MAX (64 * 1024)

/* `key` names the poster and may be any text, such as the game's file name. FAT does not
   tell capitals from small letters, so neither do keys. */

/* Makes sure of a WebP (lossy or lossless) by decoding it, and puts it on disk in place
   of what was there. Safe from any thread. False when it is no picture or the disk refused. */
bool foil_art_store(const char *key, const uint8_t *webp, size_t size);

/*
 * The poster for lv_image_set_src(), or NULL when there is none on disk.
 * Only the thread that runs LVGL may call this.
 *
 * How long the answer lasts: the pointer itself is good for ever (the FOIL_ART_CACHE
 * descriptors and their pixels are made once and never freed), but it shows this poster
 * only until FOIL_ART_CACHE other keys have been asked for after the last time this key
 * was. So a screen that asks for every poster it shows while it is being built, and shows
 * no more than FOIL_ART_CACHE of them, keeps them all for as long as it stands; a screen
 * built earlier and still alive may by then show the wrong picture, never freed memory.
 * A poster that is stored again, forgotten or trimmed keeps its old pixels on a screen
 * that already shows it; the next foil_art() reads the disk again.
 */
const lv_image_dsc_t *foil_art(const char *key);

/*
 * The same poster at another size, with its corners already rounded and see-through, so that
 * drawing it is a plain copy: stretching and clipping it anew cost most of a slide's time.
 * Made once and kept; the pointer lasts as foil_art()'s does, counted among posters of the
 * same `side`, of which foil_art_cut_room(side) are kept. NULL when there is no poster or
 * no memory. Only the thread that runs LVGL may call this.
 */
const lv_image_dsc_t *foil_art_cut(const char *key, int side, int radius);
int foil_art_cut_room(int side);
/* Up to this size they are the signs of a list, which may be long: one that is on the page never becomes another's. When
 * there is no more room foil_art_cut() says NULL. foil_art_page(): another page is about to be built. */
#define FOIL_ART_SMALL 48
void foil_art_page(void);

/* Is it in memory already, so that foil_art_cut() of this size is there at once? Any thread. */
bool foil_art_ready(const char *key, int side);
/*
 * Unpacks a poster on a thread of its own, one at a time, so that the interface goes on meanwhile. To be asked again
 * until it says so. Only the thread that runs LVGL may call this.
 */
typedef enum { FOIL_AHEAD_WAIT, FOIL_AHEAD_READY, FOIL_AHEAD_FAILED } foil_ahead_t;
foil_ahead_t foil_art_ahead(const char *key);
/* How many bytes the cut posters of one size may take; for a board with more memory. */
void foil_art_cut_budget(int bytes);

/* Is there a poster on disk? Looks at the folder and reads nothing. Safe from any thread. */
bool foil_art_has(const char *key);
void foil_art_forget(const char *key);

/*
 * Deletes the oldest posters that `owned` does not claim until the folder holds no more
 * than keep_bytes (counted in the 4 KB blocks the disk gives out). `owned` gets the key
 * the poster was stored with and may be NULL; a key too long or too odd to be a file
 * name is kept under a number, and `owned` gets that file name, which begins with "~". Safe from any thread; `owned` is
 * called on the caller's thread, with no lock held.
 */
void foil_art_trim(uint32_t keep_bytes, bool (*owned)(const char *key));

/* An `owned` for that: is the game of this poster on the device? Such a poster is never cleared away. */
bool foil_art_of_game(const char *key);

/* ---- the parts without a disk, here so a test can reach them */

#define FOIL_ART_NAME 224
/* The file name a key gets inside <data>/art, with its ".565". Never a path: no key can
   leave the folder. False for an empty key. */
bool foil_art_file_name(const char *key, char *out, size_t size);
/* The key a file name was made from. False when it was not made by foil_art_file_name()
   or holds only the key's number. */
bool foil_art_file_key(const char *name, char *out, size_t size);
/* Fits w x h pixels of R, G, B, A bytes to the square: the middle is kept when it is not
   square, see-through parts are laid on FOIL_ART_MATTE. `out` holds FOIL_ART_SIDE squared. */
void foil_art_scale(const uint8_t *rgba, int w, int h, uint16_t *out);
/* A stored poster to `side` squared: colours first, then a plane of alpha with the corners cut. */
void foil_art_cut_pixels(const uint16_t *from, int side, int radius, uint8_t *out);
/* What shows through a picture with holes, as 0xRRGGBB: a white the screen has exactly. */
#define FOIL_ART_MATTE 0xf7f7f7
