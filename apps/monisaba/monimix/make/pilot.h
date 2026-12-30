/* A finger that puts all words together by itself, and first tries what is wrong. */
#include "../../pilot.h"
static int homes, tried;
static void think(void)
{
#ifdef PART
    if (part_tired()) { up(10), tap(home.x + 48, home.y + 48); return; }
#endif
    static int last_won;
    if (won_at != last_won) last_won = won_at, tried = 0;
    if (scene == HOME) { if (homes++ == 1) tap(SHELF_X(12) + 30, SHELF_Y(12) + 30); else tap(open_.x + 95, open_.y + 90); return; }
    if (scene == DONE) { up(150); if (kept.words == 2) tap(home.x + 48, home.y + 48); else tap(next.x + 48, next.y + 48); return; }
    if (won_at) { up(4); return; }
    if (kind == MERGE) {
        if (wrong_at) { up(4); return; }
        for (int i = 0; i < 3; i++) if ((tile[i].what == want % 10) == (tried > 0)) { tried++, drag(tile[i].x + 65, tile[i].y + 65, FREE_X + 60, FREE_Y + 60), up(12); return; }
    } else if (kind == STIR) {
        if (!tile[0].gone) { tap(tile[0].x + 50, tile[0].y + 50); return; }
        if (!tile[1].gone) { drag(tile[1].x + 50, tile[1].y + 50, POT_X + 200, POT_Y + 170), up(20); return; }
        for (int i = 0; i < 60; i++) go(POT_X + 180 + (int) (cosf((float) i / 6) * 90), POT_Y + 180 + (int) (sinf((float) i / 6) * 90));
        up(6);
    } else if (kind == REEL) {
        for (int d = 0; d < 2; d++) if (drum[d][at_drum(d)] != (d ? want % 10 : want / 10)) { drag(DRUM_X(d) + 70, DRUM_Y + 228, DRUM_X(d) + 70, DRUM_Y + 128), up(14); return; }
        up(4);
    } else if (kind == PULL) {
        if (broken_at) { up(4); return; }
        const int way = want % 4;
        if (!tried++) drag(MIDDLE_X, MIDDLE_Y, MIDDLE_X + 90, MIDDLE_Y + 30);
        else drag(MIDDLE_X, MIDDLE_Y, MIDDLE_X + (way == 0 ? 215 : way == 1 ? -215 : 30), MIDDLE_Y + (way == 2 ? 190 : way == 3 ? -195 : 20));
    } else {
        if (!tried++) { drag(tile[0].x + 50, tile[0].y + 50, SEAT_X(tile[0].what == WORD[word].part[0]) + 50, SEAT_Y + 50), up(20); return; }
        for (int s = 0; s < WORD[word].count; s++) for (int i = 0; i < tiles; i++) if (!(filled >> s & 1) && !tile[i].gone && tile[i].what == WORD[word].part[s]) { drag(tile[i].x + 50, tile[i].y + 50, SEAT_X(s) + 60, SEAT_Y + 44), up(14); return; }
        up(4);
    }
}
