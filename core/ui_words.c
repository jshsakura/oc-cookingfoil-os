/*
 * The words on the glass in each language. English is written where it is used and is the key;
 * core/ui_words.txt says each phrase in Korean, and tools/words.py packs that table into
 * core/ui_words_packed.h and fails when a phrase has no line there. It is unpacked into far
 * memory the first time Korean is asked for. When that fails the English shows.
 *
 * Only the thread that draws the interface comes here.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "engine.h"
#include "squeeze.h"
#include "ui_kit.h"
#include "ui_words_packed.h"

/* A key that ends in %s is also matched as a beginning, for words put together before they reach
 * the interface (an engine's reason for stopping). Shorter beginnings would catch other people's words. */
#define HEAD_LEAST 16
#define HEADS_MOST 8

typedef struct {
    const char *en, *ko;
} pair_t;

static struct {
    const pair_t *pair; /* WORDS_COUNT of them in the order of the English, with their letters behind */
    const pair_t *head[HEADS_MOST];
    int heads;
    bool asked;
} words;

static void unpack(void)
{
    words.asked = true;
    pair_t *pair = foil_big_alloc(WORDS_COUNT * sizeof *pair + WORDS_SIZE);
    if (!pair) return;
    char *at = (char *) (pair + WORDS_COUNT), *const end = at + WORDS_SIZE;
    bool good = foil_inflate(WORDS_PACKED, sizeof WORDS_PACKED, (uint8_t *) at, WORDS_SIZE) == WORDS_SIZE && !end[-1];
    for (int i = 0; good && i < WORDS_COUNT; i++) {
        const char **side[2] = {&pair[i].en, &pair[i].ko};
        for (int k = 0; good && k < 2; k++) {
            good = at < end;
            if (good) *side[k] = at, at += strlen(at) + 1;
        }
    }
    if (!good) {
        foil_big_free(pair);
        return;
    }
    words.pair = pair;
    for (int i = 0; i < WORDS_COUNT && words.heads < HEADS_MOST; i++) {
        const size_t n = strlen(pair[i].en);
        const char *cut = strchr(pair[i].en, '%');
        if (cut && cut - pair[i].en >= HEAD_LEAST && !strcmp(pair[i].en + n - 2, "%s") && strchr(pair[i].ko, '%'))
            words.head[words.heads++] = &pair[i];
    }
}

const char *ui_word(const char *en)
{
    static char made[160];
    if (!en || foil_settings.lang != 0) return en;
    if (!words.asked) unpack();
    if (!words.pair) return en;
    for (int low = 0, high = WORDS_COUNT - 1; low <= high;) {
        const int middle = (low + high) / 2, order = strcmp(en, words.pair[middle].en);
        if (!order) return words.pair[middle].ko;
        if (order < 0) high = middle - 1;
        else low = middle + 1;
    }
    for (int i = 0; i < words.heads; i++) {
        const pair_t *p = words.head[i];
        const size_t head = (size_t) (strchr(p->en, '%') - p->en);
        if (strncmp(p->en, en, head)) continue;
        snprintf(made, sizeof made, "%.*s%s", (int) (strchr(p->ko, '%') - p->ko), p->ko, en + head);
        return made;
    }
    return en;
}
