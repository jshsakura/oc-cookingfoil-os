/*
 * The hub client against tests/fake_hub.py, with the real HTTP of the PC port.
 * Run without arguments: it starts the fake, goes through a first day of use, then runs
 * itself again on the same data to check what was kept.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "card.h"
#include "changes.h"
#include "hub.h"
#include "hub_blue.h"
#include "hub_about.h"
#include "hub_chat.h"
#include "hub_speak.h"
#include "hub_voice.h"
#include "net_console.h"
#include "port.h"
#include "port_net.h"

#define SMALL_SIZE (32 * 1024)

static char data[200];
static uint64_t free_space = 15u << 20;
static volatile int64_t clock_was_set;
static int failures;

const char *port_data_dir(void) { return data; }
static char card[300];
static bool card_in;
port_card_t port_card(void) { return card_in ? PORT_CARD_IN : PORT_CARD_NONE; }
const char *port_card_dir(void) { return card_in ? card : NULL; }
void port_card_usage(uint64_t *total, uint64_t *free_bytes) { *total = 59ull << 30, *free_bytes = 58ull << 30; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 18u << 20, *free_bytes = free_space; }
/* A system of 5000 bytes, all sevens. */
static bool keep_fails, went;
static int said_good;
uint32_t port_update_size(void) { return 5000; }
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent))
{
    FILE *f = keep_fails ? NULL : fopen(path, "wb");
    if (!f) return false;
    for (int i = 0; i < 5000; i++) fputc(7, f);
    progress(100);
    memset(sum, 0xab, 32);
    return fclose(f) == 0;
}
uint64_t port_update_room(void) { return free_space; }
bool port_update_go(void) { return went = true; }
void port_update_good(void) { said_good++; }
void port_clock_set(int64_t seconds) { clock_was_set = seconds; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

/* The radio. Off `board`, it is the PC port's: always online. */
static volatile bool board, form_waiting, form_hub_only;
static volatile port_wifi_state_t radio;
static char joined[33];

const char *__real_port_wifi_fixed_name(void);
port_wifi_state_t __real_port_wifi_state(void);
bool __real_port_setup_submitted(port_setup_form_t *form);
const char *__wrap_port_wifi_fixed_name(void) { return board ? NULL : __real_port_wifi_fixed_name(); }
port_wifi_state_t __wrap_port_wifi_state(void) { return board ? radio : __real_port_wifi_state(); }
void __wrap_port_wifi_join(const char *name, const char *password)
{
    (void) password;
    snprintf(joined, sizeof joined, "%s", name);
    radio = PORT_WIFI_JOINING;
}
/* What the radio hears, once the test says it can. */
static volatile bool ears, nameless, faint; /* faint: only a long listen hears anything */
static volatile int near_home, near_phone, listens, quick_listens;
bool __wrap_port_wifi_listen(const char names[][33], int count, int8_t *signal, bool *veiled, port_listen_t how)
{
    if (!board || !ears) return false;
    how == PORT_LISTEN_THERE ? quick_listens++ : listens++;
    for (int i = 0; i < count; i++) signal[i] = (int8_t) (!strcmp(names[i], "home") ? near_home : !strcmp(names[i], "phone") ? near_phone : 0);
    for (int i = 0; faint && how != PORT_LISTEN_LONG && i < count; i++) signal[i] = 0;
    *veiled = nameless;
    return true;
}
void __real_port_wifi_leave(void);
void __wrap_port_wifi_leave(void) { if (board) radio = PORT_WIFI_OFF; else __real_port_wifi_leave(); }
static volatile bool on_battery;
bool port_external_power(void) { return !on_battery; }
bool __wrap_port_setup_submitted(port_setup_form_t *form)
{
    if (!form_waiting) return __real_port_setup_submitted(form);
    form_waiting = false;
    *form = (port_setup_form_t){.wifi = "home", .password = "made-up", .hub = "hub.example.com/"};
    if (form_hub_only) *form = (port_setup_form_t){.hub = "other.example.com"};
    return true;
}

/* The microphone: a voice for so many reads, then a room that is not quite silent. */
static int mic_reads, mic_voice;
static bool mic_open, mic_silent;
bool port_mic_open(void) { mic_reads = 0; return mic_open = true; }
int port_mic_read(int16_t *mono, int frames)
{
    const int loud = mic_silent ? 0 : mic_reads++ < mic_voice ? 4000 : 40;
    for (int i = 0; i < frames; i++) mono[i] = (int16_t) (i / 20 % 2 ? loud : -loud);
    usleep(200);
    return frames;
}
void port_mic_close(void) { mic_open = false; }
/* The speaker: how many blocks of a voice it was given, whether in their order, and that nobody plays into a closed one. */
static _Atomic bool horn, horn_broken;
static _Atomic int heard_blocks, heard_wrong, horn_ms;
bool port_audio_open(void) { if (horn_broken || horn) return false; return horn = true; }
void port_audio_write(const int16_t *stereo, int frames)
{
    if (frames != 1010) return;
    if (!horn || stereo[2] != ++heard_blocks) heard_wrong++;
    if (horn_ms) usleep(horn_ms * 1000);
}
void port_audio_close(void) { horn = false; }
static void check(bool good, const char *what)
{
    printf("%-52s %s\n", what, good ? "ok" : "WRONG");
    failures += !good;
}

#define WAIT(condition)                                              \
    do {                                                             \
        for (int waited = 0; waited < 500 && !(condition); waited++) \
            usleep(10000);                                           \
    } while (0)

static void hear(void)
{
    foil_voice_begin(true);
    WAIT(foil_voice_state() >= FOIL_VOICE_DONE);
}

static long file_size(const char *name)
{
    char path[300];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", data, name);
    return stat(path, &st) == 0 ? (long) st.st_size : -1;
}

static bool file_holds_pattern(const char *name)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", data, name);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    long at = 0;
    int c;
    bool same = true;
    while ((c = fgetc(f)) != EOF) same &= c == (int) (at++ & 255);
    fclose(f);
    return same && at == SMALL_SIZE;
}

static bool first_line_is(const char *name, const char *want)
{
    char path[300], line[100] = "";
    snprintf(path, sizeof path, "%s/%s", data, name);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    fclose(f);
    line[strcspn(line, "\r\n")] = 0;
    return !strcmp(line, want);
}

static int find(const char *name)
{
    for (int i = 0; i < foil_store_count(); i++) {
        if (!strcmp(foil_store_item(i)->name, name)) return i;
    }
    return -1;
}

