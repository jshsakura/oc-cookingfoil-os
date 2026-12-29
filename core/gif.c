#ifdef FOIL_TABLET
#include "gif.h"

#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "engine.h"
#include "port.h"

enum { FILES = 60, NAME = 64, STACK = 6144 };
#define FILE_MOST (12u << 20)

static struct {
    char (*name)[NAME];
    int count;
    char wanted[NAME], coming[NAME]; /* the second is the thread's */
    uint8_t *data, *next;
    size_t size, next_size;
    bool failed;
} gif;
static _Atomic bool busy, ready;

static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }

int foil_gif_count(bool look)
{
    if (!look && gif.name) return gif.count;
    char dir[220];
    snprintf(dir, sizeof dir, "%s/photos", port_data_dir());
    mkdir(dir, 0775);
    if (!gif.name) gif.name = foil_big_alloc(FILES * NAME);
    gif.count = 0;
    DIR *d = gif.name ? opendir(dir) : NULL;
    for (struct dirent *e; d && gif.count < FILES && (e = readdir(d)) != NULL;) {
        const char *dot = strrchr(e->d_name, '.');
        if (dot && e->d_name[0] != '.' && strlen(e->d_name) < NAME && !strcasecmp(dot, ".gif")) strcpy(gif.name[gif.count++], e->d_name);
    }
    if (d) closedir(d);
    if (gif.count > 1) qsort(gif.name, (size_t) gif.count, NAME, by_name);
    return gif.count;
}
const char *foil_gif_name(int i) { return i >= 0 && i < gif.count ? gif.name[i] : ""; }

static void *work(void *unused)
{
    (void) unused;
    char path[330];
    snprintf(path, sizeof path, "%s/photos/%s", port_data_dir(), gif.coming);
    gif.next_size = 0;
    gif.next = foil_read_file(path, FILE_MOST, &gif.next_size);
    atomic_store(&ready, true);
    return NULL;
}

static void go_on(void)
{
    if (atomic_load(&ready)) {
        atomic_store(&ready, false);
        atomic_store(&busy, false);
        if (strcmp(gif.coming, gif.wanted)) foil_big_free(gif.next);
        else gif.data = gif.next, gif.size = gif.next_size, gif.failed = !gif.next;
        gif.next = NULL;
    }
    if (atomic_load(&busy) || !gif.wanted[0] || gif.data || gif.failed) return;
    strcpy(gif.coming, gif.wanted);
    atomic_store(&busy, true);
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attr, work, NULL) != 0) atomic_store(&busy, false), gif.failed = true;
    pthread_attr_destroy(&attr);
}

void foil_gif_want(const char *name)
{
    if (!name) name = "";
    if (strcmp(name, gif.wanted)) {
        foil_big_free(gif.data);
        gif.data = NULL, gif.size = 0, gif.failed = false;
        snprintf(gif.wanted, sizeof gif.wanted, "%s", name);
    }
    go_on();
}
const uint8_t *foil_gif(size_t *size)
{
    go_on();
    *size = gif.size;
    return gif.data;
}
bool foil_gif_failed(void) { return gif.failed; }
bool foil_gif_drop(int i)
{
    char path[330];
    if (i < 0 || i >= gif.count || atomic_load(&busy)) return false;
    snprintf(path, sizeof path, "%s/photos/%s", port_data_dir(), gif.name[i]);
    if (remove(path) != 0) return false;
    foil_gif_count(true);
    return true;
}
#endif
