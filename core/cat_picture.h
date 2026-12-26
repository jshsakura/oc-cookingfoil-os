/* The one full-glass picture a cat face needs: decoded from WebP kept only while it is shown. Interface thread. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../ui/assets/moni.h"
#include "lvgl.h"

enum { CAT_SIDE = 466 };

/* Makes room for it. NULL when there is none. */
const lv_image_dsc_t *foil_cat_picture_dsc(void);
/* Lays one part of him into it. */
bool foil_cat_picture(const foil_part_t *part);
void foil_cat_picture_free(void);
