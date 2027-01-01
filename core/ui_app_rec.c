/*
 * Sound notes: a list of what was said, and one lens that hears and plays. Each is a file
 * under <data>/voice named by the moment it was made.
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "recorder.h"
#include "ui_kit.h"

enum { MOST = 60, NAME = 48 };
enum { R_ADD = 1000, R_LENS, R_DROP, R_DELETE };
typedef enum { LIST, HEAR, ONE } page_t;

static FOIL_FAR struct {
    char name[MOST][NAME];
    int length[MOST]; /* milliseconds */
    int count, open;
    bool read;
    page_t page;
    foil_rec_state_t shown;
    int second;
    lv_obj_t *bars[5], *rim, *time;
} rec;

static void path_of(const char *name, char *out, size_t size) { snprintf(out, size, "%s/voice/%s", port_bulk_dir(), name); }

static int newest_first(const void *a, const void *b) { return strcmp(b, a); }

static void look(void)
{
    char path[200];
    snprintf(path, sizeof path, "%s/voice", port_bulk_dir());
    rec.count = 0;
    DIR *dir = opendir(path);
    for (struct dirent *e; dir && rec.count < MOST && (e = readdir(dir));) {
        const size_t n = strlen(e->d_name);
        if (n < 5 || n >= NAME || e->d_name[0] == '.' || strcmp(e->d_name + n - 4, ".wav") != 0) continue;
        memcpy(rec.name[rec.count++], e->d_name, n + 1);
    }
    if (dir) closedir(dir);
    qsort(rec.name, (size_t) rec.count, NAME, newest_first);
    for (int i = 0; i < rec.count; i++) {
        path_of(rec.name[i], path, sizeof path);
        rec.length[i] = foil_rec_length(path);
    }
    rec.read = true;
}

/* "20261227-011803.wav" is said as a day and a time; a file with another name by that name. */
static void title(const char *name, char *out, size_t size)
{
    int month, day, hour, minute;
    if (strlen(name) == 19 && name[8] == '-' && isdigit((unsigned char) name[0]) && sscanf(name, "%*4d%2d%2d-%2d%2d", &month, &day, &hour, &minute) == 4) {
        snprintf(out, size, "%d/%d  %d:%02d", month, day, hour, minute);
    } else {
        snprintf(out, size, "%.*s", (int) strlen(name) - 4, name);
    }
}

static void clock_words(int ms, char *out, size_t size) { snprintf(out, size, "%d:%02d", ms / 60000, ms / 1000 % 60); }

static void begin(void)
{
    char path[200], name[NAME];
    const struct tm tm = ui_time();
    snprintf(path, sizeof path, "%s/voice", port_bulk_dir());
    mkdir(path, 0777);
    if (tm.tm_year > 124) strftime(name, sizeof name, "%Y%m%d-%H%M%S.wav", &tm);
    else snprintf(name, sizeof name, "%08lx.wav", (unsigned long) (port_us() / 1000000));
    path_of(name, path, sizeof path);
    rec.page = HEAR;
    foil_rec_begin(path);
}

/* Ends what runs. A new note is kept unless thrown away, and the list is where it shows. */
static void end(bool drop)
{
    foil_rec_stop(drop);
    if (rec.page != HEAR) return;
    rec.page = LIST;
    look();
}

static void rec_key(int key)
{
    char path[200];
    if (key == R_ADD) {
        begin();
    } else if (key == R_DROP) {
        end(true);
    } else if (key == R_LENS && rec.page == HEAR) {
        end(false);
    } else if (key == R_LENS) {
        path_of(rec.name[rec.open], path, sizeof path);
        if (foil_rec_state() == FOIL_REC_PLAYING) foil_rec_stop(false);
        else foil_rec_play(path);
    } else if (key == R_DELETE) {
        if (!ui_app_sure()) return;
        foil_rec_stop(false);
        path_of(rec.name[rec.open], path, sizeof path);
        remove(path);
        rec.page = LIST;
        look();
    } else if (key >= 0 && key < rec.count) {
        rec.open = key;
        rec.page = ONE;
    }
    ui_again();
}

