/* SOLO's client against tests/fake_solo.py, with the real HTTP of the PC port and a speaker that counts. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "art.h"
#include "hub.h"
#include "port.h"
#include "port_net.h"
#include "solo.h"

static char data[200], server[64];
static int failures;
static volatile bool open_now, slow, roomy, away;
enum { SONGS = 5, LOUD = 1000 };
static volatile int rate_now;
/* Of each song in the queue: how much was played, how often it swung, and what came last. */
static struct { volatile long heard; volatile int rate, swings, last; } ear[SONGS];
foil_settings_t foil_settings = {.volume = 100};

const char *port_data_dir(void) { return data; }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}
void port_random(void *out, size_t size) { memset(out, 7, size); }
void port_storage_usage(uint64_t *total, uint64_t *left) { *total = *left = roomy ? 8ull << 30 : 1 << 24; }
foil_wifi_state_t foil_wifi_state(void) { return away ? FOIL_WIFI_FAILED : FOIL_WIFI_UP; }
bool port_audio_open_at(int rate) { return rate_now = rate, open_now = true; }
bool port_audio_open(void) { return port_audio_open_at(32000); }
void port_audio_close(void) { open_now = false; }
void port_audio_write(const int16_t *stereo, int frames)
{
    static bool low;
    foil_solo_now_t now;
    foil_solo_now(&now);
    for (int i = 0; i < frames; i++) {
        /* A swing goes from one loud side to the other: the hiss before the first note is none. */
        if (stereo[i * 2] < -LOUD) low = true;
        else if (low && stereo[i * 2] > LOUD) low = false, ear[now.at].swings++;
    }
    if (frames) ear[now.at].last = stereo[frames * 2 - 1];
    ear[now.at].rate = rate_now;
    ear[now.at].heard += frames;
    if (slow) usleep((useconds_t) (frames * 1000000LL / rate_now));
}

static void check(bool good, const char *what)
{
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    failures += !good;
}

#define UNTIL(what) ({ \
    const int64_t end = port_us() + 12000000; \
    bool yes; \
    while (!(yes = (foil_solo_tick(), foil_solo_now(&now), (what))) && port_us() < end) usleep(5000); \
    yes; })

static void ears(void) { memset((void *) ear, 0, sizeof ear); }
static bool about(long value, long wanted, long off) { return labs(value - wanted) <= off; }

/* What stays when the server goes. A run of its own (`solo_test kept`), beside the other. */
static void keeping(int served)
{
    foil_keeping_t kept;
    foil_solo_now_t now;
    char command[600];
    foil_solo_pair(server, "open sesame");
    check(UNTIL(foil_solo_count() == 4), "paired");
    foil_solo_keeping(&kept);
    check(!kept.any && !kept.roomy, "where there is little room no song is kept");
    roomy = true;
    foil_solo_refresh();
    int tagged = 0;
    while (tagged < foil_solo_count() && strcmp(foil_solo_song(tagged)->id, "suno-tagged")) tagged++;
    foil_solo_play(tagged);
    check(UNTIL(foil_solo_is_kept("suno-tagged")), "with room a song that was heard is kept");
    foil_solo_quiet();
    foil_solo_keep_all();
    check(UNTIL((foil_solo_keeping(&kept), !kept.busy)) && kept.kept == 3 && kept.of == 4, "all are kept that the server has");
    check(foil_solo_is_kept("packed one") && !foil_solo_is_kept("gone"), "also one the server has to unpack");
    snprintf(command, sizeof command, "cmp -n 7000 '%s/tone.mp3' $(ls -S '%s'/solo/*/*.mp3 | tail -1)", FOIL_TESTS, data);
    check(system(command) == 0, "byte for byte");
    snprintf(command, sizeof command, "ls '%s'/solo/*/*.half* >/dev/null 2>&1", data);
    check(system(command) != 0, "nothing half is left");

    /* The server goes away, and the device is told of its server anew, as after a start. */
    away = true;
    const bool heart = foil_solo_song(tagged)->liked;
    foil_solo_like(tagged);
    check(UNTIL(foil_solo_song(tagged)->liked == heart), "a heart nobody was told of turns back");
    if (served > 0) kill(served, SIGTERM);
        foil_solo_refresh();
    usleep(100000);
    foil_solo_tick();
    check(foil_solo_state() == FOIL_SOLO_READY && foil_solo_count() == 4, "without the server the list stays");
    ears();
    foil_solo_play(tagged);
    check(UNTIL(now.at == tagged + 1) && about(ear[tagged].heard, 3 * 44100, 4000), "a kept song plays without it, whole");
    check(UNTIL(now.at >= tagged + 2) && about(ear[tagged + 1].heard, 3 * 44100, 4000), "and the next");
    check(UNTIL(now.failed || !now.playing) && ear[tagged + 2].rate == 22050 && about(ear[tagged + 2].heard, 12 * 22050, 2) && ear[tagged + 2].last == 1001, "and the unpacked one");
    foil_solo_play(foil_solo_count() - 1);
    check(UNTIL(now.failed), "one that is not here says so at once");
    slow = true;
    foil_solo_play(tagged);
    check(UNTIL(now.ms > 1200), "it plays");
    foil_solo_step(-1);
    foil_solo_seek(2500);
    foil_solo_now(&now);
    check(now.ms == 2500 || now.ms == 0, "and is sought in");
    slow = false;
    foil_solo_quiet();
    foil_solo_keep_drop();
    check(UNTIL((foil_solo_keeping(&kept), kept.kept == 1)) && foil_solo_is_kept(now.song.id), "all but the one in the player can be removed");
    snprintf(command, sizeof command, "test $(ls '%s'/solo/*/*.mp3 '%s'/solo/*/*.pcm 2>/dev/null | wc -l) = 1", data, data);
    check(system(command) == 0, "from the disk too");
    foil_solo_play(0);
    foil_solo_leave();
    foil_solo_now(&now);
    check(!now.song.id[0] && !now.count, "a server that is left takes its songs out of the player");
}

