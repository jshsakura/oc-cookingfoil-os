/* What is put down in pieces of any size comes out whole and in order, and a full disk is told. */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "behind.h"

void *foil_big_alloc(size_t size) { return malloc(size); }
void foil_big_free(void *p) { free(p); }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static int wrong;
#define CHECK(is, what) ((is) ? (void) 0 : (void) (wrong++, printf("BAD %s\n", what)))

int main(void)
{
    enum { SIZE = 3 * 1000 * 1000 + 7 };
    uint8_t *in = malloc(SIZE), *out = malloc(SIZE);
    for (int i = 0; i < SIZE; i++) in[i] = (uint8_t) (rand() >> 7);
    static const size_t PIECES[] = {1, 4096, 700, 300000, 16384, 65537};
    for (int round = 0; round < 6; round++) {
        FILE *f = tmpfile();
        foil_behind_t *b = foil_behind_begin(f);
        CHECK(b, "it begins");
        bool good = true;
        const int all = round ? SIZE : 40000;
        for (int at = 0, k = round; at < all; k++) {
            size_t n = round ? PIECES[k % 6] : 1;
            if (n > (size_t) (all - at)) n = (size_t) (all - at);
            good &= foil_behind_put(b, in + at, n);
            at += (int) n;
        }
        good &= foil_behind_end(b, NULL);
        CHECK(good, "all of it is taken");
        rewind(f);
        CHECK(fread(out, 1, SIZE, f) == (size_t) all && !memcmp(in, out, (size_t) all), "it comes out as it went in");
        fclose(f);
    }
    FILE *full = fopen("/dev/full", "wb");
    setvbuf(full, NULL, _IONBF, 0);
    foil_behind_t *b = foil_behind_begin(full);
    bool good = true;
    for (int at = 0; good && at + 4096 < SIZE; at += 4096) good = foil_behind_put(b, in + at, 4096);
    CHECK(!good, "a full disk stops it");
    CHECK(!foil_behind_end(b, NULL), "and is told at the end");
    fclose(full);
    b = foil_behind_begin(NULL);
    int64_t us = 5;
    CHECK(foil_behind_end(b, &us) && us == 5, "nothing put, nothing written");
    printf("behind: %d wrong\n", wrong);
    return wrong != 0;
}
