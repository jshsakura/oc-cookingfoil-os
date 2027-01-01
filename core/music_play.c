/*
 * The sound: read from the file by one thread, played by another, with a ring between them. What was unpacked
 * stays for a while in the groove, so that a hand can turn the record back without reading it again.
 */
#include "music.h"
#ifdef FOIL_MUSIC

#include "music_inner.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "chime.h"
#include "engine.h"
#include "port.h"
#include "slow.h"

/* rust/sound/src/hand.rs, which says what each is. */
typedef struct {
    int64_t at, tail, head, first, last;
    float part, v, speed, gap, age, low, pop;
    uint32_t seed;
    bool loose;
    float target;
} hand_t;
bool foil_hand_play(hand_t *hand, const int16_t *ring, uint32_t rate, int16_t *out, size_t frames);

enum {
#if CONFIG_IDF_TARGET_ESP32S3 /* a quarter of the tablet's memory */
    RING = 128 * 1024,
    GROOVE = 1 << 18,
#else
    RING = 512 * 1024,
    GROOVE = 1 << 20,   /* unpacked sound kept for a hand on the record, about 23 seconds; RING in hand.rs */
#endif
    WORK = 32 * 1024,
    BEGIN = 48 * 1024,  /* this much has to be there before the first note, and after a drought */
    ENOUGH = 16 * 1024, /* the decoder takes a step with this much, see mp3.rs */
    TAG = 10,
    PLAIN_PIECE = 576,  /* what the speaker gets at once: a hand is felt after no more than this */
    HAND_PIECE = 240,
#if CONFIG_IDF_TARGET_ESP32S3
    SPARE = 4,          /* a part of a second that is always unpacked before the needle: the glass takes its time */
#else
    SPARE = 0,
#endif
    AHEAD_S = 2,        /* unpacked before the needle while a hand is on the record */
};

static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up;
    foil_song_t *queue;
    int count, at;
    foil_song_t song;
    bool want, open; /* somebody pressed play; the speaker is ours */
    /* Goes up when the stream has to start anew: another song, or another place in it. */
    int epoch, fed;
    bool anew;   /* and it is another song, whose headers come first */
    bool opened; /* they are known */
    int from_ms, ms;
    size_t offset;
    uint8_t *ring;
    size_t in, out; /* count up for ever; their distance is what the ring holds */
    bool ended, failed, dry;
    float pitch;
    bool lifted; /* the record is being changed */
    bool held; /* a hand is on the record; after it, needle.loose until the motor has it again */
    /* Learnt while it plays; a place in the song is found with them. */
    size_t head;
    int bytes_a_second;
} play = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER, .pitch = 1};

static void hold(void) { pthread_mutex_lock(&play.lock); }
static void let(void) { pthread_mutex_unlock(&play.lock); }
static void tell(void) { pthread_cond_broadcast(&play.moved); }

/* ------------------------------------------------------------------ taking it in */

typedef struct {
    int epoch;
    size_t at, due; /* where the next byte belongs, and from where on it is played */
    bool first;     /* the file is read from its beginning */
} feed_t;

static bool put(const feed_t *f, const uint8_t *data, size_t size)
{
    hold();
    while (size && play.epoch == f->epoch) {
        const size_t room = RING - (play.in - play.out), at = play.in % RING;
        size_t n = size < room ? size : room;
        if (n > RING - at) n = RING - at;
        if (!n) {
            pthread_cond_wait(&play.moved, &play.lock);
            continue;
        }
        memcpy(play.ring + at, data, n);
        play.in += n;
        data += n;
        size -= n;
        tell();
    }
    const bool good = play.epoch == f->epoch;
    let();
    return good;
}

static bool on_sound(feed_t *f, const uint8_t *data, size_t size)
{
    if (f->first && size >= TAG && !memcmp(data, "ID3", 3)) {
        /* The cover inside the tag may be larger than all that is played in a minute. */
        f->due = TAG + ((size_t) (data[6] & 127) << 21 | (size_t) (data[7] & 127) << 14 | (size_t) (data[8] & 127) << 7 | (data[9] & 127));
        hold();
        if (play.epoch == f->epoch) play.head = f->due;
        let();
    }
    f->first = false;
    const size_t early = f->due > f->at ? f->due - f->at : 0, over = early < size ? early : size;
    f->at += size;
    return put(f, data + over, size - over);
}

