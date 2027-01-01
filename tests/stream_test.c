/*
 * Radio stations through a program that plays them (tests/widgets/radio), against tests/fake_radio.py.
 *   stream_test <radio.foil> <folder of the tests> <case or "all">
 *   stream_test <radio.foil> <folder of the tests> real <server> <path, or @path of a list>   a real one, for 20 seconds
 */
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "hub.h"
#include "port.h"
#include "port_net.h"
#include "widget_conf.h"

static char data[64];
const char *port_data_dir(void) { return data; }
port_card_t port_card(void) { return PORT_CARD_NONE; }
const char *port_card_dir(void) { return NULL; }
bool port_audio_open(void) { return false; }
void port_audio_write(const int16_t *stereo, int frames) { (void) stereo, (void) frames; }
void port_audio_close(void) {}
void port_card_usage(uint64_t *total, uint64_t *free_bytes) { *total = *free_bytes = 0; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 18u << 20, *free_bytes = 15u << 20; }
uint32_t port_update_size(void) { return 0; }
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent)) { (void) path, (void) sum, (void) progress; return false; }
uint64_t port_update_room(void) { return 0; }
bool port_update_go(void) { return false; }
void port_update_good(void) {}
void port_clock_set(int64_t seconds) { (void) seconds; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}
bool port_external_power(void) { return true; }
bool port_mic_open(void) { return false; }
int port_mic_read(int16_t *mono, int frames) { (void) mono, (void) frames; return 0; }
void port_mic_close(void) {}

static int checks, failures;
static const char *now = "";
#define CHECK(good, ...) do { checks++; if (!(good)) { failures++; printf("%s, line %d: ", now, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static struct said { int started, state, waited, played, fetched; } said;
static char pack[200], save[200], base[300];

/* How much of this tone is in one side, of all of it. */
static double share(const int16_t *s, int frames, int side, double hertz)
{
    double re = 0, im = 0, all = 1;
    for (int i = 0; i < frames; i++) {
        const double v = s[i * 2 + side], a = 2 * M_PI * hertz * i / 32000;
        re += v * cos(a), im += v * sin(a), all += v * v;
    }
    return (re * re + im * im) * 2 / (all * frames);
}

typedef struct {
    double left, right;  /* share of 440 Hz and of 1250 Hz, the middle one of all quarters of a second that were heard */
    double slowest;      /* one frame, ms */
    int quarters, loud;  /* frames of sound */
} heard_t;

static int by_size(const void *a, const void *b) { return (*(const double *) a > *(const double *) b) - (*(const double *) a < *(const double *) b); }

