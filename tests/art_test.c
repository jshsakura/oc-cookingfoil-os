/*
 * Posters without a screen or a hub: names, scaling, the disk, the cache, trimming, and
 * the fetch queue against a hub that is a function in this file.
 *
 * Run without arguments for the checks. With `<data dir> <key> <file.webp>` it stores
 * that one picture and stops, which is how a real file is put through the same code.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

#include "art.h"
#include "hub_art.h"
#include "hub_internal.h"

/* 16 x 16: red and green above, blue and white below. Made with Pillow, both kinds. */
static const uint8_t LOSSLESS[] = {
    82, 73, 70, 70, 54, 0, 0, 0, 87, 69, 66, 80, 86, 80, 56, 76, 42, 0, 0, 0,
    47, 15, 192, 3, 0, 31, 32, 16, 72, 222, 31, 58, 141, 249, 23, 16, 20, 252, 31, 221,
    252, 71, 100, 15, 128, 48, 219, 104, 146, 147, 156, 228, 189, 207, 32, 162, 255, 81, 250, 193,
    246, 1,
};
static const uint8_t LOSSY[] = {
    82, 73, 70, 70, 68, 0, 0, 0, 87, 69, 66, 80, 86, 80, 56, 32, 56, 0, 0, 0,
    48, 2, 0, 157, 1, 42, 16, 0, 16, 0, 0, 192, 18, 37, 160, 2, 116, 186, 1, 248,
    1, 250, 128, 4, 232, 0, 0, 254, 75, 255, 255, 112, 207, 255, 228, 112, 255, 255, 190, 224,
    223, 253, 222, 99, 189, 252, 213, 191, 255, 90, 55, 93, 25, 92, 0, 0,
};

#define RED 0xf800
#define GREEN 0x07e0
#define BLUE 0x001f
#define WHITE 0xffff

static char data[200];
static int failures;

#define CHECK(what) \
    do { \
        if (!(what)) { \
            failures++; \
            printf("FAILED line %d: %s\n", __LINE__, #what); \
        } \
    } while (0)

/* ---- the board and the hub, as far as posters need them */
static uint64_t free_space = 15u << 20;
static int64_t now_us = 1000000;
static foil_wifi_state_t wifi = FOIL_WIFI_UP;
static char asked[8][120];
static int asked_count;

hub_net_t net = {.lock = PTHREAD_MUTEX_INITIALIZER, .getting = -1};
const char *port_data_dir(void) { return data; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 22u << 20, *free_bytes = free_space; }
int64_t port_us(void) { return now_us; }
foil_wifi_state_t foil_wifi_state(void) { return wifi; }

call_t call_now(void)
{
    call_t c = {.epoch = net.epoch};
    return c;
}

bool stop_stale(void *ctx) { return ((const answer_t *) ctx)->epoch != net.epoch; }

int hub_call(const call_t *c, const char *method, const char *path, const char *body,
             bool (*sink)(void *, const uint8_t *, size_t), bool (*stop)(void *), void *ctx)
{
    (void) c, (void) method, (void) body, (void) stop;
    if (asked_count < 8) snprintf(asked[asked_count++], sizeof asked[0], "%s", path);
    if (strstr(path, "/gone-")) return 404;
    if (strstr(path, "/down-")) return 0;
    if (strstr(path, "/moved-")) net.epoch++; /* the hub is changed while the answer is on its way */
    if (strstr(path, "/huge-")) {
        static uint8_t piece[8192];
        for (int i = 0; i < 9; i++) {
            if (!sink(ctx, piece, sizeof piece)) return 0;
        }
        return 200;
    }
    if (strstr(path, "/junk-")) return sink(ctx, (const uint8_t *) "not a picture", 13) ? 200 : 0;
    return sink(ctx, LOSSY, sizeof LOSSY) ? 200 : 0;
}

/* ---- */

static void names(void)
{
    char name[FOIL_ART_NAME], other[FOIL_ART_NAME], key[FOIL_ART_NAME], longest[400];
    CHECK(foil_art_file_name("Tetris (World).gb", name, sizeof name) && !strcmp(name, "Tetris (World).gb.565"));
    CHECK(foil_art_file_name("젤다의 전설.gbc", name, sizeof name) && !strcmp(name, "젤다의 전설.gbc.565"));
    CHECK(!foil_art_file_name("", name, sizeof name));

    static const char *const odd[] = {"../../etc/passwd", "..", ".hidden", "a/b\\c:d*e?f\"g<h>i|j", "50% off~", "~tilde", "ends. ", "tab\there"};
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        CHECK(foil_art_file_name(odd[i], name, sizeof name));
        CHECK(!strpbrk(name, "/\\:*?\"<>|") && name[0] != '.' && name[0] != '~');
        CHECK(foil_art_file_key(name, key, sizeof key) && !strcmp(key, odd[i]));
    }

    memset(longest, 'a', sizeof longest - 1);
    longest[sizeof longest - 1] = 0;
    CHECK(foil_art_file_name(longest, name, sizeof name) && name[0] == '~' && strlen(name) == 21);
    longest[0] = 'b';
    CHECK(foil_art_file_name(longest, other, sizeof other) && strcmp(name, other));
    CHECK(!foil_art_file_key(name, key, sizeof key));
    /* Bytes that are no text cannot be a file name on the device. */
    CHECK(foil_art_file_name("\xff\xfe.gb", name, sizeof name) && name[0] == '~');
    CHECK(!foil_art_file_key("stranger.txt", key, sizeof key) && !foil_art_file_key("bad%zz.565", key, sizeof key));
}