static void finish(int epoch, bool good)
{
    hold();
    if (play.epoch == epoch) {
        play.ended = true;
        play.failed = !good;
        tell();
    }
    let();
}

/* From f->at on. False when it cannot be read to its end. */
static bool feed_from(FILE *file, feed_t *f)
{
    enum { BITE = 16 * 1024 };
    static uint8_t *bite;
    if (!bite && !(bite = foil_big_alloc(BITE))) return false;
    f->due = f->at;
    f->first = !f->at;
    if (fseek(file, (long) f->at, SEEK_SET)) return false;
    for (;;) {
        const size_t n = fread(bite, 1, BITE, file);
        if (n && !on_sound(f, bite, n)) return true;
        if (n < BITE) return !ferror(file);
    }
}

static void *feed(void *ctx)
{
    (void) ctx;
    static FOIL_FAR feed_t f; /* only the one thread */
    for (;;) {
        hold();
        while (play.fed == play.epoch) pthread_cond_wait(&play.moved, &play.lock);
        f = (feed_t) {.epoch = play.fed = play.epoch, .at = play.offset};
        const foil_song_t song = play.song;
        let();
        if (!song.id[0]) continue;
        FILE *file = music_file(song.id);
        const bool good = file && feed_from(file, &f);
        if (file) fclose(file);
        finish(f.epoch, good);
    }
    return NULL;
}

/* ------------------------------------------------------------------ playing it */

/* With the lock held: the stream begins anew at this place of the chosen song. */
static void begin(int ms)
{
    play.epoch++;
    play.held = false;
    play.in = play.out = 0;
    play.ended = play.failed = false;
    play.dry = true;
    play.from_ms = play.ms = ms;
    size_t in = ms ? (size_t) ((int64_t) ms * play.bytes_a_second / 1000) : 0;
    if (play.song.grain) in -= in % play.song.grain;
    play.offset = ms ? play.head + in : 0;
    play.anew = !play.offset;
    tell();
}

static void choose(const foil_song_t *song)
{
    play.song = *song;
    play.opened = false;
    play.head = song->head;
    play.bytes_a_second = (int) song->a_second;
    begin(0);
}

/* With the lock held: what follows a song that came to its end. */
static void follow(void)
{
    if (play.failed) {
        play.want = false;
    } else if (play.at + 1 < play.count) {
        choose(&play.queue[++play.at]);
    } else {
        play.want = false;
        begin(0);
    }
}

/* All but the two buffers of the sound's own thread is read and written with the lock held. */
static struct {
    void *decoder;
    int16_t *groove;
    hand_t needle;     /* where in the groove, counted since the stream began */
    uint8_t work[WORK];
    size_t from, have, used, front; /* front: of the used, what stood before the first sound */
    bool short_of; /* the last step found too little for a piece of sound */
    int16_t sound[MUSIC_MOST], out[PLAIN_PIECE * 2];
    int epoch;
    uint8_t kind;
    uint32_t rate;     /* of the song; 0 until its first frame */
    uint32_t speaker;  /* what the speaker runs at */
    bool busy;         /* the lock is let go of, but what is here is in use */
    bool over;         /* everything there is lies in the groove */
} *horn;

static bool by_hand(void) { return play.held || horn->needle.loose; }

static void tell_place(void)
{
    if (horn->rate) play.ms = play.from_ms + (int) (horn->needle.at * 1000 / horn->rate);
}

/* The speaker is given back. */
static void shut(void)
{
    if (!play.open) return;
    foil_speaker_close();
    play.open = false;
    horn->speaker = 0;
    tell();
}

/* False when somebody else has the speaker, or there is none: then nobody plays. */
static bool tuned(void)
{
    if (play.open && horn->speaker == horn->rate) return true;
    shut();
    if (!foil_speaker_open_at((int) horn->rate)) {
        play.want = play.held = horn->needle.loose = false;
        return false;
    }
    foil_slow_voice("music");
    play.open = true;
    horn->speaker = horn->rate;
    return true;
}

/* Out it goes. The lock is let go of meanwhile. False when another stream began. */
static bool speak(int frames)
{
    const int epoch = horn->epoch;
    for (int i = 0; i < frames * 2; i++) horn->out[i] = (int16_t) (horn->out[i] * foil_settings.volume / 100);
    horn->busy = true;
    let();
    foil_slow_sound((int) ((int64_t) frames * FOIL_RATE / (int) horn->rate));
    port_audio_write(horn->out, frames);
    foil_slow_sounded();
    hold();
    horn->busy = false;
    tell();
    return epoch == play.epoch;
}

