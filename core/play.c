/*
 * The running game.
 *
 * A game runs on its own thread so the interface never slows it down, and it is the only
 * thread that calls the engine. Sound sets the speed: the speaker takes samples at an
 * exact rate and the write waits for room, so the game cannot drift from the sound.
 * When the chip falls behind, pictures are skipped and the game itself keeps its pace.
 *
 * An app is no machine whose sound comes out of its frames: it says what is to be heard. That is mixed by a thread
 * of its own (speak), which a picture that takes long cannot hold up, and the clock sets the speed of the app.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "turbo.h"
#include "app.h"
#include "chime.h"
#include "glass.h"
#include "sketch.h"
#include "slow.h"
#include "port.h"
#include "rom.h"
#include "music.h"
#include "music_thread.h"

#define MAX_SKIP 3
#define STILL_MAX 30

enum { CMD_NONE, CMD_START, CMD_PAUSE, CMD_CONTINUE, CMD_STOP, CMD_DROP, CMD_MOVE, CMD_SHOW, CMD_KEEP };

static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER, done = PTHREAD_COND_INITIALIZER;
static bool thread_up;
static int command;
static bool want_resume;
/* A game that was opened, continued or moved stands still until the interface has drawn the
 * screen around it: its picture goes straight to the panel and would be there first. */
static bool held;
/* Writing the spot takes seconds, so the menu does not wait for it: a pause owes it, and it is
 * written a moment later, when the menu stands. `stored` says that nothing was played since. */
#define OWED_AFTER_MS 400
static bool owed, stored;
static char game_path[260], save_path[260];
static foil_play_layout_t layout;
static const foil_engine_t *engine;
static _Atomic int state = FOIL_PLAY_IDLE;
static _Atomic uint32_t keys, pressed, turned; /* turned: the keys that press themselves */
static foil_turbo_t turbo; /* the game thread's */
static _Atomic int stat_fps, stat_drawn, stat_us, stat_engine_us;

static uint16_t *picture;
static size_t picture_size;
static FOIL_FAR int16_t sound[FOIL_MAX_AUDIO * 2];

static bool inside(const foil_rect_t *r, const port_point_t *p, int slack)
{
    return r->w > 0 && p->x >= r->x - slack && p->x < r->x + r->w + slack && p->y >= r->y - slack
        && p->y < r->y + r->h + slack;
}

/* Of four keys in a square on its corner one thumb holds two at once, by lying between them. */
static bool four_keys(const foil_play_layout_t *l, const port_point_t *p, uint32_t *pad)
{
    uint32_t held = 0;
    if (inside(&l->a, p, 10)) held |= FOIL_PAD_A;
    if (inside(&l->b, p, 10)) held |= FOIL_PAD_B;
    if (inside(&l->x, p, 10)) held |= FOIL_PAD_X;
    if (inside(&l->y, p, 10)) held |= FOIL_PAD_Y;
    *pad |= held;
    return held != 0;
}

static bool held_back; /* what was pressed before the game stood on the glass was not meant for it */

/* Fingers to buttons. The cross is read by direction from its centre, so a thumb can
   slide between directions and hold a diagonal. */
static void read_touch(foil_input_t *in)
{
    port_point_t points[5];
    int n = port_touch(points, 5);
    static unsigned came;
    port_point_t at;
    const unsigned now = port_touch_came(&at);
    if (!n && now != came && !held_back) points[n++] = at;
    came = now, held_back = false;
    in->x = in->y = -1;
    if (engine->fit) {
        /* It has all of the glass but the corner with the key of the system. */
        for (int i = 0; i < n && in->x < 0; i++) {
            if (points[i].x < FOIL_KEY_ROOM && points[i].y < FOIL_KEY_ROOM) continue;
            in->x = (int16_t) points[i].x;
            in->y = (int16_t) points[i].y;
        }
        return;
    }
    if (layout.glass) {
        in->pad |= foil_glass_read(&layout, points, n);
        return;
    }
    for (int i = 0; i < n; i++) {
        const port_point_t *p = &points[i];
        if (inside(&layout.dpad, p, 14)) {
            const int dx = p->x - (layout.dpad.x + layout.dpad.w / 2);
            const int dy = p->y - (layout.dpad.y + layout.dpad.h / 2);
            const int dead = layout.dpad.w / 9;
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            if (ax > dead && ax * 2 > ay) in->pad |= dx < 0 ? FOIL_PAD_LEFT : FOIL_PAD_RIGHT;
            if (ay > dead && ay * 2 > ax) in->pad |= dy < 0 ? FOIL_PAD_UP : FOIL_PAD_DOWN;
        } else if (inside(&layout.l, p, 10)) {
            in->pad |= FOIL_PAD_L;
        } else if (inside(&layout.r, p, 10)) {
            in->pad |= FOIL_PAD_R;
        } else if (layout.x.w && four_keys(&layout, p, &in->pad)) {
            continue;
        } else if (inside(&layout.a, p, 10)) {
            in->pad |= FOIL_PAD_A;
        } else if (inside(&layout.b, p, 10)) {
            in->pad |= FOIL_PAD_B;
        } else if (inside(&layout.start, p, 4)) {
            in->pad |= FOIL_PAD_START;
        } else if (inside(&layout.select, p, 4)) {
            in->pad |= FOIL_PAD_SELECT;
        } else if (engine->uses_touch && inside(&layout.picture, p, 0) && in->x < 0) {
            in->x = (int16_t) ((p->x - layout.picture.x) * FOIL_ZOOM / layout.zoom);
            in->y = (int16_t) ((p->y - layout.picture.y) * FOIL_ZOOM / layout.zoom);
        }
    }
}

