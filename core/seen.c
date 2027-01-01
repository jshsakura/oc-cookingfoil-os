#include "seen.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define FAST IRAM_ATTR
#else
#define FAST
#endif

typedef uint32_t __attribute__((may_alias)) pair_t;

/* A rotation between, or two changes of the highest bits would undo each other. */
static inline uint32_t stir(uint32_t h, uint32_t pair)
{
    h ^= pair;
    return (h << 13 | h >> 19) * 0x9e3779b1u;
}

static inline uint32_t mark_of(const uint16_t *d, int n)
{
    uint32_t h = 0x2545f491u;
    if (((uintptr_t) d & 3) == 0) for (const pair_t *p = (const pair_t *) (const void *) d; n >= 2; n -= 2) h = stir(h, *p++), d += 2;
    else for (; n >= 2; n -= 2, d += 2) h = stir(h, d[0] | (uint32_t) d[1] << 16);
    return n ? stir(h, d[0]) : h;
}

bool FAST foil_seen_row(uint32_t *marks, const uint16_t *row, int w, bool all, int *from, int *to)
{
    if (*from < 0) *from = 0;
    if (*to > w) *to = w;
    if (*from >= *to) return false;
    const int last = (*to - 1) / FOIL_SEEN_DOTS;
    int a = -1, b = 0;
    for (int i = *from / FOIL_SEEN_DOTS; i <= last; i++) {
        const int at = i * FOIL_SEEN_DOTS, n = w - at < FOIL_SEEN_DOTS ? w - at : FOIL_SEEN_DOTS;
        const uint32_t mark = mark_of(row + at, n);
        if (mark == marks[i] && !all) continue;
        marks[i] = mark;
        if (a < 0) a = at;
        b = at + n;
    }
    if (a < 0) return false;
    *from = a, *to = b;
    return true;
}

void FAST foil_seen_turn(uint16_t *to, const uint16_t *from, int n)
{
    if ((((uintptr_t) to | (uintptr_t) from) & 3) == 0) {
        pair_t *t = (pair_t *) (void *) to;
        const pair_t *f = (const pair_t *) (const void *) from;
        for (int i = n >> 1; i > 0; i--) {
            const uint32_t v = *f++;
            *t++ = (v & 0x00ff00ffu) << 8 | (v >> 8 & 0x00ff00ffu);
        }
        to += n & ~1, from += n & ~1, n &= 1;
    }
    for (; n > 0; n--) *to++ = __builtin_bswap16(*from++);
}
