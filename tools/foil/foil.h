/*
 * What a .foil program can ask of CookingFoil OS (docs/FOIL.md).
 *
 * A game has a round picture of 466x466. A program whose app.json takes "rect" has all of a glass with
 * corners, and one that has a "compact" view also draws cards for the home: foil_slot_info() says what
 * it draws on. Colours are RGB565 (RGB() makes one). A program exports
 *   update()  30 times a second: read the finger, move things on, make sounds
 *   draw()    after it when there is time to show a picture; drawing works only in here
 * and may export start() (once, at the beginning), leave() (last chance to keep()) and
 * resized() (its place has another size now; everything is to be drawn again).
 * What was drawn stays until it is drawn over.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define FOIL_C extern "C"
#else
#define FOIL_C extern
#endif
#define FOIL_IN(name) FOIL_C __attribute__((import_module("foil"), import_name(#name)))
#define FOIL_OUT(name) FOIL_C __attribute__((export_name(#name))) void name(void)

#define SIDE 466
#define RGB(r, g, b) ((((r) &0xf8) << 8) | (((g) &0xfc) << 3) | ((b) >> 3))

/* Drawing lands only in this box until the next draw(). */
FOIL_IN(clip) void foil_clip(int x, int y, int w, int h);
/* A filled box with round corners; radius w / 2 makes a disc. alpha 0..255. */
FOIL_IN(box) void foil_box(int x, int y, int w, int h, int radius, int color, int alpha);
FOIL_IN(frame) void foil_frame(int x, int y, int w, int h, int radius, int thick, int color);
FOIL_IN(triangle) void foil_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color);
FOIL_IN(line) void foil_line(int x0, int y0, int x1, int y1, int thick, int color);

/* Sheets of pictures. A handle, or 0. An open one is unpacked in memory: close what is not shown. */
FOIL_IN(picture_open) int foil_picture_open(const char *name);
FOIL_IN(picture_close) void foil_picture_close(int picture);
FOIL_IN(picture_frames) int foil_picture_frames(int picture);
FOIL_IN(picture_size) int foil_picture_size(int picture); /* height << 16 | width */
/* scale is whole; tint is a colour for all of it, or -1. */
FOIL_IN(picture) void foil_picture(int picture, int frame, int x, int y, int scale, int flip, int tint);

FOIL_IN(letters_open) int foil_letters_open(const char *name);
FOIL_IN(letters_height) int foil_letters_height(int letters);
FOIL_IN(letters_width) int foil_letters_width(int letters, const char *text, int scale);
FOIL_IN(text) void foil_text(int letters, const char *text, int x, int y, int scale, int color);

/* Any other piece of the file. data() copies all of it or nothing. */
FOIL_IN(data_size) int foil_data_size(const char *name);
FOIL_IN(data) int foil_data(const char *name, void *to, uint32_t max);

enum { TONE_SQUARE, TONE_SOFT, TONE_NOISE };
enum { SOUND_VOICE, SOUND_MUSIC };
FOIL_IN(tone) void foil_tone(int hertz, int ms, int volume, int shape);
/* A recording from the file. One voice and one piece of music play together. */
FOIL_IN(sound) int foil_sound(int which, const char *name, int volume, int again);
FOIL_IN(sound_stop) void foil_sound_stop(int which);
FOIL_IN(sound_on) int foil_sound_on(int which);

/* y << 16 | x of the finger, or -1. */
FOIL_IN(touch) int foil_touch(void);
/* Keys of a controller, if there is one: 1 up, 2 down, 4 left, 8 right, 16 A, 32 B. */
FOIL_IN(pad) int foil_pad(void);

/* The clock on the wall in seconds since 1970: now % 86400 is the time of day here. */
FOIL_IN(now) int64_t foil_now(void);
/* Milliseconds of play. Stands still while the game is paused. */
FOIL_IN(ms) int foil_ms(void);
FOIL_IN(random) int foil_random(void);

/* Up to 64 KB that are there again next time. */
FOIL_IN(keep) int foil_keep(const void *data, uint32_t size);
FOIL_IN(kept) int foil_kept(void *to, uint32_t max);
FOIL_IN(note) void foil_note(const char *text);

/* ---- since "api": 2 in foil.json */

enum { FOIL_SHAPE_ROUND = 0, FOIL_SHAPE_RECT = 1 };
enum { FOIL_VIEW_COMPACT = 0, FOIL_VIEW_FULL = 1 };
typedef struct {
    int32_t width, height; /* wider than high: the glass lies */
    int32_t shape, view;
    int32_t safe_left, safe_top, safe_right, safe_bottom; /* RECT: a rim to keep free of what matters */
    int32_t safe_radius; /* ROUND: from the middle, this far is always seen; else 0 */
} foil_slot_t;
/* foil_slot_info(&slot, sizeof slot). Returns the bytes written. */
FOIL_IN(slot_info) int foil_slot_info(void *out, uint32_t size);

