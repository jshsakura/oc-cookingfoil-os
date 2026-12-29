/* The lock screens that are drawn: instruments and toys that move while somebody looks. Interface thread. */
#pragma once

#include "ui_kit.h"

enum { ART_ORBS, ART_CORE, ART_CELLS, ART_SONAR, ART_GLOW, ART_STONE, ART_CAPSULE, ART_PLANE, ART_COMPASS, ART_SCOPE, ART_MAP, ART_TAPE, ART_RECORD, ART_MEDAL, ART_SKY, ART_COUNT };
enum { UI_FACE_ART = 8 }; /* the first of them among the lock screens */

/* Lays the picture on `on`. Still: it is drawn when the minute changes and not between. NULL without the memory for it. */
lv_obj_t *ui_art_begin(lv_obj_t *on, int kind, bool still);
void ui_art_minute(void);
/* Where the time and the date go on each, from the middle in dots of the round glass, and in what colour. */
typedef struct { int16_t size, y, day; uint32_t ink, second, quiet; } ui_art_words_t;
const ui_art_words_t *ui_art_words(int kind);
/* One picture of it, so many seconds on, into BASE x BASE dots, for whoever shows it otherwise. */
void ui_art_paint(int kind, uint16_t *dots, float seconds);
