/* The radio among the apps: on the tablet the page of rust/tablet/src/radio.rs, on the round one the glass is its dial
 * (ui_app_dial.c). */
#include "ui_kit.h"

#ifdef FOIL_TABLET
static void screen(void) { ui_wide() ? ui_tab_radio() : ui_dial_screen(); }
static void key(int n) { ui_wide() ? ui_tab_radio_key(n) : ui_dial_key(n); }
static void tick(bool showing) { ui_wide() ? ui_tab_radio_tick(showing) : ui_dial_tick(showing); }
#else
static void screen(void) { ui_dial_screen(); }
static void key(int n) { ui_dial_key(n); }
static void tick(bool showing) { ui_dial_tick(showing); }
#endif
static void turn(int by) { ui_dial_turn(by); }

const ui_app_t ui_app_radio = {.image = &foil_icon_radio, .name = "Radio", .screen = screen, .key = key, .tick = tick, .turn = turn};
