/* A core that is plugged in, played as the system plays it: the one in Rust, and bad ones in C. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core_engine.h"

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
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
