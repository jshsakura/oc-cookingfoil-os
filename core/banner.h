/* The pictures of the tablet's banner, unpacked when they are first asked for and kept. Interface thread. */
#pragma once

#include "../ui/assets/banner.h"
#include "lvgl.h"

/* Moni and his parts in their colours, words as their ink alone. NULL when there is no room. */
const lv_image_dsc_t *foil_banner(int part);
/* One of his own parts as it is when he stands `side` high instead of BANNER_SIDE: made once, where LVGL would scale it
 * again for every picture. *x and *y are where it goes from his corner. NULL: there is no room. */
enum { BANNER_SIDE = 460 };
const lv_image_dsc_t *foil_banner_at(int part, int side, int *x, int *y);