static void apply_layout(void)
{
    port_game_window(layout.picture.x, layout.picture.y, engine->width, engine->height, layout.zoom);
}

/*
 * Leaving without saving goes back to where this sitting began. So the spot as it was at
 * the start is kept beside the live one until the game is closed.
 */
static void spot_paths(char *live, char *was, size_t size)
{
    snprintf(live, size, "%s.spot", save_path);
    snprintf(was, size, "%s.spot.was", save_path);
}

static void keep_first_spot(void)
{
    char live[300], was[300];
    size_t size = 0;
    spot_paths(live, was, sizeof live);
    remove(was);
    uint8_t *spot = foil_read_file(live, 4u << 20, &size);
    if (!spot) return;
    foil_write_file(was, spot, size);
    foil_big_free(spot);
}

static void keep_first_spot_done(void)
{
    char live[300], was[300];
    spot_paths(live, was, sizeof live);
    remove(was);
}

static void drop_this_sitting(void)
{
    char live[300], was[300];
    spot_paths(live, was, sizeof live);
    remove(live);
    rename(was, live);
}

static void quieter(int16_t *stereo, int frames)
{
    const int volume = foil_settings.volume;
    for (int i = 0; volume < 100 && i < frames * 2; i++) stereo[i] = (int16_t) (stereo[i] * volume / 100);
}

/*
 * The pictures of an app are sent by a thread of their own, most of whose time goes by waiting for the panel: the app
 * reckons its next one meanwhile. What it draws is only written down at first (sketch.h), so the picture that is going
 * out is not touched before sent(), which waits for the end of it.
 */
static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up, busy;      /* busy: a picture is going out */
    bool stamped;       /* the game thread's: the marks of the system are still on it */
    bool is_told, is_over;
} sender = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER};

static FOIL_FAR foil_rows_t sender_rows;

static void *send_pictures(void *unused)
{
    (void) unused;
    pthread_mutex_lock(&sender.lock);
    for (;;) {
        while (!sender.busy && !sender.is_over) pthread_cond_wait(&sender.moved, &sender.lock);
        if (sender.is_over) break;
        pthread_mutex_unlock(&sender.lock);
        port_game_present(picture, sender.is_told ? &sender_rows : NULL);
        pthread_mutex_lock(&sender.lock);
        sender.busy = false;
        pthread_cond_broadcast(&sender.moved);
    }
    sender.up = false;
    pthread_cond_broadcast(&sender.moved);
    pthread_mutex_unlock(&sender.lock);
    return NULL;
}

static void lift_marks(void)
{
    if (engine->fit) foil_glass_key_lift(picture, engine->width);
    if (layout.bare) foil_glass_battery_lift(picture, engine->width);
    if (layout.glass) foil_glass_lift(picture, engine->width);
}

/* The last picture is out, and is again as the game left it. */
static void sent(void)
{
    if (!sender.stamped) return;
    pthread_mutex_lock(&sender.lock);
    while (sender.busy) pthread_cond_wait(&sender.moved, &sender.lock);
    pthread_mutex_unlock(&sender.lock);
    lift_marks();
    sender.stamped = false;
}

/* No app is open any more: what its pictures were drawn and sent with goes, for the near memory is short. */
static void dismiss(void)
{
    sent();
    pthread_mutex_lock(&sender.lock);
    sender.is_over = true;
    pthread_cond_broadcast(&sender.moved);
    while (sender.up) pthread_cond_wait(&sender.moved, &sender.lock);
    sender.is_over = false;
    pthread_mutex_unlock(&sender.lock);
    port_both_done();
}

