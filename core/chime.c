#include "music.h"
#include "chime.h"

#include <math.h>
#include <pthread.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "engine.h"
#include "port.h"

#define BLOCK 320      /* 10 ms */
#define VOICES 8
#define NOTE CHIMES /* a voice with a note of its own */
#define LINGER_S 8     /* the speaker takes a moment to wake, which the next key would have to wait for */
#define STACK 6144

/* A note begins at `at`, rings for `ms` and fades all the way. */
typedef struct { uint16_t at, hz, ms, loud; } note_t;

enum { STEPS = 5 };

/* The speaker is the size of a fingernail: under 500 Hz there is next to nothing. All of it is one family of
   notes, C D E G A, so no two of them clash. */
static const note_t NOTES[CHIMES][6] = {
    [CHIME_TAP] = {{0, 1568, 38, 9000}},
    [CHIME_OPEN] = {{0, 1047, 45, 8000}, {38, 1568, 70, 9500}},
    [CHIME_BACK] = {{0, 1319, 45, 8000}, {38, 880, 70, 9000}},
    [CHIME_ON] = {{0, 1175, 60, 10000}, {60, 1760, 120, 12000}},
    [CHIME_OFF] = {{0, 1175, 60, 10000}, {60, 784, 120, 11000}},
    [CHIME_KEY] = {{0, 1175, 28, 8600}},
    [CHIME_ERASE] = {{0, 1047, 30, 7000}, {22, 784, 45, 7000}},
    [CHIME_PAGE] = {{0, 784, 60, 7000}, {35, 1047, 60, 7500}, {70, 1319, 60, 8000}, {105, 1568, 120, 8500}},
    [CHIME_LIFT] = {{0, 880, 50, 8000}, {40, 1319, 90, 9000}},
    [CHIME_DROP] = {{0, 1047, 40, 9000}, {30, 659, 130, 11000}},
    [CHIME_ADD] = {{0, 1047, 80, 9000}, {60, 1319, 80, 9500}, {120, 2093, 260, 11000}},
    [CHIME_REMOVE] = {{0, 1319, 60, 9000}, {50, 1047, 60, 9000}, {100, 659, 200, 10500}},
    [CHIME_POKE] = {{0, 1319, 50, 8500}, {45, 1760, 60, 9000}, {90, 2093, 160, 9500}},
    [CHIME_SEND] = {{0, 784, 60, 10000}, {50, 1175, 110, 12000}},
    [CHIME_REPLY] = {{0, 1047, 90, 11000}, {70, 1319, 90, 11000}, {140, 1568, 220, 13000}},
    [CHIME_FAIL] = {{0, 784, 130, 12000}, {120, 587, 240, 13000}},
    [CHIME_UNLOCK] = {{0, 1175, 50, 9000}, {55, 1760, 90, 11000}, {120, 2349, 260, 12000}},
    [CHIME_DONE] = {{0, 1047, 160, 12000}, {90, 1319, 160, 12000}, {180, 1568, 180, 13000}, {270, 2093, 480, 15000}},
    [CHIME_PLUG] = {{0, 784, 160, 12000}, {110, 1568, 360, 14000}},
    [CHIME_LEVEL] = {{0, 1047, 180, 15000}, {110, 1568, 300, 15000}},
    [CHIME_CALL] = {{0, 1760, 170, 20000}, {200, 1760, 170, 20000}, {400, 2349, 300, 21000}, {900, 1760, 170, 20000}, {1100, 1760, 170, 20000}, {1300, 2349, 420, 21000}},
};

static struct {
    pthread_mutex_t lock;
    pthread_cond_t more, freed;
    bool up;      /* the thread is there, and with it the speaker */
    int taken;    /* others who have the speaker or the microphone */
    struct { bool on; foil_chime_t which; int at; note_t own; int step; } voice[VOICES];
} chime = {.lock = PTHREAD_MUTEX_INITIALIZER, .more = PTHREAD_COND_INITIALIZER, .freed = PTHREAD_COND_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&chime.lock); }
static void let(void) { pthread_mutex_unlock(&chime.lock); }