/* Plays for so long, as a game does. `pause` ms in the middle nobody asks for its sound. */
static heard_t play(const char *what, int ms, int pause)
{
    enum { QUARTER = 8000 };
    const foil_engine_t *e = &foil_engine_app;
    static uint16_t fb[466 * 466];
    static int16_t audio[4096 * 2], part[(QUARTER + 4096) * 2];
    static double left[200], right[200];
    heard_t h = {0};
    char disk[220], file[100];
    size_t size = 0;
    int have = 0;
    foil_conf_forget("radio.foil");
    snprintf(file, sizeof file, "%s/games/radio.foil", data);
    static char about[2000] = "{\"id\":\"radio-test\",\"permissions\":[\"net.local\",\"net.stream\"],\"allowed_hosts\":[\"radio.example\"],\"config_schema\":[{\"key\":\"base_url\",\"type\":\"url\"},{\"key\":\"what\",\"type\":\"text\"}]}";
    foil_conf_t *c = foil_conf_open("radio.foil", about);
    CHECK(foil_conf_set(c, "base_url", base) && foil_conf_set(c, "what", what), "conf");
    foil_conf_close(c);
    snprintf(disk, sizeof disk, "%s.disk", save);
    remove(disk);
    memset(&said, 0, sizeof said);
    if (!e->open(pack, save)) {
        CHECK(false, "open: %s", foil_engine_error());
        return h;
    }
    const foil_input_t in = {.x = -1, .y = -1};
    const int64_t began = port_us();
    int64_t due = began;
    for (int i = 0; port_us() - began < ms * 1000LL; i++) {
        if (pause && port_us() - began > ms * 500LL) usleep((useconds_t) pause * 1000), due = port_us(), pause = 0;
        const int64_t before = port_us();
        const int n = e->frame(&in, fb, audio);
        const double took = (double) (port_us() - before) / 1000;
        if (i > 2 && took > h.slowest) h.slowest = took;
        memcpy(part + have * 2, audio, (size_t) n * 4);
        have += n;
        for (int k = 0; k < n; k++) h.loud += audio[k * 2] != 0;
        if (have >= QUARTER) {
            int quiet = 0;
            for (int k = 0; k < QUARTER; k++) quiet += part[k * 2] == 0;
            if (quiet < QUARTER / 10 && h.quarters < 200) left[h.quarters] = share(part, QUARTER, 0, 440), right[h.quarters++] = share(part, QUARTER, 1, 1250);
            memmove(part, part + QUARTER * 2, (size_t) (have - QUARTER) * 4);
            have -= QUARTER;
        }
        due += 33333;
        const int64_t left_us = due - port_us();
        if (left_us > 0) usleep((useconds_t) left_us);
    }
    e->store(true);
    const int64_t closing = port_us();
    e->close();
    CHECK(port_us() - closing < 100000, "closing waits: %d ms", (int) ((port_us() - closing) / 1000));
    uint8_t *kept = foil_read_file(disk, sizeof said, &size);
    if (kept) memcpy(&said, kept, size);
    foil_big_free(kept);
    if (h.quarters) {
        qsort(left, (size_t) h.quarters, sizeof *left, by_size), qsort(right, (size_t) h.quarters, sizeof *right, by_size);
        h.left = left[h.quarters / 2], h.right = right[h.quarters / 2];
    }
    printf("%-9s started %d state %d waited %d played %d; %d quarters, 440 Hz %.2f, 1250 Hz %.2f, slowest frame %.1f ms\n", now, said.started, said.state, said.waited, said.played, h.quarters, h.left, h.right, h.slowest);
    return h;
}

#define SOUNDS(h, most_wait) do { \
        CHECK(said.started == 0 && said.state == FOIL_STREAM_PLAYS, "it plays"); \
        CHECK(said.waited < (most_wait), "waited for %d frames", said.waited); \
        CHECK((h).left > 0.8 && (h).right > 0.8, "each side has its tone: %.2f %.2f", (h).left, (h).right); \
        CHECK((h).slowest < 25, "a frame took %.1f ms", (h).slowest); \
    } while (0)

static char log_path[100];
static int times(const char *line)
{
    char text[300];
    int n = 0;
    FILE *f = fopen(log_path, "r");
    while (f && fgets(text, sizeof text, f)) text[strcspn(text, "\n")] = 0, n += !strcmp(text, line);
    if (f) fclose(f);
    return n;
}

/* Each case has a server of its own: what one asked for, and how long a live list has run, are not the next one's. */
static int all(char **argv)
{
    static const char *const CASES[] = {"mp3", "aac", "hls", "mp4", "led", "drops", "file", "pause", "denied", "away", "page"};
    enum { MOST = sizeof CASES / sizeof *CASES };
    pid_t runs[MOST];
    int wrong = 0;
    for (int i = 0; i < MOST; i++) if (!(runs[i] = fork())) execv("/proc/self/exe", (char *[]) {argv[0], argv[1], argv[2], (char *) CASES[i], NULL}), _exit(127);
    for (int i = 0; i < MOST; i++) {
        int end = 1;
        if (runs[i] < 0 || waitpid(runs[i], &end, 0) < 0 || end) wrong++, printf("case %s failed\n", CASES[i]);
    }
    printf("%d cases, %d failed\n", MOST, wrong);
    return wrong != 0;
}

