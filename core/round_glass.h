#pragma once
/*
 * What only a round glass asks of LVGL. Its corners are not seen, so they are neither drawn nor sent: what is to be drawn
 * anew is cut into bands no wider than the glass is there. And a list that is pushed up or down is not drawn anew for
 * every step: its picture is held for that long, goes round in there, and only the rows that came into sight are drawn.
 */
#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

/* How the board takes what goes out past LVGL. All of it on the thread that draws. */
typedef struct {
    void (*begin)(void);                 /* the panel is asked for; what LVGL sent is out */
    uint16_t *(*room)(void);             /* for FOIL_ROUND_DOTS dots, and not one that is still going out */
    void (*send)(int x, int y, int w, int h, const uint16_t *dots); /* may come back before they are out */
    void (*end)(void);                   /* all are out */
} foil_round_panel_t;
enum { FOIL_ROUND_ROWS = 24, FOIL_ROUND_DOTS = 466 * FOIL_ROUND_ROWS };

/* For a display as high as it is wide whose glass is the circle in it. */
void foil_round_glass(lv_display_t *display, const foil_round_panel_t *panel);
/* A piece LVGL has drawn, as it would be sent. True: it was taken and goes out later with the rest of the list. */
bool foil_round_take(const lv_area_t *area, const uint16_t *dots);
/* The device is held turned: lists are drawn anew each time. */
void foil_round_plain(bool plain);

/* Moves what is seen in this box down by `by` rows, up when it is less than nothing. What comes into sight is then to be
 * drawn. False when it has to be drawn whole, as the first time, when the box begins to be held. */
bool foil_round_shift(int x, int y, int w, int h, int by);
/* The list rests or is gone. */
void foil_round_let_go(void);
