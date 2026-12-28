#pragma once

#include "moni.h"

/* The banner of the tablet's home: him, what is laid over him when he blinks and speaks, what he greets with
 * and what he has to tell, in the order of tools/pack_banner.py. */
enum { BANNER_MONI, BANNER_SHUT, BANNER_TALK, BANNER_GREET, BANNER_LINE = BANNER_GREET + 6, BANNER_PARTS = BANNER_LINE + 8 };
extern const foil_part_t foil_banner_parts[BANNER_PARTS];
