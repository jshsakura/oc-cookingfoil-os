/*
 * The running game.
 *
 * A game runs on its own thread so the interface never slows it down, and it is the only
 * thread that calls the engine. Sound sets the speed: the speaker takes samples at an
 * exact rate and the write waits for room, so the game cannot drift from the sound.
 * When the chip falls behind, pictures are skipped and the game itself keeps its pace.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "port.h"
#include "rom.h"
#include "solo.h"

#define MAX_SKIP 3
#define STILL_MAX 30

enum { CMD_NONE, CMD_START, CMD_PAUSE, CMD_CONTINUE, CMD_STOP, CMD_DROP, CMD_MOVE };

static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER, done = PTHREAD_COND_INITIALIZER;
static bool thread_up;
static int command;
static bool want_resume;
static char game_path[260], save_path[260];
static foil_play_layout_t layout;
static const foil_engine_t *engine;
static _Atomic int state = FOIL_PLAY_IDLE;
static _Atomic uint32_t keys;
static _Atomic int stat_fps, stat_drawn, stat_us, stat_engine_us;

static uint16_t *picture;
static size_t picture_size;
static int16_t sound[FOIL_MAX_AUDIO * 2];

static bool inside(const foil_rect_t *r, const port_point_t *p, int slack)
{
    return r->w > 0 && p->x >= r->x - slack && p->x < r->x + r->w + slack && p->y >= r->y - slack
        && p->y < r->y + r->h + slack;
}

/* Fingers to buttons. The cross is read by direction from its centre, so a thumb can
   slide between directions and hold a diagonal. */
static void read_touch(foil_input_t *in)
{
    port_point_t points[4];
    const int n = port_touch(points, 4);
    in->x = in->y = -1;
    for (int i = 0; i < n; i++) {
        const port_point_t *p = &points[i];
        if (inside(&layout.dpad, p, 14)) {
            const int dx = p->x - (layout.dpad.x + layout.dpad.w / 2);
            const int dy = p->y - (layout.dpad.y + layout.dpad.h / 2);
            const int dead = layout.dpad.w / 9;
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            if (ax > dead && ax * 2 > ay) in->pad |= dx < 0 ? FOIL_PAD_LEFT : FOIL_PAD_RIGHT;
            if (ay > dead && ay * 2 > ax) in->pad |= dy < 0 ? FOIL_PAD_UP : FOIL_PAD_DOWN;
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

static bool open_game(void)
{
    engine = foil_engine_for(game_path);
    if (!engine) {
        foil_engine_fail("실행할 수 없는 파일입니다");
        return false;
    }
    /* A picture over the whole glass takes 434 KB, so each game gets only what it shows. */
    const size_t need = (size_t) engine->width * (size_t) engine->height * sizeof *picture;
    if (picture_size != need) {
        foil_big_free(picture);
        picture = foil_big_alloc(need);
        picture_size = picture ? need : 0;
    }
    if (!picture || !engine->open(game_path, save_path)) return false;
    keep_first_spot();
    if (want_resume) engine->resume();
    foil_solo_quiet();
    if (!port_audio_open()) {
        engine->close();
        foil_engine_fail("소리를 켜지 못했습니다");
        return false;
    }
    apply_layout();
    return true;
}

static void close_game(bool keep)
{
    if (keep) engine->store(true);
    engine->close();
    if (keep) keep_first_spot_done();
    else drop_this_sitting();
    port_audio_close();
    port_game_window(0, 0, 0, 0, 0);
    foil_shrink_hold(false);
}

/* Takes the next command. Waits for one unless a game is running. */
static int next_command(void)
{
    pthread_mutex_lock(&lock);
    while (command == CMD_NONE && state != FOIL_PLAY_RUNNING) pthread_cond_wait(&wake, &lock);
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
    int skipped = 0, frames = 0, drawn = 0, still = STILL_MAX;
    int64_t due = 0, second = 0, work = 0, engine_work = 0;

    for (;;) {
        switch (next_command()) {
        case CMD_START:
            if (state == FOIL_PLAY_RUNNING || state == FOIL_PLAY_PAUSED) close_game(true);
            foil_shrink_hold(true);
            if (open_game()) {
                finish_command(FOIL_PLAY_RUNNING);
            } else {
                foil_shrink_hold(false);
                finish_command(FOIL_PLAY_FAILED);
            }
            due = second = port_us();
            frames = drawn = 0;
            work = 0;
            still = STILL_MAX;
            continue;
        case CMD_PAUSE:
            if (state == FOIL_PLAY_RUNNING) {
                engine->store(true);
                port_audio_close();
                port_game_window(0, 0, 0, 0, 0);
                finish_command(FOIL_PLAY_PAUSED);
            } else {
                finish_command(state);
            }
            continue;
        case CMD_CONTINUE:
            if (state == FOIL_PLAY_PAUSED && port_audio_open()) {
                apply_layout();
                due = second = port_us();
                frames = drawn = 0;
                work = 0;
                still = STILL_MAX;
                finish_command(FOIL_PLAY_RUNNING);
            } else {
                finish_command(state);
            }
            continue;
        case CMD_MOVE:
            if (state == FOIL_PLAY_RUNNING) apply_layout();
            still = STILL_MAX;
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
        const int64_t engine_began = port_us();
        const int samples = engine->frame(&in, draw ? picture : NULL, sound);
        engine_work += port_us() - engine_began;
        if (samples < 0) {
            close_game(true);
            pthread_mutex_lock(&lock);
            state = FOIL_PLAY_FAILED;
            pthread_mutex_unlock(&lock);
            continue;
        }
        if (draw) {
            /* Looking through a picture for what changed costs time and battery, so one the engine
             * left alone is only sent now and then: the interface may have drawn over it. */
            if (!engine->changed || engine->changed() || still >= STILL_MAX) {
                port_game_present(picture);
                still = 0;
            } else {
                still++;
            }
            drawn++;
            skipped = 0;
        } else {
            skipped++;
        }
        work += port_us() - began;
        due += engine->frame_us;
        if (samples > 0) {
            const int volume = foil_settings.volume;
            if (volume < 100) {
                for (int i = 0; i < samples * 2; i++) sound[i] = (int16_t) (sound[i] * volume / 100);
            }
            /* The speaker sets the pace. When it makes us wait we are ahead of it, however
             * the two clocks have drifted, so there is nothing to catch up. */
            const int64_t before = port_us();
            port_audio_write(sound, samples);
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
    foil_game_path(game, game_path, sizeof game_path);
    foil_save_path(game, save_path, sizeof save_path);
    layout = *where;
    want_resume = resume;
    keys = 0;
    send(CMD_START);
    return state == FOIL_PLAY_RUNNING;
}

void foil_play_pause(void) { send(CMD_PAUSE); }

void foil_play_continue(const foil_play_layout_t *where)
{
    layout = *where;
    send(CMD_CONTINUE);
}

void foil_play_move(const foil_play_layout_t *where)
{
    layout = *where;
    send(CMD_MOVE);
}

void foil_play_stop(void) { send(CMD_STOP); }
void foil_play_drop(void) { send(CMD_DROP); }
foil_play_state_t foil_play_state(void) { return (foil_play_state_t) state; }
const foil_engine_t *foil_play_engine(void) { return engine; }
void foil_play_keys(uint32_t pad) { keys = pad; }

void foil_play_stats(int *fps, int *drawn_percent, int *frame_us)
{
    if (fps) *fps = stat_fps;
    if (drawn_percent) *drawn_percent = stat_drawn;
    if (frame_us) *frame_us = stat_us;
}

int foil_play_engine_us(void) { return stat_engine_us; }
