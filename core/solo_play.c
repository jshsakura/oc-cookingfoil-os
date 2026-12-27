/*
 * The sound of SOLO: taken in by one thread, played by another, with a ring between them that holds
 * about twenty seconds. A connection that breaks is taken up again where it broke. What was unpacked
 * stays for a while in the groove, so that a hand can turn the record back without asking the server.
 */
#ifdef FOIL_TABLET

#include "solo_inner.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "engine.h"
#include "hub.h"
#include "port.h"

/* rust/tablet/src/tune.rs */
typedef struct {
    size_t used, frames;
    uint32_t rate;
} tune_t;
size_t foil_tune_size(void);
void foil_tune_start(void *at);
tune_t foil_tune_next(void *at, const uint8_t *mp3, size_t size, bool ended, int16_t *out);

/* rust/tablet/src/hand.rs, which says what each is. */
typedef struct {
    int64_t at, tail, head, first, last;
    float part, v, speed, gap, age, low, pop;
    uint32_t seed;
    bool loose;
    float target;
} hand_t;
bool foil_hand_play(hand_t *hand, const int16_t *ring, uint32_t rate, int16_t *out, size_t frames);

enum {
    RING = 512 * 1024,
    WORK = 32 * 1024,
    BEGIN = 48 * 1024,  /* this much has to be there before the first note, and after a drought */
    SAMPLES = 2304,     /* what one frame can hold, both sides */
    PLAIN_RATE = 22050, /* the server's own unpacked sound, for files this device cannot unpack */
    PLAIN_MS = 10000,   /* and how it is cut */
    ENOUGH = 16 * 1024, /* the decoder takes a step with this much, see tune.rs */
    TRIES = 6,
    TAG = 10,
    GROOVE = 1 << 20,   /* unpacked sound kept for a hand on the record, about 23 seconds; RING in hand.rs */
    PLAIN_PIECE = 576,  /* what the speaker gets at once: a hand is felt after no more than this */
    HAND_PIECE = 240,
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
    int from_ms, ms;
    size_t offset;
    uint8_t *ring;
    size_t in, out; /* count up for ever; their distance is what the ring holds */
    bool ended, failed, plain, dry;
    bool held; /* a hand is on the record; after it, needle.loose until the motor has it again */
    /* Learnt while it plays; a place in the song is found with them. */
    size_t head;
    int bytes_a_second;
} play = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&play.lock); }
static void let(void) { pthread_mutex_unlock(&play.lock); }
static void tell(void) { pthread_cond_broadcast(&play.moved); }

/* ------------------------------------------------------------------ taking it in */

typedef struct {
    int epoch;
    size_t at, due;     /* where the next byte belongs, and from where on it is played */
    size_t asked;
    size_t base;        /* what came in pieces before this one, of the unpacked kind */
    bool first, packed; /* packed: a kind that only the server can unpack */
    bool whole;
    solo_save_t save;
    port_http_response_t answer;
} feed_t;

static bool gone(void *ctx)
{
    hold();
    const bool yes = play.epoch != ((feed_t *) ctx)->epoch;
    let();
    return yes;
}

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

bool solo_is_packed(const uint8_t *data, size_t size) { return size >= 8 && !memcmp(data + 4, "ftyp", 4); }

bool solo_is_hungry(void)
{
    hold();
    const bool yes = play.want && !play.ended && !play.failed && play.in - play.out < RING / 2;
    let();
    return yes;
}

void solo_playing(char id[72])
{
    hold();
    memcpy(id, play.song.id, sizeof play.song.id);
    let();
}

