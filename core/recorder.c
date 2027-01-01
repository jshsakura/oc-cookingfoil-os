#include "chime.h"
#include "recorder.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "engine.h"
#include "port.h"
#include "music.h"

enum {
    RATE = 16000,
    HEAD = 60,
    SETTLE = 6,          /* pieces of 20 ms skipped while the microphone wakes up */
    WAITING = 128,       /* blocks that may wait for the flash: 4 s */
    SPARE = 1024 * 1024, /* room on the device a note never takes */
    LOUDEST = 6000,
    STACK = 6 * 1024,
};

static struct {
    pthread_mutex_t lock;
    pthread_cond_t more;
    pthread_t thread;
    bool up, stop, drop;
    foil_rec_state_t state;
    int blocks, level;
    char path[160];
    /* Blocks between the microphone, which cannot wait, and the flash, which makes it. */
    uint8_t *queue;
    unsigned in, out;
    bool last, full;
} rec = {.lock = PTHREAD_MUTEX_INITIALIZER, .more = PTHREAD_COND_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&rec.lock); }
static void let(void) { pthread_mutex_unlock(&rec.lock); }

/* ------------------------------------------------------------------ IMA ADPCM */

static const int16_t STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t MOVE[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

/* What a code means after what came before it. */
static int follow(int code, int *value, int *index)
{
    const int step = STEP[*index];
    int by = step >> 3;
    if (code & 4) by += step;
    if (code & 2) by += step >> 1;
    if (code & 1) by += step >> 2;
    const int next = *value + (code & 8 ? -by : by);
    *value = next > 32767 ? 32767 : next < -32768 ? -32768 : next;
    const int at = *index + MOVE[code & 7];
    *index = at < 0 ? 0 : at > 88 ? 88 : at;
    return *value;
}

static int code_for(int sample, int *value, int *index)
{
    int step = STEP[*index], off = sample - *value, code = 0;
    if (off < 0) code = 8, off = -off;
    for (int bit = 4; bit; bit >>= 1, step >>= 1) {
        if (off >= step) code |= bit, off -= step;
    }
    follow(code, value, index);
    return code;
}

void foil_rec_pack(const int16_t *samples, uint8_t *block, int *index)
{
    int value = samples[0];
    block[0] = (uint8_t) value;
    block[1] = (uint8_t) (value >> 8);
    block[2] = (uint8_t) *index;
    block[3] = 0;
    for (int i = 4; i < FOIL_REC_BLOCK; i++) {
        const int low = code_for(samples[(i - 4) * 2 + 1], &value, index);
        block[i] = (uint8_t) (low | code_for(samples[(i - 4) * 2 + 2], &value, index) << 4);
    }
}

void foil_rec_unpack(const uint8_t *block, int16_t *samples)
{
    int value = (int16_t) (block[0] | block[1] << 8), index = block[2] > 88 ? 88 : block[2];
    samples[0] = (int16_t) value;
    for (int i = 4; i < FOIL_REC_BLOCK; i++) {
        samples[(i - 4) * 2 + 1] = (int16_t) follow(block[i] & 15, &value, &index);
        samples[(i - 4) * 2 + 2] = (int16_t) follow(block[i] >> 4, &value, &index);
    }
}

/* ------------------------------------------------------------------ the file */

static void put(uint8_t *at, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; i++) at[i] = (uint8_t) (value >> (8 * i));
}

static void head(uint8_t *h, uint32_t blocks)
{
    const uint32_t bytes = blocks * FOIL_REC_BLOCK;
    memset(h, 0, HEAD);
    memcpy(h, "RIFF....WAVEfmt ", 16);
    put(h + 4, bytes + HEAD - 8, 4);
    put(h + 16, 20, 4);
    put(h + 20, 0x11, 2);
    put(h + 22, 1, 2);
    put(h + 24, RATE, 4);
    put(h + 28, RATE * FOIL_REC_BLOCK / FOIL_REC_SAMPLES, 4);
    put(h + 32, FOIL_REC_BLOCK, 2);
    put(h + 34, 4, 2);
    put(h + 36, 2, 2);
    put(h + 38, FOIL_REC_SAMPLES, 2);
    memcpy(h + 40, "fact", 4);
    put(h + 44, 4, 4);
    put(h + 48, blocks * FOIL_REC_SAMPLES, 4);
    memcpy(h + 52, "data", 4);
    put(h + 56, bytes, 4);
}

/* Opens one of ours and stands at its first block. The number of blocks, or 0. */
static int open_note(const char *path, FILE **file)
{
    uint8_t h[HEAD], own[HEAD];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    const int blocks = (int) ((ftell(f) - HEAD) / FOIL_REC_BLOCK);
    fseek(f, 0, SEEK_SET);
    head(own, 0);
    if (blocks < 1 || fread(h, 1, HEAD, f) != HEAD || memcmp(h + 8, own + 8, 40) != 0) {
        fclose(f);
        return 0;
    }
    *file = f;
    return blocks;
}