/* How often the hub was asked for a list so far, and how often it said nothing changed. */
static bool sentence(const char *text);
static int asked(int *same)
{
    char path[300], line[8];
    int all = 0;
    snprintf(path, sizeof path, "%s/asked", data);
    FILE *f = fopen(path, "r");
    *same = 0;
    while (f && fgets(line, sizeof line, f)) all++, *same += !strcmp(line, "304\n");
    if (f) fclose(f);
    return all;
}

/* Makes the kept list of every system look this many seconds old. The time comes after four numbers of four bytes. */
static void age_list(int seconds)
{
    char path[300];
    snprintf(path, sizeof path, "%s/config/shop-all-0.bin", data);
    FILE *f = fopen(path, "r+b");
    const int64_t at = time(NULL) - seconds;
    if (!f) return;
    fseek(f, 16, SEEK_SET);
    fwrite(&at, sizeof at, 1, f);
    fclose(f);
}

/* Opening a list, and what it cost the hub. */
static void kept_lists(void)
{
    int same, same_before;
    const int before = asked(&same_before);
    foil_store_open("*", "");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 3, "a list seen before is there at once");
    check(foil_store_item(0)->size && foil_store_item(0)->id[0] && foil_store_total() == 6, "with all that was known of it");
    usleep(400000);
    check(asked(&same) == before, "and within half an hour the hub is not asked");

    age_list(29 * 60);
    foil_store_open("*", "");
    usleep(400000);
    check(asked(&same) == before, "nor after 29 minutes");
    age_list(31 * 60);
    foil_store_open("*", "");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 3, "an older one is shown at once too");
    WAIT(asked(&same) == before + 1);
    usleep(200000);
    check(asked(&same) == before + 1 && same == same_before + 1 && !foil_store_settle(), "the hub says nothing changed, and nothing does");
    foil_store_open("*", "");
    usleep(400000);
    check(asked(&same) == before + 1, "which is good for another half hour");

    char path[300];
    snprintf(path, sizeof path, "%s/more", data);
    FILE *f = fopen(path, "w");
    if (f) fclose(f);
    age_list(31 * 60);
    foil_store_open("*", "");
    usleep(500000);
    check(foil_store_count() == 3 && find("새 게임") < 0, "a newer list waits while the old one is in use");
    check(foil_store_settle() && foil_store_count() == 4 && find("새 게임") >= 0, "and is put in its place when asked");
    remove(path);
    foil_store_refresh();
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_count() == 3, "a refresh by hand asks right away");

    board = true;
    radio = PORT_WIFI_FAILED;
    foil_store_open("*", "");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 3, "without a network the kept list is still there");
    board = false;
    snprintf(path, sizeof path, "%s/config/shop-all-0.bin", data);
    if (truncate(path, 150) != 0) puts("not cut");
    foil_store_open("*", "");
    check(foil_store_state() == FOIL_STORE_LOADING, "half a file is not taken for a list");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_count() == 3, "it is fetched again");

    snprintf(path, sizeof path, "%s/config/shop-gb-0.bin", data);
    remove(path);
    foil_store_shelf("gb", FOIL_BY_RATING);
    WAIT(foil_store_state() == FOIL_STORE_READY);
    foil_store_open("gb", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    usleep(100000);
    foil_store_shelf("gb", FOIL_BY_RATING);
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() > 0, "a list opened for the first time leaves the kept shelf alone");
    foil_store_open("*", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
}

static foil_update_t update_now(void)
{
    foil_update_t u;
    foil_update_state(&u);
    return u;
}

static void write_step(const char *step)
{
    char path[300];
    snprintf(path, sizeof path, "%s/config/update.conf", data);
    FILE *f = fopen(path, "w");
    fprintf(f, "%s\nnew=x\nold=y\n", step);
    fclose(f);
}

/* The way breaks off again and again: each try goes on behind the last, and one that cannot starts anew. */
static void update_breaks(const char *how)
{
    char path[300];
    foil_update_settle();
    foil_update_check();
    WAIT(!update_now().checking && update_now().ready);
    snprintf(path, sizeof path, "%s/%s", data, how);
    FILE *f = fopen(path, "w");
    if (f) fclose(f);
    foil_update_start();
    WAIT(update_now().progress < 0);
    check(update_now().staged && !update_now().error && file_size("update/new.bin") == 508, how);
    remove(path);
}

/* A hub that keeps one waiting: the check ends by itself, can be asked for again, and never spins on. */
static void update_late(void)
{
    char path[300];
    foil_update_settle();
    snprintf(path, sizeof path, "%s/sleeps", data);
    FILE *f = fopen(path, "w");
    if (f) fclose(f);
    const int64_t began = port_us();
    foil_update_check();
    WAIT(!update_now().checking);
    const int64_t took = port_us() - began;
    check(update_now().failed && update_now().why && took > 1000000 && took < 3000000, "a check that hangs gives up");
    remove(path);
    WAIT(update_now().ready);
    check(!update_now().checking && !update_now().failed, "an answer that comes late is taken");
    foil_update_check();
    WAIT(!update_now().checking);
    check(update_now().ready, "and the next check goes well");
}

static void mark(const char *name, bool on)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", data, name);
    FILE *f = on ? fopen(path, "w") : NULL;
    if (f) fclose(f);
    if (!on) remove(path);
}

/* Given up in the middle, and asked for once more by hand: what came is not fetched a second time. */
static void update_goes_on(void)
{
    foil_update_settle();
    foil_update_check();
    WAIT(!update_now().checking && update_now().ready);
    mark("stalls", true);
    foil_update_start();
    WAIT(update_now().progress < 0);
    check(!update_now().staged && update_now().error && file_size("update/new.bin") == 100, "an update given up in the middle keeps what came");
    mark("stalls", false);
    mark("cuts", true);
    foil_update_start();
    WAIT(update_now().progress < 0);
    check(update_now().staged && !update_now().error && file_size("update/new.bin") == 508 && file_size("went-on") == 0, "and the next press goes on from there");
    mark("cuts", false);
    mark("went-on", false);
}

static int ranges(void)
{
    char path[300], line[40];
    int n = 0;
    snprintf(path, sizeof path, "%s/ranges", data);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) n++;
    if (f) fclose(f);
    remove(path);
    return n;
}