/* A quarter of a wave is enough to know all of it. */
static float wave(uint32_t phase)
{
    static float quarter[129];
    if (quarter[128] == 0.0f) {
        for (int i = 0; i <= 128; i++) quarter[i] = sinf((float) i * 3.14159265f / 256.0f);
    }
    const uint32_t in = phase << 2 >> 2, half = phase >> 31, back = phase >> 30 & 1;
    const float at = (float) (in >> 14) / 65536.0f * 128.0f;
    const float where = back ? 128.0f - at : at;
    const int i = where >= 128.0f ? 127 : (int) where;
    const float v = quarter[i] + (quarter[i + 1] - quarter[i]) * (where - (float) i);
    return half ? -v : v;
}

/* Up a scale of five notes, in 1/1024: none of them clashes with what the others play. */
static uint32_t raised(uint32_t hz, int step)
{
    static const uint16_t UP[STEPS] = {1024, 1149, 1534, 1366, 1722};
    int by = step % STEPS;
    return hz * UP[by < 0 ? by + STEPS : by] >> 10;
}

/* One struck thing at sample `t` of `all`, between -1 and 1. */
static float struck(int tone, uint32_t step, uint32_t t, float left)
{
    const float body = left * left * left;
    const uint32_t at = step * t;
    switch (tone) {
    case FOIL_TONE_WOOD: /* a bar of wood: gone at once, and its overtone is two octaves up */
        return wave(at) * body * left * 0.85f + wave(at * 4u) * body * body * body * 0.3f;
    case FOIL_TONE_WATER: { /* a drop: it bends upwards as it closes */
        const uint32_t part = step / 5u * 2u;
        return wave(part * 2u * t + (uint32_t) ((float) part * (1.0f - left)) * t) * left * left;
    }
    case FOIL_TONE_GAME: /* nearly square, as on an old console */
        return (wave(at) + wave(at * 3u) * 0.33f + wave(at * 5u) * 0.2f) * left * 0.62f;
    case FOIL_TONE_BOX: /* the comb of a music box: an octave above, and a ring that is no part of the note */
        return wave(at * 2u) * body * 0.62f + wave(at) * body * left * 0.22f + wave(at / 4u * 23u) * body * body * body * 0.2f;
    default: /* An overtone that dies sooner makes it a struck thing and not a beep. */
        return wave(at) * body * 0.8f + wave(at * 3u) * body * body * left * 0.2f;
    }
}

static bool mix(const note_t *notes, int count, int at, int16_t *stereo, int frames, int volume, int tone, int raise)
{
    enum { ATTACK = FOIL_RATE / 400 };
    bool more = false;
    for (int n = 0; n < count && notes[n].hz; n++) {
        const note_t *note = &notes[n];
        const int from = note->at * (FOIL_RATE / 1000), all = note->ms * (FOIL_RATE / 1000);
        if (at + frames < from + all) more = true;
        const uint32_t step = (uint32_t) (((uint64_t) raised(note->hz, raise) << 32) / FOIL_RATE);
        const float loud = (float) note->loud * (float) volume / 100.0f;
        for (int i = from > at ? from - at : 0; i < frames; i++) {
            const int t = at + i - from;
            if (t >= all) break;
            const float left = 1.0f - (float) t / (float) all;
            const float in = t < ATTACK ? (float) t / (float) ATTACK : 1.0f;
            const float v = loud * in * struck(tone, step, (uint32_t) t, left);
            for (int side = 0; side < 2; side++) {
                const int sum = stereo[i * 2 + side] + (int) v;
                stereo[i * 2 + side] = (int16_t) (sum > 32767 ? 32767 : sum < -32768 ? -32768 : sum);
            }
        }
    }
    return more;
}

bool foil_chime_mix(foil_chime_t which, int at, int16_t *stereo, int frames, int volume) { return mix(NOTES[which], 6, at, stereo, frames, volume, foil_settings.tone, 0); }

