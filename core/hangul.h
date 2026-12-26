/*
 * Typing Korean on a two-set (dubeolsik) keyboard: jamo go in one at a time and come out
 * as syllables at the end of a line of UTF-8 text. It knows nothing of the screen, so a
 * plain C test can type through it.
 *
 * The line lives in a buffer the caller owns. It always ends in a zero, is always whole
 * UTF-8, and never grows past the buffer: a key that does not fit is refused.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char *text;                /* the caller's buffer */
    int size;                  /* its size, the closing zero included */
    int base;                  /* bytes that are settled; the syllable in the making follows */
    int8_t lead, vowel, tail;  /* its parts, -1 when absent (see hangul.c) */
} hangul_t;

/* Starts a line in `buffer` holding `initial` (may be NULL), cut at a whole character if
 * it is too long or stops being UTF-8. Nothing is being composed afterwards. */
void hangul_start(hangul_t *h, char *buffer, int size, const char *initial);
/* One key. A compatibility jamo (U+3131..U+3163) joins the syllable in the making; any
 * other character ends that syllable and is added as it is. False when there is no room,
 * and then nothing has changed. */
bool hangul_feed(hangul_t *h, uint32_t code);
/* Every character of a UTF-8 string through hangul_feed. Returns how many were taken;
 * it stops at the first that does not fit or is not UTF-8. */
int hangul_type(hangul_t *h, const char *utf8);
/* Backspace: takes one jamo off the syllable in the making, or else one whole character
 * off the end. False when the line was already empty. */
bool hangul_back(hangul_t *h);
/* Ends the syllable in the making: the next jamo starts a new one, and the next
 * backspace takes a whole character. The text itself does not change. */
void hangul_commit(hangul_t *h);
/* True while a syllable is in the making. */
bool hangul_composing(const hangul_t *h);
/* Drops what is left of a letter that a cut fell into. */
void foil_whole_letters(char *text);
