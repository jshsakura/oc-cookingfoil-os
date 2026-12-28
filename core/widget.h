/*
 * Widgets that come as a .foil: which of the files here are any, and the picture of each card.
 *
 * A card is a picture, not a program that runs. When it is time, or its card has another size, the
 * program is opened on a thread of its own, draws once and is closed again (foil_app_card()). The
 * pictures are kept in memory alone. Nothing is made while the home is not looked at.
 *
 * Everything here is for the thread that runs LVGL.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FOIL_WIDGETS 8 /* the places a board can name; each keeps its file when the device starts anew */

/* Is there a file for this place, with a picture for a card? */
bool foil_widget_here(int n);
/* Its name in the language of the device, "" when there is none. */
const char *foil_widget_name(int n);
/* Its place among foil_games, or -1. */
int foil_widget_game(int n);
/* The card is so large from now on. */
void foil_widget_size(int n, int w, int h);
/* The card is looked at. Said all the time; the number that comes back changes with the picture. */
uint32_t foil_widget_look(int n);
/* The newest picture, when it has this size. */
bool foil_widget_picture(int n, uint16_t *px, int w, int h);
/* It could not be made the last time. */
bool foil_widget_failed(int n);
/* This file gets the whole glass now: what is being made ends, and its card begins anew afterwards. */
void foil_widget_opens(const char *file);
