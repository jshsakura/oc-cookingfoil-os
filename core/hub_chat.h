/*
 * One question to the assistant the hub already has, and its one answer. The hub keeps no
 * conversation for a console, so what was said before goes along with every question.
 */
#pragma once

#include <stdbool.h>

typedef enum { FOIL_CHAT_IDLE, FOIL_CHAT_ASKING, FOIL_CHAT_DONE, FOIL_CHAT_FAILED } foil_chat_state_t;

typedef struct {
    bool mine;
    const char *text;
} foil_said_t;

/* Starts asking and returns at once. False while an earlier question is still out. `before` is
 * the conversation so far, oldest first; of a long one the hub gets the end. */
bool foil_chat_ask(const char *message, bool korean, const foil_said_t *before, int count);
foil_chat_state_t foil_chat_state(void);
/* What has come of the answer while still ASKING, copied out; the number of bytes. */
int foil_chat_partial(char *out, int size);
/* The answer when DONE; when FAILED, a sentence that says why, for ui_word(). */
const char *foil_chat_reply(void);
/* Back to IDLE once the screen has taken the answer. */
void foil_chat_taken(void);
/* For the network thread of hub.c. True when it spoke to the hub. */
bool step_chat(void);