static long copy(const char *from, FILE *to)
{
    char bytes[4096], path[300];
    snprintf(path, sizeof path, "%s/%s", FOIL_TESTS, from);
    FILE *f = fopen(path, "rb");
    long all = 0;
    for (size_t n; f && (n = fread(bytes, 1, sizeof bytes, f)); all += (long) n) if (to) fwrite(bytes, 1, n, to);
    if (f) fclose(f);
    return all;
}

/* Two files in the music folder: one that says what it is, with a picture, and one that says nothing. */
static void put_music(void)
{
    char path[300];
    snprintf(path, sizeof path, "%s/music", data);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/music/plain one.MP3", data);
    FILE *f = fopen(path, "wb");
    copy("tone.mp3", f);
    fclose(f);
    snprintf(path, sizeof path, "%s/music/album", data);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/music/album/x.mp3", data);
    f = fopen(path, "wb");
    static const uint8_t TITLE[] = {'T', 'I', 'T', '2', 0, 0, 0, 7, 0, 0, 1, 0xff, 0xfe, 0xc4, 0xbc, 0x5b, 0xbe}; /* two letters, little end first */
    static const uint8_t ARTIST[] = {'T', 'P', 'E', '1', 0, 0, 0, 5, 0, 0, 3, 'A', 'b', 'b', 'a'};
    static const uint8_t KIND[] = {0, 'i', 'm', 'a', 'g', 'e', '/', 'j', 'p', 'e', 'g', 0, 3, 0};
    const long picture = copy("cover.jpg", NULL), frame = picture + (long) sizeof KIND, all = (long) (sizeof TITLE + sizeof ARTIST) + 10 + frame;
    const uint8_t head[] = {'I', 'D', '3', 3, 0, 0, (uint8_t) (all >> 21 & 127), (uint8_t) (all >> 14 & 127), (uint8_t) (all >> 7 & 127), (uint8_t) (all & 127)};
    const uint8_t apic[] = {'A', 'P', 'I', 'C', (uint8_t) (frame >> 24), (uint8_t) (frame >> 16), (uint8_t) (frame >> 8), (uint8_t) frame, 0, 0};
    fwrite(head, 1, sizeof head, f);
    fwrite(TITLE, 1, sizeof TITLE, f);
    fwrite(ARTIST, 1, sizeof ARTIST, f);
    fwrite(apic, 1, sizeof apic, f);
    fwrite(KIND, 1, sizeof KIND, f);
    copy("cover.jpg", f);
    copy("tone.mp3", f);
    fclose(f);
}