static void fill(uint8_t *rgba, int w, int x0, int y0, int x1, int y1, uint32_t rgb, int alpha)
{
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            uint8_t *p = rgba + ((size_t) y * (size_t) w + (size_t) x) * 4;
            p[0] = (uint8_t) (rgb >> 16), p[1] = (uint8_t) (rgb >> 8), p[2] = (uint8_t) rgb, p[3] = (uint8_t) alpha;
        }
    }
}

static void scaling(void)
{
    const int S = FOIL_ART_SIDE;
    uint8_t *rgba = malloc(320 * 160 * 4);
    uint16_t *out = malloc(FOIL_ART_BYTES);

    /* Smaller: red on the left, blue on the right, a green band along the top. */
    fill(rgba, 160, 0, 0, 80, 160, 0xff0000, 255);
    fill(rgba, 160, 80, 0, 160, 160, 0x0000ff, 255);
    fill(rgba, 160, 0, 0, 160, 16, 0x00ff00, 255);
    foil_art_scale(rgba, 160, 160, out);
    CHECK(out[72 * S + 10] == RED && out[72 * S + 133] == BLUE);
    CHECK(out[5 * S + 10] == GREEN && out[5 * S + 133] == GREEN && out[(S - 1) * S] == RED);
    /* The pixel on the seam is a mix of both sides, not one of them picked. */
    int mixed = 0;
    for (int x = 70; x < 74; x++) mixed += out[72 * S + x] != RED && out[72 * S + x] != BLUE;
    CHECK(mixed == 0 || mixed == 1);

    /* Larger, from four pixels: the corners keep their colours. */
    fill(rgba, 2, 0, 0, 1, 1, 0xff0000, 255);
    fill(rgba, 2, 1, 0, 2, 1, 0x00ff00, 255);
    fill(rgba, 2, 0, 1, 1, 2, 0x0000ff, 255);
    fill(rgba, 2, 1, 1, 2, 2, 0xffffff, 255);
    foil_art_scale(rgba, 2, 2, out);
    CHECK(out[0] == RED && out[S - 1] == GREEN && out[(S - 1) * S] == BLUE && out[S * S - 1] == WHITE);
    CHECK(out[72 * S + 72] != RED && out[72 * S + 72] != WHITE);

    /* Wide: the middle square is kept, so the red and blue ends are cut away. */
    fill(rgba, 320, 0, 0, 80, 160, 0xff0000, 255);
    fill(rgba, 320, 80, 0, 240, 160, 0x00ff00, 255);
    fill(rgba, 320, 240, 0, 320, 160, 0x0000ff, 255);
    foil_art_scale(rgba, 320, 160, out);
    CHECK(out[72 * S] == GREEN && out[72 * S + S - 1] == GREEN);

    /* A hole shows the matte; black and white come through exactly. */
    fill(rgba, 160, 0, 0, 160, 160, 0x123456, 0);
    fill(rgba, 160, 0, 0, 80, 80, 0x000000, 255);
    fill(rgba, 160, 80, 0, 160, 80, 0xffffff, 255);
    foil_art_scale(rgba, 160, 160, out);
    const uint16_t matte = out[100 * S + 72];
    CHECK((matte >> 11) >= 29 && (matte >> 5 & 63) >= 59 && (matte & 31) >= 29);
    int black = 0, white = 0;
    for (int y = 0; y < 60; y++) {
        for (int x = 0; x < 60; x++) black += out[y * S + x] == 0, white += out[y * S + x + 80] == WHITE;
    }
    CHECK(black == 3600 && white == 3600);
    free(rgba);
    free(out);
}

