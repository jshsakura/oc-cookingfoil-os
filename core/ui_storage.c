/* What fills the device: a ring cut into kinds, what each colour is, and the ways to make room. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "carry.h"
#include "clean.h"
#include "core_file.h"
#include "hub.h"
#include "ui_kit.h"

enum { KINDS = 6, RING = 220, THICK = 32 };

void ui_storage_now(uint64_t *all, uint64_t *left)
{
    port_storage_usage(all, left);
    if (ui_frozen()) *all = 22u << 20, *left = 15u << 20;
}

bool ui_card_now(uint64_t *all, uint64_t *left)
{
    *all = *left = 0;
    if (port_card() != PORT_CARD_IN) return false;
    port_card_usage(all, left);
    if (ui_frozen()) *all = 59ull << 30, *left = 58ull << 30;
    return *all > 0;
}

/* What is left on the card, "" without one. */
void ui_card_words(char *out, int size)
{
    uint64_t all = 0, left = 0;
    char room[24];
    out[0] = 0;
    if (port_card() != PORT_CARD_IN) return;
    port_card_usage(&all, &left);
    if (ui_frozen()) left = 58ull << 30;
    ui_size_words(left, room, sizeof room);
    snprintf(out, (size_t) size, ui_word("%s free"), room);
}

static void piece(lv_obj_t *parent, int from, int to, uint32_t color)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, P(RING), P(RING));
    lv_obj_align(a, LV_ALIGN_TOP_MID, 0, P(4));
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, (lv_value_precise_t) from, (lv_value_precise_t) to);
    lv_obj_set_style_arc_width(a, P(THICK), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C(color), LV_PART_MAIN);
}

static int by_size(const void *a, const void *b)
{
    const uint32_t x = foil_games[*(const int *) a].size, y = foil_games[*(const int *) b].size;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* ------------------------------------------------------------------ ways to make room */

enum { PICKED = FOIL_CLEAN_KINDS, GAMES, EVERYTHING, WHATS, FORMAT = WHATS };
static const struct {
    const char *name, *lost;
} WHAT[WHATS + 1] = {
    [FOIL_CLEAN_TEMP] = {"Temporary", "Unfinished downloads and lists.\nGames and saves stay."},
    [FOIL_CLEAN_ART] = {"Posters and details", "Only what the hub has goes.\nCovers of my games stay."},
    [FOIL_CLEAN_LOST] = {"Left saves", "Saves of deleted games.\nThere is no going back."},
    [FOIL_CLEAN_VOICE] = {"Voice notes", "Every recording goes.\nThis cannot be undone."},
    [FOIL_CLEAN_SAVES] = {"All saves", "Every game starts over.\nThis cannot be undone."},
    [PICKED] = {"Picked games", "You can keep the save"},
    [GAMES] = {"All games", "You can keep the save"},
    [EVERYTHING] = {"Delete all", "All games and saves go.\nCovers, settings, notes stay."},
    [FORMAT] = {"Format SD card", "Everything on the card is erased:\ngames, music, pictures, all of it."},
};
static int asked = -1, pick_count;
static bool sure;
static uint64_t freed;
/* By file, not by place: a game that arrives meanwhile moves the others along. */
static FOIL_FAR char picks[FOIL_MAX_GAMES][sizeof foil_games[0].file];
static int picked_at(int index);

static uint64_t sweep_kind(foil_clean_t kind, bool now)
{
    const foil_play_state_t play = foil_play_state();
    return foil_clean(kind, now, play == FOIL_PLAY_PAUSED || play == FOIL_PLAY_RUNNING, foil_store_getting() >= 0);
}

static uint64_t weight(int what)
{
    uint64_t sum = 0;
    if (what == FORMAT) {
        uint64_t all = 0, left = 0;
        if (port_card_formats()) port_card_usage(&all, &left);
        return all - left;
    }
    if (what < FOIL_CLEAN_KINDS) return sweep_kind((foil_clean_t) what, false);
    for (int i = 0; i < foil_game_count; i++) {
        if (what != PICKED || picked_at(i) >= 0) sum += foil_games[i].size;
    }
    if (what != EVERYTHING) return sum;
    return sum + weight(FOIL_CLEAN_TEMP) + weight(FOIL_CLEAN_ART) + weight(FOIL_CLEAN_SAVES);
}

#ifdef FOIL_TABLET
void ui_tab_piece(lv_obj_t *on, int ring, int thick, int from, int to, uint32_t color)
{
    lv_obj_t *a = lv_arc_create(on);
    lv_obj_remove_style_all(a);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, ring, ring);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, (lv_value_precise_t) from, (lv_value_precise_t) to);
    lv_obj_set_style_arc_width(a, thick, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C(color), LV_PART_MAIN);
}

