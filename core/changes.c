/*
 * One small file in config: a version, its lines, and a byte that never stands in words between it and the next.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "changes.h"
#include "engine.h"
#include "hub_json.h"
#include "port.h"

enum { MOST = 9000, TEXT = 700, END = 0x1e };

static void path_of(char *out, size_t size) { snprintf(out, size, "%s/config/changes.txt", port_data_dir()); }

void foil_changes_take(const char *list)
{
    char *all = foil_json_first(list) ? foil_big_alloc(MOST) : NULL;
    if (!all) return;
    size_t n = 0;
    int count = 0;
    for (const char *c = foil_json_first(list); c && count < FOIL_CHANGES; c = foil_json_next(c)) {
        char version[24], text[TEXT];
        foil_json_string(foil_json_member(c, "version"), version, sizeof version);
        foil_json_string(foil_json_member(c, "text"), text, sizeof text);
        if (!version[0] || !text[0] || strchr(version, '\n') || strchr(text, END)) continue;
        const int wrote = snprintf(all + n, MOST - n, "%s\n%s%c", version, text, END);
        if (wrote < 0 || (size_t) wrote >= MOST - n) break;
        n += (size_t) wrote;
        count++;
    }
    char path[200];
    path_of(path, sizeof path);
    size_t had = 0;
    uint8_t *old = foil_read_file(path, MOST, &had);
    if (n && !(old && had == n && !memcmp(old, all, n))) foil_write_file(path, all, n);
    foil_big_free(old);
    foil_big_free(all);
}

char *foil_changes_read(foil_change_t *out, int *count)
{
    *count = 0;
    char path[200];
    path_of(path, sizeof path);
    size_t size = 0;
    uint8_t *file = foil_read_file(path, MOST, &size);
    char *all = file ? foil_big_alloc(size + 1) : NULL;
    if (all) memcpy(all, file, size), all[size] = 0;
    foil_big_free(file);
    for (char *p = all; p && *p && *count < FOIL_CHANGES;) {
        char *end = strchr(p, END), *line = strchr(p, '\n');
        if (!end || !line || line > end) break;
        *end = *line = 0;
        snprintf(out[*count].version, sizeof out->version, "%s", p);
        out[(*count)++].text = line + 1;
        p = end + 1;
    }
    if (*count) return all;
    foil_big_free(all);
    return NULL;
}
