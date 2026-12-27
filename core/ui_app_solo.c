/* The music player among the apps. Only the tablet has it; its pages are in rust/tablet/src/solo.rs. */
#ifdef FOIL_TABLET

#include "ui_kit.h"

const ui_app_t ui_app_solo = {.image = &foil_icon_sound, .name = "음악", .screen = ui_tab_solo, .key = ui_tab_solo_key,
    .tick = ui_tab_solo_tick, .back = ui_tab_solo_back};

#endif
