/* What solo.c (the server) and solo_play.c (the sound) share. */
#pragma once

#include <stdio.h>

#include "port_net.h"
#include "solo.h"

typedef struct {
    char base[160], token[96];
} solo_who_t;

/* Copies who the server is; false when there is none. Safe from any thread. */
bool solo_who(solo_who_t *out);
/* A thread of ours, with room for an encrypted connection. */
bool solo_thread(void *(*run)(void *));
/* A path with the id made safe to stand in an address. */
void solo_path(char *out, size_t size, const char *before, const char *id, const char *after);
/* One request. The status, 0 when there was no whole answer; `whole` tells the two apart. */
typedef struct {
    const char *method, *path, *body;
    const char *more; /* one more header, or NULL */
    bool (*sink)(void *ctx, const uint8_t *data, size_t size);
    bool (*stop)(void *ctx);
    void *ctx;
    port_http_response_t *answer;
} solo_ask_t;
int solo_ask(const solo_who_t *who, const solo_ask_t *ask, bool *whole);
/* The pages are out of date. */
void solo_news(void);
/* True while a song plays and little of what comes next is here. */
bool solo_is_hungry(void);
/* The song in the player, "" when there is none. */
void solo_playing(char id[72]);
/* Takes the songs out of the player: their server is gone. */
void solo_empty(void);
/* A kind of file that only the server can unpack, told by its beginning. */
bool solo_is_packed(const uint8_t *data, size_t size);

/* ---- what is kept on the device (solo_keep.c). Safe from any thread. */
typedef enum { SOLO_SOUND, SOLO_PLAIN, SOLO_COVER } solo_kind_t; /* PLAIN: unpacked by the server, one side, 22050 Hz */
/* Looks at what there is of this server. Slow. */
void solo_keep_open(const char *server);
bool solo_kept(solo_kind_t kind, const char *id);
/* Free with foil_big_free(). NULL when there is none. */
char *solo_list_read(size_t *size);
void solo_list_write(const char *text, size_t size);
uint16_t *solo_cover_read(const char *id);
void solo_cover_write(const char *id, const uint16_t *pixels);
/* One at a time, for the player: what it has open is not removed. */
FILE *solo_sound_open(solo_kind_t kind, const char *id);
void solo_sound_close(FILE *f);
/* It could not be read, so it is fetched again. */
void solo_sound_bad(solo_kind_t kind, const char *id);
/* A song on its way to the disk. It counts only when it is there as a whole. */
typedef struct {
    FILE *file; /* NULL when nothing is being kept */
    uint64_t mark;
    size_t size;
    char path[240], half[250];
} solo_save_t;
bool solo_save_begin(solo_save_t *s, solo_kind_t kind, const char *id, char writer);
/* `at` is the place of `data` in the file; what is there already is passed over. */
void solo_save_add(solo_save_t *s, size_t at, const uint8_t *data, size_t size);
bool solo_save_end(solo_save_t *s, bool whole);

/* solo_local.c: the songs on the device itself. Their ids begin with an @. */
bool solo_is_local(const char *id);
foil_song_t *solo_local_scan(int *count);
FILE *solo_local_open(const char *id);
uint8_t *solo_local_cover(const char *id, size_t *size);