static uint16_t pixel(const lv_image_dsc_t *art, int x, int y)
{
    const uint8_t *p = art->data + ((size_t) y * FOIL_ART_SIDE + (size_t) x) * 2;
    return (uint16_t) (p[0] | p[1] << 8); /* low byte first, whatever this machine is */
}

static bool near(uint16_t got, uint16_t want)
{
    const int r = abs((got >> 11) - (want >> 11)), g = abs((got >> 5 & 63) - (want >> 5 & 63)), b = abs((got & 31) - (want & 31));
    return r <= 2 && g <= 4 && b <= 2;
}

static bool quadrants(const lv_image_dsc_t *art, bool exact)
{
    static const uint16_t want[4] = {RED, GREEN, BLUE, WHITE};
    bool right = art != NULL;
    for (int q = 0; q < 4 && right; q++) {
        const uint16_t got = pixel(art, q % 2 ? 108 : 36, q / 2 ? 108 : 36);
        right = exact ? got == want[q] : near(got, want[q]);
    }
    return right;
}

static void disk(void)
{
    char path[400];
    struct stat st;
    CHECK(!foil_art_has("first.gb") && foil_art("first.gb") == NULL);
    CHECK(!foil_art_store("first.gb", (const uint8_t *) "RIFF????WEBPjunk", 16));
    CHECK(!foil_art_store("first.gb", LOSSLESS, sizeof LOSSLESS / 2) && !foil_art_has("first.gb"));
    CHECK(foil_art_store("first.gb", LOSSLESS, sizeof LOSSLESS) && foil_art_has("first.gb"));
    snprintf(path, sizeof path, "%s/art/first.gb.565", data);
    CHECK(stat(path, &st) == 0 && st.st_size == sizeof LOSSLESS);
    snprintf(path, sizeof path, "%s/art/incoming.tmp", data);
    CHECK(stat(path, &st) != 0);

    /* Its end was lost: it must not pass for a picture that is here. */
    CHECK(foil_art_store("cut.gb", LOSSLESS, sizeof LOSSLESS));
    snprintf(path, sizeof path, "%s/art/cut.gb.565", data);
    CHECK(!truncate(path, sizeof LOSSLESS / 2) && foil_art_has("cut.gb"));
    CHECK(!foil_art("cut.gb") && !foil_art_has("cut.gb"));
    CHECK(foil_art_store("cut.gb", LOSSLESS, sizeof LOSSLESS) && !truncate(path, sizeof LOSSLESS / 2));
    foil_ahead_t cut;
    while ((cut = foil_art_ahead("cut.gb")) == FOIL_AHEAD_WAIT) usleep(1000);
    CHECK(cut == FOIL_AHEAD_FAILED && !foil_art_has("cut.gb"));

    const lv_image_dsc_t *first = foil_art("first.gb");
    CHECK(first && first->header.w == FOIL_ART_SIDE && first->header.h == FOIL_ART_SIDE);
    CHECK(first && first->header.cf == LV_COLOR_FORMAT_RGB565 && first->header.stride == FOIL_ART_SIDE * 2);
    CHECK(first && first->header.magic == LV_IMAGE_HEADER_MAGIC && first->data_size == FOIL_ART_BYTES);
    CHECK(quadrants(first, true));
    CHECK(foil_art("first.gb") == first);

    /* Stored again, as the lossy kind: the next ask reads the new file. */
    CHECK(foil_art_store("first.gb", LOSSY, sizeof LOSSY));
    CHECK(quadrants(foil_art("first.gb"), false));
    CHECK(foil_art_store("../escape", LOSSLESS, sizeof LOSSLESS) && foil_art_has("../escape"));
    snprintf(path, sizeof path, "%s/escape.565", data);
    CHECK(stat(path, &st) != 0);
    foil_art_forget("../escape");
    CHECK(!foil_art_has("../escape") && foil_art("../escape") == NULL);

    /* A screen's worth stays whole; one more key takes the place of the one asked longest ago. */
    char key[32];
    const lv_image_dsc_t *held[FOIL_ART_CACHE];
    for (int i = 0; i < FOIL_ART_CACHE; i++) {
        snprintf(key, sizeof key, "shelf-%d.gb", i);
        CHECK(foil_art_store(key, i % 2 ? LOSSY : LOSSLESS, i % 2 ? sizeof LOSSY : sizeof LOSSLESS));
        held[i] = foil_art(key);
        CHECK(held[i] != NULL);
    }
    bool whole = true, apart = true;
    for (int i = 0; i < FOIL_ART_CACHE; i++) {
        snprintf(key, sizeof key, "shelf-%d.gb", i);
        whole = whole && foil_art(key) == held[i] && quadrants(held[i], false);
        for (int j = 0; j < i; j++) apart = apart && held[i] != held[j];
    }
    CHECK(whole && apart);
    const lv_image_dsc_t *again = foil_art("first.gb");
    CHECK(again == held[0] && quadrants(again, false)); /* shelf-0 gave way, in the same memory */
    CHECK(foil_art("shelf-1.gb") == held[1]);

    /* A file of the wrong size is not a poster. */
    snprintf(path, sizeof path, "%s/art/short.gb.565", data);
    FILE *f = fopen(path, "wb");
    fwrite("abc", 1, 3, f);
    fclose(f);
    CHECK(!foil_art_has("short.gb") && foil_art("short.gb") == NULL);
    remove(path);

    /* Plain dots from an older version are shown, but the hub is asked for the small file all the same. */
    snprintf(path, sizeof path, "%s/art/plain.gb.565", data);
    f = fopen(path, "wb");
    for (int i = 0; i < FOIL_ART_BYTES / 2; i++) fwrite("\x34\x12", 1, 2, f);
    fclose(f);
    const lv_image_dsc_t *dots = foil_art("plain.gb");
    CHECK(dots && ((const uint16_t *) dots->data)[77] == 0x1234 && !foil_art_has("plain.gb"));
    CHECK(foil_art_store("plain.gb", LOSSY, sizeof LOSSY) && foil_art_has("plain.gb"));
    CHECK(stat(path, &st) == 0 && st.st_size == sizeof LOSSY);
    foil_art_forget("plain.gb");
}

