/* LVGL settings for the PC build. The device sets the same choices in sdkconfig.defaults. */
#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 16
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
/* Only its decoder is called, by core/mark.c. */
#define LV_USE_LODEPNG 1
#define LV_DEF_REFR_PERIOD 16
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_FMT_TXT_LARGE 1
#define LV_USE_QRCODE 1
#define LV_USE_TINY_TTF 1
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1
#endif