/* The way of a game breaks off: it goes on behind what came, and never glues two files together. */
static void fetch_breaks(int item, const char *how, int asks, bool arrives)
{
    const int came = foil_store_arrivals();
    ranges();
    mark(how, true);
    check(foil_store_get(item), how);
    WAIT(foil_store_getting() < 0);
    mark(how, false);
    const int asked_now = ranges();
    if (asked_now != asks) printf("asked %d times\n", asked_now);
    check(foil_store_getting() < 0 && foil_store_arrivals() == came + arrives && asked_now == asks, arrives ? "and arrives all the same" : "is given up in the end");
}

/* The hub gets another version between the look and the download: the wrong one is never kept,
 * and the right one is there in the end without anyone asking twice. */
static void update_changes(void)
{
    char path[300];
    foil_update_settle();
    foil_update_check();
    WAIT(!update_now().checking && update_now().ready);
    snprintf(path, sizeof path, "%s/newer", data);
    FILE *f = fopen(path, "w");
    if (f) fclose(f);
    check(foil_update_start(), "asked for while the hub changes");
    WAIT(update_now().progress < 0);
    check(update_now().staged && !update_now().error && !strcmp(update_now().version, "1.9") && file_size("update/new.bin") == 508, "and the new one is what comes");
    remove(path);
}

static foil_update_t update_now(void);

/* Home and a phone's hotspot: whichever is there is joined, and nobody has to ask for it. */
static void slots(void)
{
    char name[33];
    board = true, radio = PORT_WIFI_UP;
    foil_settings.wifi = FOIL_WIFI_STAYS;
    foil_net_join("home", "made-up");
    WAIT(!strcmp(joined, "home"));
    radio = PORT_WIFI_UP, usleep(200000);
    foil_net_join("phone", "made-up too");
    WAIT(!strcmp(joined, "phone"));
    radio = PORT_WIFI_UP, usleep(200000);
    check(foil_wifi_spots() == 2 && !strcmp(foil_wifi_name(), "phone") && foil_wifi_spot(1, name) && !strcmp(name, "home"), "a second network is kept beside the first");
    radio = PORT_WIFI_FAILED;
    WAIT(!strcmp(joined, "home"));
    check(foil_wifi_state() == FOIL_WIFI_JOINING, "the one is gone, so the other is tried at once");
    radio = PORT_WIFI_UP, usleep(200000);
    check(foil_wifi_state() == FOIL_WIFI_UP && !strcmp(foil_wifi_name(), "home") && !foil_wifi_missed()[0], "and it is the one in use");
    joined[0] = 0;
    foil_net_join("phone", "");
    WAIT(!strcmp(joined, "phone"));
    radio = PORT_WIFI_FAILED;
    WAIT(!strcmp(joined, "home"));
    check(!strcmp(foil_wifi_missed(), "phone") && foil_wifi_spots() == 2, "one asked for by hand that is not there is told");

    /* none of them is there */
    radio = PORT_WIFI_FAILED;
    WAIT(foil_wifi_state() == FOIL_WIFI_FAILED);
    check(foil_wifi_state() == FOIL_WIFI_FAILED, "with none of them there it is given up for now");
    check(!update_now().ready, "and without a network no version is the newest");
    joined[0] = 0;
    foil_update_check();
    WAIT(joined[0]);
    check(joined[0] && update_now().checking, "asking for a new version tries them again");
    radio = PORT_WIFI_FAILED, usleep(200000);
    radio = PORT_WIFI_FAILED;
    WAIT(!update_now().checking);
    check(update_now().failed && !update_now().ready && update_now().why && strstr(update_now().why, "Wi-Fi"), "and says that there is no network, not that this is the newest");

    for (int i = 0; i < 6; i++) {
        snprintf(name, sizeof name, "more-%d", i);
        foil_net_join(name, "x");
    }
    check(foil_wifi_spots() == FOIL_SPOTS && !strcmp(foil_wifi_name(), "more-5"), "no more than five are kept");
    usleep(300000);
    char path[300], line[200];
    int kept = 0;
    snprintf(path, sizeof path, "%s/config/net.conf", data);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) kept += !strncmp(line, "wifi", 4);
    if (f) fclose(f);
    check(kept == FOIL_SPOTS, "all of them are written down");
    for (int i = 5; i > 0; i--) snprintf(name, sizeof name, "more-%d", i), foil_wifi_drop(name);
    check(foil_wifi_spots() == 0 && foil_wifi_state() == FOIL_WIFI_NONE, "and each can be forgotten");
    foil_net_join("home", "made-up");
    foil_settings.wifi = FOIL_WIFI_SAVES;
    board = false;
}

/* The saved ones that are here are heard first, so nobody waits for one that is not. */
static void heard(void)
{
    board = ears = true;
    foil_settings.wifi = FOIL_WIFI_STAYS;
    for (int i = 0; i < 3; i++) foil_net_join((const char *[]) {"away", "phone", "home"}[i], "x");
    WAIT(!strcmp(joined, "home"));
    radio = PORT_WIFI_UP, usleep(200000);
    /* saved: home, phone, away */
    near_home = near_phone = 0, joined[0] = 0, radio = PORT_WIFI_FAILED;
    WAIT(foil_wifi_state() == FOIL_WIFI_FAILED);
    check(foil_wifi_state() == FOIL_WIFI_FAILED && !joined[0], "listening: with none of them here nothing is tried in vain");
    check(foil_wifi_spots() == 3 && !strcmp(foil_wifi_name(), "home"), "and their order stays");

    near_phone = -60;
    usleep(2200000);
    const int64_t since = port_us();
    foil_net_use();
    WAIT(!strcmp(joined, "phone"));
    check(!strcmp(joined, "phone") && port_us() - since < 1000000, "wanted again, the one that is here is joined at once");
    radio = PORT_WIFI_UP, usleep(200000);

    /* lost for a moment, with both here */
    near_home = -40, joined[0] = 0, radio = PORT_WIFI_FAILED;
    WAIT(joined[0]);
    check(!strcmp(joined, "phone"), "one that was only lost is taken again before a stronger one");
    joined[0] = 0, radio = PORT_WIFI_FAILED;
    WAIT(joined[0]);
    check(!strcmp(joined, "home"), "and when it cannot be joined the other one is");
    radio = PORT_WIFI_UP, usleep(200000);

    near_home = -88, joined[0] = 0, radio = PORT_WIFI_FAILED;
    WAIT(joined[0]);
    check(!strcmp(joined, "phone"), "one that is hardly heard comes after a good one");
    radio = PORT_WIFI_UP, usleep(200000);

    /* a game ends: only the place of the last one is listened to */
    const int all = listens, quick = quick_listens;
    joined[0] = 0;
    foil_net_rest(true), usleep(200000), foil_net_rest(false);
    WAIT(joined[0]);
    check(!strcmp(joined, "phone") && quick_listens == quick + 1 && listens == all, "back from a game it looks only where the last one was");
    radio = PORT_WIFI_UP, usleep(200000);

    faint = true, joined[0] = 0, radio = PORT_WIFI_FAILED;
    WAIT(joined[0]);
    check(!strcmp(joined, "phone"), "one that a short listen misses is found by a longer one");
    faint = false, radio = PORT_WIFI_UP, usleep(200000);

    near_home = near_phone = 0, nameless = true, joined[0] = 0, radio = PORT_WIFI_FAILED;
    WAIT(joined[0]);
    check(joined[0], "with a nameless one nearby they are asked for by name");
    ears = nameless = false;
    foil_wifi_drop("away"), foil_wifi_drop("phone"), foil_wifi_drop("home");
    foil_net_join("home", "made-up");
    foil_settings.wifi = FOIL_WIFI_SAVES;
    board = false;
}