static void engrave(const tune_t *t)
{
    hand_t *n = &horn->needle;
    if (horn->rate != t->rate) {
        /* The first frame; or a file that changes its mind, whose places are counted anew. */
        play.from_ms = play.ms;
        n->at = n->head = 0;
        n->first = -(int64_t) play.from_ms * t->rate / 1000;
        horn->rate = t->rate;
        horn->front = horn->used - t->used;
    }
    for (size_t i = 0; i < t->frames; i++) {
        int16_t *to = horn->groove + ((size_t) (n->head + (int64_t) i) & (GROOVE - 1)) * 2;
        to[0] = horn->sound[i * 2];
        to[1] = horn->sound[i * 2 + 1];
    }
    n->head += (int64_t) t->frames;
    n->tail = n->head > GROOVE ? n->head - GROOVE : 0;
    n->last = n->head;
    if (!play.song.a_second && n->head > 2 * (int64_t) t->rate) play.bytes_a_second = (int) ((int64_t) (horn->used - horn->front) * t->rate / n->head);
}

/* Unpacks one piece into the groove. The lock is let go of meanwhile. False when there is nothing to unpack. */
static bool unpack(void)
{
    const size_t there = play.in - play.out;
    if (there >= BEGIN || play.ended) play.dry = false;
    if (play.dry || horn->over) return false;
    if (!there && !play.ended && horn->have < ENOUGH) return play.dry = true, false;
    /* Moved to the front only when little is left, or when what is there is not enough for a piece. */
    if (horn->have < WORK / 2 || horn->short_of) memmove(horn->work, horn->work + horn->from, horn->have), horn->from = 0;
    const size_t room = WORK - horn->from - horn->have;
    size_t n = there < room ? there : room;
    while (n) {
        const size_t at = play.out % RING, part = n < RING - at ? n : RING - at;
        memcpy(horn->work + horn->from + horn->have, play.ring + at, part);
        horn->have += part;
        play.out += part;
        n -= part;
    }
    tell();
    if (!horn->have) return horn->over = true, false;
    const int epoch = horn->epoch;
    const bool ended = play.ended && play.in == play.out;
    horn->busy = true;
    let();
    const tune_t t = (horn->kind == FOIL_TUNE_OPUS ? foil_opus_next : foil_tune_next)(horn->decoder, horn->work + horn->from, horn->have, ended, horn->sound);
    horn->short_of = !t.used && !t.frames;
    horn->from += t.used;
    horn->have -= t.used;
    hold();
    horn->busy = false;
    tell();
    if (epoch != play.epoch) return true;
    horn->used += t.used;
    if (t.frames) engrave(&t), play.opened = true;
    if (!t.used && !t.frames && play.in == play.out && !play.ended) play.dry = true; /* the rest of a frame is still under way */
    return !play.dry;
}

static void play_on(void)
{
    hand_t *n = &horn->needle;
    if (!tuned()) return;
    const float pitch = play.pitch;
    int frames = 0;
    int64_t at = n->at;
    float part = pitch == 1 ? 0 : n->part;
    /* Between two samples when the motor is not at the song's own speed. */
    for (; frames < PLAIN_PIECE && at < n->head; frames++) {
        const int16_t *a = horn->groove + ((size_t) at & (GROOVE - 1)) * 2;
        const int16_t *b = at + 1 < n->head ? horn->groove + ((size_t) (at + 1) & (GROOVE - 1)) * 2 : a;
        for (int side = 0; side < 2; side++) horn->out[frames * 2 + side] = (int16_t) (a[side] + (b[side] - a[side]) * part);
        part += pitch;
        const int whole = (int) part;
        at += whole;
        part -= whole;
    }
    /* Meanwhile the needle may have been put elsewhere. */
    const int64_t by = (at < n->head ? at : n->head) - n->at;
    if (!speak(frames)) return;
    n->at += by;
    n->part = part;
    tell_place();
}

/* The motor has the record again, or it came to rest. */
static void settle(void)
{
    hand_t *n = &horn->needle;
    n->loose = false;
    if (n->at >= n->tail && n->at <= n->head) return;
    if (play.bytes_a_second) begin(play.ms);
    else n->at = n->at < n->tail ? n->tail : n->head;
}

