/* The threads of sound. */
#pragma once

#include <stdbool.h>

/* How far before the others. The interface is 4 and the touch chip 6, a game is 18; what comes from the net and what
 * unpacks pictures is below the interface. The speaker holds 30 ms: whoever fills it goes before all but a game, and
 * does next to nothing each time. What unpacks for it goes before the interface. */
/* What speaks for an app goes before its pictures: they run at the same time. */
enum { SOUND_LOOKS = 3, SOUND_BRINGS = 5, SOUND_UNPACKS = 7, GAME_SENDS = 11, SOUND_SPEAKS = 12, SOUND_MIXES = 19 };
bool music_thread(void *(*run)(void *), int prio);
/* With a stack of this many bytes. */
bool music_thread_of(void *(*run)(void *), int prio, int stack);
/* With a stack in the near memory where that is what makes it quick, on the round board: let it end when its work does. */
bool music_thread_quick(void *(*run)(void *), int prio, int stack);