static void send_picture(const foil_rows_t *told, bool apart)
{
    if (layout.glass) foil_glass_stamp(picture, engine->width, engine->height, pressed, turned);
    if (layout.bare) foil_glass_battery(picture, engine->width, engine->height, engine->fit != NULL);
    if (engine->fit) foil_glass_key(picture, engine->width);
#ifdef __EMSCRIPTEN__
    apart = false; /* a page has only so many threads, and its glass takes no time */
#endif
    if (apart && !sender.up) sender.up = music_thread_quick(send_pictures, GAME_SENDS, 4 * 1024);
    if (!apart || !sender.up) {
        port_game_present(picture, told);
        lift_marks();
        return;
    }
    pthread_mutex_lock(&sender.lock);
    sender.is_told = told != NULL;
    if (told) sender_rows = *told;
    sender.busy = sender.stamped = true;
    pthread_cond_broadcast(&sender.moved);
    pthread_mutex_unlock(&sender.lock);
}

/* The thread that speaks for an app. */
enum { PIECE = 240 }; /* 7.5 ms: what is pressed is heard at once */
static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up, on, busy;
} voice = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER};

static void *speak(void *unused)
{
    (void) unused;
    static FOIL_FAR int16_t block[PIECE * 2];
    pthread_mutex_lock(&voice.lock);
    for (;;) {
        if (!voice.on) {
            voice.busy = false;
            pthread_cond_broadcast(&voice.moved);
            pthread_cond_wait(&voice.moved, &voice.lock);
            continue;
        }
        voice.busy = true;
        pthread_mutex_unlock(&voice.lock);
        engine->mix(block, PIECE);
        quieter(block, PIECE);
        foil_slow_sound(PIECE);
        port_audio_write(block, PIECE);
        foil_slow_sounded();
        pthread_mutex_lock(&voice.lock);
    }
    return NULL;
}

/* After this nobody asks the engine for sound any more. */
static void hush(void)
{
    pthread_mutex_lock(&voice.lock);
    voice.on = false;
    while (voice.busy) pthread_cond_wait(&voice.moved, &voice.lock);
    pthread_mutex_unlock(&voice.lock);
}

static void speak_up(void)
{
    foil_slow_sound(0);
    if (!engine->mix) return;
    pthread_mutex_lock(&voice.lock);
    if (!voice.up) voice.up = music_thread_of(speak, SOUND_MIXES, 8 * 1024);
    voice.on = voice.up;
    pthread_cond_broadcast(&voice.moved);
    pthread_mutex_unlock(&voice.lock);
}

/* A game that stands still has given the speaker back already. */
static bool speaker(bool on)
{
    static bool held_now;
    if (on && !held_now) {
        foil_music_quiet();
        held_now = foil_speaker_open();
        if (held_now) speak_up();
    } else if (!on && held_now) {
        hush();
        foil_speaker_close();
        held_now = false;
    }
    return held_now;
}

/* A picture over the whole glass takes 434 KB and more, so each game gets only what it shows. */
static bool fit_picture(void)
{
    if (engine->fit) engine->fit(layout.picture.w, layout.picture.h);
    const size_t need = (size_t) engine->width * (size_t) engine->height * sizeof *picture;
    if (picture_size != need) {
        foil_big_free(picture);
        picture = foil_big_alloc(need);
        picture_size = picture ? need : 0;
    }
    return picture != NULL;
}

/* The glass may have been turned since the game last ran. */
static void turn_picture(void)
{
    if (!engine || !engine->fit || (engine->width == layout.picture.w && engine->height == layout.picture.h)) return;
    if (fit_picture()) memset(picture, 0, picture_size); /* its rows are of another length now */
}

static bool open_game(void)
{
    engine = foil_engine_of(game_path);
    if (!engine) {
        foil_engine_fail("This file cannot run");
        return false;
    }
    if (!fit_picture() || !engine->open(game_path, save_path)) return false;
    owed = stored = false;
    keep_first_spot();
    if (want_resume) engine->resume();
    if (!speaker(true)) {
        engine->close();
        foil_engine_fail("The sound did not start");
        return false;
    }
    return true;
}

static void keep_spot(void)
{
    if (!stored) stored = engine->store(true);
    owed = false;
}

static void close_game(bool keep)
{
    if (keep) keep_spot();
    else if (engine->forget) engine->forget();
    owed = false;
    hush(); /* it may be reading from what is closed here */
    dismiss();
    engine->close();
    if (keep) keep_first_spot_done();
    else drop_this_sitting();
    speaker(false);
    port_game_window(0, 0, 0, 0, 0);
    foil_shrink_hold(false);
}

