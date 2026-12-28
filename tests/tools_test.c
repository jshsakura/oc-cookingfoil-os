/* The parts of the apps that can be wrong without looking wrong: the sound code and the calendar. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "turbo.h"
#include "../core/app.h"
#include "../core/chats.h"
#include "../core/chime.h"
#include "come.h"
#include "../core/turn.h"
#include "../core/hangul.h"
#include "../core/port.h"
#include "../core/recorder.h"
#include "../core/zones.h"

foil_settings_t foil_settings = {.volume = 100, .effects = true};
static int bad, voice_at, played;
static uint64_t room = 1 << 30;
static double played_power;
#define check(ok, what) do { if (!(ok)) bad++, printf("FAIL %s\n", what); } while (0)

/* A microphone that hears 440 Hz. */
static bool has_mic = true;
bool port_mic_open(void) { voice_at = 0; return has_mic; }
void port_mic_close(void) {}
int port_mic_read(int16_t *mono, int frames)
{
    for (int i = 0; i < frames; i++) mono[i] = (int16_t) (8000 * sin(2 * M_PI * 440 * voice_at++ / 16000));
    return frames;
}
bool port_audio_open(void) { played = 0; played_power = 0; return true; }
void port_audio_close(void) {}
void port_audio_write(const int16_t *stereo, int frames)
{
    for (int i = 0; i < frames; i++) played_power += (double) stereo[i * 2] * stereo[i * 2];
    played += frames;
}
void port_storage_usage(uint64_t *total, uint64_t *left) { *total = *left = room; }

static void wait_for(foil_rec_state_t state)
{
    for (int i = 0; i < 4000 && foil_rec_state() != state; i++) {
        const struct timespec ms = {.tv_nsec = 1000000};
        nanosleep(&ms, NULL);
    }
}

/* A screen that comes in: whatever is sent fits the panel, little is sent twice, and at the
 * end all of the round glass shows the new one at its own place. */
static uint32_t came[466 * 466];
static int came_wrong, came_sent;
static foil_come_t coming_in;
static void came_piece(void *ctx, int x, int y, int w, int h)
{
    (void) ctx;
    came_wrong += ((x | y | w | h) & 1) || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > 466 || y + h > 466 || h > 24;
    if (came_wrong) return;
    came_sent += w * h;
    static uint16_t old[466], new[466], out[466];
    memset(old, 0x11, sizeof old);
    memset(new, 0xee, sizeof new);
    for (int row = 0; row < h; row++) {
        uint32_t *at = &came[(y + row) * 466 + x];
        foil_come_row(&coming_in, x, y + row, w, out, 1, old, new, 1, true);
        for (int i = 0; i < w; i++) at[i] = out[i] == 0xeeee ? 2 + (uint32_t) ((y + row) * 466 + x + i) : 1;
    }
}
static uint32_t plain_keys;
/* Presses the game sees of `key` in so many frames of `pad`. */
static int presses(foil_turbo_t *t, uint32_t pad, int frames, uint32_t key)
{
    int n = 0;
    bool was = false;
    for (int i = 0; i < frames; i++) {
        const bool down = foil_turbo(t, pad, plain_keys, 16743) & key;
        n += down && !was;
        was = down;
    }
    return n;
}

static void turbo(void)
{
    foil_turbo_t t = {0};
    check(presses(&t, FOIL_PAD_A, 55, FOIL_PAD_A) == 1 && !t.on, "a key held for less than a second is one press");
    presses(&t, 0, 2, FOIL_PAD_A);
    presses(&t, FOIL_PAD_A, 65, FOIL_PAD_A);
    check(t.on == FOIL_PAD_A, "held longer it presses itself");
    const int alone = presses(&t, 0, 60, FOIL_PAD_A);
    check(alone >= 9 && alone <= 11, "ten times a second, with the finger gone");
    check(presses(&t, FOIL_PAD_RIGHT | FOIL_PAD_B, 60, FOIL_PAD_B) == 1 && t.on == FOIL_PAD_A, "the other keys are as ever");
    check(presses(&t, FOIL_PAD_A, 8, FOIL_PAD_A) == 0 && !t.on, "a tap ends it, and is no press itself");
    check(presses(&t, 0, 30, FOIL_PAD_A) == 0 && presses(&t, FOIL_PAD_A, 3, FOIL_PAD_A) == 1, "after that a press is a press again");
    presses(&t, 0, 2, FOIL_PAD_A);
    check(presses(&t, FOIL_PAD_RIGHT | FOIL_PAD_B, 600, FOIL_PAD_B) == 1 && !t.on, "with a direction held it never begins");
    check(presses(&t, FOIL_PAD_START, 600, FOIL_PAD_START) == 1, "nor for Start");
    plain_keys = FOIL_PAD_A;
    check(presses(&t, FOIL_PAD_A, 600, FOIL_PAD_A) == 1 && !t.on, "the middle of the picture never begins it");
    plain_keys = 0;
    presses(&t, 0, 2, FOIL_PAD_A), presses(&t, FOIL_PAD_A, 65, FOIL_PAD_A), presses(&t, 0, 5, FOIL_PAD_A);
    plain_keys = FOIL_PAD_A;
    presses(&t, FOIL_PAD_A, 8, FOIL_PAD_A);
    check(t.on == FOIL_PAD_A, "nor ends it");
    plain_keys = 0;
}

