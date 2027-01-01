/*
 * Two threads meet here. What is played is said by the game's, which also brings it in from the file; the speaker's
 * only takes what lies ready, so a picture that takes long to draw leaves no hole in the sound.
 */
#include "sounds.h"

#include <pthread.h>
#include <string.h>

#include "engine.h"
#include "port.h"

#define TONES 4
#define BLOCK_MAX 1024
#define AHEAD (32 * 1024) /* packed: two seconds at 32 kHz */
#define SIP (4 * 1024)    /* read at once while it plays: a quarter of a second at the least */
#define FIRST (8 * 1024)  /* and before it begins */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void hold(void) { pthread_mutex_lock(&lock); }
static void let(void) { pthread_mutex_unlock(&lock); }

static struct {
    uint32_t phase, step, noise;
    int left, all, volume, shape;
} tones[TONES];

static struct {
    foil_source_t *f;
    uint32_t from, size, at; /* the samples in the file, and how far they were played */
    uint32_t fed;            /* and read: what lies between is in the ring */
    uint8_t *ring;
    uint32_t room, in, out;  /* of the ring; how much ever came and went */
    int block, rate, volume;
    bool again;
    int have, next; /* samples unpacked, and the one that plays now */
    uint32_t part;  /* how far between it and the one after, in 65536ths */
    int16_t last;
} waves[FOIL_SOUNDS];
/* One block of each, unpacked. */
static FOIL_FAR int16_t unpacked[FOIL_SOUNDS][BLOCK_MAX * 2];
static uint8_t *ahead[FOIL_SOUNDS];
static FOIL_FAR uint8_t spare[FOIL_SOUNDS][SIP]; /* when there is no memory for that */

void foil_sounds_reset(void)
{
    hold();
    memset(tones, 0, sizeof tones);
    memset(waves, 0, sizeof waves);
    for (int i = 0; i < FOIL_SOUNDS; i++) foil_big_free(ahead[i]), ahead[i] = NULL;
    let();
}

void foil_sounds_tone(int hertz, int ms, int volume, int shape)
{
    if (hertz < 20 || hertz > 12000 || ms <= 0 || volume <= 0) return;
    int which = 0;
    hold();
    for (int i = 1; i < TONES; i++) if (tones[i].left < tones[which].left) which = i;
    const int frames = (ms > 5000 ? 5000 : ms) * (FOIL_RATE / 1000);
    tones[which].phase = 0;
    tones[which].step = (uint32_t) (((uint64_t) hertz << 32) / FOIL_RATE);
    tones[which].noise = 0x5eed;
    tones[which].left = tones[which].all = frames;
    tones[which].volume = volume > 100 ? 100 : volume;
    tones[which].shape = shape;
    let();
}