/* Takes the next command. Waits for one unless a game is running. */
static int next_command(void)
{
    pthread_mutex_lock(&lock);
    if (owed) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += OWED_AFTER_MS * 1000000L;
        until.tv_sec += until.tv_nsec / 1000000000L;
        until.tv_nsec %= 1000000000L;
        while (command == CMD_NONE && pthread_cond_timedwait(&wake, &lock, &until) == 0) {}
        if (command == CMD_NONE) {
            pthread_mutex_unlock(&lock);
            keep_spot();
            pthread_mutex_lock(&lock);
        }
    }
    while (command == CMD_NONE && (state != FOIL_PLAY_RUNNING || held)) pthread_cond_wait(&wake, &lock);
    const int c = command;
    pthread_mutex_unlock(&lock);
    return c;
}

static void finish_command(int new_state)
{
    pthread_mutex_lock(&lock);
    state = new_state;
    command = CMD_NONE;
    pthread_cond_broadcast(&done);
    pthread_mutex_unlock(&lock);
}

/* A write to the speaker that takes longer than this had to wait for room. */
#define SPEAKER_WAIT_US 1500

static void *run(void *unused)
{
    (void) unused;
    foil_sketch_both = port_both;
    foil_sketch_before = sent;
    int skipped = 0, frames = 0, drawn = 0, still = STILL_MAX, parts = 0;
    int64_t due = 0, second = 0, work = 0, engine_work = 0;

    for (;;) {
        const int asked = next_command();
        if (asked != CMD_NONE) sent();
        switch (asked) {
        case CMD_START:
            if (state == FOIL_PLAY_RUNNING || state == FOIL_PLAY_PAUSED) close_game(true);
            foil_shrink_hold(true);
            held = true;
            turbo = (foil_turbo_t) {0};
            turned = 0;
            if (open_game()) {
                finish_command(FOIL_PLAY_RUNNING);
            } else {
                foil_shrink_hold(false);
                finish_command(FOIL_PLAY_FAILED);
            }
            continue;
        case CMD_PAUSE:
            if (state == FOIL_PLAY_RUNNING) {
                speaker(false);
                port_game_window(0, 0, 0, 0, 0);
                owed = !stored;
                finish_command(FOIL_PLAY_PAUSED);
            } else {
                finish_command(state);
            }
            continue;
        case CMD_CONTINUE:
            if (state == FOIL_PLAY_PAUSED && speaker(true)) {
                turn_picture();
                held = true;
                owed = false;
                finish_command(FOIL_PLAY_RUNNING);
            } else {
                finish_command(state);
            }
            continue;
        case CMD_MOVE:
            port_game_window(0, 0, 0, 0, 0);
            turn_picture();
            held = true;
            finish_command(state);
            continue;
        case CMD_SHOW:
            if (state == FOIL_PLAY_RUNNING) apply_layout();
            foil_glass_begin();
            held = false, held_back = true;
            foil_slow_sound(0);
            due = second = port_us();
            frames = drawn = 0;
            work = engine_work = 0;
            still = STILL_MAX;
            finish_command(state);
            continue;
        case CMD_KEEP:
            if (owed) keep_spot();
            finish_command(state);
            continue;
        case CMD_STOP:
        case CMD_DROP:
            if (state == FOIL_PLAY_RUNNING || state == FOIL_PLAY_PAUSED) close_game(command != CMD_DROP);
            finish_command(FOIL_PLAY_IDLE);
            continue;
        default:
            break;
        }

        /* One frame. */
        const int64_t began = port_us();
        /* A quarter of a frame late is already late: waiting for a whole one leaves the
         * game running a little slow for good. */
        const bool draw = began - due < engine->frame_us / 4 || skipped >= MAX_SKIP;
        foil_input_t in = {.pad = keys};
        read_touch(&in);
        pressed = in.pad;
        if (!layout.bare) in.pad = foil_turbo(&turbo, in.pad, layout.glass ? foil_glass_middle() : 0, engine->frame_us);
        turned = turbo.on;
        const int64_t engine_began = port_us();
        stored = false;
        const bool apart = voice.on; /* the sound goes its own way */
        const int samples = engine->frame(&in, draw ? picture : NULL, apart ? NULL : sound);
        engine_work += port_us() - engine_began;
        if (samples < 0) {
            sent();
            close_game(true);
            pthread_mutex_lock(&lock);
            state = FOIL_PLAY_FAILED;
            pthread_mutex_unlock(&lock);
            continue;
        }
        if (draw) {
            /* Looking through a picture for what changed costs time and battery, so one the engine
             * left alone is only sent now and then: the interface may have drawn over it. */
            const bool new = !engine->changed || engine->changed();
            if (new || still >= STILL_MAX) {
                /* What is stamped on it here the engine does not know of, so once a second all of it is looked through. */
                const bool is_all = !new || still >= STILL_MAX || ++parts >= 30;
                if (is_all) parts = 0;
                sent(); /* it drew nothing since, or it is no app */
                send_picture(is_all ? NULL : foil_engine_rows, apart);
                foil_engine_rows = NULL;
                still = 0;
            } else {
                still++;
            }
            drawn++;
            skipped = 0;
        } else {
            skipped++;
        }
        const int64_t took = port_us() - began;
        work += took;
        foil_slow_frame(game_path, (int) took, draw);
        due += engine->frame_us;
        if (apart) {
            const int64_t early = due - port_us();
            if (early > 0) usleep((useconds_t) early);
        } else if (samples > 0) {
            quieter(sound, samples);
            foil_slow_sound(samples);
            /* The speaker sets the pace. When it makes us wait we are ahead of it, however
             * the two clocks have drifted, so there is nothing to catch up. */
            const int64_t before = port_us();
            port_audio_write(sound, samples);
            foil_slow_sounded();
            if (port_us() - before > SPEAKER_WAIT_US) due = port_us();
        }
        const int64_t now = port_us();
        /* Far behind (a long flash write, a sleep): start counting again from here. */
        if (now - due > 8 * (int64_t) engine->frame_us) due = now;
        frames++;
        if (now - second >= 1000000) {
            stat_fps = (int) (frames * 1000000LL / (now - second));
            stat_drawn = drawn * 100 / frames;
            stat_us = (int) (work / frames);
            stat_engine_us = (int) (engine_work / frames);
            engine_work = 0;
            frames = drawn = 0;
            work = 0;
            second = now;
        }
    }
    return NULL;
}