static bool mine(const char *key) { return !strcmp(key, "shelf-0.gb") || !strcmp(key, "first.gb"); }

static int posters(void)
{
    char key[32];
    int count = foil_art_has("first.gb");
    for (int i = 0; i < FOIL_ART_CACHE; i++) {
        snprintf(key, sizeof key, "shelf-%d.gb", i);
        count += foil_art_has(key);
    }
    return count;
}

static void trimming(void)
{
    /* Thirteen on disk: first.gb is the oldest, then shelf-0, shelf-1 and so on. */
    char path[400], key[32];
    const uint32_t each = 4096;
    for (int i = -1; i < FOIL_ART_CACHE; i++) {
        if (i < 0) snprintf(path, sizeof path, "%s/art/first.gb.565", data);
        else snprintf(path, sizeof path, "%s/art/shelf-%d.gb.565", data, i);
        const struct utimbuf when = {.actime = 1000000 + i * 60, .modtime = 1000000 + i * 60};
        CHECK(utime(path, &when) == 0);
    }
    CHECK(posters() == 13);
    foil_art_trim(each * 13, mine);
    CHECK(posters() == 13);
    /* Room for five: the two owned stay though they are the oldest, then the three newest. */
    foil_art_trim(each * 5 + 100, mine);
    CHECK(posters() == 5 && foil_art_has("first.gb") && foil_art_has("shelf-0.gb"));
    CHECK(!foil_art_has("shelf-1.gb") && !foil_art_has("shelf-8.gb"));
    CHECK(foil_art_has("shelf-9.gb") && foil_art_has("shelf-11.gb"));
    CHECK(foil_art("shelf-1.gb") == NULL && foil_art("shelf-11.gb") != NULL);
    foil_art_trim(0, mine);
    CHECK(posters() == 2);
    foil_art_trim(0, NULL);
    CHECK(posters() == 0);
    for (int i = 0; i < FOIL_ART_CACHE; i++) {
        snprintf(key, sizeof key, "shelf-%d.gb", i);
        CHECK(foil_art(key) == NULL);
    }
}

static bool asked_for(int index, const char *id)
{
    char path[120];
    snprintf(path, sizeof path, "/api/retro/games/%s/icon?size=sm", id);
    return index < asked_count && !strcmp(asked[index], path);
}