int main(int argc, char **argv)
{
    char text[900];
    int two = 0, one = 0;
    if (argc < 4) return puts("stream_test <radio.foil> <tests> <case>"), 2;
    const char *which = argv[3];
    if (!strcmp(which, "all")) return all(argv);
    strcpy(data, "/tmp/foil-stream-XXXXXX");
    if (!mkdtemp(data)) return 2;
    snprintf(text, sizeof text, "mkdir %s/games %s/config %s/saves && cp '%s' %s/games/radio.foil", data, data, data, argv[1], data);
    if (system(text)) return 2;
    snprintf(pack, sizeof pack, "%s/games/radio.foil", data);
    snprintf(save, sizeof save, "%s/saves/radio", data);
    snprintf(log_path, sizeof log_path, "%s/log", data);
    snprintf(text, sizeof text, "exec python3 '%s/fake_radio.py' '%s' 2>%s", argv[2], argv[2], log_path);
    FILE *server = popen(text, "r");
    if (!server || fscanf(server, "%d %d", &one, &two) != 2) return puts("no server"), 2;
    snprintf(base, sizeof base, "http://127.0.0.1:%d", one);
    foil_net_start();
    for (int i = 0; i < 100 && foil_wifi_state() != FOIL_WIFI_UP; i++) usleep(20000);
    heard_t h;
#define CASE(name) if ((now = name) && !strcmp(which, name))
    if (!strcmp(which, "real") && argc > 5) {
        now = "real";
        snprintf(base, sizeof base, "%s", argv[4]);
        h = play(argv[5], 20000, 0);
        CHECK(said.state == FOIL_STREAM_PLAYS && said.waited < 150 && h.loud > 32000 * 13, "it plays: %d, waited %d, %d frames", said.state, said.waited, h.loud);
    }
    CASE("mp3") {
        h = play("/live.mp3", 12000, 0); /* 20 KB a second: well over 64 KB */
        SOUNDS(h, 30);
        usleep(700000);
        CHECK(times("left /live.mp3") == 1, "the connection is closed after the program");
    }
    CASE("aac") {
        h = play("/live.aac", 6000, 0);
        SOUNDS(h, 40);
    }
    CASE("hls") {
        h = play("@/list.pls", 16000, 0);
        CHECK(said.fetched == 1, "the list");
        SOUNDS(h, 60);
        CHECK(times("/hls/low/live.m3u8") >= 4, "the list is read again: %d", times("/hls/low/live.m3u8"));
        CHECK(times("/hls/master.m3u8") == 1, "and it holds: %d", times("/hls/master.m3u8"));
    }
    CASE("mp4") {
        h = play("@/mp4.m3u", 9000, 0);
        SOUNDS(h, 60);
        CHECK(times("/mp4/init.mp4") == 1, "its beginning once: %d", times("/mp4/init.mp4"));
    }
    CASE("led") {
        h = play("/on", 5000, 0);
        SOUNDS(h, 40);
    }
    CASE("drops") {
        h = play("/drops.mp3", 16000, 0);
        CHECK(times("/drops.mp3") >= 3 && h.loud > 32000 * 10, "it is asked again: %d, %d frames", times("/drops.mp3"), h.loud);
    }
    CASE("file") {
        h = play("/file.mp3", 8000, 0);
        CHECK(said.state == FOIL_STREAM_OFF && times("/file.mp3") == 1, "a file has an end: %d", said.state);
        CHECK(h.loud > 32000, "and is heard to it: %d", h.loud);
    }
    CASE("pause") {
        h = play("/live.mp3", 9000, 5000);
        CHECK(said.state == FOIL_STREAM_OFF && times("left /live.mp3") == 1, "a pause ends it: %d", said.state);
    }
    CASE("denied") {
        play("http://radio.example/a", 300, 0);
        CHECK(said.started == FOIL_STREAM_DENIED, "an allowed host without https: %d", said.started);
        play("https://thieves.example/a", 300, 0);
        CHECK(said.started == FOIL_STREAM_DENIED, "a stranger: %d", said.started);
        snprintf(text, sizeof text, "http://127.0.0.1:%d/live.mp3", two);
        play(text, 300, 0);
        CHECK(said.started == FOIL_STREAM_DENIED, "another port, that no list has: %d", said.started);
    }
    CASE("away") {
        play("/away", 4000, 0);
        CHECK(said.started == 0 && said.state == FOIL_STREAM_ERROR && !said.played, "into the home: %d", said.state);
        CHECK(times("/live.mp3") == 0, "and nobody went there");
    }
    CASE("page") {
        play("/page", 4000, 0);
        CHECK(said.state == FOIL_STREAM_ERROR && !said.played, "a page: %d", said.state);
        play("/nothing", 4000, 0);
        CHECK(said.state == FOIL_STREAM_ERROR && !said.played, "refused: %d", said.state);
    }
    snprintf(text, sizeof text, "fuser -k %d/tcp >/dev/null 2>&1; rm -r '%s'", one, data);
    if (system(text)) failures += 0;
    printf("%d checks, %d failed\n", checks, failures);
    fflush(stdout);
    _exit(failures != 0);
}