static void send(int c)
{
    pthread_mutex_lock(&lock);
    if (!thread_up) {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 32 * 1024);
        thread_up = pthread_create(&thread, &attr, run, NULL) == 0;
        pthread_attr_destroy(&attr);
    }
    if (thread_up) {
        command = c;
        pthread_cond_signal(&wake);
        while (command != CMD_NONE) pthread_cond_wait(&done, &lock);
    }
    pthread_mutex_unlock(&lock);
}

bool foil_play_start(const foil_game_t *game, const foil_play_layout_t *where, bool resume)
{
#ifndef FOIL_TABLET
    foil_music_drop(); /* it needs what the player holds */
#endif
    foil_game_path(game, game_path, sizeof game_path);
    foil_save_path(game, save_path, sizeof save_path);
    layout = *where;
    want_resume = resume;
    foil_slow_open(game_path);
    keys = 0;
    send(CMD_START);
    return state == FOIL_PLAY_RUNNING;
}

void foil_play_pause(void) { send(CMD_PAUSE); }

const uint16_t *foil_play_picture(int *w, int *h)
{
    if (state != FOIL_PLAY_PAUSED || !engine || !picture || picture_size < (size_t) engine->width * (size_t) engine->height * sizeof *picture) return NULL;
    *w = engine->width, *h = engine->height;
    return picture;
}

void foil_play_keep(void)
{
    if (thread_up) send(CMD_KEEP);
}

void foil_play_continue(const foil_play_layout_t *where)
{
    layout = *where;
    foil_spot_give_up = true;
    send(CMD_CONTINUE);
    foil_spot_give_up = false;
}

void foil_play_move(const foil_play_layout_t *where)
{
    layout = *where;
    send(CMD_MOVE);
}

void foil_play_show(void) { send(CMD_SHOW); }
void foil_play_stop(void) { send(CMD_STOP); }
void foil_play_drop(void) { send(CMD_DROP); }
foil_play_state_t foil_play_state(void) { return (foil_play_state_t) state; }
const foil_engine_t *foil_play_engine(void) { return engine; }
void foil_play_keys(uint32_t pad) { keys = pad; }
uint32_t foil_play_pressed(void) { return pressed; }
uint32_t foil_play_turbo(void) { return turned; }

void foil_play_stats(int *fps, int *drawn_percent, int *frame_us)
{
    if (fps) *fps = stat_fps;
    if (drawn_percent) *drawn_percent = stat_drawn;
    if (frame_us) *frame_us = stat_us;
}

int foil_play_engine_us(void) { return stat_engine_us; }
