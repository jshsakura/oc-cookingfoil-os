/* The threads of sound. */
#pragma once

#include <stdbool.h>

/* How far before the others. The interface is 4 and the touch chip 6, a game is 18; what comes from the net and what
 * unpacks pictures is below the interface. The speaker holds 30 ms: whoever fills it goes before all but a game, and
 * does next to nothing each time. What unpacks for it goes before the interface. */
enum { SOUND_LOOKS = 3, SOUND_BRINGS = 5, SOUND_UNPACKS = 7, SOUND_SPEAKS = 12 };
bool music_thread(void *(*run)(void *), int prio);
