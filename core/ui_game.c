/*
 * The page of one game. A game of the library and one of the store have the same page: the
 * poster beside what is known at a glance, the one or two things to do with it, and under
 * them who made it, when, and what it is about. All of it is there without a network once
 * the game is on the device.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "art.h"
#include "hub_about.h"
#include "hub_art.h"
#include "music.h"
#include "ui_kit.h"

static int item_at, seen, art_seen;
static foil_about_t about;

lv_obj_t *ui_band(lv_obj_t *list, int tall)
{
    lv_obj_t *band = ui_box(list, 0, 0, 342, tall, ui.T->paper, 0);
    if (ui_wide()) lv_obj_set_style_margin_left(band, (ui_list_width() - P(342)) / 2, 0); /* the rows are as wide as the page */
    return band;
}

void ui_quiet_button(lv_obj_t *in, int x, int w, const lv_image_dsc_t *image, const char *words, uint32_t ink, void *action)
{
    lv_obj_t *b = ui_box(in, x, 0, w, 60, ui.T->card, KEY_ROUND);
    ui_press(b, ui.T->line, action);
    lv_obj_t *g = ui_group(b, 8);
    lv_obj_add_flag(g, LV_OBJ_FLAG_EVENT_BUBBLE);
    if (image) ui_icon(g, image, ink);
    if (words) ui_text(g, words, &foil_bold_25, ink);
    lv_obj_center(g);
}

static void fact(lv_obj_t *card, int row, const char *name, const char *value)
{
    lv_obj_set_pos(ui_text(card, name, &foil_text_20, ui.T->quiet), P(18), P(14 + row * 34));
    lv_obj_t *v;
    UI_AS_IS(v = ui_text(card, value, &foil_text_20, ui.T->ink)); /* the hub's words, or ours already said */
    lv_obj_set_style_max_width(v, P(214), 0);
    lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_height(v, lv_font_get_line_height(&foil_text_20));
    lv_obj_align(v, LV_ALIGN_TOP_RIGHT, -P(18), P(14 + row * 34));
}

