/*
 * Notes and things to do, both typed on the keyboard and kept on the device. A note is a
 * text file of its own under <data>/notes, so a computer reads and adds them as they are;
 * the things to do are one file, a line each, its first letter telling whether it is done.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "hangul.h"
#include "ui_kit.h"

enum { NOTES = 60, NAME = 48, LONG = 1200 };
enum { N_ADD = 1000, N_EDIT, N_DELETE, N_REMIND };

static FOIL_FAR struct {
    char name[NOTES][NAME];
    char title[NOTES][64]; /* the first line, for the list */
    int count, open;       /* which one is on the glass, or -1 for the list */
    bool read;
    char text[LONG];
} notes;

static void folder(char *out, size_t size) { snprintf(out, size, "%s/notes", port_data_dir()); }

static void note_path(const char *name, char *out, size_t size) { snprintf(out, size, "%s/notes/%s", port_data_dir(), name); }

static void load(const char *path, char *out, size_t size)
{
    out[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    out[fread(out, 1, size - 1, f)] = 0;
    fclose(f);
    foil_whole_letters(out);
}

static int newest_first(const void *a, const void *b) { return strcmp(b, a); }

static void look(void)
{
    char path[200];
    folder(path, sizeof path);
    notes.count = 0;
    DIR *dir = opendir(path);
    for (struct dirent *e; dir && notes.count < NOTES && (e = readdir(dir));) {
        const size_t n = strlen(e->d_name);
        if (n < 5 || n >= NAME || e->d_name[0] == '.' || strcmp(e->d_name + n - 4, ".txt") != 0) continue;
        memcpy(notes.name[notes.count++], e->d_name, n + 1);
    }
    if (dir) closedir(dir);
    qsort(notes.name, (size_t) notes.count, NAME, newest_first);
    for (int i = 0; i < notes.count; i++) {
        note_path(notes.name[i], path, sizeof path);
        load(path, notes.title[i], sizeof notes.title[i]);
        notes.title[i][strcspn(notes.title[i], "\r\n")] = 0;
    }
    notes.read = true;
}

/* A name that sorts by age: one more than the newest there is. */
static void next_name(char *out)
{
    int most = 0;
    for (int i = 0; i < notes.count; i++) {
        const int n = atoi(notes.name[i]);
        if (n > most && n < 99999) most = n;
    }
    snprintf(out, NAME, "%05d.txt", most + 1);
}

static bool blank(const char *text) { return text[strspn(text, " \r\n")] == 0; }

static void written(const char *text)
{
    char path[200], name[NAME];
    if (!blank(text) && (notes.open >= 0 || notes.count < NOTES)) {
        folder(path, sizeof path);
        mkdir(path, 0777);
        if (notes.open >= 0) snprintf(name, sizeof name, "%s", notes.name[notes.open]);
        else next_name(name);
        note_path(name, path, sizeof path);
        if (!foil_write_file(path, text, strlen(text))) return ui_fail("Could not save. Please check the storage");
        look();
        if (notes.open >= 0) snprintf(notes.text, sizeof notes.text, "%s", text);
    }
    ui_back();
}

static void note_key(int key)
{
    char path[200];
    if (key == N_ADD) {
        ui_keys_begin_long("New note", "", written);
        return ui_go(S_KEYS);
    }
    if (key == N_EDIT) {
        ui_keys_begin_long("Notes", notes.text, written);
        return ui_go(S_KEYS);
    }
    if (key == N_REMIND) return ui_remind_ask('n', notes.text);
    if (key == N_DELETE) {
        if (!ui_app_sure()) return;
        ui_remind_drop('n', notes.text);
        note_path(notes.name[notes.open], path, sizeof path);
        remove(path);
        notes.open = -1;
        look();
    } else if (key >= 0 && key < notes.count) {
        notes.open = key;
        note_path(notes.name[key], path, sizeof path);
        load(path, notes.text, sizeof notes.text);
    }
    ui_again();
}

static void one_note(void)
{
    lv_obj_t *l = ui_list("Notes");
    lv_obj_t *card = ui_box(l, 0, 0, 342, 100, ui.T->card, R_LARGE);
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    if (ui_wide()) lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_style_min_height(card, P(150), 0);
    lv_obj_set_style_pad_all(card, P(20), 0);
    lv_obj_t *words = ui_text(card, "", &foil_bold_25, ui.T->ink);
    lv_label_set_text(words, notes.text); /* a person's own words are never translated */
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(words, ui_wide() ? lv_pct(100) : P(302));
    lv_obj_set_style_text_line_space(words, P(6), 0);
    /* What the keyboard cannot hold in full it must not cut short. */
    if (strlen(notes.text) < 396) {
        ui_press(card, ui.T->line, ACT(A_TOOL, N_EDIT));
        ui_lead(&foil_icon_keys);
        ui_row(l, "Edit", "", ACT(A_TOOL, N_EDIT));
    }
    ui_lead(&foil_icon_clock);
    ui_row(l, "Reminder", ui_remind_when('n', notes.text), ACT(A_TOOL, N_REMIND));
    ui_app_trash(N_DELETE);
}

static void note_screen(void)
{
    if (!notes.read) notes.open = -1, look();
    if (notes.open >= 0) return one_note();
    lv_obj_t *l = ui_list("Notes");
    for (int i = 0; i < notes.count; i++) {
        if (ui_wide()) ui_lead(&foil_icon_note);
        UI_AS_IS(ui_row(l, notes.title[i][0] ? notes.title[i] : ui_word("Empty note"), "", ACT(A_TOOL, i)));
    }
    if (!notes.count) ui_app_empty(&foil_icon_note, "No notes yet", "Press the plus on the right\nto write a note");
    if (notes.count < NOTES) ui_rim_tab(false, &foil_icon_plus, ACT(A_TOOL, N_ADD));
    ui_app_modes();
}

/* Files may come and go over the cable while nobody looks. */
static void note_tick(bool showing)
{
    if (!showing && ui_now() != S_KEYS && notes.read && notes.open < 0) notes.read = false;
}

static bool note_back(void)
{
    if (notes.open < 0) return false;
    notes.open = -1;
    ui_again();
    return true;
}

const ui_app_t ui_app_note = {&foil_icon_note, "Notes", note_screen, note_key, note_tick, NULL, note_back, NULL};

/* ------------------------------------------------------------------ things to do */

enum { TODOS = 40, T_ADD = 1000, T_SWEEP, T_REMIND };

static FOIL_FAR struct {
    struct {
        bool done;
        char text[72];
    } item[TODOS];
    int count;
    bool read;
} todo;

static void todo_path(char *out, size_t size) { snprintf(out, size, "%s/config/todo.txt", port_home_dir()); }

static void todo_load(void)
{
    char path[200], line[96];
    todo.read = true;
    todo.count = 0;
    todo_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    while (f && todo.count < TODOS && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strlen(line) < 3) continue;
        todo.item[todo.count].done = line[0] == 'x';
        snprintf(todo.item[todo.count].text, sizeof todo.item[0].text, "%.71s", line + 2);
        foil_whole_letters(todo.item[todo.count++].text);
    }
    if (f) fclose(f);
}