static void coming(void)
{
    static const int places[][4] = {{203, 203, 263, 263}, {-10, 203, 50, 263}, {60, 300, 406, 372}, {0, 0, 466, 466}, {301, 77, 302, 78}, {430, 280, 500, 460}};
    int missing = 0, most = 0;
    {
        for (int p = 0; p < 6; p++) {
            memset(came, 0, sizeof came);
            foil_come_begin(&coming_in, 466, places[p][0], places[p][1], places[p][2], places[p][3]);
            for (int part = 0; part < 1000 + 60; part += 60) { /* about sixty pictures a second */
                came_sent = 0;
                foil_come_step(&coming_in, part, came_piece, NULL);
                if (came_sent > most) most = came_sent;
            }
            for (int y = 0; y < 466; y++) {
                for (int x = 0; x < 466; x++) {
                    const int dx = 2 * x - 465, dy = 2 * y - 465;
                    if (dx * dx + dy * dy < 465 * 465) missing += came[y * 466 + x] != 2 + (uint32_t) (y * 466 + x);
                }
            }
        }
    }
    printf("COME missing=%d sent=%d%% of the glass at most\n", missing, most * 100 / (466 * 466));
    check(!came_wrong, "a screen comes in by pieces the panel takes");
    check(most < 466 * 466, "and no step sends as much as the whole picture");
    check(!missing, "at the end all of it is there");
    foil_come_begin(&coming_in, 466, 200, 200, 260, 260);
    check(foil_come_part(&coming_in, 1000, true) < 1000, "the finger that asked for it does not cut it short");
    check(foil_come_part(&coming_in, 2000, false) < 1000 && foil_come_part(&coming_in, 3000, true) == 1000, "the next one does");
    uint16_t before[3][10] = {0}, next[3][10] = {0};
    int first, count;
    check(!foil_come_trim(before[0], next[0], 1, 10, 10, 3, &first, &count), "two pictures that are the same send nothing");
    next[1][3] = next[2][6] = 7;
    check(foil_come_trim(before[0], next[0], 1, 10, 10, 3, &first, &count) && first == 2 && count == 6, "or only the columns that differ");
}

/* A picture sent in pieces to a glass held four ways: put together it is the whole one turned, and a finger comes back
 * to where it is in the picture. */
static void turning(void)
{
    enum { SIDE = 12, W = 6, H = 4 };
    for (int q = 0; q < 4; q++) {
        int glass[SIDE][SIDE];
        bool good = true, fingers = true;
        memset(glass, -1, sizeof glass);
        for (int y = 0; y < SIDE; y += H) for (int x = 0; x < SIDE; x += W) {
            int out[W * H];
            const foil_turned_t t = foil_turned(q, SIDE, x, y, W, H);
            for (int b = 0; b < H; b++) for (int a = 0; a < W; a++) out[t.first + b * t.down + a * t.along] = (y + b) * SIDE + x + a;
            for (int b = 0; b < t.h; b++) for (int a = 0; a < t.w; a++) glass[t.y + b][t.x + a] = out[b * t.w + a];
        }
        for (int16_t y = 0; y < SIDE; y++) for (int16_t x = 0; x < SIDE; x++) {
            int16_t px = x, py = y;
            foil_turn_back(q, SIDE, &px, &py);
            fingers &= glass[y][x] == py * SIDE + px;
        }
        /* Turned once to the right, what was at the bottom left of the device is at the top left. */
        static const int CORNER[4][2] = {{0, 0}, {SIDE - 1, 0}, {SIDE - 1, SIDE - 1}, {0, SIDE - 1}};
        good = glass[CORNER[q][0]][CORNER[q][1]] == 0;
        check(good, "the top left of the picture is at the top left of the glass as it is held");
        check(fingers, "every place of the picture is on the glass, and a finger finds it");
    }
}

