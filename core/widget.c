#include "widget.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "foil_app.h"
#include "port.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#include "sdkconfig.h"
#endif

#define STACK (32 * 1024)
#define SECOND 1000000LL
/* How soon a card is made again: at the soonest, when it does not say, and when it failed. */
#define SOONEST 30
#define LATEST 86400
#define USUAL 900
#define AFTER_FAULT 300
#define UNSEEN_US SECOND       /* not looked at for so long: nobody looks */
#define AFTER_GLASS_US (2 * SECOND) /* what it kept is on the disk by then */
#define SIDE_MAX 1024

typedef struct {
    /* The interface's own. */
    char file[sizeof foil_games[0].file];
    char name[2][72];
    int game; /* among foil_games, or -1 */
    int refresh_sec;
    /* Under the lock. */
    foil_game_t is; /* as it stood there when the games were read */
    int w, h;
    int64_t seen, due;
    bool was_opened, forget, failed;
    uint16_t *px;
    int px_w, px_h;
    uint32_t made;
} place_t;

static FOIL_FAR place_t places[FOIL_WIDGETS];
static foil_card_state_t states[FOIL_WIDGETS]; /* the maker's own */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static bool thread_up, is_making;
static _Atomic bool give_up;

/* ------------------------------------------------------------------ whose place is whose */

static void conf_path(char *out, size_t size) { snprintf(out, size, "%s/config/widgets.conf", port_home_dir()); }

static void read_places(void)
{
    char path[200], line[sizeof places[0].file + 8];
    conf_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        const int n = line[0] - '1';
        if (n >= 0 && n < FOIL_WIDGETS && line[1] == ' ' && line[2]) snprintf(places[n].file, sizeof places[n].file, "%.*s", (int) sizeof places[n].file - 1, line + 2);
    }
    if (f) fclose(f);
}

static void write_places(void)
{
    char path[200], text[FOIL_WIDGETS * (sizeof places[0].file + 4)];
    int n = 0;
    conf_path(path, sizeof path);
    for (int i = 0; i < FOIL_WIDGETS; i++) if (places[i].file[0]) n += snprintf(text + n, sizeof text - (size_t) n, "%d %s\n", i + 1, places[i].file);
    foil_write_file(path, text, (size_t) n);
}

/* The place of a file: its own, else one never given away, else one whose file is gone. */
static int place_for(const char *file)
{
    int empty = -1, gone = -1;
    for (int i = FOIL_WIDGETS - 1; i >= 0; i--) {
        if (!strcmp(places[i].file, file)) return i;
        if (!places[i].file[0]) empty = i;
        else if (places[i].game < 0) gone = i;
    }
    return empty >= 0 ? empty : gone;
}

/* The games were read again. */
static void sort_out(void)
{
    static int turn = -1;
    if (turn == foil_library_turn) return;
    if (turn < 0) read_places();
    turn = foil_library_turn;
    bool changed = false;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < FOIL_WIDGETS; i++) {
        places[i].game = -1;
        for (int g = 0; g < foil_game_count && places[i].file[0]; g++) if (!strcmp(foil_games[g].file, places[i].file)) places[i].game = g;
    }
    for (int g = 0; g < foil_game_count; g++) {
        char path[260];
        foil_about_app_t about;
        if (strcmp(foil_games[g].system, "app")) continue;
        foil_game_path(&foil_games[g], path, sizeof path);
        const bool good = foil_app_about(path, &about) && about.widget && about.compact;
        int n = -1;
        for (int i = 0; i < FOIL_WIDGETS; i++) if (places[i].game == g) n = i;
        if (!good) {
            if (n >= 0) places[n].game = -1;
            continue;
        }
        if (n < 0 && (n = place_for(foil_games[g].file)) < 0) continue;
        place_t *p = &places[n];
        if (strcmp(p->file, foil_games[g].file)) {
            snprintf(p->file, sizeof p->file, "%s", foil_games[g].file);
            changed = true;
        }
        for (int k = 0; k < 2; k++) snprintf(p->name[k], sizeof p->name[k], "%s", about.name[k][0] ? about.name[k] : foil_games[g].name);
        p->game = g;
        p->is = foil_games[g];
        p->refresh_sec = about.refresh_sec;
        p->due = 0; /* the file may be a newer one */
        p->forget = true;
    }
    pthread_mutex_unlock(&lock);
    if (changed) write_places();
}

static place_t *at(int n)
{
    sort_out();
    return n >= 0 && n < FOIL_WIDGETS && places[n].game >= 0 ? &places[n] : NULL;
}

/* ------------------------------------------------------------------ the maker */

static int waiting(int64_t now)
{
    int best = -1;
    for (int i = 0; i < FOIL_WIDGETS; i++) {
        const place_t *p = &places[i];
        if (p->game < 0 || p->w <= 0 || now - p->seen > UNSEEN_US || now < p->due) continue;
        if (best < 0 || p->due < places[best].due) best = i;
    }
    return best;
}

