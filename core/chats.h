/*
 * The conversations, kept on the device: a text file each under <data>/chats, so a computer
 * reads them as they are. A turn starts a line with "> " when it is a person's and "< " when
 * it is the hub's; the rest of its lines are set in by two blanks. The number a file is
 * called by grows with every question, so the one talked in last sorts first.
 * For the thread of the interface only.
 */
#pragma once

#include <stdbool.h>

enum { FOIL_CHATS = 50, FOIL_CHAT_TITLE = 72 }; /* one more pushes the oldest out */

/* How many there are, newest first from 0. */
int foil_chats_count(void);
int foil_chats_id(int i);
const char *foil_chats_title(int i); /* its first question */
/* Writes a question down under conversation `id`, or a new one when 0, and moves it to the
 * front. The number it goes by from now on; 0 when it could not be kept. */
int foil_chats_ask(int id, const char *question);
/* Nothing happens when the conversation was deleted meanwhile. */
bool foil_chats_answer(int id, const char *answer);
void foil_chats_drop(int id);
/* Every turn in order. `text` is only good during the call. False when the file is gone. */
bool foil_chats_read(int id, void (*turn)(bool mine, const char *text));
/* Looks at the folder again before the next use: files come and go over the cable. */
void foil_chats_forget(void);
