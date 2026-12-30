/* Each game is a part of the one app. It is compiled by itself, with its own variables; what it asks of the system goes
 * through main.c, which puts the name of the part before its pictures and recordings, lets go of its pictures while
 * another one is played, holds its clock meanwhile and keeps its record beside theirs. */
#pragma once
#include "foil.h"
#define PART_JOIN_(a, b) a##_##b
#define PART_JOIN(a, b) PART_JOIN_(a, b)
#undef FOIL_OUT
#define FOIL_OUT(name) void PART_JOIN(PART, name)(void); void PART_JOIN(PART, name)(void)

int part_picture_open(const char *name);
void part_picture_close(int picture);
int part_picture_size(int picture);
void part_picture(int picture, int frame, int x, int y, int scale, int flip, int tint);
int part_letters_open(const char *name);
int part_sound(int which, const char *name, int volume, int again);
int part_ms(void);
int part_keep(const void *data, uint32_t size);
int part_kept(void *to, uint32_t max);
void part_close(void);                                        /* back to where a game is chosen */
int part_tired(void);                                         /* for the finger of a test: it was here long enough */
#define foil_picture_open part_picture_open
#define foil_picture_close part_picture_close
#define foil_picture_size part_picture_size
#define foil_picture part_picture
#define foil_letters_open part_letters_open
#define foil_sound part_sound
#define foil_ms part_ms
#define foil_keep part_keep
#define foil_kept part_kept