static uint32_t le(const uint8_t *p, int n)
{
    uint32_t v = 0;
    for (int i = n - 1; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

/* Brings in up to `much` more, round to the beginning again when it is played so. The file is read without the lock:
 * the speaker never looks at the free part of the ring. */
static void feed(int which, uint32_t much)
{
    while (much) {
        hold();
        foil_source_t *f = waves[which].f;
        uint32_t n = f ? waves[which].room - (waves[which].in - waves[which].out) : 0;
        let();
        if (waves[which].fed >= waves[which].size && waves[which].again) waves[which].fed = 0;
        const uint32_t at = waves[which].in % (waves[which].room ? waves[which].room : 1), rest = waves[which].size - waves[which].fed;
        if (n > much) n = much;
        if (n > rest) n = rest;
        if (n > waves[which].room - at) n = waves[which].room - at;
        if (!n) return;
        const bool good = foil_source_read(f, waves[which].from + waves[which].fed, waves[which].ring + at, n);
        hold();
        if (good) waves[which].in += n, waves[which].fed += n, much -= n;
        else waves[which].f = NULL;
        let();
        if (!good) return;
    }
}

bool foil_sounds_play(int which, foil_source_t *f, uint32_t at, uint32_t size, int volume, bool again)
{
    if (which < 0 || which >= FOIL_SOUNDS) return false;
    foil_sounds_stop(which);
    uint8_t head[12], chunk[28];
    if (size < 12 || !foil_source_read(f, at, head, 12) || memcmp(head, "RIFF", 4) || memcmp(head + 8, "WAVE", 4)) return false;
    int block = 0, rate = 0;
    for (uint32_t pos = 12; size - pos >= 8;) {
        if (!foil_source_read(f, at + pos, chunk, 8)) return false;
        uint32_t n = le(chunk + 4, 4);
        pos += 8;
        if (n > size - pos) n = size - pos;
        if (!memcmp(chunk, "fmt ", 4)) {
            if (n < 16 || !foil_source_read(f, at + pos, chunk, 16) || le(chunk, 2) != 0x11 || le(chunk + 2, 2) != 1 || le(chunk + 14, 2) != 4) return false;
            rate = (int) le(chunk + 4, 4), block = (int) le(chunk + 12, 2);
        } else if (!memcmp(chunk, "data", 4)) {
            if (block < 8 || block > BLOCK_MAX || rate < 4000 || rate > FOIL_RATE || n < 8) return false;
            if (!ahead[which]) ahead[which] = foil_big_alloc(AHEAD);
            /* Nobody else looks at one that does not play. */
            memset(&waves[which], 0, sizeof waves[which]);
            waves[which].from = at + pos, waves[which].size = n;
            waves[which].block = block, waves[which].rate = rate, waves[which].again = again;
            waves[which].volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
            waves[which].ring = ahead[which] ? ahead[which] : spare[which], waves[which].room = ahead[which] ? AHEAD : SIP;
            hold();
            waves[which].f = f;
            let();
            feed(which, FIRST);
            return true;
        }
        if (size - pos < n + (n & 1)) return false;
        pos += n + (n & 1);
    }
    return false;
}

void foil_sounds_stop(int which)
{
    if (which < 0 || which >= FOIL_SOUNDS) return;
    hold();
    waves[which].f = NULL;
    let();
}

bool foil_sounds_playing(int which)
{
    hold();
    const bool is = which >= 0 && which < FOIL_SOUNDS && waves[which].f;
    let();
    return is;
}

void foil_sounds_ahead(void)
{
    for (int i = 0; i < FOIL_SOUNDS; i++) feed(i, AHEAD);
}

void foil_sounds_feed(void)
{
    for (int i = 0; i < FOIL_SOUNDS; i++) feed(i, SIP);
}

enum { GOT, LATE, OVER };

/* Unpacks the next block. LATE: it is not there yet. */
static int next_block(int which)
{
    static const int8_t turn[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    static const int16_t steps[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
        209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
        2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
        20350, 22385, 24623, 27086, 29794, 32767};
    uint8_t in[BLOCK_MAX];
    if (waves[which].at >= waves[which].size) {
        if (!waves[which].again) return OVER;
        waves[which].at = 0;
    }
    uint32_t n = waves[which].size - waves[which].at;
    if (n > (uint32_t) waves[which].block) n = (uint32_t) waves[which].block;
    if (n < 5) return OVER;
    if (waves[which].in - waves[which].out < n) return LATE;
    const uint32_t from = waves[which].out % waves[which].room, part = n < waves[which].room - from ? n : waves[which].room - from;
    memcpy(in, waves[which].ring + from, part);
    memcpy(in + part, waves[which].ring, n - part);
    waves[which].out += n;
    waves[which].at += n;
    int value = (int16_t) le(in, 2), index = in[2] > 88 ? 88 : in[2], made = 0;
    int16_t *out = unpacked[which];
    out[made++] = (int16_t) value;
    for (uint32_t i = 4; i < n; i++) {
        for (int half = 0; half < 2; half++) {
            const int code = half ? in[i] >> 4 : in[i] & 15, step = steps[index];
            int by = step >> 3;
            if (code & 1) by += step >> 2;
            if (code & 2) by += step >> 1;
            if (code & 4) by += step;
            value += code & 8 ? -by : by;
            value = value > 32767 ? 32767 : value < -32768 ? -32768 : value;
            index += turn[code & 7];
            index = index < 0 ? 0 : index > 88 ? 88 : index;
            out[made++] = (int16_t) value;
        }
    }
    waves[which].have = made;
    waves[which].next = 0;
    return GOT;
}

static void add(int16_t *s, int v)
{
    v += *s;
    *s = (int16_t) (v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

void foil_sounds_mix(int16_t *stereo, int frames)
{
    memset(stereo, 0, (size_t) frames * 2 * sizeof *stereo);
    hold();
    for (int w = 0; w < FOIL_SOUNDS; w++) {
        if (!waves[w].f) continue;
        const uint32_t step = ((uint32_t) waves[w].rate << 16) / FOIL_RATE;
        for (int i = 0; i < frames; i++) {
            const int is = waves[w].next < waves[w].have ? GOT : next_block(w);
            if (is == OVER) waves[w].f = NULL;
            if (is != GOT) break;
            /* Halfway values between two samples keep the hiss of a low rate down. */
            const int to = unpacked[w][waves[w].next];
            const int v = (waves[w].last + (int) ((to - waves[w].last) * (int64_t) waves[w].part >> 16)) * waves[w].volume / 100;
            add(&stereo[i * 2], v);
            add(&stereo[i * 2 + 1], v);
            for (waves[w].part += step; waves[w].part >= 65536; waves[w].part -= 65536) waves[w].last = unpacked[w][waves[w].next++];
        }
    }
    for (int t = 0; t < TONES; t++) {
        for (int i = 0; i < frames && tones[t].left > 0; i++, tones[t].left--) {
            const uint32_t was = tones[t].phase;
            tones[t].phase += tones[t].step;
            int v = tones[t].phase >> 31 ? 6000 : -6000;
            if (tones[t].shape == FOIL_TONE_SOFT) {
                const int ramp = (int) (tones[t].phase >> 16); /* a triangle */
                v = (ramp < 32768 ? ramp : 65535 - ramp) - 16384;
                v = v * 9 / 16;
            } else if (tones[t].shape == FOIL_TONE_NOISE) {
                if (tones[t].phase < was) tones[t].noise = tones[t].noise * 1664525u + 1013904223u;
                v = tones[t].noise >> 31 ? 5000 : -5000;
            }
            /* A few milliseconds in and a longer way out, so that no tone clicks. */
            const int in = tones[t].all - tones[t].left, out = tones[t].left;
            if (in < 128) v = v * in / 128;
            if (out < 1024) v = v * out / 1024;
            v = v * tones[t].volume / 100;
            add(&stereo[i * 2], v);
            add(&stereo[i * 2 + 1], v);
        }
    }
    let();
}
