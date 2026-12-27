/* The letters of the rest of the world, for a title in any language: Chinese and Japanese whole,
 * Cyrillic, Greek, Vietnamese and signs. rust/inkpress/src/outline.rs draws them at any size. */
#pragma once

#include "lvgl.h"

/* Makes `font` one that has them, `size` dots high. */
void foil_world_font(lv_font_t *font, int size);
