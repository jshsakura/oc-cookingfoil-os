/* A finger that plays the shop by itself and makes every mistake once. */
#include "../../pilot.h"
static int made[KINDS], homes;
static void think(void)
{
#ifdef PART
    if (part_tired()) { up(10), tap(home.x + 48, home.y + 48); return; }
#endif
    if (scene == HOME) { if (homes) tap(SHELF_X(0) + 30, SHELF_Y(0) + 30), up(40); tap(open_.x + 90, open_.y + 90), homes++; return; }
    if (scene == GIFT) { up(20), tap(BOX_X(kept.days % 3) + 90, BOX_Y + 80); return; }
    if (scene == DONE) { up(140); if (kept.days == 2) tap(home.x + 48, home.y + 48); else tap(next.x + 48, next.y + 48); return; }
    if (won_at) { up(4); return; }
    if (has_guest() && (act == COMES || act >= NO)) { up(3); return; }
    if (kind == SERVE) {
                const int n = in_tray(), over = made[SERVE] < 1;
        static int phase;
        if (!n && !phase) { tap(BELL_X + 60, BELL_Y + 60), up(20), phase = over ? 1 : 2; return; }
        if (phase == 1 && n == want + 1) { tap(BELL_X + 60, BELL_Y + 60), up(20), phase = 2; return; }
        if (phase == 2 && n == want) { tap(BELL_X + 60, BELL_Y + 60), phase = 0, made[SERVE]++; return; }
        const int into = n < want + (phase == 1);
        for (int i = 0; i < things; i++) if ((thing[i].mark == 0) == into) {
            const int x = thing[i].x + 36, y = thing[i].y + 36;
            if (i % 3 == 2) tap(x, y); else if (into) drag(x, y, i % 2 ? TRAY_X + 160 : shop.gx, i % 2 ? TRAY_Y + 80 : edge - 120); else drag(x, y, shop.food_x + 100, shop.food_y + 60);
            return;
        }
    } else if (kind == COUNT) {
        for (int i = 0; i < things && !choosing; i++) if (!thing[i].mark) { tap(thing[i].x + 36, thing[i].y + 36); return; }
        for (int wrong = 1; wrong >= 0; wrong--) for (int i = 0; i < 3; i++) if (choice[i] && (choice[i] != want) == wrong && (!wrong || choice[0] * choice[1] * choice[2])) { up(10), tap(CHOICE_X(i) + 45, CHOICE_Y + 50); return; }
    } else if (kind == THROW) {
        if (flies) { up(2); return; }
        if (!misses && !got) { drag(SLING_X, SLING_Y, SLING_X - 60, SLING_Y + 5), up(30); return; }
        for (int a = 0; a < 90; a += 3) for (int l = 130; l > 50; l -= 20) {
            const int dx = -(int) (cosf((float) a * .01745f) * (float) l), dy = (int) (sinf((float) a * .01745f) * (float) l);
            sling(SLING_X + dx, SLING_Y + dy);
            float x = fly_x, y = fly_y, vy = fly_vy;
            int hit = 0;
            for (int i = 0; i < 80 && !hit && x < (float) (W - 20) && y < (float) (GROUND + 10); i++) fly_step(&x, &y, &vy), hit = hits(x, y);
            sling(SLING_X, SLING_Y);
            if (hit) { drag(SLING_X, SLING_Y, SLING_X + dx, SLING_Y + dy); return; }
        }
        foil_note("no throw reaches the guest"), up(100);
    } else if (kind == STONES) {
        static int wrong_at = -1;
        if (hop_at) { up(2); return; }
        const int look = got == 1 && wrong_at != guest_no + kept.days * 5 ? got + 2 : got + 1;
        if (look > got + 1) wrong_at = guest_no + kept.days * 5;
        for (int i = 1; i < things; i++) if (thing[i].mark == look) { tap(thing[i].x, thing[i].y), up(8); return; }
    } else {
        if (hop_at) { up(2); return; }
        for (int i = first[stroke] + at_point; i < first[stroke + 1]; i += 3) go((int) (rx[i] + 14 * sinf((float) i / 9)), (int) (ry[i] + 14 * cosf((float) i / 11)));
        up(5);
    }
}