static bool on_sound(void *ctx, const uint8_t *data, size_t size)
{
    feed_t *f = ctx;
    if (f->first) {
        f->first = false;
        /* Asked for the rest and given the whole, as a song still being made is: pass over what is known. */
        if (f->asked && f->answer.status == 200) f->at = 0;
        if (!f->asked && solo_is_packed(data, size)) return f->packed = true, false;
        if (!f->asked && size >= TAG && !memcmp(data, "ID3", 3)) {
            /* The cover inside the tag may be larger than all that is played in a minute. */
            f->due = TAG + ((size_t) (data[6] & 127) << 21 | (size_t) (data[7] & 127) << 14 | (size_t) (data[8] & 127) << 7 | (data[9] & 127));
            hold();
            if (play.epoch == f->epoch) play.head = f->due;
            let();
        }
    }
    solo_save_add(&f->save, f->base + f->at, data, size);
    const size_t early = f->due > f->at ? f->due - f->at : 0, over = early < size ? early : size;
    f->at += over;
    if (!put(f, data + over, size - over)) return false;
    f->at += size - over;
    if (f->due < f->at) f->due = f->at;
    return true;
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

/* Waits a moment, less and less eagerly. False when there is no more use in trying. */
static bool again(feed_t *f, int *tries)
{
    if (++*tries > TRIES) return false;
    for (int i = 0; i < *tries * 4; i++) {
        if (gone(f)) return false;
        usleep(100 * 1000);
    }
    return true;
}

static void feed_file(const solo_who_t *who, const foil_song_t *song, feed_t *f)
{
    char path[260], range[48];
    int tries = 0;
    if (f->due < f->at) f->due = f->at;
    solo_path(path, sizeof path, "/api/audio/", song->id, "");
    for (;;) {
        const size_t before = f->at;
        f->asked = f->at;
        f->first = true;
        snprintf(range, sizeof range, "Range: bytes=%zu-", f->at);
        bool whole = false;
        const int status = solo_ask(who, &(solo_ask_t) {.method = "GET", .path = path, .more = f->at ? range : NULL,
            .sink = on_sound, .stop = gone, .ctx = f, .answer = &f->answer}, &whole);
        if (f->packed || gone(f)) return;
        if ((whole && (status == 200 || status == 206)) || status == 416) return f->whole = true, finish(f->epoch, true);
        if (whole && status >= 400 && status < 500) return finish(f->epoch, false);
        if (f->at > before) tries = 0;
        if (!again(f, &tries)) return finish(f->epoch, false);
    }
}

/* Sound the server unpacked, in pieces of ten seconds. */
static void feed_plain(const solo_who_t *who, const foil_song_t *song, feed_t *f, int from_ms)
{
    int tries = 0;
    size_t in_piece = (size_t) (from_ms % PLAIN_MS) * PLAIN_RATE / 1000 * 2;
    for (int piece = from_ms / PLAIN_MS;;) {
        char path[280], end[16];
        snprintf(end, sizeof end, "/%d", piece);
        solo_path(path, sizeof path, "/api/pcm/", song->id, end);
        f->first = false;
        f->due = in_piece;
        f->at = 0;
        bool whole = false;
        const int status = solo_ask(who, &(solo_ask_t) {.method = "GET", .path = path,
            .sink = on_sound, .stop = gone, .ctx = f, .answer = &f->answer}, &whole);
        if (gone(f)) return;
        if (whole && status == 404) return f->whole = piece > 0, finish(f->epoch, piece > from_ms / PLAIN_MS);
        if (whole && status == 200) {
            piece++;
            f->base += f->at;
            tries = 0;
            in_piece = 0;
            continue;
        }
        in_piece = f->due;
        if (!again(f, &tries)) return finish(f->epoch, false);
    }
}

/* A file as it is, from f->at on. False when it cannot be read to its end. */
static bool feed_from(FILE *file, bool tagged, feed_t *f)
{
    enum { BITE = 16 * 1024 };
    static uint8_t *bite;
    if (!bite && !(bite = foil_big_alloc(BITE))) return false;
    f->asked = f->due = f->at;
    f->first = tagged;
    f->answer.status = f->at ? 206 : 200;
    bool good = fseek(file, (long) f->at, SEEK_SET) == 0;
    while (good) {
        const size_t n = fread(bite, 1, BITE, file);
        if (n && !on_sound(f, bite, n)) break;
        if (n < BITE) good = !ferror(file);
        if (n < BITE) break;
    }
    return good;
}

/* What the device keeps of a server's. False when it is not there, or cannot be read to its end; f->at says how far it went. */
static bool feed_kept(solo_kind_t kind, const foil_song_t *song, feed_t *f)
{
    FILE *file = solo_sound_open(kind, song->id);
    if (!file) return false;
    const bool good = feed_from(file, kind == SOLO_SOUND, f);
    solo_sound_close(file);
    if (!good) solo_sound_bad(kind, song->id);
    if (good) finish(f->epoch, true);
    return good;
}

static void feed_song(const foil_song_t *song, feed_t *f, int from, bool plain)
{
    if (solo_is_local(song->id)) {
        FILE *file = solo_local_open(song->id);
        const bool good = file && feed_from(file, true, f);
        if (file) fclose(file);
        return finish(f->epoch, good);
    }
    if (!plain && feed_kept(SOLO_SOUND, song, f)) return;
    if (plain || solo_kept(SOLO_PLAIN, song->id)) {
        hold();
        if (play.epoch == f->epoch) play.plain = true;
        let();
        plain = true;
        f->at = (size_t) ((int64_t) from * PLAIN_RATE / 1000) * 2;
        const size_t began = f->at;
        if (feed_kept(SOLO_PLAIN, song, f)) return;
        from += (int) ((int64_t) (f->at - began) / 2 * 1000 / PLAIN_RATE);
    }
    solo_who_t who;
    const foil_wifi_state_t wifi = foil_wifi_state();
    if ((wifi != FOIL_WIFI_UP && wifi != FOIL_WIFI_JOINING) || !solo_who(&who)) return finish(f->epoch, false);
    /* A song without a length is one that is still being made: there is more of it to come. */
    const bool worth = song->seconds > 0;
    if (!plain) {
        if (worth && !f->at) solo_save_begin(&f->save, SOLO_SOUND, song->id, 'b');
        feed_file(&who, song, f);
        solo_save_end(&f->save, f->whole);
        if (!f->packed) return;
        hold();
        if (play.epoch == f->epoch) play.plain = true;
        let();
    }
    if (worth && !from) solo_save_begin(&f->save, SOLO_PLAIN, song->id, 'b');
    feed_plain(&who, song, f, from);
    solo_save_end(&f->save, f->whole);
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
        const int from = play.from_ms;
        const bool plain = play.plain;
        let();
        if (song.id[0]) feed_song(&song, &f, from, plain);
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
    play.offset = ms && !play.plain ? play.head + (size_t) ((int64_t) ms * play.bytes_a_second / 1000) : 0;
    tell();
}

static void choose(const foil_song_t *song)
{
    play.song = *song;
    play.plain = false;
    play.head = 0;
    play.bytes_a_second = 0;
    begin(0);
}

/* With the lock held: the song `by` further on. Without a network those that are not kept are passed over. */
static int neighbour(int by)
{
    const int next = play.at + by;
    if (foil_wifi_state() == FOIL_WIFI_UP) return next;
    for (int i = next; i >= 0 && i < play.count; i += by) {
        if (foil_solo_is_kept(play.queue[i].id)) return i;
    }
    return next;
}

/* With the lock held: what follows a song that came to its end. */
static void follow(void)
{
    if (play.failed) {
        play.want = false;
    } else if (play.at + 1 < play.count) {
        play.at = neighbour(1);
        choose(&play.queue[play.at]);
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
    size_t have, used;
    int16_t sound[SAMPLES], out[PLAIN_PIECE * 2];
    int epoch;
    uint32_t rate;     /* of the song; 0 until its first frame */
    uint32_t speaker;  /* what the speaker runs at */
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
    port_audio_close();
    play.open = false;
    horn->speaker = 0;
    tell();
}

/* False when somebody else has the speaker, or there is none: then nobody plays. */
static bool tuned(void)
{
    if (play.open && horn->speaker == horn->rate) return true;
    shut();
    if (!port_audio_open_at((int) horn->rate)) {
        play.want = play.held = horn->needle.loose = false;
        return false;
    }
    play.open = true;
    horn->speaker = horn->rate;
    return true;
}

/* Out it goes. The lock is let go of meanwhile. False when another stream began. */
static bool speak(int frames)
{
    const int epoch = horn->epoch;
    for (int i = 0; i < frames * 2; i++) horn->out[i] = (int16_t) (horn->out[i] * foil_settings.volume / 100);
    let();
    port_audio_write(horn->out, frames);
    hold();
    return epoch == play.epoch;
}

/* Two bytes a sample, one side. */
static tune_t plain_next(void)
{
    tune_t t = {.frames = horn->have / 2, .rate = PLAIN_RATE};
    if (t.frames > SAMPLES / 2) t.frames = SAMPLES / 2;
    t.used = t.frames ? t.frames * 2 : horn->have;
    for (size_t i = 0; i < t.frames; i++) {
        horn->sound[i * 2] = horn->sound[i * 2 + 1] = (int16_t) (horn->work[i * 2] | horn->work[i * 2 + 1] << 8);
    }
    return t;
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
    }
    for (size_t i = 0; i < t->frames; i++) {
        int16_t *to = horn->groove + ((size_t) (n->head + (int64_t) i) & (GROOVE - 1)) * 2;
        to[0] = horn->sound[i * 2];
        to[1] = horn->sound[i * 2 + 1];
    }
    n->head += (int64_t) t->frames;
    n->tail = n->head > GROOVE ? n->head - GROOVE : 0;
    n->last = n->head;
    if (!play.plain && n->head > 2 * (int64_t) t->rate) play.bytes_a_second = (int) ((int64_t) horn->used * t->rate / n->head);
}

/* Unpacks one piece into the groove. The lock is let go of meanwhile. False when there is nothing to unpack. */
static bool unpack(void)
{
    const size_t there = play.in - play.out;
    if (there >= BEGIN || play.ended) play.dry = false;
    if (play.dry || horn->over) return false;
    if (!there && !play.ended && horn->have < ENOUGH) return play.dry = true, false;
    size_t n = there < WORK - horn->have ? there : WORK - horn->have;
    while (n) {
        const size_t at = play.out % RING, part = n < RING - at ? n : RING - at;
        memcpy(horn->work + horn->have, play.ring + at, part);
        horn->have += part;
        play.out += part;
        n -= part;
    }
    tell();
    if (!horn->have) return horn->over = true, false;
    const int epoch = horn->epoch;
    const bool plain = play.plain, ended = play.ended && play.in == play.out;
    let();
    const tune_t t = plain ? plain_next() : foil_tune_next(horn->decoder, horn->work, horn->have, ended, horn->sound);
    memmove(horn->work, horn->work + t.used, horn->have - t.used);
    horn->have -= t.used;
    hold();
    if (epoch != play.epoch) return true;
    horn->used += t.used;
    if (t.frames) engrave(&t);
    if (!t.used && play.in == play.out && !play.ended) play.dry = true; /* the rest of a frame is still under way */
    return !play.dry;
}

static void play_on(void)
{
    hand_t *n = &horn->needle;
    if (!tuned()) return;
    const int frames = n->head - n->at < PLAIN_PIECE ? (int) (n->head - n->at) : PLAIN_PIECE;
    for (int i = 0; i < frames * 2; i++) horn->out[i] = horn->groove[(((size_t) n->at & (GROOVE - 1)) * 2 + (size_t) i) % (GROOVE * 2)];
    if (!speak(frames)) return;
    n->at += frames;
    tell_place();
}

/* The motor has the record again, or it came to rest. */
static void settle(void)
{
    hand_t *n = &horn->needle;
    n->loose = false;
    if (n->at >= n->tail && n->at <= n->head) return;
    if (play.bytes_a_second || play.plain) begin(play.ms);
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
        if (play.epoch != horn->epoch) {
            horn->epoch = play.epoch;
            horn->have = horn->used = 0;
            horn->rate = 0;
            horn->over = false;
            *n = (hand_t) {.seed = 1};
            foil_tune_start(horn->decoder);
        }
        const bool hand = by_hand();
        if (hand || play.want) {
            const bool low = n->head - n->at < (hand ? (int64_t) AHEAD_S * horn->rate : 1);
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

static bool ready(void)
{
    if (play.up) return true;
    if (!play.ring) play.ring = foil_big_alloc(RING);
    if (!horn) horn = foil_big_alloc(sizeof *horn);
    if (horn && !horn->decoder) horn->decoder = foil_big_alloc(foil_tune_size());
    if (horn && !horn->groove) horn->groove = foil_big_alloc(GROOVE * 2 * sizeof *horn->groove);
    if (!play.ring || !horn || !horn->decoder || !horn->groove) return false;
    horn->epoch = -1;
    return play.up = solo_thread(feed) && solo_thread(sound);
}

static void play_these(foil_song_t *songs, int count, int at)
{
    if (!songs || !ready()) return foil_big_free(songs);
    hold();
    foil_song_t *before = play.queue;
    play.queue = songs;
    play.count = count;
    play.at = at;
    play.want = true;
    choose(&songs[at]);
    let();
    foil_big_free(before);
}

void foil_solo_play(int index)
{
    const int count = foil_solo_count();
    if (index < 0 || index >= count) return;
    foil_song_t *songs = foil_big_alloc((size_t) count * sizeof *songs);
    for (int i = 0; songs && i < count; i++) songs[i] = *foil_solo_song(i);
    play_these(songs, count, index);
}

void foil_solo_hear(const foil_make_t *made)
{
    foil_song_t *one = foil_big_alloc(sizeof *one);
    if (!one) return;
    if (made->track[0]) snprintf(one->id, sizeof one->id, "%s", made->track);
    else snprintf(one->id, sizeof one->id, "ace-%s", made->id);
    snprintf(one->title, sizeof one->title, "%s", made->title);
    one->cover = true;
    play_these(one, 1, 0);
}

void foil_solo_toggle(void)
{
    hold();
    if (play.song.id[0]) {
        play.want = !play.want;
        if (play.want && play.failed) begin(play.bytes_a_second || play.plain ? play.ms : 0);
        tell();
    }
    let();
}

void foil_solo_step(int by)
{
    hold();
    if (play.count) {
        /* Back means the beginning first, as on every player. */
        const int to = neighbour(by);
        if (by < 0 && (play.ms > 4000 || to < 0)) {
            begin(0);
        } else if (to >= 0 && to < play.count) {
            play.at = to;
            choose(&play.queue[to]);
        }
    }
    let();
}

void foil_solo_seek(int ms)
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
    if (play.song.id[0] && (play.bytes_a_second || play.plain)) begin(ms);
    let();
}

bool foil_solo_grab(void)
{
    if (!ready()) return false;
    hold();
    const bool good = play.song.id[0] && horn->epoch == play.epoch && !play.failed;
    if (good) {
        hand_t *n = &horn->needle;
        if (!by_hand()) n->v = n->speed = play.want && play.open ? 1 : 0;
        play.held = true;
        n->loose = false;
        n->gap = n->age = 0;
        tell();
    }
    let();
    return good;
}

void foil_solo_turn(float seconds, float speed)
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

void foil_solo_let_go(float speed)
{
    hold();
    if (play.held) {
        play.held = false;
        horn->needle.loose = true;
        horn->needle.target = play.want ? 1 : 0;
        horn->needle.speed = speed;
        tell();
    }
    let();
}

void foil_solo_now(foil_solo_now_t *out)
{
    hold();
    *out = (foil_solo_now_t) {.song = play.song, .playing = play.want, .failed = play.failed, .ms = play.ms, .at = play.at, .count = play.count};
    if (horn && horn->epoch == play.epoch) {
        const bool hand = by_hand();
        out->waiting = play.want && !hand && play.dry && !play.ended && horn->needle.at >= horn->needle.head;
        out->held = play.held;
        out->speed = hand ? horn->needle.v : play.want && play.open ? 1 : 0;
    } else {
        out->waiting = play.want && !play.ended;
    }
    let();
}

void solo_empty(void)
{
    hold();
    play.want = false;
    play.count = play.at = 0;
    choose(&(foil_song_t) {0});
    let();
}

void foil_solo_quiet(void)
{
    hold();
    play.want = play.held = false;
    if (horn) horn->needle.loose = false;
    tell();
    while (play.open) pthread_cond_wait(&play.moved, &play.lock);
    let();
}

#endif
