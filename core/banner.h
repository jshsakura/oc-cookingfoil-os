/* The pictures of the tablet's banner, unpacked when they are first asked for and kept. Interface thread. */
#pragma once

#include "../ui/assets/banner.h"
#include "lvgl.h"

/* Moni and his parts in their colours, words as their ink alone. NULL when there is no room. */
const lv_image_dsc_t *foil_banner(int part);