static void todo_save(void)
{
    char path[200];
    const size_t most = TODOS * (sizeof todo.item[0].text + 3);
    char *all = malloc(most);
    size_t n = 0;
    if (!all) return;
    for (int i = 0; i < todo.count; i++) n += (size_t) snprintf(all + n, most - n, "%c %s\n", todo.item[i].done ? 'x' : '-', todo.item[i].text);
    todo_path(path, sizeof path);
    const bool good = foil_write_file(path, all, n);
    free(all);
    if (!good) ui_fail("Could not save. Please check the storage");
}

static void todo_written(const char *text)
{
    ui_back();
    if (blank(text) || todo.count >= TODOS) return;
    /* What was just thought of comes first. */
    memmove(todo.item + 1, todo.item, sizeof todo.item[0] * (size_t) todo.count++);
    todo.item[0].done = false;
    snprintf(todo.item[0].text, sizeof todo.item[0].text, "%s", text);
    todo_save();
}

static void todo_key(int key)
{
    if (key == T_ADD) {
        ui_keys_begin("New to-do", "", todo_written);
        return ui_go(S_KEYS);
    }
    if (key >= T_REMIND) return ui_remind_ask('t', todo.item[key - T_REMIND].text);
    if (key == T_SWEEP) {
        if (!ui_app_sure()) return;
        int kept = 0;
        for (int i = 0; i < todo.count; i++) {
            if (!todo.item[i].done) todo.item[kept++] = todo.item[i];
        }
        todo.count = kept;
    } else if (key >= 0 && key < todo.count) {
        todo.item[key].done = !todo.item[key].done;
        if (todo.item[key].done) ui_remind_drop('t', todo.item[key].text);
    }
    ui_again();
    todo_save();
}