static void fetching(void)
{
    snprintf(net.saved.token, sizeof net.saved.token, "token");
    net.hub = FOIL_HUB_READY;
    CHECK(!step_art());

    /* The newest wish first, the same wish only once, and nothing that is unsafe to ask. */
    foil_art_want("one.gb", "gb-1");
    foil_art_want("two.gb", "gb-2");
    foil_art_want("two.gb", "gb-2");
    foil_art_want("bad.gb", "../admin");
    foil_art_want("one.gb", "gb-1");
    foil_art_want("three.gb", "gb-3");

    /* Not while offline, unpaired, refused or with the radio resting. */
    wifi = FOIL_WIFI_JOINING;
    CHECK(!step_art());
    wifi = FOIL_WIFI_UP;
    net.saved.token[0] = 0;
    CHECK(!step_art());
    snprintf(net.saved.token, sizeof net.saved.token, "token");
    net.hub = FOIL_HUB_DENIED;
    CHECK(!step_art());
    net.hub = FOIL_HUB_READY;
    net.resting = true;
    CHECK(!step_art());
    net.resting = false;
    CHECK(asked_count == 0 && foil_art_arrivals() == 0);

    CHECK(step_art() && step_art() && step_art() && !step_art());
    CHECK(asked_count == 3 && asked_for(0, "gb-3") && asked_for(1, "gb-1") && asked_for(2, "gb-2"));
    CHECK(foil_art_arrivals() == 3 && quadrants(foil_art("two.gb"), false));
    foil_art_want("one.gb", "gb-1"); /* on disk now */
    CHECK(!step_art());

    /* The hub has none, sends something else, or sends too much: asked once, never again. */
    static const char *const never[] = {"gone-1", "junk-1", "huge-1"};
    for (int i = 0; i < 3; i++) {
        asked_count = 0;
        foil_art_want(never[i], never[i]);
        CHECK(step_art() && asked_count == 1 && !foil_art_has(never[i]));
        foil_art_want(never[i], never[i]);
        CHECK(!step_art() && asked_count == 1);
    }
    CHECK(foil_art_arrivals() == 6); /* the interface looks again each time, so its ring stops */

    /* No answer: posters wait, then the same wish is tried again. */
    asked_count = 0;
    foil_art_want("down.gb", "down-1");
    CHECK(step_art() && !step_art() && asked_count == 1);
    foil_art_want("four.gb", "gb-4");
    CHECK(!step_art());
    now_us += 11 * 1000000LL;
    CHECK(step_art() && asked_for(1, "gb-4") && foil_art_has("four.gb"));
    CHECK(step_art() && asked_for(2, "down-1") && !step_art());
    now_us += 11 * 1000000LL;

    /* An answer for a hub that was changed meanwhile is thrown away, and so are old wishes. */
    asked_count = 0;
    foil_art_want("old.gb", "gb-5");
    foil_art_want("moved.gb", "moved-1");
    CHECK(step_art() && asked_for(0, "moved-1") && !foil_art_has("moved.gb"));
    CHECK(!step_art() && asked_count == 1 && !foil_art_has("old.gb"));
    foil_art_want("gone-1", "gone-1"); /* the new hub may have it */
    CHECK(step_art() && asked_count == 2);

    /* Games and saves come first when the disk is nearly full. */
    free_space = 100 * 1024;
    foil_art_want("late.gb", "gb-6");
    CHECK(!step_art() && asked_count == 2);
    free_space = 15u << 20;
}

static int store_one(const char *key, const char *file)
{
    static uint8_t webp[256 * 1024];
    FILE *f = fopen(file, "rb");
    if (!f) return 2;
    const size_t size = fread(webp, 1, sizeof webp, f);
    fclose(f);
    return foil_art_store(key, webp, size) ? 0 : 1;
}

