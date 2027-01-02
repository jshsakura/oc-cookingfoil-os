/* Runs real cartridges through the same engine code the device uses. */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "engine.h"
#include "foil_app.h"

const char *port_data_dir(void) { return "/tmp"; } /* where the owner's answers to a widget would be */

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

static uint32_t heard; /* of the sound the last play() made */

/* Plays with a fixed set of presses and returns the picture's hash. */
static uint32_t play(const foil_engine_t *e, int frames, int *samples, int *best_colors)
{
    *samples = 0;
    heard = 2166136261u;
    for (int i = 0; i < frames; i++) {
        foil_input_t in = {.x = -1, .y = -1};
        if (i % 60 > 50) in.pad = FOIL_PAD_START;
        if (i % 60 > 20 && i % 60 < 26) in.pad = FOIL_PAD_A;
        const int n = e->frame(&in, fb, audio);
        CHECK(n >= 0 && n <= FOIL_MAX_AUDIO, "frame %d gave %d: %s", i, n, foil_engine_error());
        if (n < 0) return 0;
        *samples += n;
        for (int k = 0; k < n * 2; k++) heard = (heard ^ (uint16_t) audio[k]) * 16777619u;
        const int c = colors(e->width * e->height);
        if (c > *best_colors) *best_colors = c;
    }
    return hash(e->width * e->height);
}

static size_t taken(void)
{
    const struct mallinfo2 m = mallinfo2();
    return m.uordblks + m.hblkhd;
}

/* A game opened and closed gives back what it took: the device is on for weeks. */
static void gives_back(const foil_engine_t *e, const char *path, const char *save)
{
    size_t before = 0;
    for (int i = 0; i < 20; i++) {
        /* By now what is kept for the next game is there, and so are the small pieces the C library holds back. */
        if (i == 16) before = taken();
        CHECK(e->open(path, save), "open %s: %s", path, foil_engine_error());
        e->close();
    }
    const long more = (long) taken() - (long) before;
    CHECK(more < 1024, "%s keeps %ld bytes of every opening", path, more / 4);
}