static void play_by_hand(void)
{
    hand_t *n = &horn->needle;
    if (!tuned()) return;
    /* What is not unpacked yet can be reached too, as far as the song is known to go. */
    const int64_t end = play.song.seconds > 0 ? ((int64_t) play.song.seconds * 1000 - play.from_ms) * horn->rate / 1000 : 0;
    n->last = horn->over || end < n->head ? n->head : end;
    const bool done = foil_hand_play(n, horn->groove, horn->rate, horn->out, HAND_PIECE);
    tell_place();
    if (speak(HAND_PIECE) && done && n->loose) settle();
}

static void *sound(void *ctx)
{
    (void) ctx;
    hold();
    for (;;) {
        hand_t *n = &horn->needle;
        if (!play.ring) {
            pthread_cond_wait(&play.moved, &play.lock); /* the memory was given back */
            continue;
        }
        if (play.epoch != horn->epoch) {
            horn->epoch = play.epoch;
            horn->from = horn->have = horn->used = 0;
            horn->rate = 0;
            horn->over = false;
            *n = (hand_t) {.seed = 1};
            horn->kind = play.song.kind;
            if (horn->kind == FOIL_TUNE_OPUS) (play.anew ? foil_opus_start : foil_opus_jump)(horn->decoder);
            else if (play.anew) foil_tune_start(horn->decoder, horn->kind);
            else foil_tune_jump(horn->decoder);
        }
        const bool hand = by_hand();
        if (hand || (play.want && !play.lifted)) {
            const bool low = n->head - n->at < (hand ? (int64_t) AHEAD_S * horn->rate : SPARE ? horn->rate / (SPARE | !SPARE) : 1);
            const bool more = (low || !horn->rate) && unpack();
            if (play.epoch != horn->epoch) continue;
            if (horn->rate && by_hand()) {
                play_by_hand();
                continue;
            }
            if (!play.want) continue;
            if (n->at < n->head) {
                play_on();
                continue;
            }
            if (more) continue;
            if (horn->over) {
                follow();
                continue;
            }
        }
        /* An open speaker with nothing to say would repeat its last moment. */
        shut();
        pthread_cond_wait(&play.moved, &play.lock);
    }
    return NULL;
}

/* ------------------------------------------------------------------ from the interface */

void (*foil_music_comes)(void);
static void comes(void) { if (foil_music_comes) foil_music_comes(); }

static bool room(void)
{
    if (!horn) horn = foil_big_alloc(sizeof *horn);
    if (horn && !horn->decoder) horn->decoder = foil_big_alloc(foil_tune_size() > foil_opus_size() ? foil_tune_size() : foil_opus_size());
    if (horn && !horn->groove) horn->groove = foil_big_alloc(GROOVE * 2 * sizeof *horn->groove);
    /* With this it begins. */
    if (horn && horn->decoder && horn->groove && !play.ring) play.ring = foil_big_alloc(RING);
    return play.ring != NULL;
}

static bool ready(void)
{
    if (play.up && play.ring) return true;
    if (!room()) {
        /* A large game that waits behind the menu can hold nearly all there is. It goes on from its spot later. */
        if (foil_play_state() != FOIL_PLAY_PAUSED) return false;
        foil_play_stop();
        if (!room()) return false;
    }
    horn->epoch = -1;
    if (play.up) return true;
    return play.up = music_thread(feed, SOUND_BRINGS) && music_thread(sound, SOUND_UNPACKS);
}

void foil_music_play(int index)
{
    const int count = foil_music_count();
    if (index < 0 || index >= count || !ready()) return;
    foil_song_t *songs = foil_big_alloc((size_t) count * sizeof *songs);
    if (!songs) return;
    for (int i = 0; i < count; i++) songs[i] = *foil_music_song(i);
    comes();
    hold();
    foil_song_t *before = play.queue;
    play.queue = songs;
    play.count = count;
    play.at = index;
    play.want = true;
    choose(&songs[index]);
    let();
    foil_big_free(before);
}

void foil_music_toggle(void)
{
    hold();
    const bool begins = play.song.id[0] && !play.want;
    let();
    if (begins) comes();
    hold();
    if (play.song.id[0]) {
        play.want = begins;
        if (play.want && play.failed) begin(play.bytes_a_second ? play.ms : 0);
        tell();
    }
    let();
}

