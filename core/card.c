#include "card.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "port.h"

/* A board without a slot says nothing about cards. */
__attribute__((weak)) port_card_t port_card(void) { return PORT_CARD_NO_SLOT; }
__attribute__((weak)) const char *port_card_dir(void) { return NULL; }
__attribute__((weak)) void port_card_usage(uint64_t *total, uint64_t *free_bytes) { *total = *free_bytes = 0; }
__attribute__((weak)) void port_card_look(void) {}
__attribute__((weak)) unsigned port_card_error(void) { return 0; }

__attribute__((weak)) port_card_t port_home_card(void) { return PORT_CARD_NO_SLOT; }
__attribute__((weak)) void port_home_card_look(void) {}
__attribute__((weak)) void port_home_card_format(void) {}

const char *foil_games_home(bool card) { return card ? port_card_dir() : port_data_dir(); }

bool foil_games_have(const char *file, size_t length)
{
    char path[520];
    struct stat st;
    for (int card = 0; card < 2; card++) {
        const char *home = foil_games_home(card);
        if (home && snprintf(path, sizeof path, "%s/games/%.*s", home, (int) length, file) < (int) sizeof path && stat(path, &st) == 0) return true;
    }
    return false;
}

static void mark(char *out, size_t size) { snprintf(out, size, "%s/config/card.used", port_data_dir()); }

void foil_card_used(void)
{
    char path[260];
    struct stat st;
    mark(path, sizeof path);
    if (stat(path, &st) == 0) return;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fputs("1\n", f);
    fclose(f);
}

bool foil_card_missed(void)
{
    char path[260];
    struct stat st;
    mark(path, sizeof path);
    return !port_card_dir() && stat(path, &st) == 0;
}

/* A fetch cut off by a restart leaves its half behind; it is never resumed. */
void foil_games_halves(bool card)
{
    char dir[200], path[500];
    const char *home = foil_games_home(card);
    if (!home) return;
    snprintf(dir, sizeof dir, "%s/games", home);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || strcasecmp(dot, ".part")) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        remove(path);
    }
    closedir(d);
}
