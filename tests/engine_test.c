/* Runs real cartridges through the same engine code the device uses. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "engine.h"

#define FRAMES 300
static int failures;
#define CHECK(ok, ...) do { if (!(ok)) { failures++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static uint16_t fb[FOIL_MAX_W * FOIL_MAX_H];
static int16_t audio[FOIL_MAX_AUDIO * 2];

static int colors(int n)
{
    int found = 0;
    uint16_t seen[8];
    for (int i = 0; i < n && found < 8; i++) {
        int k = 0;
        while (k < found && seen[k] != fb[i]) k++;
        if (k == found) seen[found++] = fb[i];
    }
    return found;
}

static uint32_t hash(int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ fb[i]) * 16777619u;
    return h;
}

static void write_ppm(const foil_engine_t *e, const char *name)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", e->width, e->height);
    for (int i = 0; i < e->width * e->height; i++) {
        const uint8_t c[3] = {(fb[i] >> 11) << 3, ((fb[i] >> 5) & 63) << 2, (fb[i] & 31) << 3};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

/* Plays with a fixed set of presses and returns the picture's hash. */
static uint32_t play(const foil_engine_t *e, int frames, int *samples, int *best_colors)
{
    *samples = 0;
    for (int i = 0; i < frames; i++) {
        foil_input_t in = {.x = -1, .y = -1};
        if (i % 60 > 50) in.pad = FOIL_PAD_START;
        if (i % 60 > 20 && i % 60 < 26) in.pad = FOIL_PAD_A;
        const int n = e->frame(&in, fb, audio);
        CHECK(n >= 0 && n <= FOIL_MAX_AUDIO, "frame %d gave %d: %s", i, n, foil_engine_error());
        if (n < 0) return 0;
        *samples += n;
        const int c = colors(e->width * e->height);
        if (c > *best_colors) *best_colors = c;
    }
    return hash(e->width * e->height);
}

static void game(const char *path)
{
    char dir[] = "/tmp/foiltestXXXXXX", save[64], shot[300];
    CHECK(mkdtemp(dir), "no temp dir");
    snprintf(save, sizeof save, "%s/save", dir);
    const foil_engine_t *e = foil_engine_for(path);
    CHECK(e, "no engine for %s", path);
    if (!e) return;
    CHECK(e->open(path, save), "open %s: %s", path, foil_engine_error());
    int samples = 0, best = 0;
    const clock_t t0 = clock();
    play(e, FRAMES, &samples, &best);
    const double ms = (double) (clock() - t0) * 1000 / CLOCKS_PER_SEC;
    const double rate = samples / (FRAMES * 1.0 * e->frame_us / 1e6);
    printf("%-44s %s colors=%d rate=%.0f host=%.2fms/frame\n", strrchr(path, '/') + 1, e->id, best, rate, ms / FRAMES);
    CHECK(best >= 2, "%s drew nothing", path);
    CHECK(rate > 31000 && rate < 33000, "%s sound rate %.0f", path, rate);
    snprintf(shot, sizeof shot, "%s.ppm", getenv("SHOTS") ? strrchr(path, '/') + 1 : "/dev/null");
    if (getenv("SHOTS")) { char full[600]; snprintf(full, sizeof full, "%s/%s", getenv("SHOTS"), shot); write_ppm(e, full); }

    /* A stored spot comes back exactly, even after the game is closed. */
    CHECK(e->store(true), "store");
    if (strcmp(e->id, "gb") == 0 || strcmp(e->id, "nes") == 0) {
        best = 0;
        const uint32_t a = play(e, 120, &samples, &best);
        /* Going back into the game gives up the storing; the spot from before stays. */
        foil_spot_give_up = true;
        CHECK(!e->store(true), "stored though given up");
        foil_spot_give_up = false;
        e->close();
        CHECK(e->open(path, save), "reopen");
        CHECK(e->resume(), "resume");
        const uint32_t b = play(e, 120, &samples, &best);
        CHECK(a == b, "%s went somewhere else after resuming", path);
    }
    e->close();
    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -r '%s'", dir);
    CHECK(system(cmd) == 0, "cleanup");
}

static void rejects(const char *path)
{
    const foil_engine_t *e = foil_engine_for(path);
    if (!e) return;
    bool alive = e->open(path, "/tmp/foiltest-none");
    foil_input_t in = {.x = -1, .y = -1};
    for (int i = 0; alive && i < 5; i++) alive = e->frame(&in, fb, audio) >= 0;
    CHECK(!alive, "%s should have been stopped", path);
    printf("%-44s stopped: %s\n", strrchr(path, '/') + 1, foil_engine_error());
    e->close();
}

int main(int argc, char **argv)
{
    CHECK(foil_engine_for("a.GBC") == &foil_engine_gb, "upper case extension");
    CHECK(foil_engine_for("a.wasm") == &foil_engine_w4, "wasm");
    CHECK(foil_engine_for("a.NES") == &foil_engine_nes, "nes");
    CHECK(!foil_engine_for("a.gba") && !foil_engine_for("gb") && !foil_engine_for("a."), "unknown kinds");
    for (int i = 1; i < argc; i++) (strstr(argv[i], "/bad-") ? rejects : game)(argv[i]);
    puts(failures ? "FAILED" : "all engine checks passed");
    return failures != 0;
}