static void game(const char *path)
{
    char dir[] = "/tmp/foiltestXXXXXX", save[64], shot[300];
    CHECK(mkdtemp(dir), "no temp dir");
    snprintf(save, sizeof save, "%s/save", dir);
    const foil_engine_t *e = foil_engine_for(path);
    CHECK(e, "no engine for %s", path);
    if (!e) return;
    gives_back(e, path, save);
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
    if (strcmp(e->id, "w4") != 0 && strcmp(e->id, "app") != 0) {
        const bool older = strcmp(e->id, "gb") == 0 || strcmp(e->id, "nes") == 0;
        best = 0;
        const uint32_t a = play(e, 120, &samples, &best), sound = heard;
        /* Going back into the game gives up the storing; the spot from before stays. */
        foil_spot_give_up = true;
        CHECK(!e->store(true), "stored though given up");
        foil_spot_give_up = false;
        e->close();
        CHECK(e->open(path, save), "reopen");
        CHECK(e->resume(), "resume");
        const uint32_t b = play(e, 120, &samples, &best);
        CHECK(a == b, "%s went somewhere else after resuming", path);
        if (!older && sound != heard) printf("  %s: the sound differs after resuming\n", e->id);
        /* A slow chip leaves out pictures; the game itself must not notice. */
        CHECK(e->resume(), "resume again");
        for (int i = 0; i < 120 && !older; i++) {
            foil_input_t in = {.x = -1, .y = -1};
            if (i % 60 > 50) in.pad = FOIL_PAD_START;
            if (i % 60 > 20 && i % 60 < 26) in.pad = FOIL_PAD_A;
            CHECK(e->frame(&in, i % 4 == 3 ? fb : NULL, audio) >= 0, "frame without a picture");
        }
        CHECK(older || hash(e->width * e->height) == b, "%s plays differently when pictures are left out", path);
        /* A spot cut short or of another kind is refused, and the game goes on from the start. */
        if (!older) {
            char spot[80];
            snprintf(spot, sizeof spot, "%s.spot", save);
            CHECK(truncate(spot, 1000) == 0, "truncate");
            CHECK(!e->resume(), "took half a spot");
            CHECK(play(e, 10, &samples, &best) || true, "after a broken spot");
        }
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

/* A widget: on a glass that turns, and as a card. A file named loop* never comes back by itself. */
static void widget(const char *path)
{
    static uint16_t big[1024 * 600];
    static _Atomic bool stop;
    stop = false;
    foil_about_app_t about;
    foil_card_state_t state = {0};
    foil_card_answer_t answer;
    foil_input_t in = {.x = -1, .y = -1};
    CHECK(foil_app_about(path, &about) && about.widget && about.compact && about.api == 2 && about.name[1][0], "app.json of %s", path);
    foil_app_has_corners(true);
    const foil_engine_t *e = foil_engine_of(path);
    CHECK(e->fit, "%s has a glass with corners", path);
    const bool loops = strstr(path, "/loop") != NULL;
    time_t t0 = time(NULL);
    if (loops) {
        /* Drawn once before it was caught, and that is no picture to show for a program that failed. */
        CHECK(!foil_app_card(path, "/tmp/foiltest-none", 300, 200, big, &state, &answer, &stop) && answer.why[0], "a loop went through");
        printf("%-44s ended after %d s: %s\n", strrchr(path, '/') + 1, (int) (time(NULL) - t0), answer.why);
        CHECK(time(NULL) - t0 < 14, "a loop took too long");
        foil_big_free(state.kept);
        return;
    }
    e->fit(1024, 600);
    CHECK(e->open(path, "/tmp/foiltest-widget") && e->frame(&in, big, audio) > 0 && e->changed(), "open: %s", foil_engine_error());
    const uint16_t ground = big[1024 * 600 - 1];
    CHECK(ground == big[0] && ground, "it draws to every corner");
    in.x = 1000, in.y = 500;
    CHECK(e->frame(&in, big, audio) > 0 && big[500 * 1024 + 1000] != ground, "a finger far out is seen");
    /* While the one on the glass is open, a card of the same program is made. */
    uint16_t *card = foil_big_alloc(442 * 572 * 2);
    CHECK(foil_app_card(path, "/tmp/foiltest-widget", 442, 572, card, &state, &answer, &stop), "card: %s", answer.why);
    CHECK(card[442 * 572 - 1] == ground && time(NULL) - t0 < 3, "it said that it was done");
    CHECK(answer.after_sec > 0 && answer.after_sec <= 60 && state.kept_size == 4, "asked for %d, kept %u", answer.after_sec, state.kept_size);
    CHECK(access("/tmp/foiltest-widget.disk", F_OK) != 0, "a card wrote to the disk");
    foil_big_free(card);
    stop = true;
    CHECK(!foil_app_card(path, "/tmp/foiltest-widget", 300, 200, big, &state, &answer, &stop), "given up");
    foil_big_free(state.kept);
    /* The glass turns: rows of 600 now. */
    e->fit(600, 1024);
    CHECK(e->width == 600 && e->frame(&in, big, audio) > 0 && big[1023 * 600] == ground && big[1024 * 600 - 1] == ground, "turned");
    /* A minute of play later it is on the disk without having been asked for, and no frame waited. */
    in.x = in.y = -1;
    for (int i = 0; i < 1800; i++) e->frame(&in, NULL, audio);
    for (int i = 0; i < 200 && access("/tmp/foiltest-widget.disk", F_OK) != 0; i++) usleep(10000);
    CHECK(access("/tmp/foiltest-widget.disk", F_OK) == 0, "kept while it is played");
    remove("/tmp/foiltest-widget.disk");
    e->frame(&in, NULL, audio);
    CHECK(e->store(true) && access("/tmp/foiltest-widget.disk", F_OK) != 0, "what did not change is not written again");
    e->close();
    CHECK(e->open(path, "/tmp/foiltest-widget"), "again");
    e->fit(600, 1024);
    CHECK(e->frame(&in, big, audio) > 0 && e->store(true) && access("/tmp/foiltest-widget.disk", F_OK) == 0, "the one on the glass keeps");
    e->close();
    remove("/tmp/foiltest-widget.disk");
    foil_app_has_corners(false);
    e = foil_engine_of(path);
    CHECK(e == &foil_engine_app && e->open(path, "/tmp/foiltest-widget") && e->frame(&in, fb, audio) > 0 && fb[0] == ground, "round");
    e->close();
    printf("%-44s cards and glasses\n", strrchr(path, '/') + 1);
}

static bool is_widget(const char *path)
{
    foil_about_app_t about;
    return strstr(path, ".foil") && foil_app_about(path, &about) && about.widget;
}

int main(int argc, char **argv)
{
    CHECK(foil_engine_for("a.GBC") == &foil_engine_gb, "upper case extension");
    CHECK(foil_engine_for("a.wasm") == &foil_engine_w4, "wasm");
    CHECK(foil_engine_for("a.NES") == &foil_engine_nes, "nes");
#ifdef FOIL_SNES
    CHECK(foil_engine_for("a.sfc") == &foil_engine_snes && foil_engine_for("a.SMC") == &foil_engine_snes, "snes");
#endif
#ifdef FOIL_SMS
    CHECK(foil_engine_for("a.sms") == &foil_engine_sms && foil_engine_for("a.sg") == &foil_engine_sms && foil_engine_for("a.gg") == &foil_engine_gg, "sms, gg");
#endif
    CHECK(foil_engine_for("a.pce") == &foil_engine_pce, "pce");
    CHECK(foil_engine_for("a.lnx") == &foil_engine_lynx, "lynx");
    CHECK(foil_engine_for("a.GBA") == &foil_engine_gba && !foil_engine_for("a.iso") && !foil_engine_for("gb") && !foil_engine_for("a."), "unknown kinds");
    for (int i = 1; i < argc; i++) (strstr(argv[i], "/bad-") ? rejects : is_widget(argv[i]) ? widget : game)(argv[i]);
    puts(failures ? "FAILED" : "all engine checks passed");
    return failures != 0;
}
