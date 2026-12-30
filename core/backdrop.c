#include "backdrop.h"

#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#include "freertos/FreeRTOS.h"
#endif

#include "engine.h"
#include "photo.h"
#include "port.h"

enum { FILES = 60, NAME = 64, PATIENCE = 40 };
#define FILE_MOST (6u << 20)

/* rust/inkpress/src/moving.rs */
size_t foil_moving_room(void);
bool foil_moving_open(void *room, const uint8_t *data, size_t size, uint32_t *w, uint32_t *h);
uint32_t foil_moving_step(void *room, const uint8_t *data, size_t size, uint16_t *sheet, size_t dots);
void foil_moving_cover(uint16_t *out, uint32_t side, const uint16_t *sheet, uint32_t w, uint32_t h);

/* ------------------------------------------------------------------ what there is */

static char (*names)[NAME];
static int count;

static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }

int foil_backdrop_count(bool look)
{
    if (!look && names) return count;
    char dir[220];
    snprintf(dir, sizeof dir, "%s/photos", port_bulk_dir());
    if (!names) names = foil_big_alloc(FILES * NAME);
    count = 0;
    DIR *d = names ? opendir(dir) : NULL;
    for (struct dirent *e; d && count < FILES && (e = readdir(d)) != NULL;) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || e->d_name[0] == '.' || strlen(e->d_name) >= NAME) continue;
        if (!strcasecmp(dot, ".gif") || !strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg")) strcpy(names[count++], e->d_name);
    }
    if (d) closedir(d);
    if (count > 1) qsort(names, (size_t) count, NAME, by_name);
    return count;
}
const char *foil_backdrop_name(int i) { return i >= 0 && i < count ? names[i] : ""; }
int foil_backdrop_find(const char *name)
{
    for (int i = 0; i < count; i++) if (!strcmp(names[i], name)) return i;
    return -1;
}

/* ------------------------------------------------------------------ the thread */

/* The interface shows px[front] while the thread makes the other. `fresh` says whose turn it is. Once told to quit,
 * the thread gives everything back, and this with it. */
typedef struct {
    char name[NAME];
    int side;
    uint16_t *px[2];
    atomic_int front;
    atomic_bool fresh, quit, still, failed;
    bool is_shown;
} show_t;
static show_t *show;

static void rest(show_t *s, int ms)
{
    for (; ms > 0 && !atomic_load(&s->quit); ms -= 10) usleep(10000);
}

/* Memory that another picture is just giving back is waited for. */
static void *room(show_t *s, size_t bytes)
{
    for (int i = 0; i < PATIENCE && !atomic_load(&s->quit); i++) {
        void *p = foil_big_alloc(bytes);
        if (p) return p;
        rest(s, 50);
    }
    return NULL;
}

/* Darker towards the foot, where the time stands. */
static void shade(uint16_t *px, int side)
{
    const int from = side / 2;
    for (int y = from; y < side; y++) {
        const unsigned left = 32 - (unsigned) ((y - from) * 40 / from > 18 ? 18 : (y - from) * 40 / from);
        uint16_t *row = px + y * side;
        for (int x = 0; x < side; x++) {
            const uint32_t c = (row[x] | (uint32_t) row[x] << 16) & 0x07e0f81f, m = (c * left >> 5) & 0x07e0f81f;
            row[x] = (uint16_t) (m | m >> 16);
        }
    }
}

static void hand_over(show_t *s)
{
    atomic_store(&s->fresh, true);
    while (atomic_load(&s->fresh) && !atomic_load(&s->quit)) usleep(10000);
}