static void todo_screen(void)
{
    if (!todo.read) todo_load();
    int done = 0;
    lv_obj_t *l = ui_list("To-do");
    for (int i = 0; i < todo.count; i++) {
        done += todo.item[i].done;
        ui_lead(todo.item[i].done ? &foil_icon_check : &foil_icon_open);
        const char *when = todo.item[i].done ? "" : ui_remind_when('t', todo.item[i].text);
        lv_obj_t *row;
        UI_AS_IS(row = ui_row(l, todo.item[i].text, when[0] ? when : todo.item[i].done || ui_wide() ? "" : "      ", ACT(A_TOOL, i)));
        lv_obj_t *front = lv_obj_get_child(row, 0);
        if (!todo.item[i].done) {
            /* The end of the row sets a reminder; the rest of it ticks the thing off. */
            lv_obj_t *key = ui_box(row, 0, 0, 74, 62, ui.T->card, R_LARGE);
            lv_obj_add_flag(key, LV_OBJ_FLAG_IGNORE_LAYOUT);
            lv_obj_set_style_bg_opa(key, LV_OPA_TRANSP, 0);
            if (ui_wide()) lv_obj_align(key, LV_ALIGN_TOP_RIGHT, 16, -16); /* a card, with the words at its foot */
            else lv_obj_align(key, LV_ALIGN_RIGHT_MID, 0, 0);
            ui_press(key, ui.T->line, ACT(A_TOOL, T_REMIND + i));
            if (!when[0] || ui_wide()) lv_obj_center(ui_icon(key, &foil_icon_clock, when[0] ? BUTTER : ui.T->quiet));
        }
        if (!todo.item[i].done) continue;
        lv_obj_t *badge = lv_obj_get_child(front, 0);
        lv_obj_set_style_bg_color(badge, C(BUTTER), 0);
        lv_obj_set_style_image_recolor(lv_obj_get_child(badge, 0), C(INK), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(front, 1), C(ui.T->quiet), 0);
    }
    if (!todo.count) ui_app_empty(&foil_icon_todo, "Nothing to do yet", "Press the plus on the right\nto add something to do");
    /* Once everything is done there is only one thing left to do. */
    if (todo.count && done == todo.count) ui_app_trash(T_SWEEP);
    else ui_rim_tab(false, &foil_icon_plus, ACT(A_TOOL, T_ADD));
    ui_app_modes();
}

#ifdef FOIL_TABLET
const char *ui_note_latest(void)
{
    static FOIL_FAR char text[LONG];
    char path[200];
    if (!notes.read) notes.open = -1, look();
    if (!notes.count) return "";
    note_path(notes.name[0], path, sizeof path);
    load(path, text, sizeof text);
    return text;
}

int ui_todo_count(int *done)
{
    if (!todo.read) todo_load();
    *done = 0;
    for (int i = 0; i < todo.count; i++) *done += todo.item[i].done;
    return todo.count;
}

const char *ui_todo_item(int index, bool *done)
{
    if (index < 0 || index >= todo.count) return NULL;
    *done = todo.item[index].done;
    return todo.item[index].text;
}

void ui_todo_tick(int index)
{
    if (index < 0 || index >= todo.count) return;
    todo.item[index].done = !todo.item[index].done;
    todo_save();
}
#endif

const ui_app_t ui_app_todo = {&foil_icon_todo, "To-do", todo_screen, todo_key, NULL, NULL, NULL, NULL};
