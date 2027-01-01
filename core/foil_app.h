/*
 * One opened .foil (docs/FOIL.md). The game on the glass is one, through foil_engine_app; a card on the home is another, for the moment its picture is made anew
 * (core/widget.c). Each has its own state, and only the first makes sounds.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "engine.h"

/* The newest interface this system speaks: "api" in app.json. */
#define FOIL_API 5
#define FOIL_ABOUT_MAX (16 * 1024)

enum { FOIL_SHAPE_ROUND, FOIL_SHAPE_RECT };
enum { FOIL_VIEW_COMPACT, FOIL_VIEW_FULL };

/* What a program is told of its place; the same as in tools/foil/foil.h. */
typedef struct {
    int32_t width, height;
    int32_t shape, view;
    int32_t safe_left, safe_top, safe_right, safe_bottom;
    int32_t safe_radius;
} foil_slot_t;

/* What app.json says. A file without one is a game for the round glass. */
typedef struct {
    int api;
    bool widget;        /* "kind" */
    int shelf;          /* "category": foil_shelf_t */
    bool compact, rect; /* it has a picture for a card; it takes a glass with corners */
    bool round;         /* it takes a round one: any that does not say what it takes does */
    int refresh_sec;    /* 0: it did not say */
    char name[2][72];   /* Korean, English */
} foil_about_app_t;
/* False when the file is no .foil. */
bool foil_app_about(const char *path, foil_about_app_t *out);
/* It is made for glasses of another shape than this device has: on the round one only the middle of it would be seen. */
bool foil_app_is_foreign(const char *path);

/* The glass of this device has corners: a program that takes one gets all of it (foil_engine_of()).
 * Said once, before anything is opened. */
void foil_app_has_corners(bool corners);

/* What a card keeps between two pictures, in memory alone. */
typedef struct {
    uint8_t *kept;
    uint32_t kept_size;
} foil_card_state_t;
typedef struct {
    int after_sec; /* when it asked to be woken again, or 0 */
    char why[160]; /* when it failed */
} foil_card_answer_t;
/* Opens the program, lets it draw a card of w x h into `px`, and closes it. Takes until it says
 * that it is done, ten seconds at most. False when there is no new picture; `px` is then no good.
 * `give_up` ends it early. From one thread at a time, which may be another than the game's. */
bool foil_app_card(const char *path, const char *save, int w, int h, uint16_t *px, foil_card_state_t *state,
                   foil_card_answer_t *out, const _Atomic bool *give_up);

/* ---- the network, for a program that may use it */
enum { FOIL_HTTP_PENDING = 0, FOIL_HTTP_DONE = 1, FOIL_HTTP_ERROR = -1, FOIL_HTTP_DENIED = -2, FOIL_HTTP_MORE = 2 };
enum { FOIL_STREAM_OFF = 0, FOIL_STREAM_WAITS = 1, FOIL_STREAM_PLAYS = 2, FOIL_STREAM_ERROR = -1, FOIL_STREAM_DENIED = -2 };
/* The same as in tools/foil/foil.h. */
typedef struct {
    int32_t state, status;
    int32_t copied_len, total_len;
} foil_http_res_t;

/* Who carries it out: core/widget_net.c. Nothing here waits. By then it was decided that it may go out. */
typedef struct foil_fetch foil_fetch_t;
typedef struct {
    /* `lines` are header lines, one per LF, and `auth` is one more. All of it is copied. */
    /* `stream`: one window is filled, the program copies it, and the same window takes the rest. */
    foil_fetch_t *(*start)(const char *method, const char *url, const char *lines, const char *auth, const void *body, size_t size, bool stream);
    void (*look)(foil_fetch_t *f, foil_http_res_t *out, void *body, size_t max);
    /* Also in the middle: nobody hears the answer any more. */
    void (*end)(foil_fetch_t *f);
    bool (*wake)(const uint8_t mac[6]);
    /* Sound from the network, core/stream.c. `hosts` are the names it may go on to, each with its NUL and one more behind
     * the last, or NULL when the owner named the address: then see foil_guard_goes_on(). False without room. */
    bool (*tune)(const char *url, const char *hosts);
    void (*tune_off)(void);
    int (*tune_state)(void);
    void (*tune_mix)(int16_t *stereo, int frames); /* adds it, at 32 kHz */
} foil_app_net_t;
/* Said once, before anything is opened. Without it nothing goes out. */
void foil_app_net(const foil_app_net_t *net);

/* What a turn of the open app took on average since the last time this was asked: its update(), its draw(), which only
 * writes down what is to be drawn, and the drawing itself. */
void foil_app_spent(int *update_us, int *draw_us, int *paint_us);
