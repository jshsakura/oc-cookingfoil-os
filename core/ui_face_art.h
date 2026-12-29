/* The lock screens that are drawn: instruments and toys that move while somebody looks. Interface thread. */
#pragma once

#include "ui_kit.h"

enum { ART_ORBS, ART_CORE, ART_CELLS, ART_SONAR, ART_GLOW, ART_STONE, ART_CAPSULE, ART_PLANE, ART_COMPASS, ART_SCOPE, ART_MAP, ART_TAPE, ART_RECORD, ART_MEDAL, ART_SKY, ART_COUNT };

/* Lays the picture on `on`. Still: it is drawn when the minute changes and not between. NULL without the memory for it. */
lv_obj_t *ui_art_begin(lv_obj_t *on, int kind, bool still);
void ui_art_minute(void);
