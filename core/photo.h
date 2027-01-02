/*
 * The photo frame: the JPEG pictures in the folder `photos`, beside the games and on the card, one after another.
 * A thread of its own unpacks each to the size it is shown at. For the interface's thread. Only the tablet has it.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* It is on the glass at this size. */
void foil_photo_want(int w, int h);
/* The one that is ready, w x h dots of RGB565, or NULL. It holds until the next foil_photo_tick(). */
const uint16_t *foil_photo(int w, int h);
/* How many there are, -1 while nobody has looked yet. */
int foil_photo_count(void);
void foil_photo_next(void);
/* Goes up when another one is ready, or it is known that there is none. */
int foil_photo_seen(void);
void foil_photo_tick(void);

int gallery_scan(void);
int gallery_item(int i);
const char *gallery_name(int i);
int gallery_mark(int i,bool star);
int gallery_resume(void);
int gallery_navigate(int index);
int gallery_filter(int only);
int gallery_starred(int i);
int gallery_read_percent(int i);
int gallery_depth(void);
int gallery_load(int first, int full);
int gallery_status(void);
int gallery_poll(void);
int gallery_prefetch(int index);
const uint16_t *gallery_tile(int i, int *w, int *h);
void gallery_close(void);

/* ---- the unpacking, by itself */
/* All of w x h is filled, what sticks out is cut, and a picture taken on its side stands upright. False for what is no
 * such JPEG: also one stored progressively, which this cannot read. `out` holds w * h dots. */
bool foil_photo_unpack(const uint8_t *data, size_t size, int w, int h, uint16_t *out);

int gallery_album_options(void);
int gallery_clock_set(int options);
int gallery_standby(int options);
int gallery_bookmark(int index);
int gallery_scroll(int delta);
int gallery_archive(void);
int gallery_text(int style,int current);
int gallery_next_title(void);
int gallery_frame(int mode);
int gallery_clear_cache(void);
int gallery_sync(int options);
int gallery_sync_poll(int cancel);
int gallery_progress(void);