/* Every sound of the system: loud enough, never cut off, and the speaker handed over when asked for. */
static void chimes(const char *folder)
{
    enum { MOST = FOIL_RATE * 3 };
    static int16_t all[MOST * 2];
    for (int c = 0; c < CHIMES * FOIL_TONES; c++) {
        foil_settings.tone = c / CHIMES;
        memset(all, 0, sizeof all);
        int at = 0, peak = 0;
        while (at < MOST - 320 && foil_chime_mix((foil_chime_t) (c % CHIMES), at, all + at * 2, 320, 100)) at += 320;
        at += 320;
        for (int i = 0; i < at * 2; i++) if (abs(all[i]) > peak) peak = abs(all[i]);
        check(at < MOST - 320, "a sound ends");
        check(peak > 4000 && peak < 32700, "it is heard and not cut off");
        check(abs(all[0]) < 700 && abs(all[at * 2 - 2]) < 300, "it begins and ends without a click");
        if (folder) {
            char path[300];
            snprintf(path, sizeof path, "%s/%d-%02d.raw", folder, c / CHIMES, c % CHIMES);
            FILE *f = fopen(path, "wb");
            if (f) fwrite(all, 4, (size_t) at, f), fclose(f);
        }
    }
    foil_settings.tone = FOIL_TONE_BELL;
    foil_chime(CHIME_DONE);
    check(foil_chime_busy(), "a sound takes the speaker");
    check(foil_speaker_open(), "a game takes it over");
    check(!foil_chime_busy(), "and the system is silent by then");
    foil_chime(CHIME_TAP);
    check(!foil_chime_busy(), "and stays so");
    foil_speaker_close();
    foil_settings.effects = false;
    foil_chime(CHIME_TAP);
    check(!foil_chime_busy(), "with the effects off a key is silent");
    foil_chime(CHIME_LEVEL);
    check(foil_chime_busy(), "but how loud it is can be heard");
    foil_chime_hush();
    foil_settings.effects = true;
}

static void sound(void)
{
    int16_t in[FOIL_REC_SAMPLES], out[FOIL_REC_SAMPLES];
    uint8_t block[FOIL_REC_BLOCK];
    int index = 0;
    double noise = 0, power = 0;
    for (int b = 0; b < 8; b++) {
        for (int i = 0; i < FOIL_REC_SAMPLES; i++) in[i] = (int16_t) (9000 * sin((b * FOIL_REC_SAMPLES + i) * 0.21));
        foil_rec_pack(in, block, &index);
        foil_rec_unpack(block, out);
        for (int i = 0; b && i < FOIL_REC_SAMPLES; i++) noise += pow(in[i] - out[i], 2), power += pow(in[i], 2);
    }
    check(10 * log10(power / noise) > 25, "the code keeps a voice 25 dB above its own noise");
}

static void files(const char *path)
{
    room = 1024 * 1024 + 256 * 100;
    remove(path);
    check(foil_rec_begin(path), "a note begins");
    wait_for(FOIL_REC_DONE);
    check(foil_rec_state() == FOIL_REC_DONE, "it ends by itself when the room runs out");
    foil_rec_stop(false);
    check(foil_rec_length(path) == 100 * 505 * 1000 / 16000, "it is as long as what was heard");
    check(foil_rec_play(path), "it plays");
    wait_for(FOIL_REC_DONE);
    foil_rec_stop(false);
    check(played == 100 * 505 * 2, "all of it, at the speaker's rate");
    check(fabs(sqrt(played_power / played) - 8000 / sqrt(2)) < 200, "as loud as it was");

    char other[200];
    snprintf(other, sizeof other, "%s.other", path);
    room = 1 << 30;
    foil_rec_begin(other);
    wait_for(FOIL_REC_HEARING);
    foil_rec_stop(true);
    check(foil_rec_length(other) == 0, "one thrown away leaves nothing");
    room = 1000;
    foil_rec_begin(other);
    wait_for(FOIL_REC_FAILED);
    check(foil_rec_state() == FOIL_REC_FAILED, "a full device says so");
    room = 1 << 30;
    has_mic = false;
    foil_rec_begin(other);
    wait_for(FOIL_REC_FAILED);
    check(foil_rec_state() == FOIL_REC_FAILED && foil_rec_length(other) == 0, "so does one without a microphone");
    foil_rec_stop(false);
}

