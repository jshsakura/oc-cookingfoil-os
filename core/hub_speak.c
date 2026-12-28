#include "hub_speak.h"

#include "app.h"
#include "chime.h"
#include "engine.h"
#include "hub_internal.h"
#include "music.h"
#include "recorder.h"

enum {
    TEXT_BYTES = 2048,             /* an answer of the hub's */
    HEAD = 60,                     /* of the file it sends, before its blocks (recorder.h) */
    PIECE = 256 * FOIL_REC_BLOCK,  /* memory is taken as the sound comes: eight seconds at a time */
    PIECES = 16,                   /* two minutes, more than the longest answer */
    AHEAD = 16 * FOIL_REC_BLOCK,   /* half a second is there before it starts */
    WAIT_MS = 20000,
    STACK = 6144,
};

static FOIL_FAR struct {
    char text[TEXT_BYTES];
    uint8_t *piece[PIECES];
} far_part;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t more;
    foil_speak_state_t state;
    const char *why;
    int turn;          /* one more for every text and every stop; what belongs to an older one is thrown away */
    bool asked, korean, all;
    int64_t since;
    size_t have, used; /* bytes of blocks that came, and that were played */
    pthread_t thread;
    bool up;
} speak = {.lock = PTHREAD_MUTEX_INITIALIZER, .more = PTHREAD_COND_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&speak.lock); }
static void let(void) { pthread_mutex_unlock(&speak.lock); }

/* ------------------------------------------------------------------ the speaker */

/* The next block, waiting for it. False at the end, and when it was stopped. */
static bool next_block(int turn, uint8_t *block)
{
    hold();
    while (speak.turn == turn && !speak.all && speak.have - speak.used < FOIL_REC_BLOCK) pthread_cond_wait(&speak.more, &speak.lock);
    const bool there = speak.turn == turn && speak.have - speak.used >= FOIL_REC_BLOCK;
    if (there) {
        memcpy(block, far_part.piece[speak.used / PIECE] + speak.used % PIECE, FOIL_REC_BLOCK);
        speak.used += FOIL_REC_BLOCK;
    }
    let();
    return there;
}

static void *play(void *ctx)
{
    const int turn = (int) (intptr_t) ctx;
    static FOIL_FAR int16_t sound[FOIL_REC_SAMPLES], both[FOIL_REC_SAMPLES * 4];
    uint8_t block[FOIL_REC_BLOCK];
    foil_music_quiet();
    const bool open = foil_speaker_open();
    int before = 0;
    while (open && next_block(turn, block)) {
        foil_rec_unpack(block, sound);
        /* The speaker runs twice as fast: one sample goes between every two. */
        for (int i = 0; i < FOIL_REC_SAMPLES; i++) {
            const int now = sound[i] * foil_settings.volume / 100;
            both[i * 4] = both[i * 4 + 1] = (int16_t) ((before + now) / 2);
            both[i * 4 + 2] = both[i * 4 + 3] = (int16_t) now;
            before = now;
        }
        port_audio_write(both, FOIL_REC_SAMPLES * 2);
    }
    if (open) foil_speaker_close();
    hold();
    if (speak.turn == turn) {
        speak.state = open ? FOIL_SPEAK_IDLE : FOIL_SPEAK_FAILED;
        speak.why = "The sound did not start";
        speak.turn++; /* the rest of it, if any is still to come, is not wanted */
    }
    let();
    return NULL;
}

/* Lock held. */
static bool start_playing(void)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK);
    speak.up = pthread_create(&speak.thread, &attr, play, (void *) (intptr_t) speak.turn) == 0;
    pthread_attr_destroy(&attr);
    if (speak.up) speak.state = FOIL_SPEAK_TALKING;
    return speak.up;
}

/* ------------------------------------------------------------------ from the interface */

