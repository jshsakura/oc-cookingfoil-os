#include "hub_voice.h"
#include "chime.h"

#include <math.h>

#include "engine.h"
#include "hub_internal.h"
#include "music.h"

enum {
    RATE = 16000,
    PIECE = RATE / 50,                      /* 20 ms at a time */
    MOST = RATE * FOIL_VOICE_SECONDS,       /* what the hub takes at once */
    HEAD = 44,
    SETTLE = 6,                             /* pieces skipped while the microphone wakes up */
    PAUSE = 70,                             /* pieces of quiet that end a sentence: 1.4 s */
    SPOKEN = 12,                            /* pieces of voice before a pause counts */
    ROOM = 400,                             /* the loudest a quiet room is taken for */
    LOUDEST = 6000,                         /* a voice close to the glass */
    WRITE_MS = 45000,
};

static struct {
    pthread_mutex_t lock;
    foil_voice_state_t state;
    bool korean, end, cancel;
    int level, used, low, high;
    int64_t since;
    char words[600];
} voice = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&voice.lock); }
static void let(void) { pthread_mutex_unlock(&voice.lock); }

bool foil_voice_begin(bool korean)
{
    hold();
    const bool taken = voice.state == FOIL_VOICE_IDLE;
    if (taken) {
        voice.state = FOIL_VOICE_STARTING;
        voice.korean = korean;
        voice.since = port_us();
        voice.end = voice.cancel = false;
        voice.level = voice.used = voice.high = 0;
        voice.low = 1 << 15;
    }
    let();
    return taken;
}

void foil_voice_end(void)
{
    hold();
    voice.end = true;
    let();
}

void foil_voice_cancel(void)
{
    hold();
    voice.cancel = true;
    if (voice.state == FOIL_VOICE_DONE || voice.state == FOIL_VOICE_FAILED) voice.state = FOIL_VOICE_IDLE;
    let();
}

foil_voice_state_t foil_voice_state(void)
{
    hold();
    const foil_voice_state_t state = voice.state;
    let();
    return state;
}

int foil_voice_level(void)
{
    hold();
    const int level = voice.level;
    let();
    return level;
}

int foil_voice_used(void)
{
    hold();
    const int used = voice.used;
    let();
    return used;
}

void foil_voice_range(int *low, int *high)
{
    hold();
    *low = voice.low;
    *high = voice.high;
    let();
}

/* Read by the interface only after the state is DONE or FAILED, and not written again before foil_voice_taken(). */
const char *foil_voice_words(void) { return voice.words; }

void foil_voice_taken(void)
{
    hold();
    if (voice.state == FOIL_VOICE_DONE || voice.state == FOIL_VOICE_FAILED) voice.state = FOIL_VOICE_IDLE;
    let();
}

static void finish(foil_voice_state_t state, const char *words)
{
    hold();
    snprintf(voice.words, sizeof voice.words, "%s", words);
    voice.state = voice.cancel ? FOIL_VOICE_IDLE : state;
    let();
}

/* How loud one piece is, without the steady offset a microphone has. */
static int loudness(const int16_t *s, int count)
{
    int64_t sum = 0, square = 0;
    for (int i = 0; i < count; i++) sum += s[i], square += (int32_t) s[i] * s[i];
    const int64_t mean = sum / count;
    return (int) sqrtf((float) (square / count - mean * mean));
}

/* Fills `sound` until told to stop, a sentence is over or the time is up. The samples heard. */
static int listen(int16_t *sound)
{
    int have = 0, spoken = 0, quiet = 0, room = ROOM;
    for (int i = 0; i < SETTLE; i++) {
        if (port_mic_read(sound, PIECE) != PIECE) return 0;
    }
    hold();
    voice.state = FOIL_VOICE_LISTENING;
    let();
    while (have + PIECE <= MOST) {
        if (port_mic_read(sound + have, PIECE) != PIECE) break;
        const int loud = loudness(sound + have, PIECE);
        have += PIECE;
        /* The room itself is the quietest there has been. A voice may be there from the first
         * piece on, so what counts as quiet has a ceiling; in a louder room a press ends it. */
        if (loud < room) room = loud;
        const bool talks = loud > room * 3 + 120;
        spoken += talks;
        quiet = talks ? 0 : quiet + 1;
        hold();
        const int level = loud >= LOUDEST ? 100 : loud * 100 / LOUDEST;
        voice.level = level > voice.level ? level : (voice.level * 3 + level) / 4;
        if (loud < voice.low) voice.low = loud;
        if (loud > voice.high) voice.high = loud;
        voice.used = (int) ((int64_t) have * 100 / MOST);
        const bool stop = voice.end || voice.cancel;
        let();
        if (stop || (spoken >= SPOKEN && quiet >= PAUSE)) break;
    }
    return have;
}

