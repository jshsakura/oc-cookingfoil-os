/* A finger that walks every letter by itself and plays what comes after it. */
#include "../../pilot.h"
static void think(void)
{
#ifdef PART
    if (part_tired()) { up(10), tap(home.x + 48, home.y + 48); return; }
#endif
    static int slips;
    if (scene == VILLAGE) { int x, y; tile_at(first_new(), &x, &y), up(30), tap(x + 30, y + 30); return; }
    if (scene == DONE) { up(110); if (kept.fish % 9 == 5) tap(home.x + 48, home.y + 48); else tap(next.x + 48, next.y + 48); return; }
    if (walked_at || (scene == PLAY && won_at) || (scene == WALK && hop_at)) { up(4); return; }
    if (scene == WALK) {
        if (kept.fish == 1 && !slips++) { go((int) rx[0], (int) ry[0]), go((int) rx[0] + 180, (int) ry[0] + 170), up(20); return; }
        for (int i = first[stroke] + at_point; i < first[stroke + 1]; i += 3) go((int) (rx[i] + 14 * sinf((float) i / 9)), (int) (ry[i] + 14 * cosf((float) i / 11)));
        up(5);
    } else if (kind == RUB) {
        for (int y = 0; y < CELLS; y += 2) for (int x = 0; x < 20; x++) go(COVER_X + (y % 4 ? 19 - x : x) * CELL * CELLS / 20 + 8, COVER_Y + y * CELL + CELL / 2);
        up(4);
    } else if (kind == POP_UP) {
        static int wrong;
        for (int i = 0; i < SPOTS; i++) if (spot[i].letter >= 0 && !spot[i].gone && (spot[i].letter == letter || !(++wrong % 9))) { tap(SPOT_X(i), SPOT_Y(i)); return; }
        up(6);
    } else if (kind == FEED) {
        for (int i = 0; i < FISH; i++) if (!food[i].eaten) { drag(food[i].x + 50, food[i].y + 50, EATER_X + 90, EATER_Y + 100), up(12); return; }
    } else go(fall_x + FISH_W / 2, FLOOR - 40);
}
