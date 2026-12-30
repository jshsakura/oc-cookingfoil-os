/* A finger that goes into one game after the other; inside, the finger of that game takes over. */
#include "../pilot.h"
static void think(void)
{
    static int visits;
    const int i = visits++ % GAMES;
    up(60), tap(card_x(i) + CARD_W / 2, card_y(i) + CARD_H / 2);
}
