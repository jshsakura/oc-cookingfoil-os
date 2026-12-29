/*
 * A battery that is known only by the voltage on its line. With none on it the charger holds that line near full and
 * lets it swing, so there is one only where the line is lower than a charger leaves it, or lies still.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "port.h"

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

/* The AXP2101 tells by itself. What it says in one look at its two status registers. */
port_charge_t foil_axp_charge(uint8_t status1, uint8_t status2);
typedef struct {
    port_charge_t is;
    int streak; /* looks in a row that say something else */
} foil_charge_t;
/* The cable counts at once. Between going and paused it takes several looks to agree, as a charger that has just
   been plugged in needs a moment and a weak one wavers. */
void foil_charge_saw(foil_charge_t *charge, port_charge_t seen);