/* A new version of this system: fetched, checked, and the old one put beside it before anything is started. */
static void update(void)
{
    foil_update_check();
    WAIT(!update_now().checking && update_now().ready);
    check(update_now().available && !strcmp(update_now().version, "1.4") && update_now().progress < 0, "update: the hub has another version");
    const uint64_t room = free_space;
    free_space = 100000;
    check(foil_update_start(), "it can be asked for");
    WAIT(update_now().progress < 0);
    check(!update_now().staged && update_now().error && file_size("update/new.bin") < 0, "without the room nothing is fetched");
    free_space = 526000;
    check(foil_update_start(), "with room for one");
    WAIT(update_now().progress < 0);
    check(update_now().staged && file_size("update/new.bin") == 508 && file_size("update/old.bin") < 0, "update: only the new one is put down");
    foil_update_settle();
    free_space = room;
    keep_fails = true;
    foil_update_start();
    WAIT(update_now().progress < 0);
    check(!update_now().staged && update_now().error && file_size("update/new.bin") < 0 && file_size("config/update.conf") < 0, "without a copy of the old one nothing goes on");
    keep_fails = false;
    check(foil_update_start() && !foil_update_start(), "asked for once");
    WAIT(update_now().progress < 0);
    check(update_now().staged && !update_now().error && !went, "then it waits to be started");
    foil_update_check();
    for (int waited = 0; waited < 100 && update_now().checking; waited++) usleep(10000);
    check(!update_now().checking && !update_now().failed && update_now().staged, "asked again meanwhile, the check ends and nothing is lost");
    check(file_size("update/new.bin") == 508 && file_size("update/old.bin") == 5000 && file_size("config/update.conf") > 200, "with both files and what to do");
    check(foil_update_go() && went, "and starts the updater");

    const char *words = foil_update_settle();
    check(said_good == 2 && words && strstr(words, "This is\nstill the old"), "an update that was never written is told");
    check(file_size("update/new.bin") < 0 && file_size("update/old.bin") < 0 && file_size("config/update.conf") < 0, "and nothing is left");
    write_step("step=trying");
    words = foil_update_settle();
    check(words && strstr(words, "The update is in"), "one that works too");
    write_step("step=restored");
    words = foil_update_settle();
    check(words && strstr(words, "one is back"), "and one that went back");
    check(!foil_update_settle() && said_good == 5, "and then nothing more");
    update_late();
    update_changes();
    update_goes_on();
    update_breaks("cuts");
    update_breaks("whole");
}

