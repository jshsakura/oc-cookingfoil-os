/*
 * A memory card, on the boards that have a slot for one. It holds games and nothing else:
 * saves, settings and posters stay inside the device, so a card can be taken out at any time.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/* Where games lie, inside the device or on the card. NULL for a card that is not there. */
const char *foil_games_home(bool card);
/* Whether a game with this name is in either place. */
bool foil_games_have(const char *file, size_t length);
/* Drops what a fetch cut off by a restart left behind. Not while one is running. */
void foil_games_halves(bool card);
/* Said when a game goes onto a card. From then on a missing card means that games may exist
 * which cannot be seen, and what belongs to them must not be taken for left over. */
void foil_card_used(void);
bool foil_card_missed(void);
