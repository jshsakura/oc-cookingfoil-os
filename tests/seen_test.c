/* The glass has to end up as the picture, whatever changed in it and whatever was told of it. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "seen.h"

enum { W = 466, H = 40 };
static uint16_t picture[H * W + 1], glass[H * W];
static uint32_t marks[H * (W / FOIL_SEEN_DOTS + 1)];

static long show(uint16_t *px, int w, bool all, bool told, int x0, int x1)
{
    long sent = 0;
    for (int y = 0; y < H; y++) {
        int a = told ? x0 : 0, b = told ? x1 : w;
        if (!foil_seen_row(marks + y * foil_seen_marks(w), px + y * w, w, all, &a, &b)) continue;
        assert(a >= 0 && b <= w && a < b);
        uint16_t turned[W];
        foil_seen_turn(turned, px + y * w + a, b - a);
        for (int i = a; i < b; i++) glass[y * w + i] = __builtin_bswap16(turned[i - a]);
        sent += b - a;
    }
    return sent;
}

int main(void)
{
    srand(3);
    const int widths[] = {466, 465, 160, 32, 31, 1};
    for (size_t k = 0; k < sizeof widths / sizeof *widths; k++) for (int odd = 0; odd < 2; odd++) {
        const int w = widths[k];
        uint16_t *px = picture + odd;
        memset(marks, 0, sizeof marks), memset(glass, 0xff, sizeof glass);
        for (int i = 0; i < w * H; i++) px[i] = (uint16_t) rand();
        assert(show(px, w, true, false, 0, 0) == (long) w * H);
        assert(memcmp(px, glass, (size_t) w * H * 2) == 0);
        assert(show(px, w, false, false, 0, 0) == 0);
        for (int n = 0; n < 4000; n++) {
            /* A part is drawn on; half of the time only it is told of, as an app does. */
            const int x0 = rand() % w, x1 = x0 + 1 + rand() % (w - x0), y = rand() % H, kind = rand() % 4;
            for (int i = x0; i < x1; i++) {
                uint16_t *d = px + y * w + i;
                if (kind == 0) *d = (uint16_t) rand(); else if (kind == 1) *d ^= 0x8000; else if (kind == 2) *d ^= 1; else *d = 0;
            }
            show(px, w, false, n & 1, x0, x1);
            assert(memcmp(px + y * w, glass + y * w, (size_t) w * 2) == 0);
        }
        assert(memcmp(px, glass, (size_t) w * H * 2) == 0);
    }
    /* Changes of the highest bit alone, in every pair of places of a piece: none may hide the other. */
    for (int i = 0; i < FOIL_SEEN_DOTS; i++) for (int j = i + 1; j < FOIL_SEEN_DOTS; j++) for (int bit = 0; bit < 16; bit++) {
        uint16_t d[FOIL_SEEN_DOTS] = {0};
        uint32_t m = 0;
        int a = 0, b = FOIL_SEEN_DOTS;
        foil_seen_row(&m, d, FOIL_SEEN_DOTS, true, &a, &b);
        d[i] ^= (uint16_t) (1 << bit), d[j] ^= (uint16_t) (1 << bit);
        a = 0, b = FOIL_SEEN_DOTS;
        assert(foil_seen_row(&m, d, FOIL_SEEN_DOTS, false, &a, &b));
    }
    puts("seen: ok");
    return 0;
}