_Static_assert((int) WHATS == (int) UI_DISK_WHATS && (int) KINDS == (int) UI_DISK_KINDS, "ui_kit.h");
static void wide_storage(const ui_disk_part_t *kinds, uint64_t all, uint64_t left)
{
    static FOIL_FAR ui_disk_t d;
    memset(&d, 0, sizeof d);
    d.all = all, d.left = left, d.freed = freed, d.games = foil_game_count;
    d.card = port_card();
    d.on_card = foil_store_to_card();
    d.formats = port_card_formats();
    d.cores = foil_core_files_new();
    if (d.card == PORT_CARD_IN) port_card_usage(&d.card_all, &d.card_left);
    memcpy(d.kind, kinds, sizeof d.kind);
    for (int i = 0; i < WHATS; i++) {
        if (i != PICKED) d.clean[i] = (ui_disk_part_t) {WHAT[i].name, weight(i), 0};
    }
    ui_tab_disk(&d);
    if (!ui_frozen()) freed = 0;
}
#endif

static void say(lv_obj_t *list, const char *words, uint32_t color)
{
    lv_obj_t *t = ui_text(list, words, &foil_text_20, color);
    lv_obj_set_width(t, ui_wide() ? lv_pct(100) : P(342));
    lv_obj_set_style_text_align(t, ui_wide() ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0); /* the cards begin at the left */
    lv_obj_set_style_pad_bottom(t, P(10), 0);
}

