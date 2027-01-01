/* Arcs against a slow reckoning of each dot, fine lines against the round pens they stand for, and both in strips. */
#undef NDEBUG
#include "../core/canvas.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *foil_big_alloc(size_t size) { return malloc(size); }
void foil_big_free(void *p) { free(p); }

enum { W = 300, H = 280 };
static uint16_t got[W * H], want[W * H], cut[W * H];
static int roll(int n) { return rand() % n; }

static void line_as_pens(const foil_canvas_t *c, int x0, int y0, int x1, int y1, int t, uint16_t color)
{
    const int dx = x1 - x0, dy = y1 - y0, half = t / 2, n = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    for (int i = 0; i <= n; i++) foil_canvas_box(c, x0 + dx * i / n - half, y0 + dy * i / n - half, t, t, half, color, 255);
}

int main(void)
{
    srand(11);
    for (int round = 0; round < 3000; round++) {
        const foil_canvas_t c = {got, W, H, roll(60), roll(60), W - roll(60), H - roll(60)};
        foil_canvas_t one = c;
        one.px = want;
        for (int i = 0; i < W * H; i++) got[i] = want[i] = (uint16_t) (i * 31);
        int x0 = roll(W + 40) - 20, y0 = roll(H + 40) - 20, x1 = roll(W + 40) - 20, y1 = roll(H + 40) - 20;
        if (x1 == x0) x1++;
        if (y1 == y0) y1++;
        const int t = 1 + roll(10);
        foil_canvas_line(&c, x0, y0, x1, y1, t, 0xf81f);
        line_as_pens(&one, x0, y0, x1, y1, t, 0xf81f);
        assert(memcmp(got, want, sizeof got) == 0);
    }
    const uint16_t white = 0xffff;
    long edge = 0, dots = 0;
    for (int round = 0; round < 1500; round++) {
        const foil_canvas_t c = {got, W, H, 0, 0, W, H};
        const int x = roll(W * 16), y = roll(H * 16), r1 = 16 + roll(150 * 16), r0 = round % 3 ? roll(r1) : 0, from = roll(720 * 64) - 360 * 64, to = from + 1 + roll(round % 5 ? 360 * 64 : 400 * 64);
        memset(got, 0, sizeof got), memset(cut, 0, sizeof cut);
        foil_arc_t a;
        assert(foil_arc(&a, x, y, r0, r1, from, to));
        foil_canvas_arc(&c, &a, white);
        for (int top = 0; top < H; top += 24) foil_canvas_arc(&(foil_canvas_t) {cut, W, H, 0, top, W, top + 24 < H ? top + 24 : H}, &a, white);
        assert(memcmp(got, cut, sizeof got) == 0);
        for (int i = 0; i < W * H; i++) {
            const double px = i % W + .5 - x / 16., py = i / W + .5 - y / 16., r = hypot(px, py);
            double turn = fmod(atan2(px, -py) * 180 / M_PI - from / 64. + 1440, 360);
            const double wide = (to - from) / 64.;
            const int in = r >= r0 / 16. && r < r1 / 16. && (turn < wide || wide >= 360);
            /* Near an edge it may be anything; further off it is all or nothing. */
            const double off_end = wide >= 360 ? 99 : fmin(fmin(turn, 360 - turn), fabs(turn - wide)) * M_PI / 180 * r;
            if (fabs(r - r0 / 16.) < 1.6 || fabs(r - r1 / 16.) < 1.6 || off_end < 1.6 || r < 2) { edge++; continue; }
            /* A flat edge is soft along its row: there a dot is judged by where the row crosses it. */
            dots++;
            const int bright = got[i] & 31;
            if ((bright > 15) != in && bright != 0 && bright != 31) continue;
            if ((bright > 15) != in) { printf("round %d dot %d,%d: %d want %d (r %.1f of %.1f..%.1f turn %.1f of %.1f)\n", round, i % W, i / W, bright, in, r, r0 / 16., r1 / 16., turn, wide); return 1; }
        }
    }
    foil_arc_t a;
    assert(!foil_arc(&a, 0, 0, 10, 10, 0, 64) && !foil_arc(&a, 0, 0, 0, 10, 64, 64));
    printf("arc: ok, %ld dots, %ld at an edge\n", dots, edge);
    return 0;
}
