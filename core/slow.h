/* How long this very device takes: each screen and each app, its slowest pictures and the holes in its sound. Kept since
 * it was started, so that what is slow in the hand can be read off in numbers. Any thread may ask and tell. */
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char name[20];
    int drawn;          /* pictures */
    int late_ms;        /* one in a hundred takes this or longer */
    int worst_ms;
    int open_ms;        /* from the press to its first picture, the longest; 0 when it was not opened */
    int holes, hole_ms; /* how often the speaker ran dry, and for how long at the most */
} foil_slow_t;

/* The slowest first. How many there are. */
int foil_slow_list(foil_slow_t *out, int max);
/* The same in one line, for the hub: "name drawn late worst open holes hole;...". */
void foil_slow_words(char *out, size_t size);
void foil_slow_clear(void);

/* `name` may be a path: what counts is the file. */
void foil_slow_open(const char *name);
/* One turn of it took `us`, and drew a picture or not. */
void foil_slow_frame(const char *name, int us, bool drew);
/* `frames` of sound go to the speaker now; 0: it begins anew. And they are there. */
void foil_slow_sound(int frames);
/* Sound that is of no app begins: the radio's. */
void foil_slow_voice(const char *name);
void foil_slow_sounded(void);
/* The speaker was fed, but with silence: what comes from the net ran out for so long. Counts as a hole of whoever plays. */
void foil_slow_ran_out(int ms);
/* Prints them, and forgets them after that when it is asked to. */
void foil_slow_say(bool anew);