void ui_storage_screen(void)
{
    char words[64];
    uint64_t all = 0, left = 0;
    foil_usage_t u;
    ui_storage_now(&all, &left);
    foil_library_usage(&u);
    const uint64_t used = all - left, known = u.gb + u.nes + u.more + u.brew + u.saves + u.art;
    const ui_disk_part_t kinds[KINDS] = {{"Game Boy", u.gb, GOLD}, {"NES", u.nes, 0xf0705c}, {u.more ? "Other games" : "Homebrew", u.more + u.brew, 0x5ab0ff}, {"Saves", u.saves, 0x4cc38a},
                      {"Posters and details", u.art, 0xb18cff}, {"System", used > known ? used - known : 0, 0x8d95a5}};
#ifdef FOIL_TABLET
    if (ui_wide()) return wide_storage(kinds, all, left);
#endif
    lv_obj_t *l = ui_list("Storage");

    lv_obj_t *top = ui_box(l, 0, 0, 342, RING + 12, ui.T->paper, 0);
    piece(top, 0, 360, ui.T->line);
    int from = 0;
    for (int i = 0; i < KINDS && all; i++) {
        /* Something small still has to be seen: three degrees at the least, and a hair of ring between two. */
        int wide = (int) (kinds[i].size * 360 / all);
        if (!kinds[i].size) continue;
        if (wide < 4) wide = 4;
        if (from + wide > 358) wide = 358 - from;
        if (wide < 2) break;
        piece(top, from, from + wide - 1, kinds[i].color);
        from += wide;
    }
    snprintf(words, sizeof words, "%d%%", all ? (int) (used * 100 / all) : 0);
    lv_obj_align(ui_text(top, words, ui_font(50), left < (1u << 20) ? ALERT : ui.T->ink), LV_ALIGN_CENTER, 0, -P(20));
    char size[24];
    ui_size_words(left, size, sizeof size);
    snprintf(words, sizeof words, ui_word("%s free"), size);
    lv_obj_align(ui_text(top, words, &foil_text_20, ui.T->quiet), LV_ALIGN_CENTER, 0, P(22));

    lv_obj_t *card = ui_box(l, 0, 0, 342, 24 + KINDS * 34, ui.T->card, R_LARGE);
    for (int i = 0; i < KINDS; i++) {
        const int y = 14 + i * 34;
        ui_box(card, 18, y + 5, 14, 14, kinds[i].color, R_PILL);
        lv_obj_set_pos(ui_text(card, kinds[i].name, &foil_text_20, ui.T->ink), P(44), P(y));
        ui_size_words(kinds[i].size, words, sizeof words);
        lv_obj_align(ui_text(card, words, &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_RIGHT, -P(18), P(y));
    }
    const port_card_t slot = port_card();
    if (slot == PORT_CARD_IN) {
        /* A press on the one that is on changes nothing. */
        ui_section(l, "Games go to");
        ui_size_words(left, size, sizeof size);
        ui_row_switch(l, "Built-in", foil_settings.place != 2, ACT(A_PLACE, 1));
        ui_row_switch(l, "SD card", foil_settings.place == 2, ACT(A_PLACE, 2));
        char room[40];
        ui_card_words(room, sizeof room);
        snprintf(words, sizeof words, "%s %s", ui_word("SD card"), room);
        say(l, words, ui.T->quiet);
    } else if (slot != PORT_CARD_NO_SLOT) {
        ui_section(l, "SD card");
        if (slot == PORT_CARD_UNREADABLE) say(l, "The card cannot be read.\nPlease use an exFAT or\nFAT32 card.", ALERT);
        snprintf(words, sizeof words, "%s", slot == PORT_CARD_NONE ? ui_word("None") : "");
        if (slot == PORT_CARD_NONE && port_card_error()) snprintf(words + strlen(words), sizeof words - strlen(words), " %X", port_card_error());
        ui_lead(&foil_icon_again);
        ui_row(l, slot == PORT_CARD_LOOKING ? "Looking" : "Look for SD card", words, ACT(A_CARD, 0));
    }
    if (freed) {
        /* Said once, by the page one comes back to. */
        ui_size_words(freed, size, sizeof size);
        snprintf(words, sizeof words, ui_word("%s freed"), size);
        say(l, words, ui.T->good);
        if (!ui_frozen()) freed = 0;
    }
    ui_section(l, "Make room");
    if (foil_game_count) {
        snprintf(words, sizeof words, ui_word("%d"), foil_game_count);
        ui_lead(&foil_icon_check);
        ui_row(l, "Pick games", words, ACT(A_GO, S_PICKS));
    }
    for (int i = 0; i < WHATS; i++) {
        const uint64_t bytes = weight(i);
        if (i == PICKED || !bytes) continue;
        ui_size_words(bytes, words, sizeof words);
        ui_lead(&foil_icon_trash);
        ui_row(l, WHAT[i].name, words, ACT(A_CLEAN, i));
    }
}

void ui_place_screen(void)
{
    char inside[40], card[40], size[24];
    uint64_t all = 0, left = 0;
    ui_storage_now(&all, &left);
    ui_size_words(left, size, sizeof size);
    snprintf(inside, sizeof inside, ui_word("%s free"), size);
    ui_card_words(card, sizeof card);
    lv_obj_t *l = ui_list("Save it where?");
    ui_lead(&foil_icon_box);
    ui_row(l, "SD card", card, ACT(A_PLACE, 2));
    ui_lead(&foil_icon_box);
    ui_row(l, "Built-in", inside, ACT(A_PLACE, 1));
    say(l, "Saves always stay built-in.\nChange this later in\nSettings, Storage.", ui.T->quiet);
}

/* ------------------------------------------------------------------ games picked by hand */

static int picked_at(int index)
{
    for (int i = 0; i < pick_count; i++) {
        if (!strcmp(picks[i], foil_games[index].file)) return i;
    }
    return -1;
}

void ui_picks_tick(int index)
{
    if (index < 0 || index >= foil_game_count) return;
    const int at = picked_at(index);
    if (at < 0) snprintf(picks[pick_count++], sizeof picks[0], "%s", foil_games[index].file);
    else memmove(picks[at], picks[--pick_count], sizeof picks[0]);
}

void ui_picks_none(void) { pick_count = 0; }

void ui_picks_screen(void)
{
    char words[64], size[24];
    int order[FOIL_MAX_GAMES];
    lv_obj_t *l = ui_list("Pick games");
    lv_obj_t *in = ui_band(l, 60);
    if (pick_count) {
        ui_size_words(weight(PICKED), size, sizeof size);
        snprintf(words, sizeof words, ui_word("Delete %d · %s"), pick_count, size);
        ui_quiet_button(in, 0, 342, &foil_icon_trash, words, ALERT, ACT(A_CLEAN, PICKED));
    } else {
        lv_obj_center(ui_text(in, foil_game_count ? "Pick the games to delete" : "No games yet", &foil_text_20, ui.T->quiet));
    }
    for (int i = 0; i < foil_game_count; i++) order[i] = i;
    qsort(order, (size_t) foil_game_count, sizeof order[0], by_size);
    for (int i = 0; i < foil_game_count; i++) {
        const foil_game_t *g = &foil_games[order[i]];
        ui_lead_game(g);
        UI_AS_IS(ui_row_switch(l, g->name, picked_at(order[i]) >= 0, ACT(A_TICK, order[i])));
    }
}

/* ------------------------------------------------------------------ what goes, said before it does */

void ui_clean_ask(int what)
{
    asked = what;
    sure = false;
}

void ui_clean_screen(void)
{
    char size[24];
    if (asked < 0 || asked > WHATS) return ui_go(S_STORAGE);
    lv_obj_t *l = ui_list(WHAT[asked].name);
    ui_size_words(weight(asked), size, sizeof size);
    lv_obj_t *in = ui_band(l, 74);
    lv_obj_center(ui_text(in, size, ui_font(50), ui.T->ink));
    say(l, sure ? asked == FORMAT ? "This cannot be undone.\nReally erase the card?" : "This cannot be undone.\nReally delete all?" : WHAT[asked].lost, sure ? ALERT : ui.T->ink);
    in = ui_band(l, 60);
    if (asked == PICKED || asked == GAMES) {
        ui_quiet_button(in, 0, 167, NULL, "Game only", ALERT, ACT(A_SWEEP, 0));
        ui_quiet_button(in, 175, 167, NULL, "Save too", ALERT, ACT(A_SWEEP, 1));
        in = ui_band(l, 60);
        ui_quiet_button(in, 0, 342, NULL, "Cancel", ui.T->ink, ACT(A_BACK, 0));
        return;
    }
    /* The second time the two change places, so that pressing twice in a row takes nothing. */
    ui_quiet_button(in, sure ? 175 : 0, 167, NULL, asked == FORMAT ? "Erase" : "Delete", ALERT, ACT(A_SWEEP, 1));
    ui_quiet_button(in, sure ? 0 : 175, 167, NULL, "Cancel", ui.T->ink, ACT(A_BACK, 0));
}

/* Inside and on the card together: a game may have been on either. */
static uint64_t room_left(void)
{
    uint64_t all = 0, inside = 0, card = 0;
    port_storage_usage(&all, &inside);
    port_card_usage(&all, &card);
    return inside + card;
}

void ui_cores_take(void)
{
    foil_core_files_take();
    foil_library_scan();
}

bool ui_clean_do(bool saves)
{
    uint64_t before, after;
    if (asked < 0 || asked > WHATS) return true;
    if ((asked == EVERYTHING || asked == FORMAT) && !sure) {
        sure = true;
        return false;
    }
    if (asked == FORMAT) {
        asked = -1;
        sure = false;
        if (foil_store_getting() >= 0) ui_fail("Wait for the download\nto finish first");
        else if (foil_carry_percent() >= 0) ui_fail("Wait for the app\nto be moved first");
        else {
            if (foil_play_state() != FOIL_PLAY_IDLE) foil_play_stop();
            ui_card_empty();
        }
        return false;
    }
    before = room_left();
    const bool games = asked == PICKED || asked == GAMES || asked == EVERYTHING;
    /* A paused game holds its files; it is closed as if left, and only then do they go. */
    if ((games || asked == FOIL_CLEAN_SAVES) && foil_play_state() == FOIL_PLAY_PAUSED) {
        foil_play_stop();
        foil_net_rest(false);
    }
    /* While the games are still here, so that their own posters stay for when they come back. */
    if (asked == EVERYTHING) sweep_kind(FOIL_CLEAN_ART, true);
    for (int i = foil_game_count - 1; games && i >= 0; i--) {
        if (asked != PICKED || picked_at(i) >= 0) ui_game_drop(i, saves);
    }
    if (games) pick_count = 0;
    if (asked < FOIL_CLEAN_KINDS) sweep_kind((foil_clean_t) asked, true);
    /* Recordings are not games: they stay unless they are asked for by name. */
    for (int k = 0; asked == EVERYTHING && k < FOIL_CLEAN_KINDS; k++) {
        if (k != FOIL_CLEAN_VOICE && k != FOIL_CLEAN_ART) sweep_kind((foil_clean_t) k, true);
    }
    after = room_left();
    freed = after > before ? after - before : 0;
    asked = -1;
    sure = false;
    return true;
}