static void *run(void *unused)
{
    (void) unused;
    int16_t *block = foil_big_alloc(BLOCK * 4);
    const bool open = block && port_audio_open();
    hold();
    while (open && !chime.taken) {
        bool any = false;
        memset(block, 0, BLOCK * 4);
        for (int i = 0; i < VOICES; i++) {
            if (!chime.voice[i].on) continue;
            any = true;
            chime.voice[i].on = chime.voice[i].which == NOTE ? mix(&chime.voice[i].own, 1, chime.voice[i].at, block, BLOCK, foil_settings.volume, FOIL_TONE_BELL, 0)
                                                              : mix(NOTES[chime.voice[i].which], 6, chime.voice[i].at, block, BLOCK, foil_settings.volume, foil_settings.tone, chime.voice[i].step);
            chime.voice[i].at += BLOCK;
        }
        if (any) {
            let();
            port_audio_write(block, BLOCK);
            hold();
            continue;
        }
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += LINGER_S;
        if (pthread_cond_timedwait(&chime.more, &chime.lock, &until) != 0) {
            for (int i = 0; i < VOICES; i++) any |= chime.voice[i].on;
            if (!any) break;
        }
    }
    let();
    if (open) port_audio_close();
    foil_big_free(block);
    hold();
    memset(chime.voice, 0, sizeof chime.voice);
    chime.up = false;
    pthread_cond_broadcast(&chime.freed);
    let();
    return NULL;
}

static void sound(foil_chime_t which, note_t own, int step)
{
    hold();
    if (!chime.taken) {
        int to = 0;
        for (int i = 0; i < VOICES; i++) {
            /* The same thing again starts over, and does not pile up on itself. */
            if (chime.voice[i].on && chime.voice[i].which == which && chime.voice[i].own.hz == own.hz) { to = i; break; }
            if (!chime.voice[i].on || (chime.voice[to].on && chime.voice[i].at > chime.voice[to].at)) to = i;
        }
        chime.voice[to].on = true;
        chime.voice[to].which = which;
        chime.voice[to].own = own;
        chime.voice[to].step = step;
        chime.voice[to].at = 0;
        if (!chime.up) {
            pthread_t thread;
            pthread_attr_t attr;
            pthread_attr_init(&attr);
            pthread_attr_setstacksize(&attr, STACK);
            pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            chime.up = pthread_create(&thread, &attr, run, NULL) == 0;
            pthread_attr_destroy(&attr);
        }
        pthread_cond_signal(&chime.more);
    }
    let();
}

void foil_chime(foil_chime_t which) { foil_chime_step(which, 0); }

void foil_chime_step(foil_chime_t which, int step)
{
    if (!foil_settings.volume || (!foil_settings.effects && which != CHIME_LEVEL && which != CHIME_CALL)) return;
    sound(which, (note_t) {0}, step);
}

void foil_chime_note(int hertz)
{
    if (foil_settings.volume) sound(NOTE, (note_t) {.hz = (uint16_t) hertz, .ms = 1500, .loud = 9500}, 0);
}

static void take(void)
{
    hold();
    chime.taken++;
    pthread_cond_signal(&chime.more);
    while (chime.up) pthread_cond_wait(&chime.freed, &chime.lock);
    let();
}

static void give(void)
{
    hold();
    if (chime.taken) chime.taken--;
    let();
}

void foil_chime_hush(void)
{
    take();
    give();
}

bool foil_chime_busy(void)
{
    hold();
    const bool up = chime.up;
    let();
    return up;
}

bool foil_speaker_open(void)
{
    take();
    if (port_audio_open()) return true;
    give();
    return false;
}

#ifdef FOIL_MUSIC
bool foil_speaker_open_at(int rate)
{
    take();
    if (port_audio_open_at(rate)) return true;
    give();
    return false;
}
#endif

void foil_speaker_close(void)
{
    port_audio_close();
    give();
}

bool foil_mic_open(void)
{
    take();
    if (port_mic_open()) return true;
    give();
    return false;
}

void foil_mic_close(void)
{
    port_mic_close();
    give();
}
