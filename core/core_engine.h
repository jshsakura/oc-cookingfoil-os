/* The cores that are plugged in, as engines. They come before the ones built in: a core for .gb takes over from it. */
#pragma once

#include "engine.h"
#include "foil_core.h"

/* NULL when none of them reads this kind of file. Any thread. */
const foil_engine_t *foil_core_engine_for(const char *path);
/* One that is not among them, as an engine: the last one asked for. NULL when it is not made for this system. */
const foil_engine_t *foil_core_engine(const foil_core_t *core);
/* Adds one, before anything is played. False when it is not made for this system. */
bool foil_core_plug(const foil_core_t *core);
