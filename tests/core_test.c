/* A core that is plugged in, played as the system plays it: the one in Rust, and bad ones in C. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core_engine.h"
#include "core_file.h"

const char *port_data_dir(void) { return "."; }

static int failures, checks;
#define CHECK(good, words) (checks++, (good) ? (void) 0 : (void) (failures++, printf("WRONG %s\n", words)))

static uint16_t picture[FOIL_MAX_W * FOIL_MAX_H];
static int16_t sound[FOIL_MAX_AUDIO * 2];
static char path[300], save[300];

static void put(const char *name, const void *data, size_t size)
{
    snprintf(path, sizeof path, "%s", name);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, size, f) != size || fclose(f)) exit(2);
}

/* One that breaks its word: more sound than there is room for in the third frame. */
static int starts, stops, frames;
static bool c_start(foil_core_run_t *run)
{
    char all[8] = "";
    starts++;
    frames = 0;
    if (run->rom || run->read(run, 2, all, 100) != 3 || strcmp(all, "cde") || run->read(run, 5, all, 1) || strcmp(run->extension, "odd")) return false;
    return !((uintptr_t) run->quick & 15) && !((uintptr_t) run->big & 15) && *(uint8_t *) run->big == 0;
}
static int32_t c_frame(foil_core_run_t *run, uint32_t keys, uint16_t *out, int16_t *pcm, bool *is_new)
{
    (void) run, (void) keys, (void) out, (void) pcm, (void) is_new;
    return ++frames == 3 ? 5000 : 0;
}
static void *c_battery(foil_core_run_t *run, uint32_t *bytes) { return *bytes = 0, (void) run, NULL; }
static uint32_t c_save(foil_core_run_t *run, void *out) { return (void) run, (void) out, 0; }
static bool c_load(foil_core_run_t *run, const void *data, uint32_t bytes) { return (void) run, (void) data, (void) bytes, true; }
static void c_stop(foil_core_run_t *run) { (void) run, stops++; }
static foil_core_t odd = {.abi = FOIL_CORE_ABI, .size = sizeof odd, .id = "odd", .label = "Odd", .extensions = "odd", .width = 8, .height = 8, .frame_us = 20000,
    .rom_most = 100, .quick = 100, .big = 100, .start = c_start, .frame = c_frame, .battery = c_battery, .save = c_save, .load = c_load, .stop = c_stop};

/* What lies behind the firmware: nothing, until the test says so. */
static const void *within;
static size_t within_size;
void port_asset_done(const uint8_t *data) { (void) data; }
const uint8_t *port_asset(const char *name, size_t *size)
{
    *size = strcmp(name, "within.core") ? 0 : within_size;
    return *size ? within : NULL;
}

/* A console in a file: what its head says is believed only when it can be. */
static void files(const char *save)
{
    static struct __attribute__((packed)) {
        uint8_t magic[8];
        uint16_t version, chip;
        uint32_t host, image, room, fixes, slots, slots_at, list_at, crc, packed;
        uint16_t kind, engines;
        struct {
            char id[8], label[24], extensions[32];
            uint16_t width, height, keys, zero;
            uint32_t frame_us, more[3];
        } about[2];
        uint8_t rest[40];
    } good = {{'F', 'O', 'I', 'L', 'C', 'O', 'R', 'E'}, 1, 18, 1, 64, 80, 1, 4, 16, 0, 0, 40, 0, 2,
              {{"one", "One", "aa bb", 160, 144, 0, 0, 16667, {0}}, {"two", "Two", "cc", 256, 192, 64, 0, 16667, {0}}}, {0}}, bad;
    _Static_assert(sizeof good == 52 + 2 * 88 + 40, "as tools/core_file.py writes it");
    mkdir("cores", 0777);
    foil_core_files_look();
    CHECK(!foil_engine_for("x.aa"), "none yet");
    put("cores/good.core", &good, sizeof good);
    foil_core_files_look();
    const foil_engine_t *e = foil_engine_for("x.CC");
    CHECK(e && !strcmp(e->label, "Two") && e->keys == 64 && foil_engine_for("x.bb") && foil_core_file_count() == 2, "a file is known by its head");
    CHECK(e && !e->open("x.cc", save) && !strcmp(foil_engine_error(), "The console could not be started") && e->frame(NULL, NULL, sound) == -1, "made for another chip, it does not run");
    e->close();
#define BAD(words, change) bad = good, change, put("cores/good.core", &bad, sizeof bad), foil_core_files_look(), CHECK(!foil_core_file_count(), words)
    BAD("no such version", bad.version = 2);
    BAD("made for another system", bad.host = 99);
    BAD("the table lies outside", bad.slots_at = 64);
    BAD("the table reaches out", bad.slots = 13);
    BAD("the table is too long to count", bad.slots = 0x40000001);
    BAD("the list lies outside", bad.list_at = 60);
    BAD("more in the image than there is room", bad.image = 84);
    BAD("no end of memory", bad.room = 0xfffffff0);
    BAD("more places than the image has", bad.fixes = 33);
    BAD("too many consoles", bad.engines = 5);
    BAD("a name without an end", memset(bad.about[0].label, 'x', 24));
    BAD("a picture too large", bad.about[0].width = 467);
    BAD("a frame of no time", bad.about[0].frame_us = 0);
    put("cores/good.core", &good, 60);
    foil_core_files_look();
    CHECK(!foil_core_file_count(), "half a head");
    remove("cores/good.core");
    foil_core_files_look();
    CHECK(!foil_engine_for("x.cc"), "gone with its file");

    within = &good, within_size = sizeof good;
    foil_core_files_look();
    e = foil_engine_for("x.cc");
    CHECK(e && !strcmp(e->label, "Two") && foil_core_file_count() == 2, "one that comes with the firmware");
    CHECK(e && !e->open("x.cc", save) && !strcmp(foil_engine_error(), "The console could not be started"), "and it is opened from there");
    bad = good, strcpy(bad.about[1].label, "Own"), put("cores/own.core", &bad, sizeof bad);
    foil_core_files_look();
    e = foil_engine_for("x.cc");
    CHECK(e && !strcmp(e->label, "Own"), "a file goes before it");
    bad.host = 99, put("cores/own.core", &bad, sizeof bad);
    foil_core_files_look();
    e = foil_engine_for("x.cc");
    CHECK(e && !strcmp(e->label, "Two"), "a file of an older system does not stand in its way");
    remove("cores/own.core");
    within_size = 60;
    foil_core_files_look();
    CHECK(!foil_core_file_count(), "half of one behind the firmware");
    within_size = 0;
    foil_core_files_look();
}