/* The hub's own list of apps for this kind of device. */
static void homebrew(void)
{
    int same, same_before;
    char path[300];
    foil_store_shelf("w4", FOIL_BY_AGE);
    WAIT(foil_store_state() == FOIL_STORE_READY);
    usleep(100000);
    check(foil_store_count() == 4 && find("Firm") < 0, "homebrew: without what is too big, for another device, or the system itself");
    const int before = asked(&same_before);
    foil_store_shelf("w4", FOIL_BY_RATING);
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 4, "one answer is every order of it");
    foil_store_open("w4", "SNA");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 1, "and is searched on the device");
    foil_store_open("w4", "");
    check(foil_store_count() == 4 && asked(&same) == before, "none of which asks the hub");
    /* The store shows it as the cartridges, which are games whatever is said of them, and the apps, which are every .foil,
       and each says what it is for. */
    foil_store_open("brew", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_count() == 3 && find("Whole glass") < 0 && find("Snake") >= 0 && find("Bad sum") >= 0, "the cartridges are a list of their own");
    snprintf(path, sizeof path, "%s/config/shop-alearn-0.bin", port_home_dir());
    foil_write_file(path, (const uint8_t *) "old", 3);
    foil_store_open("apps", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_count() == 1 && find("Whole glass") == 0 && foil_store_item(0)->kind == FOIL_KIND_HOMEBREW && foil_store_item(0)->shelf == FOIL_SHELF_LIFE, "the apps are one list, and each says what it is for");
    check(access(path, F_OK) != 0, "the lists each kind had before are cleared away");
    foil_store_open("brew", "");
    foil_store_open("apps", "");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 1 && foil_store_item(0)->shelf == FOIL_SHELF_LIFE, "which the kept list still says");
    foil_store_open("w4", "");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 4, "while all of it stays one list for what looks for a newer one");
    char shelves[300];
    snprintf(shelves, sizeof shelves, "%s/config/apps.txt", port_home_dir());
    size_t kept = 0;
    uint8_t *lines = foil_read_file(shelves, 4096, &kept);
    check(lines && kept > 8 && !memcmp(lines + kept - 3, "\t4\n", 3) && memchr(lines, '\n', kept) == lines + kept - 1, "what each app is for is written down for those that are here");
    foil_big_free(lines);

    foil_change_t news[FOIL_CHANGES];
    int count;
    char *said = foil_changes_read(news, &count);
    check(count == 2 && !strcmp(news[0].version, "1.9") && !strcmp(news[0].text, "가나\n둘째") && !strcmp(news[1].version, "1.8"), "what each version of the firmware brought is kept, without what says nothing");
    foil_big_free(said);

    const int one = find("Snake"), two = find("가나 게임");
    char file[112];
    snprintf(file, sizeof file, "%s", foil_store_item(one)->file);
    check(strcmp(file, foil_store_item(two)->file) && strstr(file, ".wasm"), "two called cart.wasm are two files");
    foil_about_t about;
    foil_about_open(file, foil_store_item(one)->id, "Snake");
    check(!foil_about_read(&about) && !strcmp(about.version, "1.1") && !strcmp(about.developer, "누군가") && about.released == 20261201 &&
          strstr(about.text, "Snake"), "its page is there without asking");
    check(foil_store_get(one), "a cartridge is fetched");
    WAIT(foil_store_getting() < 0);
    fetch_breaks(find("Whole glass"), "pieces", 6, true);
    foil_library_scan();
    snprintf(path, sizeof path, "games/%s", file);
    check(file_size(path) == 508 && foil_store_item(one)->have, "and arrives");
    /* The one that is here was another once: got again it takes its place, and the save beside it stays. */
    char sum[300], save[300];
    snprintf(sum, sizeof sum, "info/%s.sum", file);
    check(file_size(sum) == 32 && !foil_store_item(one)->newer && !foil_store_app_newer(file) && foil_store_next_newer(0) < 0, "what was just got is the newest");
    char full[400];
    snprintf(full, sizeof full, "%s/%s", port_data_dir(), sum);
    foil_write_file(full, "another sum of thirty-two bytes!", 32);
    foil_library_scan();
    check(foil_store_item(one)->newer && foil_store_app_newer(file) && foil_store_next_newer(0) == one && foil_store_find(file) == one, "one of another sum is told to be old");
    snprintf(full, sizeof full, "%s/%s", port_data_dir(), path);
    foil_write_file(full, "old", 3);
    snprintf(full, sizeof full, "%s/%s", port_data_dir(), sum);
    remove(full);
    foil_library_scan();
    check(foil_store_item(one)->newer, "and one of another size, with no sum kept");
    snprintf(save, sizeof save, "saves/%s.sav", file);
    snprintf(full, sizeof full, "%s/%s", port_data_dir(), save);
    foil_write_file(full, "kept", 4);
    check(foil_store_get(one), "it is got over the old one");
    WAIT(foil_store_getting() < 0);
    foil_library_scan();
    check(file_size(path) == 508 && !foil_store_item(one)->newer && file_size(save) == 4, "and is the newest, with its save");
    remove(full);
    const int whole = find("Whole glass");
    snprintf(file, sizeof file, "%s", foil_store_item(whole)->file);
    check(strstr(file, ".foil") && foil_store_get(whole), "a .foil is fetched, larger than a cartridge may be");
    WAIT(foil_store_getting() < 0);
    foil_library_scan();
    snprintf(path, sizeof path, "games/%s", file);
    check(file_size(path) == 8 + 256 * 1200 && foil_store_item(whole)->have, "and arrives whole");
    const int bad = find("Bad sum");
    snprintf(path, sizeof path, "games/%s", foil_store_item(bad)->file);
    foil_store_get(bad);
    WAIT(foil_store_getting() < 0);
    check(file_size(path) == -1 && sentence(foil_hub_error()), "one with another sum is thrown away");

    foil_store_open("music", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_count() == 1 && foil_store_item(0)->kind == FOIL_KIND_SONG && !foil_store_item(0)->have, "songs are a list of their own");
    check(foil_store_get(0), "one is fetched");
    WAIT(foil_store_getting() < 0);
    snprintf(file, sizeof file, "%s", foil_store_item(0)->file);
    snprintf(path, sizeof path, "music/%s", file);
    check(file_size(path) == 508 && foil_store_item(0)->have, "into the music folder");
    snprintf(path, sizeof path, "music/%s.name", file);
    check(file_size(path) == -1 && foil_song_path(file, NULL, 0) && !foil_song_path("none.opus", NULL, 0), "with nothing beside it");

    foil_store_open("*", "a");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(find("Snake") >= 0, "a search through everything finds homebrew too");
}

/* A sentence for a person, and not a code or nothing. */
static bool sentence(const char *text) { return text[0] >= 'A' && text[0] <= 'Z' && strchr(text, ' '); }

static int again(void)
{
    foil_library_scan();
    foil_net_start();
    check(foil_hub_state() == FOIL_HUB_READY, "after a restart the device is still paired");
    foil_store_open("*", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 3, "the kept token opens the store");
    const int small = find("작은 게임");
    check(small >= 0 && foil_store_item(small)->have, "a fetched game is marked as here");
    check(file_size("games/left.gb.part") == -1, "a half fetched game from before is removed");
    return failures != 0;
}

/* The settings file is read here, and it hands its touch correction to a board that is not in this test. */
void port_touch_trim(const int trim[4]) { (void) trim; }

/* What an iPhone answers with, in Seoul, in New York in summer, and with nothing about the zone. */
static void phone_time(void)
{
    static const uint8_t seoul[10] = {0xea, 0x07, 12, 27, 11, 20, 30, 7}, zone[2] = {36, 0};
    static const uint8_t york[10] = {0xea, 0x07, 7, 1, 0, 0, 0, 3}, summer[2] = {(uint8_t) -20, 4};
    static const uint8_t never[10] = {0};
    int64_t t = 0;
    check(foil_blue_time(seoul, 10, zone, 2, &t) && t == 1798338030, "a phone's clock and zone make the time");
    check(foil_blue_time(york, 10, summer, 2, &t) && t == 1782878400, "summer time counts too");
    char before[64] = "";
    if (getenv("TZ")) snprintf(before, sizeof before, "%s", getenv("TZ"));
    setenv("TZ", "KST-9", 1), tzset();
    check(foil_blue_time(seoul, 10, NULL, 0, &t) && t == 1798338030, "without a zone it is the device's own");
    if (before[0]) setenv("TZ", before, 1);
    else unsetenv("TZ");
    tzset();
    check(!foil_blue_time(never, 10, zone, 2, &t) && !foil_blue_time(seoul, 5, zone, 2, &t), "a phone that does not know is not believed");
}