void foil_music_step(int by)
{
    hold();
    if (play.count) {
        /* Back means the beginning first, as on every player. */
        const int to = play.at + by;
        if (by < 0 && (play.ms > 4000 || to < 0)) {
            begin(0);
        } else if (to >= 0 && to < play.count) {
            play.at = to;
            choose(&play.queue[to]);
        }
    }
    let();
}

void foil_music_seek(int ms)
{
    hold();
    const int most = play.song.seconds > 1 ? play.song.seconds * 1000 - 1000 : 0;
    ms = ms < 0 ? 0 : ms > most ? most : ms;
    if (horn && horn->rate && horn->epoch == play.epoch) {
        /* What the groove still holds is there at once. */
        const int64_t at = (int64_t) (ms - play.from_ms) * horn->rate / 1000;
        if (at >= horn->needle.tail && at < horn->needle.head) {
            horn->needle.at = at;
            horn->needle.loose = play.held = false;
            play.ms = ms;
            tell();
            return let();
        }
    }
    if (play.song.id[0] && play.bytes_a_second && play.opened) begin(ms);
    let();
}

bool foil_music_grab(void)
{
    if (!ready()) return false;
    hold();
    const bool good = play.song.id[0] && horn->epoch == play.epoch && !play.failed;
    if (good) {
        hand_t *n = &horn->needle;
        if (!by_hand()) n->v = n->speed = play.want && play.open ? play.pitch : 0;
        play.held = true;
        n->loose = false;
        n->gap = n->age = 0;
        tell();
    }
    let();
    return good;
}

void foil_music_turn(float seconds, float speed)
{
    hold();
    if (play.held) {
        hand_t *n = &horn->needle;
        n->gap += seconds;
        if (n->gap > 3) n->gap = 3;
        if (n->gap < -3) n->gap = -3;
        n->speed = speed;
        n->age = 0;
    }
    let();
}

void foil_music_let_go(float speed)
{
    hold();
    if (play.held) {
        play.held = false;
        horn->needle.loose = true;
        horn->needle.target = play.want ? play.pitch : 0;
        horn->needle.speed = speed;
        tell();
    }
    let();
}

void foil_music_pitch(float pitch)
{
    hold();
    play.pitch = pitch < 1 - FOIL_PITCH ? 1 - FOIL_PITCH : pitch > 1 + FOIL_PITCH ? 1 + FOIL_PITCH : pitch;
    if (horn && horn->needle.loose && play.want) horn->needle.target = play.pitch;
    let();
}

void foil_music_lift(bool lifted)
{
    hold();
    if (play.lifted != lifted) {
        play.lifted = lifted;
        tell();
    }
    let();
}

void foil_music_now(foil_music_now_t *out)
{
    hold();
    *out = (foil_music_now_t) {.song = play.song, .playing = play.want, .failed = play.failed, .ms = play.ms, .at = play.at, .count = play.count, .pitch = play.pitch};
    if (horn && horn->epoch == play.epoch) {
        const bool hand = by_hand();
        out->waiting = play.want && !play.lifted && !hand && play.dry && !play.ended && horn->needle.at >= horn->needle.head;
        out->held = play.held;
        out->speed = hand ? horn->needle.v : play.want && play.open ? play.pitch : 0;
    } else {
        out->waiting = play.want && !play.ended;
    }
    let();
}

void foil_music_quiet(void)
{
    comes();
    hold();
    play.want = play.held = false;
    if (horn) horn->needle.loose = false;
    tell();
    while (play.open) pthread_cond_wait(&play.moved, &play.lock);
    let();
}

void foil_music_drop(void)
{
    foil_music_quiet();
    if (!play.up) return;
    hold();
    play.epoch++;
    play.fed = play.epoch; /* there is nothing to read */
    play.song = (foil_song_t) {0};
    play.count = 0;
    play.in = play.out = 0;
    tell();
    while (horn->busy) pthread_cond_wait(&play.moved, &play.lock);
    foil_big_free(play.ring);
    foil_big_free(horn->decoder);
    foil_big_free(horn->groove);
    foil_big_free(play.queue);
    play.ring = NULL, play.queue = NULL;
    horn->decoder = NULL, horn->groove = NULL;
    horn->rate = 0;
    let();
}

#endif