/* A card is drawn once and the program is closed again: this says that it is ready. Ten seconds are
 * the most. Without it the card stands as it was drawn last. */
FOIL_IN(done) void foil_done(void);
/* When the card should be drawn again, in seconds; else after "refresh_sec". At least 30. */
FOIL_IN(request_refresh) void foil_request_refresh(int after_sec);

/* What the owner answered to "config_schema" of foil.json. Returns the length, or -1: no answer, or
 * a token. The rows of a list: "targets.#" is how many, "targets.0.name" one field of the first. */
FOIL_IN(config_get) int foil_config_get(const char *key, char *out, uint32_t max);
/* 1 when there is a token of this name. The token itself is never told. */
FOIL_IN(config_has_auth) int foil_config_has_auth(const char *key);

/* A request goes on by itself; two at a time. It may go to an address the owner answered ("net.local"
 * in "permissions"), or over https to one of "allowed_hosts". `auth` names a token to send along, which
 * works only for the address it is bound to. `lines` are "Name: value", one per \n. No text is NULL:
 * nothing is "". Returns a handle, 0 when there is no room now, or FOIL_HTTP_DENIED. */
enum { FOIL_HTTP_PENDING = 0, FOIL_HTTP_DONE = 1, FOIL_HTTP_ERROR = -1, FOIL_HTTP_DENIED = -2, FOIL_HTTP_MORE = 2 };
typedef struct {
    int32_t state, status;         /* status is 200 and so on, once it is done */
    int32_t copied_len, total_len; /* total_len counts bytes that have arrived */
} foil_http_res_t;
FOIL_IN(http_start) int foil_http_start(const char *method, const char *url, const char *auth, const char *lines, const void *body, uint32_t size);
/* Same arguments. The reply is handed over one window at a time, then the window is reused, so a long
 * body still arrives whole. Poll returns FOIL_HTTP_MORE with each piece, then FOIL_HTTP_DONE. */
FOIL_IN(http_open) int foil_http_open(const char *method, const char *url, const char *auth, const char *lines, const void *body, uint32_t size);
/* foil_http_poll(handle, &res, sizeof res, body, sizeof body). Returns the state. */
FOIL_IN(http_poll) int foil_http_poll(int handle, void *res, uint32_t res_size, void *body, uint32_t max);
FOIL_IN(http_close) void foil_http_close(int handle);
/* ---- since "api": 3 in foil.json */

/* A radio station, with "net.stream" in "permissions": MP3 or AAC-LC as it is, or HLS with either in it. It may be an
 * address the owner answered, one that stands in a list which foil_http_start() brought from there, or over https one of
 * "allowed_hosts". The system connects, unpacks and plays it with the rest of the sound; one at a time, a new one ends
 * the other. Returns 0 when it is under way, else FOIL_STREAM_DENIED, or FOIL_STREAM_ERROR when there is no room or
 * no network. It ends with the program, and when the program is paused: then the state is FOIL_STREAM_OFF. */
enum { FOIL_STREAM_OFF = 0, FOIL_STREAM_WAITS = 1, FOIL_STREAM_PLAYS = 2, FOIL_STREAM_ERROR = -1, FOIL_STREAM_DENIED = -2 };
FOIL_IN(stream_start) int foil_stream_start(const char *url);
FOIL_IN(stream_stop) void foil_stream_stop(void);
/* WAITS while it connects and whenever too little has come; ERROR after several attempts, or for what cannot be played. */
FOIL_IN(stream_state) int foil_stream_state(void);

/* ---- since 4, which a program asks for with foil_data_size("#api") >= 4: an older system answers 0 there. Without
 * "api": 4 in foil.json it is then still played by that one, as long as it does not call this. */

/* Unpacks a sheet of pictures behind the scenes: foil_picture_open() holds everything up for a moment, up to a third of
 * a second for a large one. 1: it is there, and the next foil_picture_open() of it takes no time. 0: not yet, ask again at
 * the next update(). One at a time; the one before that was not opened is given up. */
FOIL_IN(picture_ahead) int foil_picture_ahead(const char *name);

/* ---- since 5, asked for in the same way */

/* A part of a ring from r0 to r1 round x, y, all in 16ths of a dot, r0 = 0 being a slice; from `from` clockwise to `to` in
 * 64ths of a degree from the top. In one go, where triangles take many. */
FOIL_IN(arc) void foil_arc(int x, int y, int r0, int r1, int from, int to, int color);

/* Wakes a computer: "AA:BB:CC:DD:EE:FF". Needs "net.wol". */
FOIL_IN(wol) int foil_wol(const char *mac);
