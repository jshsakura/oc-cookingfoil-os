/* Own pictures behind the clock: opened, changed and shut at every moment, broken ones too. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "backdrop.h"

const char *port_data_dir(void) { return "backdrop.tmp"; }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

/* Three dots by two and two pictures, as in rust/paint/src/gif.rs: every colour's code is three bits, cleared before each. */
static unsigned char small[120];
static size_t small_size;
static void make(void)
{
    static const unsigned char HEAD[] = {'G', 'I', 'F', '8', '9', 'a', 3, 0, 2, 0, 0x81, 0, 0, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255};
    static const unsigned char DOTS[2][6] = {{1, 1, 2, 2, 3, 3}, {3, 3, 3, 1, 1, 1}};
    memcpy(small, HEAD, sizeof HEAD), small_size = sizeof HEAD;
    for (int k = 0; k < 2; k++) {
        const unsigned char part[] = {0x21, 0xf9, 4, 0, 3, 0, 0, 0, 0x2c, 0, 0, 0, 0, 3, 0, 2, 0, 0, 2, 5};
        memcpy(small + small_size, part, sizeof part), small_size += sizeof part;
        unsigned long long held = 5ull << 36;
        for (int i = 0; i < 6; i++) held |= (4ull | (unsigned long long) DOTS[k][i] << 3) << i * 6;
        for (int i = 0; i < 5; i++) small[small_size++] = (unsigned char) (held >> i * 8);
        small[small_size++] = 0;
    }
    small[small_size++] = 0x3b;
}

static const char *const FILES[] = {"b.gif", "A.GIF", "bad.gif", "bad.jpg", "notes.txt", ".hidden.gif"};
static void path_of(const char *name, char *out) { snprintf(out, 100, "backdrop.tmp/photos/%s", name); }
static void put(const char *name, const void *data, size_t size)
{
    char path[100];
    path_of(name, path);
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, size, f) == size);
    fclose(f);
}
static const uint16_t *wait_new(int ms)
{
    const uint16_t *px = NULL;
    for (; ms > 0 && !(px = foil_backdrop_new()) && !foil_backdrop_failed(); ms -= 5) usleep(5000);
    return px;
}

int main(void)
{
    make();
    mkdir("backdrop.tmp", 0775), mkdir("backdrop.tmp/photos", 0775);
    put("b.gif", small, small_size), put("A.GIF", small, small_size), put("bad.gif", small, 20), put("bad.jpg", "\xff\xd8\xff\xe0nothing here", 16);
    put("notes.txt", "x", 1), put(".hidden.gif", small, small_size);
    assert(foil_backdrop_count(true) == 4);
    assert(!strcmp(foil_backdrop_name(0), "A.GIF") && foil_backdrop_find("b.gif") == 1 && foil_backdrop_find("notes.txt") == -1 && !foil_backdrop_name(9)[0]);

    /* It moves: the first picture is red at the top left and the second blue. */
    foil_backdrop_open("b.gif", 64, false);
    unsigned red = 0, blue = 0, sum = 0;
    for (int i = 0; i < 12; i++) {
        const uint16_t *px = wait_new(2000);
        assert(px && px == foil_backdrop_now());
        red += px[0] == 0xf800, blue += px[0] == 0x001f;
        for (int k = 0; k < 64 * 64; k++) sum += px[k];
    }
    assert(sum && red > 2 && blue > 2);
    /* The same again goes on; standing still, nothing new comes after what was on its way. */
    foil_backdrop_open("b.gif", 64, true);
    assert(foil_backdrop_now());
    for (int i = 0; i < 3; i++) usleep(80000), foil_backdrop_new();
    usleep(150000);
    assert(!foil_backdrop_new() && foil_backdrop_now());
    foil_backdrop_open("b.gif", 64, false);
    assert(wait_new(2000));

    const char *const BROKEN[] = {"bad.gif", "bad.jpg", "gone.gif"};
    for (int i = 0; i < 3; i++) {
        foil_backdrop_open(BROKEN[i], 64, false);
        assert(!wait_new(4000) && foil_backdrop_failed() && !foil_backdrop_now());
    }
    /* Shut at every moment. */
    for (int i = 0; i < 120; i++) {
        foil_backdrop_open(i & 1 ? "b.gif" : "A.GIF", 64 + i % 7, i % 5 == 0);
        usleep((useconds_t) (i * 331 % 23000));
        const uint16_t *px = foil_backdrop_new();
        if (px) sum += px[0];
        if (i % 3 == 0) foil_backdrop_close();
    }
    foil_backdrop_close();
    assert(!foil_backdrop_now());
    usleep(500000);
    for (size_t i = 0; i < sizeof FILES / sizeof *FILES; i++) { char path[100]; path_of(FILES[i], path), remove(path); }
    rmdir("backdrop.tmp/photos"), rmdir("backdrop.tmp");
    puts("backdrop: ok");
    return 0;
}