/* The lens of the talk, with the time under the bars instead of a word. */
static void lens(const char *foot, bool live)
{
    lv_obj_t *o = ui_lens(foot, ACT(A_TOOL, R_LENS));
    for (int i = 0; i < 5; i++) {
        rec.bars[i] = ui_box(o, 0, 0, 12, 12, live ? BUTTER : ui.T->line, R_PILL);
        lv_obj_align(rec.bars[i], LV_ALIGN_CENTER, P((i - 2) * 22), -P(38));
    }
    rec.time = ui_text(o, "", ui_font(56), ui.T->ink);
    lv_obj_align(rec.time, LV_ALIGN_CENTER, 0, P(34));
    rec.second = -1;
}

static void follow(void)
{
    static const int REACH[5] = {46, 78, 100, 78, 46};
    const int level = foil_rec_level(), ms = foil_rec_ms();
    for (int i = 0; i < 5; i++) {
        const int32_t tall = P(12 + level * REACH[i] * 62 / 10000);
        if (rec.bars[i] && lv_obj_get_style_height(rec.bars[i], 0) != tall) lv_obj_set_height(rec.bars[i], tall);
    }
    const bool still = rec.page == ONE && rec.shown != FOIL_REC_PLAYING;
    const int whole = rec.page == ONE ? rec.length[rec.open] : FOIL_REC_MOST_MS, now = still ? whole : ms;
    if (rec.rim && whole) ui_rim_set(rec.rim, ms * 100 / whole > 100 ? 100 : ms * 100 / whole);
    if (now / 1000 == rec.second) return;
    char words[16];
    clock_words(now, words, sizeof words);
    lv_label_set_text(rec.time, words);
    rec.second = now / 1000;
}

static void rec_screen(void)
{
    char words[64], time[16];
    memset(rec.bars, 0, sizeof rec.bars);
    rec.rim = rec.time = NULL;
    rec.shown = foil_rec_state();
    if (!rec.read) rec.page = LIST, look();
    if (rec.page == LIST) {
        lv_obj_t *l = ui_list("Voice notes");
        for (int i = 0; i < rec.count; i++) {
            title(rec.name[i], words, sizeof words);
            clock_words(rec.length[i], time, sizeof time);
            ui_lead(&foil_icon_play);
            ui_row(l, words, time, ACT(A_TOOL, i));
        }
        if (!rec.count) ui_app_empty(&foil_icon_wave, "No voice notes yet", "Press the microphone\non the right to record");
        if (rec.count < MOST) ui_rim_tab(false, &foil_icon_mic, ACT(A_TOOL, R_ADD));
        ui_app_modes();
        return;
    }
    if (rec.page == HEAR && rec.shown == FOIL_REC_FAILED) {
        ui_head("Voice notes");
        return ui_app_empty(&foil_icon_wave, "The microphone did not start", NULL);
    }
    if (rec.page == HEAR) {
        ui_head("Voice notes");
        lens("Save", rec.shown == FOIL_REC_HEARING);
        ui_line(374, 300, rec.shown == FOIL_REC_HEARING ? "Recording" : "Getting ready", &foil_text_20, ui.T->quiet);
        ui_rim_tab(false, &foil_icon_stop, ACT(A_TOOL, R_DROP));
    } else {
        title(rec.name[rec.open], words, sizeof words);
        ui_head(words);
        lens(rec.shown == FOIL_REC_PLAYING ? "Stop" : "Listen", rec.shown == FOIL_REC_PLAYING);
        ui_app_trash(R_DELETE);
    }
    if (rec.shown == FOIL_REC_HEARING || rec.shown == FOIL_REC_PLAYING) rec.rim = ui_rim(0);
    follow();
}

static void rec_tick(bool showing)
{
    const foil_rec_state_t state = foil_rec_state();
    if (!showing) {
        /* Nobody is listened to behind their back. */
        if (state != FOIL_REC_IDLE) end(false);
        else if (rec.page == LIST) rec.read = false; /* files may come and go over the cable */
        return;
    }
    if (rec.page == LIST) return;
    if (state == FOIL_REC_DONE) end(false);
    if (state == FOIL_REC_DONE || state != rec.shown) return ui_again();
    if (state != FOIL_REC_HEARING && state != FOIL_REC_PLAYING && state != FOIL_REC_STARTING) return;
    lv_display_trigger_activity(NULL);
    follow();
}

static bool rec_back(void)
{
    if (rec.page == LIST) return false;
    end(false);
    rec.page = LIST;
    ui_again();
    return true;
}

const ui_app_t ui_app_rec = {&foil_icon_wave, "Voice notes", rec_screen, rec_key, rec_tick, NULL, rec_back, NULL};
