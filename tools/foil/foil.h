/*
 * What a .foil program can ask of CookingFoil OS (docs/FOIL.md).
 *
 * The glass is 466x466 and round. Colours are RGB565 (RGB() makes one). A program exports
 *   update()  30 times a second: read the finger, move things on, make sounds
 *   draw()    after it when there is time to show a picture; drawing works only in here
 * and may export start() (once, at the beginning) and leave() (last chance to keep()).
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