static int block_ms(int blocks) { return (int) ((int64_t) blocks * FOIL_REC_SAMPLES * 1000 / RATE); }

int foil_rec_length(const char *path)
{
    FILE *f;
    const int blocks = open_note(path, &f);
    if (blocks) fclose(f);
    return block_ms(blocks);
}

static int loudness(const int16_t *s, int count);

bool foil_rec_shape(const char *path, uint8_t *levels, int count)
{
    FILE *f;
    const int blocks = open_note(path, &f);
    if (!blocks) return false;
    const long from = ftell(f);
    uint8_t block[FOIL_REC_BLOCK];
    int16_t *sound = malloc(FOIL_REC_SAMPLES * sizeof *sound);
    int most = LOUDEST / 12; /* a room in which nobody speaks stays a low line */
    int *loud = malloc((size_t) count * sizeof *loud);
    bool good = sound && loud;
    for (int i = 0; good && i < count; i++) {
        const long at = (long) ((int64_t) i * blocks / count);
        good = fseek(f, from + at * FOIL_REC_BLOCK, SEEK_SET) == 0 && fread(block, 1, sizeof block, f) == sizeof block;
        if (!good) break;
        foil_rec_unpack(block, sound);
        loud[i] = loudness(sound, FOIL_REC_SAMPLES);
        if (loud[i] > most) most = loud[i];
    }
    for (int i = 0; good && i < count; i++) levels[i] = (uint8_t) (loud[i] * 100 / most);
    free(loud);
    free(sound);
    fclose(f);
    return good;
}

/* ------------------------------------------------------------------ hearing */

static void *write_down(void *ctx)
{
    FILE *f = ctx;
    for (;;) {
        hold();
        while (rec.in == rec.out && !rec.last) pthread_cond_wait(&rec.more, &rec.lock);
        const bool over = rec.in == rec.out;
        const unsigned at = rec.out % WAITING;
        let();
        if (over) return NULL;
        const bool wrote = fwrite(rec.queue + at * FOIL_REC_BLOCK, 1, FOIL_REC_BLOCK, f) == FOIL_REC_BLOCK;
        hold();
        rec.out++;
        if (!wrote) rec.full = true;
        let();
    }
}

static int loudness(const int16_t *s, int count)
{
    int64_t sum = 0;
    int far = 0;
    for (int i = 0; i < count; i++) sum += s[i];
    const int mean = (int) (sum / count);
    for (int i = 0; i < count; i++) {
        const int off = s[i] > mean ? s[i] - mean : mean - s[i];
        if (off > far) far = off;
    }
    return far;
}

/* Until told to stop, or there is no more time or room. The blocks heard. */
static int hear(int most)
{
    static FOIL_FAR int16_t sound[FOIL_REC_SAMPLES];
    int index = 0, blocks = 0;
    for (int i = 0; i < SETTLE; i++) {
        if (port_mic_read(sound, RATE / 50) != RATE / 50) return 0;
    }
    hold();
    rec.state = FOIL_REC_HEARING;
    let();
    for (bool stop = false; !stop && blocks < most;) {
        if (port_mic_read(sound, FOIL_REC_SAMPLES) != FOIL_REC_SAMPLES) break;
        foil_rec_pack(sound, rec.queue + rec.in % WAITING * FOIL_REC_BLOCK, &index);
        const int loud = loudness(sound, FOIL_REC_SAMPLES) * 100 / LOUDEST;
        hold();
        rec.level = loud > 100 ? 100 : loud > rec.level ? loud : (rec.level * 3 + loud) / 4;
        /* The flash is four seconds behind: something is wrong with it, and going on would tear the sound. */
        stop = rec.stop || rec.full || rec.in - rec.out >= WAITING - 1;
        rec.in++;
        rec.blocks = ++blocks;
        pthread_cond_signal(&rec.more);
        let();
    }
    return blocks;
}

static bool threaded(pthread_t *thread, void *(*work)(void *), void *ctx)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK);
    const bool up = pthread_create(thread, &attr, work, ctx) == 0;
    pthread_attr_destroy(&attr);
    return up;
}

/* What the file held in full; the name it is kept under appears only when it is whole. */
static bool keep(FILE *f, const char *temp, int blocks)
{
    uint8_t h[HEAD];
    head(h, (uint32_t) blocks);
    bool good = blocks > 0 && !rec.drop && fseek(f, 0, SEEK_SET) == 0 && fwrite(h, 1, HEAD, f) == HEAD;
    good = fclose(f) == 0 && good && foil_replace_file(temp, rec.path);
    if (!good) remove(temp);
    return good;
}

