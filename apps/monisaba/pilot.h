/* A finger that plays by itself. An app built with -DPILOT includes this at its end, before its own think(): that one sees
 * what the program knows and puts the next strokes into the plan; they go through the same touch as a hand. */
#pragma once
static short plan[4000][2];
static int plan_count, plan_at, rest_ = 40;
static void go(int x, int y) { if (plan_count < 4000) plan[plan_count][0] = (short) x, plan[plan_count++][1] = (short) y; }
static void up(int n) { while (n--) go(-1, -1); }
static void tap(int x, int y) { go(x, y), go(x, y), up(6); }
static void drag(int x0, int y0, int x1, int y1) { for (int i = 0; i <= 12; i++) go(x0 + (x1 - x0) * i / 12, y0 + (y1 - y0) * i / 12); go(x1, y1), up(5); }
static void think(void);
#undef foil_touch
static int pilot_touch(void)
{
    if (rest_ > 0) { rest_--; return -1; }
    if (plan_at == plan_count) plan_at = plan_count = 0, think();
    if (plan_at == plan_count) return -1;
    const int x = plan[plan_at][0], y = plan[plan_at++][1];
    return x < 0 ? -1 : y << 16 | x;
}