int main(int argc, char **argv)
{
    srand((unsigned) time(NULL));
    if (argc > 2 && !strcmp(argv[1], "again")) {
        snprintf(data, sizeof data, "%s", argv[2]);
        return again();
    }

    phone_time();
    snprintf(data, sizeof data, "/tmp/foil-hub-XXXXXX");
    if (!mkdtemp(data)) return 2;
    char path[300];
    static const char *const folders[] = {"games", "saves", "config"};
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", data, folders[i]);
        mkdir(path, 0700);
    }

    int out[2];
    if (pipe(out)) return 2;
    const pid_t hub = fork();
    if (hub == 0) {
        dup2(out[1], 1);
        execlp("python3", "python3", "-I", FOIL_TESTS "/fake_hub.py", data, (char *) NULL);
        _exit(127);
    }
    close(out[1]);
    char port[16] = "";
    if (read(out[0], port, sizeof port - 1) <= 0) return 2;
    char address[64];
    snprintf(address, sizeof address, "127.0.0.1:%d", atoi(port));

    foil_library_scan();
    foil_net_start();
    check(foil_wifi_state() == FOIL_WIFI_UP && !strcmp(foil_wifi_name(), "PC"), "the PC is online");
    check(foil_hub_state() == FOIL_HUB_NONE && !foil_hub_address()[0], "a fresh device knows no hub");

    /* a board's first day: no network, then a phone fills in the page */
    board = true;
    check(foil_wifi_state() == FOIL_WIFI_NONE, "a board starts without a network");
    foil_wifi_setup_begin();
    check(foil_wifi_state() == FOIL_WIFI_SETUP && strstr(foil_wifi_setup_qr(), "S:CookingFoil-"), "setup shows its access point");
    usleep(200000);
    form_waiting = true;
    WAIT(!strcmp(joined, "home"));
    check(!strcmp(joined, "home") && !strcmp(foil_wifi_name(), "home"), "what the phone sent is saved and joined");
    check(!strcmp(foil_hub_address(), "hub.example.com"), "the hub address too");
    check(foil_wifi_state() == FOIL_WIFI_JOINING, "setup gives way to joining");

    /* the same page again, for the hub's address alone */
    joined[0] = 0;
    foil_wifi_setup_begin();
    usleep(200000);
    form_waiting = form_hub_only = true;
    WAIT(!strcmp(joined, "home"));
    check(!strcmp(foil_hub_address(), "other.example.com"), "the hub's address can be sent by itself");
    check(!strcmp(joined, "home") && !strcmp(foil_wifi_name(), "home"), "and the network that was saved is joined again");

    foil_hub_set_address(address);
    foil_hub_pair_begin();
    usleep(300000);
    check(foil_hub_state() == FOIL_HUB_ASKING, "pairing waits while the network comes up");
    radio = PORT_WIFI_FAILED;
    WAIT(foil_hub_state() == FOIL_HUB_UNREACHABLE);
    check(foil_wifi_state() == FOIL_WIFI_FAILED && foil_hub_state() == FOIL_HUB_UNREACHABLE && sentence(foil_hub_error()),
          "and fails with words when it does not");

    /* on battery the radio is there only for those who need it */
    joined[0] = 0;
    usleep(2100000);
    foil_net_use();
    WAIT(joined[0]);
    check(!strcmp(joined, "home"), "needed again after it failed, it is tried at once and not half a minute later");
    radio = PORT_WIFI_UP;
    usleep(900000);
    check(foil_wifi_state() == FOIL_WIFI_UP, "on a cable the network stays");
    foil_net_use(), on_battery = true;
    for (int i = 0; i < 8; i++) foil_net_use(), usleep(200000);
    check(foil_wifi_state() == FOIL_WIFI_UP, "on battery it stays while something needs it");
    WAIT(foil_wifi_state() == FOIL_WIFI_ASLEEP);
    usleep(200000);
    check(foil_wifi_state() == FOIL_WIFI_ASLEEP && radio == PORT_WIFI_OFF, "and goes off soon after");
    foil_net_rest(true), usleep(200000), foil_net_rest(false), usleep(200000);
    check(foil_wifi_state() == FOIL_WIFI_ASLEEP && radio == PORT_WIFI_OFF, "a game or a sleep in between does not bring it back");
    joined[0] = 0;
    foil_net_use();
    check(foil_wifi_state() == FOIL_WIFI_JOINING, "asked for, it is on its way at once");
    WAIT(!strcmp(joined, "home"));
    check(!strcmp(joined, "home"), "to the network that was saved");
    foil_settings.wifi = FOIL_WIFI_NEVER;
    WAIT(radio == PORT_WIFI_OFF);
    foil_net_use(), usleep(200000);
    check(foil_wifi_state() == FOIL_WIFI_OFF && radio == PORT_WIFI_OFF, "kept off by hand nothing brings it back");
    foil_settings.wifi = FOIL_WIFI_STAYS;
    joined[0] = 0;
    foil_net_use();
    WAIT(!strcmp(joined, "home"));
    radio = PORT_WIFI_UP;
    usleep(900000);
    check(foil_wifi_state() == FOIL_WIFI_UP, "and set to stay it stays, on battery too");
    foil_settings.wifi = FOIL_WIFI_SAVES, on_battery = false;

    board = false;
    foil_hub_set_address("");

    /* nobody there */
    foil_hub_set_address("127.0.0.1:1");
    foil_hub_pair_begin();
    WAIT(foil_hub_state() == FOIL_HUB_UNREACHABLE);
    check(foil_hub_state() == FOIL_HUB_UNREACHABLE, "a hub that is not there is unreachable");
    check(sentence(foil_hub_error()), "and the reason is said in words");

    /* pairing */
    foil_hub_set_address(address);
    check(foil_hub_state() == FOIL_HUB_NONE && !foil_hub_error()[0], "a new address starts clean");
    foil_hub_pair_begin();
    WAIT(foil_hub_state() == FOIL_HUB_WAITING);
    check(foil_hub_state() == FOIL_HUB_WAITING, "pair request leads to waiting");
    check(!strcmp(foil_hub_pair_code(), "ABCD2345") && strstr(foil_hub_pair_qr(), "/pair/"), "with a link and a code to show");
    WAIT(foil_hub_state() == FOIL_HUB_READY);
    check(foil_hub_state() == FOIL_HUB_READY, "approval leads to ready");
    check(clock_was_set == 1798260734, "the clock is set from the hub's answer");

    /* the store */
    foil_store_open("*", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 3, "three games can run here");
    const int small = find("작은 게임"), slow = find("느린 게임"), colour = find("Colour: test");
    check(small >= 0 && slow >= 0 && colour >= 0, "archives, switched off cores and paths are left out");
    if (small < 0 || slow < 0 || colour < 0) goto done;
    check(!foil_store_item(small)->have && !strcmp(foil_store_item(small)->system, "gb") &&
          foil_store_item(small)->size == SMALL_SIZE, "an item says its system and size");

    kept_lists();
    homebrew();
    update();
    slots();
    heard();
    foil_store_open("*", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);

    /* no room */
    free_space = SMALL_SIZE + 256 * 1024 - 1;
    check(!foil_store_get(small) && foil_store_getting() == -1, "a fetch without room is refused");
    check(sentence(foil_hub_error()), "and says so");
    free_space = SMALL_SIZE + 256 * 1024;

    /* a list on its way */
    foil_store_refresh();
    check(!foil_store_get(small), "no fetch starts while the list is being loaded");
    WAIT(foil_store_state() == FOIL_STORE_READY);

    /* a fetch; the homebrew above has brought one already */
    int came = foil_store_arrivals();
    const int had = foil_game_count;
    check(foil_store_get(small), "with just enough room it starts");
    WAIT(foil_store_arrivals() == came + 1 && foil_store_getting() == -1);
    check(foil_store_arrivals() == came + 1 && foil_store_progress() == 100, "and arrives");
    check(file_holds_pattern("games/small.gb"), "with the right bytes");
    check(first_line_is("games/small.gb.name", "작은 게임"), "and the hub's name beside it");
    check(file_size("games/small.gb.part") == -1, "leaving no part file");
    fetch_breaks(small, "pieces", 5, true);
    check(file_holds_pattern("games/small.gb"), "with every byte in its place");
    fetch_breaks(small, "swapped", 3, true);
    check(file_holds_pattern("games/small.gb"), "and nothing of the file it was before");
    fetch_breaks(small, "dead", 4, false);
    check(file_size("games/small.gb.part") == -1 && file_holds_pattern("games/small.gb"), "and the game that was here is still here");
    came = foil_store_arrivals() - 1;
    foil_library_scan();
    check(foil_game_count == had + 1 && foil_store_item(small)->have, "after a rescan the library has it");

    /* a name FAT would refuse */
    free_space = 15u << 20;
    foil_store_get(colour);
    WAIT(foil_store_arrivals() == came + 2 && foil_store_getting() == -1);
    check(file_size("games/Colour_ test_.gbc") == SMALL_SIZE, "characters FAT refuses are replaced");

    /* onto a memory card, when that is where games go */
    snprintf(card, sizeof card, "%s/card", data);
    foil_settings.place = 2;
    check(!foil_store_get(small) && strstr(foil_hub_error(), "No SD card"), "without the card nothing is fetched, and it says why");
    char folder[300];
    mkdir(card, 0777), snprintf(folder, sizeof folder, "%s/games", card), mkdir(folder, 0777);
    card_in = true, free_space = 0;
    foil_library_scan();
    const int all = foil_game_count;
    check(foil_store_get(small), "a full device does not matter to a card");
    WAIT(foil_store_arrivals() == came + 3 && foil_store_getting() == -1);
    check(file_holds_pattern("card/games/small.gb") && first_line_is("card/games/small.gb.name", "작은 게임"), "the game is on the card, with its name");
    check(file_size("games/small.gb") == -1 && file_size("games/small.gb.name") == -1, "and no longer inside the device");
    foil_library_scan();
    int on_card = 0;
    for (int i = 0; i < foil_game_count; i++) on_card += foil_games[i].card;
    check(foil_game_count == all && on_card == 1, "the library has both places, each game once");
    card_in = false;
    foil_library_scan();
    check(foil_game_count == all - 1 && foil_card_missed(), "with the card out its game is not listed, and the device knows one is missing");
    foil_settings.place = 1, free_space = 15u << 20;
    foil_store_get(small);
    WAIT(foil_store_arrivals() == came + 4 && foil_store_getting() == -1);
    foil_library_scan();
    check(foil_game_count == all && file_size("games/small.gb") > 0, "fetched again it is inside the device");
    card_in = true;
    foil_store_get_to(small, 2);
    foil_settings.place = 0; /* what is changed meanwhile is for the next one */
    WAIT(foil_store_arrivals() == came + 5 && foil_store_getting() == -1);
    check(file_holds_pattern("card/games/small.gb") && file_size("games/small.gb") == -1, "one can be sent to the card alone");
    foil_settings.place = 2;
    foil_store_get_to(small, 1);
    WAIT(foil_store_arrivals() == came + 6 && foil_store_getting() == -1);
    check(file_size("card/games/small.gb") == -1 && file_size("games/small.gb") > 0, "or be kept inside when all others go there");
    card_in = false, foil_settings.place = 1;
    came += 4;

    /* cancelled half way */
    check(foil_store_get(slow) && !foil_store_get(small), "one fetch at a time");
    WAIT(foil_store_progress() > 0);
    check(foil_store_getting() == slow && file_size("games/slow.gb.part") >= 0, "a running fetch shows progress");
    foil_store_cancel();
    WAIT(foil_store_getting() == -1);
    check(foil_store_getting() == -1 && foil_store_arrivals() == came + 2, "cancel stops it");
    check(file_size("games/slow.gb.part") == -1 && file_size("games/slow.gb") == -1, "and leaves no file behind");

    /* a question out loud: 6 reads go by unheard, 50 of voice, and 70 of quiet end it */
    mic_voice = 56;
    hear();
    check(foil_voice_state() == FOIL_VOICE_DONE && !strcmp(foil_voice_words(), "들은 말 38400"), "a pause after some words ends it, and all of it arrives");
    check(!mic_open, "the microphone is closed again");
    check(!foil_voice_begin(true), "no new one before the words are taken");
    foil_voice_taken();
    mic_voice = 1 << 20;
    hear();
    check(!strcmp(foil_voice_words(), "들은 말 240000"), "fifteen seconds is the most");
    foil_voice_taken();
    mic_silent = true;
    foil_voice_begin(true);
    WAIT(foil_voice_state() == FOIL_VOICE_LISTENING);
    usleep(20000);
    foil_voice_end();
    WAIT(foil_voice_state() >= FOIL_VOICE_DONE);
    check(foil_voice_state() == FOIL_VOICE_FAILED && strstr(foil_voice_words(), "No voice was heard"), "silence is said to be silence");
    foil_voice_taken();
    foil_voice_begin(true);
    WAIT(foil_voice_state() == FOIL_VOICE_LISTENING);
    foil_voice_cancel();
    WAIT(foil_voice_state() == FOIL_VOICE_IDLE);
    check(foil_voice_state() == FOIL_VOICE_IDLE && !mic_open, "cancel throws it away");
    mic_silent = false;

    /* an answer read out loud */
    foil_settings.volume = 100;
    foil_speak("all 700", true);
    check(foil_speak_state() == FOIL_SPEAK_WAITING, "an answer waits for its sound");
    WAIT(foil_speak_state() == FOIL_SPEAK_IDLE);
    check(heard_blocks == 700 && !heard_wrong && !horn, "all of it is heard in its order, across the pieces of memory, and the speaker is let go");
    heard_blocks = 0;
    foil_speak("all 3", true);
    WAIT(foil_speak_state() == FOIL_SPEAK_IDLE);
    check(heard_blocks == 3 && !heard_wrong, "a word shorter than what is waited for is heard too");
    heard_blocks = 0;
    foil_speak("slow 40", true);
    WAIT(foil_speak_state() == FOIL_SPEAK_TALKING);
    check(foil_speak_state() == FOIL_SPEAK_TALKING && heard_blocks < 40, "it begins before all of it is there");
    WAIT(foil_speak_state() == FOIL_SPEAK_IDLE);
    check(heard_blocks == 40 && !heard_wrong, "and waits for what is late");
    heard_blocks = 0, horn_ms = 5;
    foil_speak("all 700", true);
    WAIT(heard_blocks > 3);
    foil_speak_stop();
    const int until = heard_blocks;
    check(!horn && foil_speak_state() == FOIL_SPEAK_IDLE, "stopped, the speaker is free at once");
    usleep(50000);
    check(heard_blocks == until && until < 700, "and nothing more is heard");
    heard_blocks = 0;
    foil_speak("slow 700", true);
    WAIT(heard_blocks > 1);
    foil_speak("all 20", true);
    heard_blocks = 0;
    WAIT(foil_speak_state() == FOIL_SPEAK_IDLE);
    check(heard_blocks == 20 && !heard_wrong && !horn, "another one takes its place");
    heard_blocks = 0, horn_ms = 0;
    foil_speak("cut 30", true);
    WAIT(foil_speak_state() == FOIL_SPEAK_IDLE);
    check(heard_blocks == 30 && !heard_wrong, "what came before the line broke is still said");
    foil_speak("none", true);
    WAIT(foil_speak_state() == FOIL_SPEAK_FAILED);
    check(foil_speak_state() == FOIL_SPEAK_FAILED && strstr(foil_speak_why(), "no voice"), "a hub without a voice says so");
    horn_broken = true;
    foil_speak("all 20", true);
    WAIT(foil_speak_state() == FOIL_SPEAK_FAILED);
    check(foil_speak_state() == FOIL_SPEAK_FAILED, "and so does a speaker that does not start");
    horn_broken = false;
    foil_speak_stop();
    check(foil_speak_state() == FOIL_SPEAK_IDLE, "which is taken back");

    /* a typed question, with what was said before */
    static char wide[1801];
    for (int i = 0; i < 1800; i += 3) memcpy(wide + i, "가", 4);
    const foil_said_t before[] = {{true, "처\"음"}, {false, "답\n둘"}};
    foil_chat_ask("이건?", true, NULL, 0);
    WAIT(foil_chat_state() == FOIL_CHAT_DONE);
    check(!strcmp(foil_chat_reply(), "이건?|0|"), "a first question goes alone");
    foil_chat_taken();
    foil_chat_ask("그럼?", true, before, 2);
    WAIT(foil_chat_state() == FOIL_CHAT_DONE);
    check(!strcmp(foil_chat_reply(), "그럼?|2|user:처\"음/assistant:답 둘"), "the next one takes what was said along, oldest first");
    foil_chat_taken();
    foil_said_t many[12];
    for (int i = 0; i < 12; i++) many[i] = (foil_said_t) {i % 2 == 0, wide};
    foil_chat_ask("길다", true, many, 12);
    WAIT(foil_chat_state() == FOIL_CHAT_DONE);
    check(!strncmp(foil_chat_reply(), "길다|5|", strlen("길다|5|")), "of a long talk only the end that fits");
    foil_chat_taken();
    board = true;
    radio = PORT_WIFI_JOINING;
    foil_chat_ask("기다려", true, NULL, 0);
    usleep(300000);
    check(foil_chat_state() == FOIL_CHAT_ASKING, "a question waits while the network comes up");
    board = false;
    WAIT(foil_chat_state() == FOIL_CHAT_DONE);
    check(foil_chat_state() == FOIL_CHAT_DONE, "and is answered once it is there");
    foil_chat_taken();

    /* the console */
    char reply[256];
    check(foil_net_command("wifi home not-a-real-password", reply, sizeof reply) && !strstr(reply, "password"),
          "the console does not repeat a password");
    check(foil_net_command("net", reply, sizeof reply) && !strncmp(reply, "NET wifi=up", 11) &&
          !strstr(reply, "password") && !strstr(reply, "fake-access-key"), "net shows neither password nor token");
    check(!foil_net_command("tap 1 2", reply, sizeof reply), "other lines are left to the port");

    /* what a restart finds */
    usleep(300000);
    snprintf(path, sizeof path, "%s/games/left.gb.part", data);
    FILE *left = fopen(path, "w");
    if (left) fclose(left);
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        execl("/proc/self/exe", argv[0], "again", data, (char *) NULL);
        _exit(127);
    }
    int status = 1;
    waitpid(child, &status, 0);
    check(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the second run passes");

    /* "try again" after a hub that did not answer */
    kill(hub, SIGSTOP);
    foil_store_refresh();
    for (int i = 0; i < 2500 && foil_hub_state() != FOIL_HUB_UNREACHABLE; i++) usleep(10000);
    check(foil_hub_state() == FOIL_HUB_UNREACHABLE, "a paired device notices the hub is gone");
    kill(hub, SIGCONT);
    foil_hub_pair_begin();
    WAIT(foil_hub_state() == FOIL_HUB_READY);
    check(foil_hub_state() == FOIL_HUB_READY, "trying again keeps the pairing");

    /* forgetting */
    foil_hub_forget();
    check(foil_hub_state() == FOIL_HUB_NONE && !strcmp(foil_hub_address(), address) && foil_store_count() == 0,
          "forget drops the pairing and keeps the address");
    check(file_size("config/shop-all-0.bin") == -1, "and the lists of that hub");

done:
    kill(hub, SIGTERM);
    waitpid(hub, NULL, 0);
    snprintf(path, sizeof path, "rm -rf '%s'", data);
    if (system(path) != 0) puts("the test folder stayed");
    puts(failures ? "FAILED" : "hub test passed");
    return failures != 0;
}
