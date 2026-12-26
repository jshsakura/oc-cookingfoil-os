#include "chats.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"
#include "hangul.h"
#include "port.h"

enum { TURN_MOST = 2048 };

static FOIL_FAR struct {
    int id[FOIL_CHATS + 1];
    char title[FOIL_CHATS + 1][FOIL_CHAT_TITLE];
    int count;
    bool read;
} chats;

static const char *path_of(int id)
{
    static char path[200];
    snprintf(path, sizeof path, "%s/chats/%08d.txt", port_data_dir(), id);
    return path;
}

static int newest_first(const void *a, const void *b) { return *(const int *) b - *(const int *) a; }

static void set_title(char *title, const char *from)
{
    snprintf(title, FOIL_CHAT_TITLE, "%s", from);
    title[strcspn(title, "\r\n")] = 0;
    foil_whole_letters(title);
}

static void look(void)
{
    char folder[160], line[FOIL_CHAT_TITLE + 2];
    if (chats.read) return;
    chats.read = true;
    chats.count = 0;
    snprintf(folder, sizeof folder, "%s/chats", port_data_dir());
    DIR *dir = opendir(folder);
    for (struct dirent *e; dir && (e = readdir(dir));) {
        char *end;
        const long id = strtol(e->d_name, &end, 10);
        if (end != e->d_name + 8 || strcmp(end, ".txt") != 0 || id < 1) continue;
        /* With too many, the oldest makes room in the list; its file stays. */
        if (chats.count == FOIL_CHATS) {
            int oldest = 0;
            for (int i = 1; i < chats.count; i++) oldest = chats.id[i] < chats.id[oldest] ? i : oldest;
            if (id > chats.id[oldest]) chats.id[oldest] = (int) id;
        } else {
            chats.id[chats.count++] = (int) id;
        }
    }
    if (dir) closedir(dir);
    qsort(chats.id, (size_t) chats.count, sizeof chats.id[0], newest_first);
    for (int i = 0; i < chats.count; i++) {
        FILE *f = fopen(path_of(chats.id[i]), "r");
        set_title(chats.title[i], f && fgets(line, sizeof line, f) && strlen(line) > 2 ? line + 2 : "");
        if (f) fclose(f);
    }
}

static int place_of(int id)
{
    look();
    for (int i = 0; i < chats.count; i++) {
        if (chats.id[i] == id) return i;
    }
    return -1;
}

int foil_chats_count(void) { return look(), chats.count; }
int foil_chats_id(int i) { return chats.id[i]; }
const char *foil_chats_title(int i) { return chats.title[i]; }
void foil_chats_forget(void) { chats.read = false; }

static bool put(int id, char mark, const char *text)
{
    FILE *f = fopen(path_of(id), "a");
    if (!f) return false;
    fputc(mark, f), fputc(' ', f);
    for (; *text; text++) {
        if (*text == '\r') continue;
        fputc(*text, f);
        if (*text == '\n') fputs("  ", f);
    }
    fputc('\n', f);
    const bool good = !ferror(f);
    return fclose(f) == 0 && good;
}

static void take_out(int place)
{
    const size_t after = (size_t) (--chats.count - place);
    memmove(chats.id + place, chats.id + place + 1, after * sizeof chats.id[0]);
    memmove(chats.title + place, chats.title + place + 1, after * sizeof chats.title[0]);
}

int foil_chats_ask(int id, const char *question)
{
    char title[FOIL_CHAT_TITLE], was[200];
    const int place = place_of(id), next = chats.count ? chats.id[0] + 1 : 1;
    if (place >= 0) {
        memcpy(title, chats.title[place], sizeof title);
        if (place > 0) {
            snprintf(was, sizeof was, "%s", path_of(id));
            if (rename(was, path_of(next)) != 0) return 0;
        }
    } else {
        snprintf(was, sizeof was, "%s/chats", port_data_dir());
        mkdir(was, 0777);
        set_title(title, question);
    }
    const int now = place == 0 ? id : next;
    const bool good = put(now, '>', question);
    if (place < 0 && !good) return remove(path_of(now)), 0;
    if (place >= 0) take_out(place);
    memmove(chats.id + 1, chats.id, (size_t) chats.count * sizeof chats.id[0]);
    memmove(chats.title + 1, chats.title, (size_t) chats.count++ * sizeof chats.title[0]);
    chats.id[0] = now;
    memcpy(chats.title[0], title, sizeof title);
    if (chats.count > FOIL_CHATS) foil_chats_drop(chats.id[chats.count - 1]);
    return now;
}

bool foil_chats_answer(int id, const char *answer) { return place_of(id) >= 0 && put(id, '<', answer); }

void foil_chats_drop(int id)
{
    const int place = place_of(id);
    if (place < 0) return;
    remove(path_of(id));
    take_out(place);
}

bool foil_chats_read(int id, void (*turn)(bool mine, const char *text))
{
    FILE *f = fopen(path_of(id), "r");
    char *text = f ? malloc(TURN_MOST) : NULL, line[256];
    char mark = 0;
    size_t n = 0;
    bool start = true;
    if (f && !text) fclose(f);
    if (!text) return false;
    text[0] = 0;
    while (fgets(line, sizeof line, f)) {
        const char *from = line;
        const bool turns = start && (line[0] == '>' || line[0] == '<') && line[1] == ' ';
        if (turns) {
            if (n && text[n - 1] == '\n') text[--n] = 0;
            if (mark && n) turn(mark == '>', text);
            mark = line[0], n = 0, text[0] = 0;
        }
        if (turns || (start && line[0] == ' ' && line[1] == ' ')) from += 2;
        start = strchr(line, '\n') != NULL;
        n += (size_t) snprintf(text + n, TURN_MOST - n, "%s", from);
        if (n >= TURN_MOST) foil_whole_letters(text), n = strlen(text);
    }
    if (n && text[n - 1] == '\n') text[--n] = 0;
    if (mark && n) turn(mark == '>', text);
    free(text);
    fclose(f);
    return true;
}