static void put(uint8_t *at, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; i++) at[i] = (uint8_t) (value >> (8 * i));
}

static void wav_head(uint8_t *h, uint32_t bytes)
{
    memcpy(h, "RIFF    WAVEfmt ", 16);
    put(h + 4, bytes + HEAD - 8, 4);
    put(h + 16, 16, 4);
    put(h + 20, 1, 2); /* plain samples */
    put(h + 22, 1, 2);
    put(h + 24, RATE, 4);
    put(h + 28, RATE * 2, 4);
    put(h + 32, 2, 2);
    put(h + 34, 16, 2);
    memcpy(h + 36, "data", 4);
    put(h + 40, bytes, 4);
}

static bool gone(void *ctx)
{
    hold();
    const bool cancel = voice.cancel;
    let();
    return cancel || stop_stale(ctx);
}

static void write_down(const uint8_t *wav, size_t size, bool korean)
{
    const call_t c = call_now();
    answer_t a = {.epoch = c.epoch};
    const hub_body_t body = {.data = wav, .size = size, .type = "audio/wav", .wait_ms = WRITE_MS};
    const int status = hub_send(&c, "POST", korean ? "/api/device/speech?lang=ko" : "/api/device/speech?lang=en", &body, collect, gone, &a);
    char words[sizeof voice.words] = "";
    if (status == 200 && a.length) foil_json_string(foil_json_member(a.text, "text"), words, sizeof words);
    free(a.text);
    if (words[0]) finish(FOIL_VOICE_DONE, words);
    else if (status == 0) finish(FOIL_VOICE_FAILED, SAY_UNREACHABLE);
    else if (status == 200 || status == 422) finish(FOIL_VOICE_FAILED, "No voice was heard. Speak a little closer");
    else if (status == 404) finish(FOIL_VOICE_FAILED, "This hub cannot write down speech yet");
    else if (status == 503) finish(FOIL_VOICE_FAILED, "The hub has no speech engine set up");
    else if (status == 429) finish(FOIL_VOICE_FAILED, SAY_BUSY);
    else if (status == 401 || status == 403) finish(FOIL_VOICE_FAILED, SAY_DENIED);
    else finish(FOIL_VOICE_FAILED, "That could not be written down. Say it again");
}

void step_voice(void)
{
    hold();
    const bool wanted = voice.state == FOIL_VOICE_STARTING, korean = voice.korean, dropped = voice.cancel;
    const int64_t since = voice.since;
    let();
    if (!wanted) return;
    if (dropped) return finish(FOIL_VOICE_IDLE, "");
    const char *why;
    if (hub_coming(since, &why)) return;
    if (why) return finish(FOIL_VOICE_FAILED, why);
    uint8_t *wav = foil_big_alloc(HEAD + MOST * 2);
    foil_music_quiet();
    if (!wav || !foil_mic_open()) {
        foil_big_free(wav);
        return finish(FOIL_VOICE_FAILED, "The microphone did not start");
    }
    const uint32_t bytes = (uint32_t) listen((int16_t *) (wav + HEAD)) * 2;
    foil_mic_close();
    hold();
    const bool cancel = voice.cancel;
    if (!cancel) voice.state = FOIL_VOICE_WRITING;
    let();
    if (cancel) finish(FOIL_VOICE_IDLE, "");
    else if (!bytes) finish(FOIL_VOICE_FAILED, "The microphone did not start");
    else {
        wav_head(wav, bytes);
        write_down(wav, HEAD + bytes, korean);
    }
    foil_big_free(wav);
}
