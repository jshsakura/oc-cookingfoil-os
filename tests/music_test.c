/* The music on the device: found, shown, played and turned by hand, with a speaker that counts. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "art.h"
#include "port.h"
#include "music.h"

/* No game plays here. */
foil_play_state_t foil_play_state(void) { return FOIL_PLAY_IDLE; }
void foil_play_stop(void) {}

static char data[200];
static int failures;
static volatile bool open_now, slow;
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
bool port_audio_open_at(int rate) { return rate_now = rate, open_now = true; }
bool port_audio_open(void) { return port_audio_open_at(32000); }
void port_audio_close(void) { open_now = false; }
void port_audio_write(const int16_t *stereo, int frames)
{
    static bool low;
    foil_music_now_t now;
    foil_music_now(&now);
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
    while (!(yes = (foil_music_tick(), foil_music_now(&now), (what))) && port_us() < end) usleep(5000); \
    yes; })

static void ears(void) { memset((void *) ear, 0, sizeof ear); }
static bool about(long value, long wanted, long off) { return labs(value - wanted) <= off; }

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

/* In the music folder: two files that say nothing, and in a folder of its own one that says what it is, twice. */
static void put_music(void)
{
    char path[300];
    snprintf(path, sizeof path, "%s/music", data);
    mkdir(path, 0700);
    FILE *f;
    for (const char *const *name = (const char *const[]) {"a plain one.MP3", "b.mp3", NULL}; *name; name++) {
        snprintf(path, sizeof path, "%s/music/%s", data, *name);
        f = fopen(path, "wb");
        copy("tone.mp3", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/music/album", data);
    mkdir(path, 0700);
    for (char name = 'x'; name <= 'y'; name++) {
        snprintf(path, sizeof path, "%s/music/album/%c.mp3", data, name);
        f = fopen(path, "wb");
        static const uint8_t TITLE[] = {'T', 'I', 'T', '2', 0, 0, 0, 7, 0, 0, 1, 0xff, 0xfe, 0xc4, 0xbc, 0x5b, 0xbe}; /* two letters, little end first */
        const uint8_t ARTIST[] = {'T', 'P', 'E', '1', 0, 0, 0, 5, 0, 0, 3, 'A', 'b', 'b', name == 'x' ? 'a' : 'c'};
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
}

static void put(const char *name, const char *from, bool as_wav)
{
    char path[300];
    snprintf(path, sizeof path, "%s/music/%s", data, name);
    FILE *f = fopen(path, "wb");
    if (as_wav) {
        const uint32_t size = (uint32_t) copy(from, NULL);
        const uint8_t head[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0, 0x44, 0xac, 0, 0,
            0x10, 0xb1, 2, 0, 4, 0, 16, 0, 'd', 'a', 't', 'a', (uint8_t) size, (uint8_t) (size >> 8), (uint8_t) (size >> 16), 0};
        fwrite(head, 1, sizeof head, f);
    }
    copy(from, f);
    fclose(f);
}

/* Whatever its owner puts there: Opus, FLAC and WAV beside MP3. */
static void formats(void)
{
    foil_music_now_t now;
    char command[300];
    snprintf(command, sizeof command, "rm -r '%s/music/'*", data);
    if (system(command)) return;
    put("a.opus", "tone.opus", false);
    put("b.flac", "tone.flac", false);
    put("c.WAV", "tone_flac.raw", true);
    put("d.ogg", "tone.mp3", false);  /* only its name says Ogg */
    put("e.wav", "cover.jpg", false);
    foil_music_refresh();
    check(UNTIL(foil_music_ready()) && foil_music_count() == 3, "what only has the name of a song is left out");
    int opus = 0;
    while (opus < 2 && foil_music_song(opus)->kind != FOIL_TUNE_OPUS) opus++;
    const foil_song_t *o = foil_music_song(opus);
    check(!strcmp(o->title, "Opus tone") && !strcmp(o->artist, "Zed") && o->cover && o->seconds == 3, "an Opus file says what it is, and how long");
    char id[24];
    snprintf(id, sizeof id, "%s", o->id);
    check(UNTIL(foil_music_disc(id) != NULL), "its picture comes out of the comments");
    const uint16_t *pixels = foil_music_disc(id);
    check(pixels && (pixels[FOIL_DISC * 100 + 20] >> 11) > 28 && (pixels[FOIL_DISC * 100 + 200] & 31) > 28, "large, for the round glass");
    slow = false;
    ears();
    foil_music_play(0);
    check(UNTIL(!now.playing && !open_now), "all three are played to the end");
    for (int i = 0; i < 3; i++) {
        const foil_song_t *s = foil_music_song(i);
        if (s->kind == FOIL_TUNE_OPUS) check(ear[i].rate == 48000 && about(ear[i].heard, 3 * 48000, 5000) && about(ear[i].swings, 3 * 440, 8), "Opus: whole and at its pitch");
        else check(ear[i].rate == 44100 && ear[i].heard == copy("tone_flac.raw", NULL) / 4, s->kind == FOIL_TUNE_WAV ? "WAV: every sample" : "FLAC: every sample");
    }
    slow = true;
    foil_music_play(opus);
    check(UNTIL(now.ms > 2200), "Opus again, at its own speed");
    ears();
    foil_music_seek(1000);
    check(UNTIL(now.at != opus || !now.playing) && about(ear[opus].heard, 2 * 48000, 6000), "and from another place in it");
    foil_music_play(opus);
    check(UNTIL(now.ms > 300), "a game begins while it plays");
    foil_music_drop();
    foil_music_now(&now);
    check(!open_now && !now.song.id[0] && !now.playing, "the speaker and the memory are given back");
    foil_music_toggle(), foil_music_step(1), foil_music_seek(5), foil_music_quiet(), foil_music_drop();
    usleep(50000);
    check(!open_now, "without a song no key does anything");
    ears();
    slow = false;
    foil_music_play(opus);
    check(UNTIL(now.at != opus || !now.playing) && about(ear[opus].heard, 3 * 48000, 5000), "and after the game it plays as before");
    foil_music_quiet();
}

int main(void)
{
    foil_music_now_t now;
    char command[300], path[300];
    snprintf(data, sizeof data, "%s/music-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(data)) return 1;
    lv_init();
    foil_music_open();
    check(UNTIL(foil_music_ready()) && !foil_music_count(), "no folder is no music, and no trouble");
    put_music();
    foil_music_refresh();
    check(!foil_music_ready() && UNTIL(foil_music_ready()) && foil_music_count() == 4, "looked again, it is there");
    if (foil_music_count() != 4) return 1;
    const foil_song_t *plain = foil_music_song(0), *told = foil_music_song(2);
    check(!strcmp(plain->title, "a plain one") && !plain->cover, "a file that says nothing goes by its name");
    check(!strcmp(told->title, "별빛") && !strcmp(told->artist, "Abba") && told->cover, "a file that says what it is is believed");
    check(plain->seconds == 3 && told->seconds == 3, "both are as long as they are");

    check(UNTIL(foil_music_cover(told->id) != NULL), "the picture in a file is shown");
    const lv_image_dsc_t *cover = foil_music_cover(told->id);
    const uint16_t *pixels = cover ? (const uint16_t *) cover->data : NULL;
    const uint16_t left = pixels ? pixels[FOIL_SLEEVE * 70 + 20] : 0, right = pixels ? pixels[FOIL_SLEEVE * 70 + 120] : 0;
    check((left >> 11) > 28 && (left & 31) < 4 && (right & 31) > 28 && (right >> 11) < 4, "with its colours the right way round");
    check(foil_music_label(told->id) != NULL, "and as a label");

    snprintf(path, sizeof path, "%s/music/album/y.mp3", data);
    remove(path);
    foil_music_play(0);
    check(UNTIL(now.at == 1), "a song ends and the next one follows");
    check(ear[0].rate == 44100 && about(ear[0].heard, 3 * 44100, 4000), "nothing of the first is missing");
    check(about(ear[0].swings, 3 * 440, 5), "and it has its pitch");
    check(UNTIL(now.at >= 2) && UNTIL(now.at == 3), "the others follow");
    check(about(ear[2].heard, 3 * 44100, 4000) && about(ear[2].swings, 3 * 440, 5), "of one with a tag only the song is played");
    check(UNTIL(now.failed && !now.playing), "a song that is not there stops the music");
    check(UNTIL(!open_now), "and frees the speaker");

    slow = true;
    foil_music_play(1);
    check(UNTIL(now.ms > 1200), "time passes");
    foil_music_toggle();
    check(UNTIL(!open_now) && !now.playing, "pause frees the speaker");
    const int there = now.ms;
    usleep(100000);
    foil_music_now(&now);
    check(now.ms == there, "and holds the place");
    foil_music_toggle();
    check(UNTIL(now.ms > there), "from which it goes on");
    foil_music_quiet();
    check(!open_now, "a game gets the speaker at once");
    foil_music_play(1);
    check(UNTIL(now.ms > 2100), "it has learnt how fast the song runs");
    ears();
    foil_music_seek(500);
    foil_music_now(&now);
    check(now.ms == 500, "a jump back shows at once");
    check(UNTIL(now.at >= 2) && about(ear[1].heard, 44100 * 5 / 2, 44100 / 8), "and is played from there");
    slow = true;
    foil_music_play(1);
    check(UNTIL(now.ms > 1500) && foil_music_grab(), "a hand is laid on the record");
    const int from = now.ms;
    ears();
    /* As a finger tells it: a hundredth of a second at a time, twice as fast as it plays, backwards. */
    for (int i = 0; i < 40; i++) foil_music_turn(-.02f, -2), usleep(10000);
    usleep(500000);
    foil_music_now(&now);
    check(about(now.ms, from - 800, 160) && now.held, "it goes back with the hand");
    check(ear[1].swings > 200, "and is heard doing so");
    const int stopped = now.ms;
    usleep(150000);
    foil_music_now(&now);
    check(about(now.ms, stopped, 5), "a hand that is still holds it");
    foil_music_let_go(-3);
    check(UNTIL(now.speed < -1), "thrown, it turns back by itself");
    check(UNTIL(now.speed == 1) && now.playing, "until the motor has it again");
    check(UNTIL(now.at >= 2), "and the song goes on to its end");
    foil_music_play(1);
    check(UNTIL(now.ms > 800), "once more");
    foil_music_toggle();
    check(UNTIL(!open_now) && foil_music_grab(), "a record that stands still can be turned too");
    for (int i = 0; i < 20; i++) foil_music_turn(.02f, 2), usleep(10000);
    check(open_now, "with its sound");
    foil_music_let_go(0);
    check(UNTIL(!open_now) && !now.playing, "and rests again afterwards");
    foil_music_grab();
    foil_music_quiet();
    check(!open_now, "a game takes the speaker out of the hand");
    slow = false;

    formats();

    snprintf(command, sizeof command, "rm -r '%s'", data);
    if (system(command)) printf("left %s behind\n", data);
    printf("%s\n", failures ? "FAILED" : "all good");
    return failures != 0;
}
