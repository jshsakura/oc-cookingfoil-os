/* The music player among the apps. Only the tablet has it; its pages are in rust/tablet/src/music.rs. */
#ifdef FOIL_TABLET

#include "ui_kit.h"

const ui_app_t ui_app_music = {.image = &foil_icon_sound, .name = "Music", .screen = ui_tab_music, .key = ui_tab_music_key,
    .tick = ui_tab_music_tick, .back = ui_tab_music_back};

#endif
