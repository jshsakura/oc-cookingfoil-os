/* The music player among the apps: on the tablet the pages of rust/tablet/src/music.rs, on the round one a record that
 * fills the glass (ui_app_disc.c). */
#include "ui_kit.h"

#ifdef FOIL_TABLET
static void screen(void) { ui_wide() ? ui_tab_music() : ui_disc_screen(); }
static void key(int n) { ui_wide() ? ui_tab_music_key(n) : ui_disc_key(n); }
static void tick(bool showing) { ui_wide() ? ui_tab_music_tick(showing) : ui_disc_tick(showing); }
static bool back(void) { return ui_wide() ? ui_tab_music_back() : ui_disc_back(); }
#else
static void screen(void) { ui_disc_screen(); }
static void key(int n) { ui_disc_key(n); }
static void tick(bool showing) { ui_disc_tick(showing); }
static bool back(void) { return ui_disc_back(); }
#endif

const ui_app_t ui_app_music = {.image = &foil_icon_sound, .name = "Music", .screen = screen, .key = key, .tick = tick, .back = back};