static bool move(show_t *s, const uint8_t *data, size_t size)
{
    uint32_t w = 0, h = 0;
    void *gif = room(s, foil_moving_room());
    uint16_t *sheet = NULL;
    bool any = false;
    if (gif && foil_moving_open(gif, data, size, &w, &h) && (sheet = room(s, (size_t) w * h * 2))) {
        memset(sheet, 0, (size_t) w * h * 2);
        int64_t due = port_us();
        int skipped = 0;
        while (!atomic_load(&s->quit)) {
            if (any && atomic_load(&s->still)) {
                rest(s, 60);
                due = port_us();
                continue;
            }
            const uint32_t ms = foil_moving_step(gif, data, size, sheet, (size_t) w * h);
            if (!ms) break;
            const int64_t now = port_us();
            const bool is_late = any && now > due + ms * 1000LL;
            if (is_late && skipped < 3) {
                /* This chip is slower than the picture: some are left out, so that it keeps its pace. */
                skipped++;
                due += ms * 1000LL;
                usleep(1000);
                continue;
            }
            uint16_t *out = s->px[1 - atomic_load(&s->front)];
            foil_moving_cover(out, (uint32_t) s->side, sheet, w, h);
            shade(out, s->side);
            if (now < due) rest(s, (int) ((due - now) / 1000));
            if (is_late) due = now;
            skipped = 0;
            due += ms * 1000LL;
            any = true;
            hand_over(s);
            usleep(1000);
        }
    }
    foil_big_free(sheet);
    foil_big_free(gif);
    return any;
}

static void *work(void *given)
{
    show_t *s = given;
    char path[330];
    snprintf(path, sizeof path, "%s/photos/%s", port_bulk_dir(), s->name);
    const size_t bytes = (size_t) s->side * (size_t) s->side * 2;
    s->px[0] = room(s, bytes);
    s->px[1] = s->px[0] ? room(s, bytes) : NULL;
    size_t size = 0;
    uint8_t *data = s->px[1] ? foil_read_file(path, FILE_MOST, &size) : NULL;
    for (int i = 0; !data && s->px[1] && i < 6 && !atomic_load(&s->quit); i++) rest(s, 200), data = foil_read_file(path, FILE_MOST, &size);
    bool good = false;
    if (data && size > 6 && !memcmp(data, "GIF8", 4)) good = move(s, data, size);
    else if (data && foil_photo_unpack(data, size, s->side, s->side, s->px[1])) {
        foil_big_free(data);
        data = NULL;
        good = true;
        shade(s->px[1], s->side);
        hand_over(s);
    }
    foil_big_free(data);
    if (!good) atomic_store(&s->failed, true);
    while (!atomic_load(&s->quit)) usleep(30000);
    foil_big_free(s->px[0]);
    foil_big_free(s->px[1]);
    free(s);
    return NULL;
}

void foil_backdrop_close(void)
{
    if (show) atomic_store(&show->quit, true);
    show = NULL;
}

void foil_backdrop_open(const char *name, int side, bool still)
{
    if (show && !strcmp(show->name, name) && show->side == side && !atomic_load(&show->failed)) {
        atomic_store(&show->still, still);
        return;
    }
    foil_backdrop_close();
    show_t *s = calloc(1, sizeof *s);
    if (!s) return;
    snprintf(s->name, sizeof s->name, "%s", name);
    s->side = side;
    atomic_store(&s->still, still);
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    /* Behind the interface, on the other core, as posters are unpacked. */
    esp_pthread_cfg_t was, mine = esp_pthread_get_default_config();
    const bool had = esp_pthread_get_cfg(&was) == ESP_OK;
    mine.stack_size = 12 * 1024;
    mine.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    mine.prio = 2;
    mine.pin_to_core = !xPortGetCoreID();
    mine.thread_name = "backdrop";
    esp_pthread_set_cfg(&mine);
    pthread_attr_setstacksize(&attr, 12 * 1024);
#endif
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const bool up = pthread_create(&thread, &attr, work, s) == 0;
#ifdef ESP_PLATFORM
    if (!had) was = esp_pthread_get_default_config();
    esp_pthread_set_cfg(&was);
#endif
    pthread_attr_destroy(&attr);
    if (up) show = s;
    else free(s);
}

const uint16_t *foil_backdrop_new(void)
{
    if (!show || !atomic_load(&show->fresh)) return NULL;
    const int front = 1 - atomic_load(&show->front);
    atomic_store(&show->front, front);
    show->is_shown = true;
    atomic_store(&show->fresh, false);
    return show->px[front];
}
const uint16_t *foil_backdrop_now(void) { return show && show->is_shown ? show->px[atomic_load(&show->front)] : NULL; }
bool foil_backdrop_failed(void) { return !show || atomic_load(&show->failed); }