static void *make(void *unused)
{
    (void) unused;
    pthread_mutex_lock(&lock);
    for (;;) {
        int n;
        is_making = false;
        while ((n = waiting(port_us())) < 0) pthread_cond_wait(&wake, &lock);
        is_making = true;
        place_t *p = &places[n];
        const foil_game_t game = p->is;
        const int w = p->w, h = p->h, every = p->refresh_sec;
        const bool forget = p->forget;
        p->forget = false;
        give_up = false;
        pthread_mutex_unlock(&lock);

        char path[260], save[260];
        foil_card_answer_t answer = {0};
        foil_game_path(&game, path, sizeof path);
        foil_save_path(&game, save, sizeof save);
        if (forget) {
            foil_big_free(states[n].kept);
            states[n] = (foil_card_state_t){0};
        }
        uint16_t *px = foil_big_alloc((size_t) w * (size_t) h * sizeof *px);
        const bool good = px && foil_app_card(path, save, w, h, px, &states[n], &answer, &give_up);
        if (!good && !give_up) printf("widget: %s: %s\n", game.file, answer.why);

        pthread_mutex_lock(&lock);
        if (good) {
            uint16_t *old = p->px;
            p->px = px;
            p->px_w = w;
            p->px_h = h;
            px = old;
        }
        /* One that was cut short is made as soon as it is looked at again. */
        if (!give_up) {
            int after = !good ? AFTER_FAULT : answer.after_sec ? answer.after_sec : every ? every : USUAL;
            after = after < SOONEST ? SOONEST : after > LATEST ? LATEST : after;
            if (p->w == w && p->h == h && !p->forget) p->due = port_us() + after * SECOND;
            p->failed = !good;
            p->made++;
        }
        foil_big_free(px);
    }
    return NULL;
}

static void start(void)
{
    static bool tried;
    pthread_t thread;
    pthread_attr_t attr;
    if (tried) return;
    tried = true;
#ifdef ESP_PLATFORM
    esp_pthread_cfg_t before;
    if (esp_pthread_get_cfg(&before) != ESP_OK) before = esp_pthread_get_default_config();
    esp_pthread_cfg_t mine = esp_pthread_get_default_config();
    mine.stack_size = STACK;
    mine.prio = 1; /* everything a person waits for goes first */
#if CONFIG_SPIRAM_XIP_FROM_PSRAM /* only then is the far memory there while the flash is written */
    mine.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#endif
    mine.thread_name = "widgets";
    esp_pthread_set_cfg(&mine);
#endif
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK);
    thread_up = pthread_create(&thread, &attr, make, NULL) == 0;
    pthread_attr_destroy(&attr);
    if (thread_up) pthread_detach(thread);
#ifdef ESP_PLATFORM
    esp_pthread_set_cfg(&before);
#endif
}

/* ------------------------------------------------------------------ for the board */

bool foil_widget_here(int n) { return at(n) != NULL; }
int foil_widget_game(int n) { return at(n) ? places[n].game : -1; }
const char *foil_widget_name(int n) { return at(n) ? places[n].name[foil_settings.lang == 1] : ""; }
bool foil_widget_failed(int n) { return at(n) && places[n].failed; }

void foil_widget_size(int n, int w, int h)
{
    place_t *p = at(n);
    if (!p || w < 1 || h < 1 || w > SIDE_MAX || h > SIDE_MAX || (p->w == w && p->h == h)) return;
    pthread_mutex_lock(&lock);
    p->w = w;
    p->h = h;
    p->due = 0;
    pthread_mutex_unlock(&lock);
}

uint32_t foil_widget_look(int n)
{
    place_t *p = at(n);
    if (!p) return 0;
    start();
    pthread_mutex_lock(&lock);
    const int64_t now = port_us();
    p->seen = now;
    if (p->was_opened) {
        p->was_opened = false;
        p->forget = true;
        p->due = now + AFTER_GLASS_US;
    }
    if (thread_up && !is_making && p->w > 0 && now >= p->due) pthread_cond_signal(&wake);
    const uint32_t made = p->made << 1 | 1;
    pthread_mutex_unlock(&lock);
    return made;
}

bool foil_widget_picture(int n, uint16_t *px, int w, int h)
{
    place_t *p = at(n);
    if (!p) return false;
    pthread_mutex_lock(&lock);
    const bool good = p->px && p->px_w == w && p->px_h == h;
    if (good) memcpy(px, p->px, (size_t) w * (size_t) h * sizeof *px);
    pthread_mutex_unlock(&lock);
    return good;
}

void foil_widget_opens(const char *file)
{
    pthread_mutex_lock(&lock);
    give_up = true;
    for (int i = 0; i < FOIL_WIDGETS; i++) if (!strcmp(places[i].file, file)) places[i].was_opened = true;
    pthread_mutex_unlock(&lock);
}
