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
#include "hub.h"
#include "hub_blue.h"
#include "hub_about.h"
#include "hub_chat.h"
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
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 18u << 20, *free_bytes = free_space; }
void port_clock_set(int64_t seconds) { clock_was_set = seconds; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

/* The radio. Off `board`, it is the PC port's: always online. */
static volatile bool board, form_waiting;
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
bool __wrap_port_setup_submitted(port_setup_form_t *form)
{
    if (!form_waiting) return __real_port_setup_submitted(form);
    form_waiting = false;
    *form = (port_setup_form_t){.wifi = "home", .password = "made-up", .hub = "hub.example.com/"};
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
static bool korean(const char *text);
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

/* The hub's own list of apps for this kind of device. */
static void homebrew(void)
{
    int same, same_before;
    char path[300];
    foil_store_shelf("w4", FOIL_BY_AGE);
    WAIT(foil_store_state() == FOIL_STORE_READY);
    usleep(100000);
    check(foil_store_count() == 4 && foil_store_item(0)->kind == FOIL_KIND_FIRMWARE, "homebrew: the newest first, without what is too big or for another device");
    const int before = asked(&same_before);
    foil_store_shelf("w4", FOIL_BY_RATING);
    check(foil_store_state() == FOIL_STORE_READY && !strcmp(foil_store_item(0)->name, "Firm"), "one answer is every order of it");
    foil_store_open("w4", "SNA");
    check(foil_store_state() == FOIL_STORE_READY && foil_store_count() == 1, "and is searched on the device");
    foil_store_open("w4", "");
    check(foil_store_count() == 4 && asked(&same) == before, "none of which asks the hub");

    const int one = find("Snake"), two = find("가나 게임"), firm = find("Firm");
    char file[112];
    snprintf(file, sizeof file, "%s", foil_store_item(one)->file);
    check(strcmp(file, foil_store_item(two)->file) && strstr(file, ".wasm"), "two called cart.wasm are two files");
    check(!foil_store_get(firm), "firmware is not fetched");
    foil_about_t about;
    foil_about_open(file, foil_store_item(one)->id, "Snake");
    check(!foil_about_read(&about) && !strcmp(about.version, "1.1") && !strcmp(about.developer, "누군가") && about.released == 20261201 &&
          strstr(about.text, "Snake"), "its page is there without asking");
    check(foil_store_get(one), "a cartridge is fetched");
    WAIT(foil_store_getting() < 0);
    foil_library_scan();
    snprintf(path, sizeof path, "games/%s", file);
    check(file_size(path) == 508 && foil_store_item(one)->have, "and arrives");
    const int bad = find("Bad sum");
    snprintf(path, sizeof path, "games/%s", foil_store_item(bad)->file);
    foil_store_get(bad);
    WAIT(foil_store_getting() < 0);
    check(file_size(path) == -1 && korean(foil_hub_error()), "one with another sum is thrown away");

    foil_store_open("*", "a");
    WAIT(foil_store_state() == FOIL_STORE_READY);
    check(find("Snake") >= 0, "a search through everything finds homebrew too");
}

static bool korean(const char *text) { return text[0] && (unsigned char) text[0] >= 0x80; }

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

    foil_hub_set_address(address);
    foil_hub_pair_begin();
    usleep(300000);
    check(foil_hub_state() == FOIL_HUB_ASKING, "pairing waits while the network comes up");
    radio = PORT_WIFI_FAILED;
    WAIT(foil_hub_state() == FOIL_HUB_UNREACHABLE);
    check(foil_wifi_state() == FOIL_WIFI_FAILED && foil_hub_state() == FOIL_HUB_UNREACHABLE && korean(foil_hub_error()),
          "and fails with words when it does not");
    board = false;
    foil_hub_set_address("");

    /* nobody there */
    foil_hub_set_address("127.0.0.1:1");
    foil_hub_pair_begin();
    WAIT(foil_hub_state() == FOIL_HUB_UNREACHABLE);
    check(foil_hub_state() == FOIL_HUB_UNREACHABLE, "a hub that is not there is unreachable");
    check(korean(foil_hub_error()), "and the reason is in Korean");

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
    foil_store_open("*", "");
    WAIT(foil_store_state() == FOIL_STORE_READY);

    /* no room */
    free_space = SMALL_SIZE + 256 * 1024 - 1;
    check(!foil_store_get(small) && foil_store_getting() == -1, "a fetch without room is refused");
    check(korean(foil_hub_error()), "and says so");
    free_space = SMALL_SIZE + 256 * 1024;

    /* a list on its way */
    foil_store_refresh();
    check(!foil_store_get(small), "no fetch starts while the list is being loaded");
    WAIT(foil_store_state() == FOIL_STORE_READY);

    /* a fetch; the homebrew above has brought one already */
    const int came = foil_store_arrivals(), had = foil_game_count;
    check(foil_store_get(small), "with just enough room it starts");
    WAIT(foil_store_arrivals() == came + 1 && foil_store_getting() == -1);
    check(foil_store_arrivals() == came + 1 && foil_store_progress() == 100, "and arrives");
    check(file_holds_pattern("games/small.gb"), "with the right bytes");
    check(first_line_is("games/small.gb.name", "작은 게임"), "and the hub's name beside it");
    check(file_size("games/small.gb.part") == -1, "leaving no part file");
    foil_library_scan();
    check(foil_game_count == had + 1 && foil_store_item(small)->have, "after a rescan the library has it");

    /* a name FAT would refuse */
    free_space = 15u << 20;
    foil_store_get(colour);
    WAIT(foil_store_arrivals() == came + 2 && foil_store_getting() == -1);
    check(file_size("games/Colour_ test_.gbc") == SMALL_SIZE, "characters FAT refuses are replaced");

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
    check(foil_voice_state() == FOIL_VOICE_FAILED && strstr(foil_voice_words(), "들리지 않았습니다"), "silence is said to be silence");
    foil_voice_taken();
    foil_voice_begin(true);
    WAIT(foil_voice_state() == FOIL_VOICE_LISTENING);
    foil_voice_cancel();
    WAIT(foil_voice_state() == FOIL_VOICE_IDLE);
    check(foil_voice_state() == FOIL_VOICE_IDLE && !mic_open, "cancel throws it away");
    mic_silent = false;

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
