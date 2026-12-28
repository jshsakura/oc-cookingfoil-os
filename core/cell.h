/*
 * A battery that is known only by the voltage on its line. With none on it the charger holds that line near full and
 * lets it swing, so there is one only where the line is lower than a charger leaves it, or lies still.
 */
#pragma once

#include <stdbool.h>

typedef struct {
    bool there;
    int mv;     /* smoothed; 0 before the first look */
    int streak; /* looks in a row that speak against `there` */
} foil_cell_t;

/* One look at the line, in millivolts: the least, the mean and the most of a short while. */
void foil_cell_saw(foil_cell_t *cell, int least, int mean, int most);
/* 0..100 for a lithium cell at rest. */
int foil_cell_percent(int mv);
/* The line stands where only a charger puts it. */
bool foil_cell_charging(const foil_cell_t *cell);