/* Posters at the size of a screen's tile, with round corners. */
static void cutting(void)
{
    static uint16_t from[FOIL_ART_SIDE * FOIL_ART_SIDE];
    static uint8_t out[180 * 180 * 3];
    static const int SIDES[] = {40, 106, 144, 176};
    for (int i = 0; i < FOIL_ART_SIDE * FOIL_ART_SIDE; i++) from[i] = 0xabcd;
    bool flat = true, cut = true, even = true;
    for (int k = 0; k < 4; k++) {
        const int side = SIDES[k], radius = side / 6;
        foil_art_cut_pixels(from, side, radius, out);
        const uint16_t *colour = (const uint16_t *) out;
        const uint8_t *alpha = out + side * side * 2;
        for (int i = 0; i < side * side; i++) flat = flat && colour[i] == 0xabcd;
        cut = cut && alpha[0] == 0 && alpha[side * side - 1] == 0 && alpha[side / 2] == 255 && alpha[side * side / 2 + side / 2] == 255 && alpha[side * radius] == 255;
        for (int y = 0; y < side; y++) {
            for (int x = 0; x < side; x++) even = even && alpha[y * side + x] == alpha[x * side + y] && alpha[y * side + x] == alpha[y * side + side - 1 - x];
        }
    }
    CHECK(flat); /* a flat poster stays flat at every size */
    CHECK(cut); /* its corners are cut and nothing else */
    CHECK(even); /* all four corners alike */

    CHECK(foil_art_store("cut", LOSSLESS, sizeof LOSSLESS)); /* a poster to cut */
    const lv_image_dsc_t *one = foil_art_cut("cut", 40, 6);
    CHECK(one && one->header.w == 40 && one->header.cf == LV_COLOR_FORMAT_RGB565A8); /* it is cut to size */
    CHECK(foil_art_cut("CUT", 40, 6) == one); /* once, and kept */
    const lv_image_dsc_t *other = foil_art_cut("cut", 106, 17);
    CHECK(other && other != one && other->header.w == 106); /* another size is another picture */
    const uint16_t before = ((const uint16_t *) one->data)[40 * 4 + 20];
    foil_art_store("cut", LOSSY, sizeof LOSSY);
    memset((void *) one->data, 0, 40 * 40 * 2);
    const lv_image_dsc_t *anew = foil_art_cut("cut", 40, 6);
    CHECK(anew && before && ((const uint16_t *) anew->data)[40 * 4 + 20]); /* a poster stored again is cut again */
    foil_art_forget("cut");
    CHECK(!foil_art_cut("cut", 40, 6)); /* a forgotten one is gone */
    CHECK(!foil_art_cut("never", 40, 6)); /* and one never stored was never there */
    bool kept = true;
    const lv_image_dsc_t *shown[12];
    /* A list shows more small ones than that, and none takes another's place while the page stands. */
    enum { ROWS = 70 };
    const lv_image_dsc_t *row[ROWS];
    int pictured = 0, twice = 0;
    foil_art_page();
    for (int i = 0; i < ROWS; i++) {
        char key[20];
        snprintf(key, sizeof key, "row%d", i);
        foil_art_store(key, LOSSLESS, sizeof LOSSLESS);
        row[i] = foil_art_cut(key, 40, 6);
        pictured += row[i] != NULL;
        for (int k = 0; k < i; k++) twice += row[i] && row[i] == row[k];
    }
    CHECK(pictured == 64 && !twice && !row[ROWS - 1]);
    foil_art_page();
    CHECK(foil_art_cut("row69", 40, 6)); /* on the next page there is room again */
    const int room = foil_art_cut_room(100);
    for (int i = 0; i < room; i++) {
        char key[8];
        snprintf(key, sizeof key, "r%d", i);
        foil_art_store(key, LOSSLESS, sizeof LOSSLESS);
        shown[i] = foil_art_cut(key, 100, 16);
        for (int j = 0; j < i; j++) kept = kept && shown[i] && shown[i] != shown[j];
    }
    CHECK(kept && room >= 4); /* a page of them has a place each */

    /* The store of the tablet: six rows of four of this size, and none takes the place of another. */
    enum { STORE = 24, SIDE = 152 };
    const lv_image_dsc_t *all[STORE];
    foil_art_cut_budget(2560 * 1024);
    kept = foil_art_cut_room(SIDE) >= STORE;
    for (int i = 0; i < STORE; i++) {
        char key[8];
        snprintf(key, sizeof key, "s%d", i);
        foil_art_store(key, LOSSLESS, sizeof LOSSLESS);
        all[i] = foil_art_cut(key, SIDE, 16);
        for (int j = 0; j < i; j++) kept = kept && all[i] && all[i] != all[j];
    }
    CHECK(kept);
}

int main(int argc, char **argv)
{
    if (argc == 4) {
        snprintf(data, sizeof data, "%s", argv[1]);
        return store_one(argv[2], argv[3]);
    }
    char made[] = "/tmp/foil-art-XXXXXX", command[240];
    if (!mkdtemp(made)) return 2;
    snprintf(data, sizeof data, "%s", made);
    names();
    scaling();
    disk();
    trimming();
    fetching();
    cutting();
    snprintf(command, sizeof command, "rm -rf '%s'", made);
    if (system(command) != 0) failures++;
    printf(failures ? "art_test: %d FAILED\n" : "art_test: all passed\n", failures);
    return failures ? 1 : 0;
}