/* Every hour of six years, against the system's own tables. */
static void zones(void)
{
    static const char *const NAMES[FOIL_ZONES] = {"Asia/Seoul", "Asia/Tokyo", "Asia/Shanghai", "Asia/Singapore", "Asia/Bangkok", "Asia/Dubai",
        "Europe/Paris", "Europe/London", "America/New_York", "America/Chicago", "America/Los_Angeles", "Pacific/Honolulu"};
    int wrong = 0;
    for (int z = 0; z < FOIL_ZONES; z++) {
        setenv("TZ", NAMES[z], 1);
        tzset();
        for (int h = 0; h < 24 * 365 * 6; h++) {
            const time_t t = 1767225600 + h * 3600L;
            struct tm real;
            localtime_r(&t, &real);
            const struct tm ours = foil_zone_time(z, t);
            wrong += real.tm_hour != ours.tm_hour || real.tm_mday != ours.tm_mday || real.tm_mon != ours.tm_mon;
            wrong += foil_weekday(real.tm_year + 1900, real.tm_mon, real.tm_mday) != real.tm_wday;
        }
    }
    if (wrong) printf("%d hours differ\n", wrong);
    check(wrong == 0, "the time elsewhere agrees with the system's tables");
}

static char data[100] = "/tmp/foil-chats-XXXXXX";
const char *port_data_dir(void) { return data; }
static int turns, persons;
static char last[2100];
static void turn(bool mine, const char *text) { turns++, persons += mine, snprintf(last, sizeof last, "%s", text); }
static int read_back(int id) { return turns = persons = 0, foil_chats_read(id, turn) ? turns : -1; }

static void chats(void)
{
    char room[160];
    check(mkdtemp(data) != NULL, "a folder to try in");
    check(foil_chats_count() == 0, "no conversations at first");
    const int a = foil_chats_ask(0, "첫 질문"), b = foil_chats_ask(0, "둘째");
    check(a > 0 && b > a, "newer ones have higher numbers");
    check(foil_chats_answer(a, "한 줄\n> 두 줄\n\n끝"), "an answer is kept");
    check(read_back(a) == 2 && persons == 1 && !strcmp(last, "한 줄\n> 두 줄\n\n끝"), "an answer of several lines comes back whole");
    const int again = foil_chats_ask(a, "이어서");
    check(again > b && foil_chats_count() == 2 && foil_chats_id(0) == again && !strcmp(foil_chats_title(0), "첫 질문"), "talking on moves it to the front under its first question");
    check(read_back(again) == 3 && read_back(a) == -1, "all its turns went along");
    foil_chats_forget();
    check(foil_chats_count() == 2 && foil_chats_id(0) == again && !strcmp(foil_chats_title(1), "둘째"), "the folder says the same");
    foil_chats_drop(b);
    check(!foil_chats_answer(b, "늦은 답") && read_back(b) == -1 && foil_chats_count() == 1, "a late answer does not bring a deleted one back");
    char wide[1801];
    for (int i = 0; i < 1800; i += 3) memcpy(wide + i, "가", 4);
    foil_chats_answer(again, wide);
    check(read_back(again) == 4 && !strcmp(last, wide), "the longest answer comes back whole");
    for (int i = 0; i < FOIL_CHATS + 5; i++) foil_chats_ask(0, wide);
    check(foil_chats_count() == FOIL_CHATS && read_back(again) == -1, "the oldest make room");
    check(strlen(foil_chats_title(0)) % 3 == 0, "a title is cut between letters");
    while (foil_chats_count()) foil_chats_drop(foil_chats_id(0));
    snprintf(room, sizeof room, "%s/chats", data);
    check(rmdir(room) == 0 && rmdir(data) == 0, "nothing is left behind");
}

int main(int argc, char **argv)
{
    turning();
    coming();
    turbo();
    chimes(argc > 2 ? argv[2] : NULL);
    chats();
    sound();
    files(argc > 1 ? argv[1] : "note.wav");
    zones();
    printf(bad ? "%d failed\n" : "tools: all good\n", bad);
    return bad != 0;
}
