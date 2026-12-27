/* Games packed on the device and read back: rom_test <folder to work in> [game]... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "art.h"
#include "engine.h"
#include "port.h"
#include "rom.h"

static int failed;
#define CHECK(x) ((x) ? (void) 0 : (void) (failed++, printf("FAILED line %d: %s\n", __LINE__, #x)))

static char data[200];
static uint64_t room = 1u << 30;
const char *port_data_dir(void) { return data; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 1u << 30, *free_bytes = room; }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static const char *at(const char *name)
{
    static char out[4][500];
    static int k;
    k = (k + 1) & 3;
    snprintf(out[k], sizeof out[k], "%s/games/%s", data, name);
    return out[k];
}

static long size_of(const char *name)
{
    struct stat st;
    return stat(at(name), &st) == 0 ? (long) st.st_size : -1;
}

static void put(const char *name, const uint8_t *d, size_t n)
{
    FILE *f = fopen(at(name), "wb");
    fwrite(d, 1, n, f);
    fclose(f);
}

static int run(int most)
{
    int steps = 0;
    while (steps < most && foil_shrink_step()) steps++;
    return steps;
}

static bool holds(const char *name, const uint8_t *d, size_t n)
{
    size_t got = 0;
    uint8_t *back = foil_rom_whole(at(name), 16u << 20, &got);
    bool same = back && got == n && !memcmp(back, d, n);
    foil_big_free(back);
    foil_rom_t *r = foil_rom_open(at(name));
    uint8_t part[5000];
    unsigned seed = 3;
    for (int i = 0; i < 300 && same; i++) {
        seed = seed * 1664525 + 1013904223;
        const size_t from = (seed >> 4) % (n + 100), want = (seed >> 9) % sizeof part;
        const size_t due = from >= n ? 0 : want < n - from ? want : n - from;
        same = r && foil_rom_read(r, from, part, want) == due && !memcmp(part, d + (from < n ? from : 0), due);
    }
    foil_rom_close(r);
    return same;
}

/* The same frames and the same sound, from the plain file and the packed one. */
static uint32_t play(const char *path)
{
    static uint16_t fb[FOIL_MAX_W * FOIL_MAX_H];
    static int16_t sound[FOIL_MAX_AUDIO * 2];
    const foil_engine_t *e = foil_engine_for(path);
    char save[300];
    uint32_t h = 2166136261u;
    snprintf(save, sizeof save, "%s/none", data);
    if (!e || !e->open(path, save)) return 0;
    for (int i = 0; i < 900; i++) {
        const foil_input_t in = {.pad = i % 60 < 5 ? (i / 60 % 2 ? FOIL_PAD_START : FOIL_PAD_A) : 0, .x = -1, .y = -1};
        const int n = e->frame(&in, fb, sound);
        if (n < 0) return 0;
        for (int k = 0; k < e->width * e->height; k += 3) h = (h ^ fb[k]) * 16777619u;
        for (int k = 0; k < n * 2; k += 5) h = (h ^ (uint16_t) sound[k]) * 16777619u;
    }
    e->close();
    return h;
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    snprintf(data, sizeof data, "%s", argv[1]);
    char dir[300];
    snprintf(dir, sizeof dir, "%s/games", data);
    mkdir(data, 0777), mkdir(dir, 0777);

    static uint8_t a[100001], b[200000];
    for (size_t i = 0; i < sizeof a; i++) a[i] = (uint8_t) ((i * i >> 9) ^ (i % 700 < 300 ? i : 0));
    unsigned seed = 1;
    for (size_t i = 0; i < sizeof b; i++) b[i] = (uint8_t) ((seed = seed * 1664525 + 1013904223) >> 20);
    put("하나.gb", a, sizeof a), put("noise.nes", b, sizeof b), put("small.wasm", a, 9000), put("하나.gb.name", a, 90000);
    CHECK(holds("하나.gb", a, sizeof a));
    CHECK(run(1000) > 7);
    CHECK(size_of("하나.gb") < 90000 && size_of("noise.nes") < 200100 && size_of("small.wasm") == 9000 && size_of("하나.gb.name") == 90000);
    CHECK(holds("하나.gb", a, sizeof a) && holds("noise.nes", b, sizeof b) && holds("small.wasm", a, 9000));
    CHECK(size_of("하나.gb.pack") < 0 && foil_shrink_done() == 2);
    /* Packed ones are left alone. */
    foil_shrink_look();
    CHECK(run(10) == 0);

    /* A game that starts gets the memory, and its file stays. */
    put("two.gb", a, sizeof a);
    foil_shrink_look();
    CHECK(run(4) == 4 && size_of("two.gb.pack") >= 0);
    foil_shrink_hold(true);
    CHECK(run(5) == 0 && size_of("two.gb") == sizeof a && size_of("two.gb.pack") < 0);
    foil_shrink_hold(false);
    /* Deleted while it is packed: it does not come back. */
    CHECK(run(4) == 4);
    remove(at("two.gb"));
    run(1000);
    CHECK(size_of("two.gb") < 0 && size_of("two.gb.pack") < 0);
    /* No room, no packing. */
    put("two.gb", a, sizeof a);
    room = 1000;
    foil_shrink_look();
    run(1000);
    CHECK(size_of("two.gb") == sizeof a && size_of("two.gb.pack") < 0);
    room = 1u << 30;

    /* What a cut in power leaves: half a copy goes, a whole one without its game takes its place. */
    put("three.gb.pack", (const uint8_t *) "\0\0\0\0\0\0\0\0\0\0", 10);
    rename(at("하나.gb"), at("four.gb.pack"));
    foil_shrink_look();
    run(1000);
    CHECK(size_of("three.gb.pack") < 0 && size_of("three.gb") < 0 && size_of("four.gb.pack") < 0 && holds("four.gb", a, sizeof a));

    /* A broken file is refused, or gives something, but never more than its size. */
    size_t n = 0;
    uint8_t *good = foil_read_file(at("four.gb"), 1u << 20, &n);
    for (int i = 0; i < 400; i++) {
        uint8_t *bad = malloc(n);
        memcpy(bad, good, n);
        seed = seed * 1664525 + 1013904223;
        bad[(seed >> 6) % (i % 2 ? 48 : n)] ^= (uint8_t) (seed >> 3) | 1;
        put("bad.gb", bad, i % 5 ? n : n * (size_t) i / 400);
        size_t got;
        foil_big_free(foil_rom_whole(at("bad.gb"), 16u << 20, &got));
        free(bad);
    }
    remove(at("bad.gb"));
    foil_big_free(good);

    for (int i = 2; i < argc; i++) {
        const char *dot = strrchr(argv[i], '.');
        char name[40];
        snprintf(name, sizeof name, "real%d%s", i, dot ? dot : "");
        size_t size = 0;
        uint8_t *raw = foil_read_file(argv[i], 16u << 20, &size);
        if (!raw) continue;
        put(name, raw, size);
        play(at(name)); /* an engine's very first game starts from other leftovers than the ones after it */
        const uint32_t plain = play(at(name));
        foil_shrink_look();
        run(100000);
        const bool same = holds(name, raw, size), plays = play(at(name)) == plain && plain;
        printf("%s %8zu -> %8ld %s\n", same && plays ? "ok" : "FAILED", size, size_of(name), dot ? strrchr(argv[i], '/') : "");
        failed += !same || !plays;
        foil_big_free(raw);
        remove(at(name));
    }
    printf(failed ? "%d failed\n" : "rom_test: all passed\n", failed);
    return failed != 0;
}