int main(void)
{
    static const char GAME[] = "DEMO\x1f\x00\xe0\xff";
    char home[] = "/tmp/foil-core-XXXXXX";
    if (!mkdtemp(home) || chdir(home)) return 2;
    snprintf(save, sizeof save, "%s/game", home);
    foil_input_t in = {.x = -1};

    put("one.DEMO", GAME, 8);
    const foil_engine_t *e = foil_engine_for(path);
    CHECK(e && !strcmp(e->id, "demo") && e->width == 160 && e->height == 120, "the core in Rust is there");
    if (!e) return 1;
    CHECK(foil_engine_of(path) == e && foil_engine_for("a.gb") == &foil_engine_gb, "the others stay");
    CHECK(e->open(path, save) && !e->resume(), "it opens, and there is no spot yet");
    in.pad = FOIL_PAD_RIGHT | FOIL_PAD_A;
    int heard = 0;
    for (int i = 0; i < 60; i++) heard += e->frame(&in, picture, sound);
    CHECK(heard == 32000 && picture[60] == 0xffe0 && picture[59] == 0x001f && e->changed(), "it plays");
    in.pad = 0;
    e->frame(&in, picture, sound);
    CHECK(!e->changed(), "nothing moved, nothing new");
    CHECK(e->store(true) && access("game.sav", F_OK) == 0 && access("game.spot", F_OK) == 0, "it is stored");
    e->close();
    CHECK(e->frame(&in, picture, sound) == -1 && !e->store(true), "closed is closed");

    CHECK(e->open(path, save), "it opens again");
    e->frame(&in, picture, sound);
    CHECK(picture[0] == 0xffe0, "from the start");
    CHECK(e->resume(), "it goes back to the spot");
    e->frame(&in, picture, sound);
    CHECK(picture[60] == 0xffe0 && picture[59] == 0x001f, "and is there");
    e->close();
    FILE *f = fopen("game.sav", "rb");
    CHECK(f && fgetc(f) == 1, "the battery counted");
    if (f) fclose(f);
    CHECK(truncate("game.spot", 40) == 0 && e->open(path, save) && !e->resume(), "half a spot is none");
    e->close();

    put("two.demo", GAME, 5);
    CHECK(!e->open(path, save) && !strcmp(foil_engine_error(), "The game file could not be read"), "what the core says is told");
    CHECK(!e->open("gone.demo", save), "a game that is not there");
    char big[64] = "DEMO";
    put("three.demo", big, sizeof big);
    CHECK(!e->open(path, save), "a game too large");

    foil_core_t bad = odd;
    bad.abi = 9;
    CHECK(!foil_core_plug(&bad), "another contract is refused");
    bad = odd, bad.width = 2000;
    CHECK(!foil_core_plug(&bad), "so is a picture too wide");
    CHECK(foil_core_plug(&odd) && (e = foil_engine_for("x.odd")) && !strcmp(e->label, "Odd"), "one in C is plugged in");
    put("x.odd", "abcde", 5);
    CHECK(e->open(path, save), "it reads its game by pieces");
    CHECK(e->frame(&in, picture, sound) == 0 && e->frame(&in, NULL, sound) == 0 && e->frame(&in, picture, sound) == -1, "one that breaks its word is stopped");
    e->close();
    e->close();
    CHECK(starts == 1 && stops == 1, "stopped once");
    files(save);
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