static foil_rec_state_t record(void)
{
    char temp[sizeof rec.path + 4];
    uint8_t h[HEAD];
    uint64_t all = 0, left = 0;
    port_storage_usage(&all, &left);
    const uint64_t room = left > SPARE ? (left - SPARE) / FOIL_REC_BLOCK : 0;
    const int time = (int) ((int64_t) FOIL_REC_MOST_MS * RATE / 1000 / FOIL_REC_SAMPLES);
    const int most = room < (uint64_t) time ? (int) room : time;
    snprintf(temp, sizeof temp, "%s.new", rec.path);
    if (most < 1) return FOIL_REC_FAILED;
    rec.queue = foil_big_alloc(WAITING * FOIL_REC_BLOCK);
    FILE *f = rec.queue ? fopen(temp, "wb") : NULL;
    if (!f) {
        foil_big_free(rec.queue);
        return FOIL_REC_FAILED;
    }
    setvbuf(f, NULL, _IOFBF, 4096);
    head(h, 0);
    int blocks = 0;
    pthread_t writer;
    const bool heard = fwrite(h, 1, HEAD, f) == HEAD && foil_mic_open();
    if (heard && threaded(&writer, write_down, f)) {
        blocks = hear(most);
        hold();
        rec.last = true;
        pthread_cond_signal(&rec.more);
        let();
        pthread_join(writer, NULL);
    }
    if (heard) foil_mic_close();
    const bool good = keep(f, temp, rec.full ? (int) rec.out - 1 : blocks);
    foil_big_free(rec.queue);
    return good || rec.drop ? FOIL_REC_DONE : FOIL_REC_FAILED;
}

/* ------------------------------------------------------------------ playing */

static foil_rec_state_t play(void)
{
    static FOIL_FAR int16_t sound[FOIL_REC_SAMPLES], both[FOIL_REC_SAMPLES * 4];
    uint8_t block[FOIL_REC_BLOCK];
    FILE *f;
    int blocks = open_note(rec.path, &f), before = 0;
    if (!blocks) return FOIL_REC_FAILED;
    if (!foil_speaker_open()) {
        fclose(f);
        return FOIL_REC_FAILED;
    }
    while (blocks-- > 0 && fread(block, 1, sizeof block, f) == sizeof block) {
        foil_rec_unpack(block, sound);
        /* The speaker runs twice as fast as the microphone: one sample goes between every two. */
        for (int i = 0; i < FOIL_REC_SAMPLES; i++) {
            const int now = sound[i] * foil_settings.volume / 100;
            both[i * 4] = both[i * 4 + 1] = (int16_t) ((before + now) / 2);
            both[i * 4 + 2] = both[i * 4 + 3] = (int16_t) now;
            before = now;
        }
        port_audio_write(both, FOIL_REC_SAMPLES * 2);
        const int loud = loudness(sound, FOIL_REC_SAMPLES) * 100 / LOUDEST;
        hold();
        rec.blocks++;
        rec.level = loud > 100 ? 100 : loud > rec.level ? loud : (rec.level * 3 + loud) / 4;
        const bool stop = rec.stop;
        let();
        if (stop) break;
    }
    foil_speaker_close();
    fclose(f);
    return FOIL_REC_DONE;
}

/* ------------------------------------------------------------------ from the interface */

static void *run(void *ctx)
{
    (void) ctx;
    const foil_rec_state_t end = rec.state == FOIL_REC_PLAYING ? play() : record();
    hold();
    rec.state = end;
    rec.level = 0;
    let();
    return NULL;
}

static bool start(const char *path, foil_rec_state_t as)
{
    foil_rec_stop(false);
    foil_music_quiet();
    if (snprintf(rec.path, sizeof rec.path, "%s", path) >= (int) sizeof rec.path) return false;
    rec.stop = rec.drop = rec.last = rec.full = false;
    rec.blocks = rec.level = 0;
    rec.in = rec.out = 0;
    rec.state = as;
    rec.up = threaded(&rec.thread, run, NULL);
    if (!rec.up) rec.state = FOIL_REC_FAILED;
    return rec.up;
}

bool foil_rec_begin(const char *path) { return start(path, FOIL_REC_STARTING); }
bool foil_rec_play(const char *path) { return start(path, FOIL_REC_PLAYING); }

void foil_rec_stop(bool drop)
{
    hold();
    rec.stop = true;
    if (drop) rec.drop = true;
    let();
    if (rec.up) pthread_join(rec.thread, NULL);
    rec.up = false;
    rec.state = FOIL_REC_IDLE;
}

foil_rec_state_t foil_rec_state(void)
{
    hold();
    const foil_rec_state_t state = rec.state;
    let();
    return state;
}

int foil_rec_ms(void)
{
    hold();
    const int blocks = rec.blocks;
    let();
    return block_ms(blocks);
}

int foil_rec_level(void)
{
    hold();
    const int level = rec.level;
    let();
    return level;
}
