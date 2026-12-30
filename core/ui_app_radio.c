/* The radio among the apps: on the tablet the page of rust/tablet/src/radio.rs, on the round one the glass is its dial
 * (ui_app_dial.c). */
#include "ui_kit.h"

#ifdef FOIL_TABLET
static void own_screen(void) { ui_wide() ? ui_tab_radio() : ui_dial_screen(); }
static void own_key(int n) { ui_wide() ? ui_tab_radio_key(n) : ui_dial_key(n); }
static void own_tick(bool showing) { ui_wide() ? ui_tab_radio_tick(showing) : ui_dial_tick(showing); }
#else
static void own_screen(void) { ui_dial_screen(); }
static void own_key(int n) { ui_dial_key(n); }
static void own_tick(bool showing) { ui_dial_tick(showing); }
#endif
/* The stations of the whole world are a page in front of it (ui_app_radio_find.c). */
static void screen(void) { ui_radio_find_open() ? ui_radio_find_screen() : own_screen(); }
static void key(int n) { n == UI_RADIO_FIND ? ui_radio_find_show() : ui_radio_find_open() ? ui_radio_find_key(n) : own_key(n); }
static void tick(bool showing)
{
    own_tick(showing && !ui_radio_find_open());
    ui_radio_find_tick(showing);
}
static bool back(void) { return ui_radio_find_back(); }
/* There the rim rolls the list. */
static void turn(int by) { ui_radio_find_open() ? ui_radio_find_turn(by) : ui_dial_turn(by); }

const ui_app_t ui_app_radio = {.image = &foil_icon_radio, .name = "Radio", .screen = screen, .key = key, .tick = tick, .back = back, .turn = turn};