/* The music on the device, without any server or network. */
static void local(void)
{
    foil_solo_now_t now;
    away = true;
    check(UNTIL(foil_solo_state() == FOIL_SOLO_READY && foil_solo_count() == 2), "the music on the device is found");
    if (foil_solo_count() != 2) return;
    const foil_song_t *plain = foil_solo_song(0), *told = foil_solo_song(1);
    check(!strcmp(plain->title, "plain one") && !plain->cover, "a file that says nothing goes by its name");
    check(!strcmp(told->title, "별빛") && !strcmp(told->artist, "Abba") && told->cover, "a file that says what it is is believed");
    check(plain->seconds >= 1 && plain->seconds <= 10 && told->seconds == plain->seconds, "both are as long as they are");
    check(UNTIL(foil_solo_cover(told->id) != NULL), "the picture in a file is shown");
    foil_solo_play(1);
    check(UNTIL(ear[1].swings > 100), "a tagged file plays");
    foil_solo_play(0);
    check(UNTIL(ear[0].swings > 100), "a plain file plays");
    foil_solo_now(&now);
    check(!now.failed, "without a failure");
    foil_solo_quiet();
    away = false;
    memset((void *) ear, 0, sizeof ear);
}

int main(int argc, char **argv)
{
    foil_solo_now_t now;
    char line[32] = "", command[300], path[260];
    snprintf(data, sizeof data, "%s/solo-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(data)) return 1;
    snprintf(path, sizeof path, "%s/config", data);
    mkdir(path, 0700);
    snprintf(command, sizeof command, "exec python3 '%s/fake_solo.py'", FOIL_TESTS);
    FILE *fake = popen(command, "r");
    if (!fake || !fgets(line, sizeof line, fake)) return 1;
    int port = 0, served = 0;
    if (sscanf(line, "%d %d", &port, &served) != 2) return 1;
    snprintf(server, sizeof server, "127.0.0.1:%d/ ", port);

    lv_init();
    put_music();
    foil_solo_open();
    local();
    if (argc > 1 && !strcmp(argv[1], "kept")) {
        keeping(served);
        goto over;
    }
    foil_solo_pair(server, "wrong");
    check(UNTIL(foil_solo_state() == FOIL_SOLO_FAILED) && strstr(foil_solo_error(), "맞지 않습니다"), "a wrong password is said to be one");
    foil_solo_pair("127.0.0.1:1", "x");
    check(UNTIL(foil_solo_state() == FOIL_SOLO_FAILED) && strstr(foil_solo_error(), "연결하지 못했습니다"), "nobody there is said to be so");
    foil_solo_pair(server, "Code-from_the-page");
    check(UNTIL(foil_solo_state() == FOIL_SOLO_READY), "a code from the page pairs");
    foil_solo_leave();
    foil_solo_pair(server, "open sesame");
    check(UNTIL(foil_solo_state() == FOIL_SOLO_READY), "the password pairs");
    snprintf(path, sizeof path, "%s/config/solo.conf", data);
    FILE *f = fopen(path, "r");
    char kept[300] = "";
    if (f) kept[fread(kept, 1, sizeof kept - 1, f)] = 0, fclose(f);
    check(strstr(kept, "tttt") && !strstr(kept, "sesame"), "the token is kept and the password is not");

    check(foil_solo_count() == 4, "a song whose name does not fit is left out");
    check(!strcmp(foil_solo_song(0)->title, "꼬리표가 큰 곡") && foil_solo_song(0)->seconds == 3 && foil_solo_song(1)->liked, "titles, lengths and hearts");
    check(UNTIL(foil_solo_theme_count() == 1) && !strcmp(foil_solo_theme(0)->name, "카페"), "themes");

    check(UNTIL(foil_solo_cover("suno-tagged") != NULL), "a cover arrives");
    const lv_image_dsc_t *cover = foil_solo_cover("suno-tagged");
    const uint16_t *pixels = cover ? (const uint16_t *) cover->data : NULL;
    const uint16_t left = pixels ? pixels[FOIL_SLEEVE * 70 + 20] : 0, right = pixels ? pixels[FOIL_SLEEVE * 70 + 120] : 0;
    check((left >> 11) > 28 && (left & 31) < 4 && (right & 31) > 28 && (right >> 11) < 4, "with its colours the right way round");
    check(foil_solo_label("suno-tagged") != NULL, "and as a label");

    foil_solo_like(0);
    check(foil_solo_song(0)->liked, "a heart turns at once");

    ears();
    foil_solo_play(0);
    check(UNTIL(now.at == 1), "a song ends and the next one follows");
    check(ear[0].rate == 44100 && about(ear[0].heard, 3 * 44100, 4000), "nothing of the first is missing, its large tag is not played");
    check(about(ear[0].swings, 3 * 440, 5), "and it has its pitch");
    check(UNTIL(now.at >= 2), "a connection that breaks twice does not end a song");
    check(about(ear[1].heard, 3 * 44100, 4000) && about(ear[1].swings, 3 * 440, 5), "or lose or repeat a part of it");
    check(UNTIL(now.at == 3 || now.failed), "a file this device cannot unpack is played too");
    check(ear[2].rate == 22050 && about(ear[2].heard, 12 * 22050, 2) && ear[2].last == 1001, "whole, and in order");
    check(UNTIL(now.failed && !now.playing), "a song that is not there stops the music");
    check(UNTIL(!open_now), "and frees the speaker");

    slow = true;
    foil_solo_play(1);
    check(UNTIL(now.ms > 1200), "time passes");
    foil_solo_toggle();
    check(UNTIL(!open_now) && !now.playing, "pause frees the speaker");
    const int there = now.ms;
    usleep(100000);
    foil_solo_now(&now);
    check(now.ms == there, "and holds the place");
    foil_solo_toggle();
    check(UNTIL(now.ms > there), "from which it goes on");
    foil_solo_quiet();
    check(!open_now, "a game gets the speaker at once");
    foil_solo_play(1);
    check(UNTIL(now.ms > 2100), "it has learnt how fast the song runs");
    ears();
    foil_solo_seek(500);
    foil_solo_now(&now);
    check(now.ms == 500, "a jump back shows at once");
    check(UNTIL(now.at >= 2) && about(ear[1].heard, 44100 * 5 / 2, 44100 / 8), "and is played from there");
    slow = false;
    foil_solo_play(2);
    check(UNTIL(now.at == 3), "again");
    slow = true;
    foil_solo_play(2);
    check(UNTIL(now.ms > 100), "the unpacked kind plays");
    ears();
    foil_solo_seek(10500);
    slow = false;
    check(UNTIL(now.at == 3 || now.failed) && about(ear[2].heard, 22050 * 3 / 2, 3000) && ear[2].last == 1001, "and jumps too");

    slow = true;
    foil_solo_play(1);
    check(UNTIL(now.ms > 1500) && foil_solo_grab(), "a hand is laid on the record");
    const int from = now.ms;
    ears();
    /* As a finger tells it: a hundredth of a second at a time, twice as fast as it plays, backwards. */
    for (int i = 0; i < 40; i++) foil_solo_turn(-.02f, -2), usleep(10000);
    usleep(500000);
    foil_solo_now(&now);
    check(about(now.ms, from - 800, 160) && now.held, "it goes back with the hand");
    check(ear[1].swings > 200, "and is heard doing so");
    const int stopped = now.ms;
    usleep(150000);
    foil_solo_now(&now);
    check(about(now.ms, stopped, 5), "a hand that is still holds it");
    foil_solo_let_go(-3);
    check(UNTIL(now.speed < -1), "thrown, it turns back by itself");
    check(UNTIL(now.speed == 1) && now.playing, "until the motor has it again");
    check(UNTIL(now.at >= 2), "and the song goes on to its end");
    foil_solo_play(1);
    check(UNTIL(now.ms > 800), "once more");
    foil_solo_toggle();
    check(UNTIL(!open_now) && foil_solo_grab(), "a record that stands still can be turned too");
    for (int i = 0; i < 20; i++) foil_solo_turn(.02f, 2), usleep(10000);
    check(open_now, "with its sound");
    foil_solo_let_go(0);
    check(UNTIL(!open_now) && !now.playing, "and rests again afterwards");
    foil_solo_grab();
    foil_solo_quiet();
    check(!open_now, "a game takes the speaker out of the hand");
    slow = false;

    foil_solo_watch(true);
    foil_solo_make("cafe", "비 오는 \"밤\"\n둘째 줄", 2, true, 90);
    check(UNTIL(foil_solo_made_count() == 1), "an order is taken");
    check(!strcmp(foil_solo_made(0)->title, "비 오는 \"밤\" 둘째 줄"), "word for word");
    check(UNTIL(foil_solo_made_count() && foil_solo_made(0)->heard), "it can be heard before it is done");
    check(foil_solo_made(0)->progress > 0, "and how far it is");
    check(UNTIL(foil_solo_made(0)->state == FOIL_MAKE_DONE && foil_solo_count() == 5), "then it is in the library");
    check(!strcmp(foil_solo_made(0)->track, "made") && !strcmp(foil_solo_song(0)->id, "made"), "at the top");

over:
    if (served > 0) kill(served, SIGTERM);
    pclose(fake);
    snprintf(command, sizeof command, "rm -r '%s'", data);
    if (system(command)) printf("left %s behind\n", data);
    printf("%s\n", failures ? "FAILED" : "all good");
    return failures != 0;
}