/* Poster on the left, what is told by a glance on the right. */
static void top(lv_obj_t *list, const foil_game_t *g, bool saved)
{
    lv_obj_t *in = ui_band(list, 144);
    lv_obj_t *poster = ui_tile(in, g, 4, 4, 136, 64);
    lv_obj_remove_flag(poster, LV_OBJ_FLAG_CLICKABLE);
    ui_tile_art(poster, g->file);
    lv_obj_t *side = lv_obj_create(in);
    lv_obj_remove_style_all(side);
    lv_obj_remove_flag(side, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(side, P(156), P(4));
    lv_obj_set_size(side, P(186), P(136));
    lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(side, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(side, P(8), 0);
    char words[32];
    ui_chip(side, ui_system_words(g), ui.T->card, ui.T->ink);
    if (about.rating) {
        lv_obj_t *stars = ui_group(side, 6);
        ui_icon(stars, &foil_icon_star, GOLD);
        snprintf(words, sizeof words, "%d.%d", about.rating / 10, about.rating % 10);
        ui_text(stars, words, &foil_bold_25, ui.T->ink);
    }
    lv_obj_t *row = ui_group(side, 8);
    ui_size_words(g->size, words, sizeof words);
    ui_text(row, words, &foil_text_20, ui.T->quiet);
    if (saved) ui_text(row, "Saves", &foil_text_20, ui.T->good);
}

/* Who, when and what kind, then the words. */
static void below(lv_obj_t *list, bool waiting)
{
    char released[32], players[16];
    const char *rows[6][2];
    int n = 0;
    if (about.genres[0]) rows[n][0] = "Genre", rows[n++][1] = about.genres;
    if (about.developer[0]) rows[n][0] = "Made by", rows[n++][1] = about.developer;
    if (about.released) {
        const int y = about.released / 10000, m = about.released / 100 % 100, d = about.released % 100;
        if (m && d) snprintf(released, sizeof released, "%d.%d.%d", y, m, d);
        else snprintf(released, sizeof released, "%d", y);
        rows[n][0] = "Released", rows[n++][1] = released;
    }
    if (about.players) {
        snprintf(players, sizeof players, ui_word("%dP"), about.players);
        rows[n][0] = "Players", rows[n++][1] = players;
    }
    if (about.version[0]) rows[n][0] = "Version", rows[n++][1] = about.version;
    if (about.chip[0]) rows[n][0] = "Chip", rows[n++][1] = about.chip;
    if (n) {
        lv_obj_t *card = ui_box(list, 0, 0, 342, 24 + n * 34, ui.T->card, R_LARGE);
        for (int i = 0; i < n; i++) fact(card, i, rows[i][0], rows[i][1]);
    }
    const char *words = about.text[0] ? about.text : ui_word(waiting ? "Getting the game's details" : n ? "" : "No details saved yet");
    if (!words[0]) return;
    lv_obj_t *text;
    UI_AS_IS(text = ui_text(list, words, &foil_text_20, about.text[0] ? ui.T->ink : ui.T->quiet));
    lv_obj_set_width(text, P(342));
    lv_obj_set_style_pad_hor(text, P(10), 0);
    lv_obj_set_style_pad_top(text, P(6), 0);
    lv_obj_set_style_text_line_space(text, P(6), 0);
}

/* An app the hub has newer by now, over what can be done with the one that is here. The saves stay. */
static void newer(lv_obj_t *list, void *action)
{
    ui_lead(&foil_icon_again);
    ui_button_in(ui_band(list, 60 + CAP_LIFT), 0, 0, 342, 60, "Update", action);
    const int first = foil_store_next_newer(0);
    if (action != ACT(A_GET, item_at) || first < 0 || foil_store_next_newer(first + 1) < 0) return;
    ui_quiet_button(ui_band(list, 60), 0, 342, NULL, "Update all apps", ui.T->ink, ACT(A_UPGRADE, UI_ALL_APPS));
}

/* What can be done with a game that is here. Deleting asks first, and says what happens to the saves. */
static void owned(lv_obj_t *list, int index, bool armed, bool saved)
{
    if (armed) {
        lv_obj_t *ask = ui_text(list, saved ? "You can keep the save" : "This deletes the game from the device", &foil_text_20, ui.T->ink);
        lv_obj_set_width(ask, P(342));
        lv_obj_set_style_text_align(ask, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *in = ui_band(list, 60);
        ui_quiet_button(in, 0, 167, NULL, saved ? "Game only" : "Delete", ALERT, ACT(A_ERASE, index * 2));
        if (saved) ui_quiet_button(in, 175, 167, NULL, "Save too", ALERT, ACT(A_ERASE, index * 2 + 1));
        else ui_quiet_button(in, 175, 167, NULL, "Cancel", ui.T->ink, ACT(A_DELETE, index));
        return;
    }
    lv_obj_t *in = ui_band(list, 60 + CAP_LIFT);
    ui_lead(&foil_icon_play);
    ui_button_in(in, 0, 0, 268, 60, saved ? "Continue" : "Play", ACT(A_PLAY, index));
    ui_quiet_button(in, 282, 60, &foil_icon_trash, NULL, ALERT, ACT(A_DELETE, index));
}

bool ui_game_stale(void)
{
    const screen_t s = ui_now();
    if (ui_wide()) return (s == S_DETAIL || s == S_ITEM) && ui_tab_game_stale();
    return (s == S_DETAIL || s == S_ITEM) && (foil_about_seen() != seen || (s == S_ITEM && foil_art_arrivals() != art_seen));
}

void ui_detail_screen(int index, int armed)
{
    if (ui_wide()) return ui_tab_game(index, -1, armed);
    if (index < 0 || index >= foil_game_count) return ui_go(S_HOME);
    const foil_game_t *g = &foil_games[index];
    const bool saved = foil_game_has_save(g);
    seen = foil_about_seen();
    foil_about_open(g->file, "", g->name);
    const bool waiting = foil_about_read(&about);
    lv_obj_t *l;
    UI_AS_IS(l = ui_list(g->name));
    top(l, g, saved);
    if (armed != index && foil_store_app_newer(g->file)) newer(l, ACT(A_UPGRADE, index));
    owned(l, index, armed == index, saved);
    below(l, waiting);
}

void ui_item_pick(int index) { item_at = index; }

/* The same for a song that is here. It is told from a game by its kind, so it is asked for by its place in the store. */
static void owned_song(lv_obj_t *list, bool armed)
{
    lv_obj_t *in;
    if (armed) {
        lv_obj_t *ask = ui_text(list, "This deletes the song from the device", &foil_text_20, ui.T->ink);
        lv_obj_set_width(ask, P(342));
        lv_obj_set_style_text_align(ask, LV_TEXT_ALIGN_CENTER, 0);
        in = ui_band(list, 60);
        ui_quiet_button(in, 0, 167, NULL, "Delete", ALERT, ACT(A_SONG, 0));
        ui_quiet_button(in, 175, 167, NULL, "Cancel", ui.T->ink, ACT(A_DELETE, item_at));
        return;
    }
    in = ui_band(list, 60 + CAP_LIFT);
    ui_lead(&foil_icon_play);
    ui_button_in(in, 0, 0, 268, 60, "Listen", ACT(A_SONG, 1));
    ui_quiet_button(in, 282, 60, &foil_icon_trash, NULL, ALERT, ACT(A_DELETE, item_at));
}

void ui_item_song(int what)
{
    if (what == 2) return ui_app_show(&ui_app_music);
    const foil_store_item_t *item = foil_store_item(item_at);
    char path[340];
    if (!item || item->kind != FOIL_KIND_SONG) return;
    if (what) return ui_wide() ? ui_tab_song(item->file) : ui_disc_open(item->file);
    foil_music_drop(); /* it may be the one that plays */
    if (foil_song_path(item->file, path, sizeof path) && remove(path) != 0) ui_fail("Could not delete it");
    foil_music_refresh();
    ui_again();
}

void ui_item_screen(int armed)
{
    if (ui_wide()) return ui_tab_game(-1, item_at, armed);
    art_seen = foil_art_arrivals();
    seen = foil_about_seen();
    const foil_store_item_t *item = foil_store_state() == FOIL_STORE_READY && item_at >= 0 ? foil_store_item(item_at) : NULL;
    if (!item) return ui_go(S_STORE);
    foil_game_t g = {.size = item->size};
    snprintf(g.name, sizeof g.name, "%s", item->name);
    snprintf(g.file, sizeof g.file, "%s", item->file);
    snprintf(g.system, sizeof g.system, "%s", item->system);
    foil_about_open(item->file, item->id, item->name);
    const bool waiting = foil_about_read(&about);
    /* The list already knew this much. */
    if (!about.rating) about.rating = item->rating;
    if (!about.players) about.players = item->players;
    if (!about.released) about.released = item->year * 10000;
    int mine = -1;
    for (int i = 0; i < foil_game_count; i++) {
        if (!strcasecmp(foil_games[i].file, g.file)) mine = i;
    }
    const bool saved = mine >= 0 && foil_game_has_save(&foil_games[mine]);
    if (!foil_art_has(g.file)) foil_art_want(g.file, item->id);
    lv_obj_t *l;
    UI_AS_IS(l = ui_list(g.name));
    top(l, &g, saved);
    const int getting = foil_store_getting();
    /* Said once, on the page that watched it arrive. */
    static char arriving[112];
    ui_net_rim();
    if (getting == item_at) {
        snprintf(arriving, sizeof arriving, "%s", g.file);
    } else if ((mine >= 0 || item->have) && !strcasecmp(arriving, g.file)) {
        lv_obj_t *done = ui_text(l, "Download complete", &foil_text_20, ui.T->good);
        lv_obj_set_width(done, P(342));
        lv_obj_set_style_text_align(done, LV_TEXT_ALIGN_CENTER, 0);
    } else {
        arriving[0] = 0;
    }
    if (item->kind == FOIL_KIND_FIRMWARE) {
        lv_obj_t *how = ui_text(l, "This is firmware, put on\nthe device from a computer", &foil_text_20, ui.T->ink);
        lv_obj_set_width(how, P(342));
        lv_obj_set_style_text_align(how, LV_TEXT_ALIGN_CENTER, 0);
    } else if (item->kind == FOIL_KIND_SONG && item->have) {
        owned_song(l, armed == item_at);
    } else if (mine >= 0 && getting != item_at) {
        if (item->newer && armed != mine) newer(l, ACT(A_GET, item_at));
        owned(l, mine, armed == mine, saved);
    } else {
        lv_obj_t *in = ui_band(l, 60 + CAP_LIFT);
        if (getting == item_at) {
            ui_lead(&foil_icon_stop);
            ui_button_in(in, 0, 0, 342, 60, "Cancel", ACT(A_CANCEL, 0));
        } else {
            ui_lead(&foil_icon_down);
            ui_button_in(in, 0, 0, 342, 60, "Get", ACT(A_GET, item_at));
        }
    }
    below(l, waiting);
}