void foil_speak_stop(void)
{
    hold();
    speak.turn++;
    speak.asked = false;
    speak.state = FOIL_SPEAK_IDLE;
    const bool up = speak.up;
    speak.up = false;
    pthread_cond_signal(&speak.more);
    let();
    if (up) pthread_join(speak.thread, NULL);
    hold();
    for (int i = 0; i < PIECES; i++) {
        foil_big_free(far_part.piece[i]);
        far_part.piece[i] = NULL;
    }
    speak.have = speak.used = 0;
    let();
}

void foil_speak(const char *text, bool korean)
{
    foil_speak_stop();
    if (!text[0]) return;
    hold();
    snprintf(far_part.text, sizeof far_part.text, "%s", text);
    speak.korean = korean;
    speak.all = false;
    speak.since = port_us();
    speak.asked = true;
    speak.state = FOIL_SPEAK_WAITING;
    let();
}

foil_speak_state_t foil_speak_state(void)
{
    hold();
    const foil_speak_state_t state = speak.state;
    let();
    return state;
}

const char *foil_speak_why(void) { return speak.why; }

/* ------------------------------------------------------------------ the network */

typedef struct {
    int epoch; /* first, so that stop_stale() can read it */
    int turn;
    size_t seen;
} flow_t;

static bool given_up(void *ctx)
{
    const flow_t *f = ctx;
    hold();
    const bool old = speak.turn != f->turn;
    let();
    return old || stop_stale(ctx);
}

static bool flow(void *ctx, const uint8_t *data, size_t size)
{
    flow_t *f = ctx;
    bool good = true;
    if (f->seen < HEAD) {
        const size_t skip = size < HEAD - f->seen ? size : HEAD - f->seen;
        f->seen += skip, data += skip, size -= skip;
    }
    while (size && good) {
        hold();
        const size_t at = speak.have / PIECE, in = speak.have % PIECE, n = size < PIECE - in ? size : PIECE - in;
        good = speak.turn == f->turn && at < PIECES && (far_part.piece[at] || (far_part.piece[at] = foil_big_alloc(PIECE)));
        if (good) {
            memcpy(far_part.piece[at] + in, data, n);
            speak.have += n;
            if (!speak.up && speak.have >= AHEAD) good = start_playing();
            pthread_cond_signal(&speak.more);
        }
        let();
        data += n, size -= n;
    }
    return good;
}

static const char *failed(int status)
{
    if (status == 0) return SAY_UNREACHABLE;
    if (status == 404) return "This hub cannot read aloud yet";
    if (status == 503) return "The hub has no voice set up";
    if (status == 429) return SAY_BUSY;
    if (status == 401 || status == 403) return SAY_DENIED;
    return "It could not be read out";
}

void step_speak(void)
{
    hold();
    const bool wanted = speak.asked, korean = speak.korean;
    const int64_t since = speak.since;
    flow_t f = {.turn = speak.turn};
    let();
    if (!wanted) return;
    const char *why;
    if (hub_coming(since, &why)) return;
    int status = 0;
    char *body = why ? NULL : malloc(TEXT_BYTES * 2 + 40);
    if (body) {
        const int head = sprintf(body, "{\"lang\":\"%s\",\"text\":\"", korean ? "ko" : "en");
        hold();
        json_quote(far_part.text, body + head, TEXT_BYTES * 2);
        if (speak.turn == f.turn) speak.asked = false;
        let();
        strcat(body, "\"}");
        const call_t c = call_now();
        f.epoch = c.epoch;
        const hub_body_t text = {.data = body, .size = strlen(body), .type = "application/json", .wait_ms = WAIT_MS};
        status = hub_send(&c, "POST", "/api/device/voice", &text, flow, given_up, &f);
        free(body);
        why = failed(status);
    }
    hold();
    if (speak.turn == f.turn) {
        speak.asked = false;
        speak.all = true;
        /* A few words are over before there was half a second of them. What came before a break is still said. */
        if (!speak.up && (status != 200 || speak.have < FOIL_REC_BLOCK || !start_playing())) {
            speak.state = FOIL_SPEAK_FAILED;
            speak.why = why;
        }
        pthread_cond_signal(&speak.more);
    }
    let();
}
