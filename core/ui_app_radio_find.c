/*
 * The radio's page for the stations of the whole world: a kind is picked or a name is typed, what the list found stands
 * by country, and a star keeps one. The same list on the round glass and on the tablet. What is found and kept is
 * core/radio_find.c; the sound is core/radio.c.
 */
#include <stdio.h>
#include <string.h>

#include "radio.h"
#include "radio_find.h"
#include "ui_kit.h"

enum { F_KIND, F_TYPE = 8, F_VIEW, F_ADDRESS, F_PLAY = 100, F_STAR = 200, PAST = 50 }; /* PAST: where those listened to begin among the rows */

static struct {
    bool open, starred; /* the page is shown; and on it those with a star */
    int kind;           /* the one that is lit, -1 after a name was typed */
    char typed[64];
    char on[FOIL_FIND_URL]; /* the one of ours the radio was given, "" for none */
    bool on_starred;        /* it was picked among those with a star */
    bool on_alone;          /* it has none behind it: one that was listened to, or an address */
    bool noted;             /* it is among those listened to */
    bool gave_up;           /* it could not be had, nor those behind it */
    bool asked;             /* the radio was asked what it has kept */
    uint32_t seen;
} v = {.kind = -1};
static FOIL_FAR foil_found_t one, given; /* the one that is looked at, and the one the radio was given */

static const struct {
    const char *code, *name;
} COUNTRIES[] = {
    {"KR", "Korea"}, {"US", "United States"}, {"GB", "United Kingdom"}, {"DE", "Germany"}, {"FR", "France"}, {"JP", "Japan"},
    {"CN", "China"}, {"ES", "Spain"}, {"IT", "Italy"}, {"NL", "Netherlands"}, {"RU", "Russia"}, {"BR", "Brazil"},
    {"CA", "Canada"}, {"AU", "Australia"}, {"MX", "Mexico"}, {"PL", "Poland"}, {"CH", "Switzerland"}, {"AT", "Austria"},
    {"GR", "Greece"}, {"TR", "Turkey"}, {"IN", "India"}, {"UA", "Ukraine"}, {"SE", "Sweden"}, {"BE", "Belgium"},
    {"PT", "Portugal"}, {"AR", "Argentina"}, {"CZ", "Czechia"}, {"HU", "Hungary"}, {"RO", "Romania"}, {"TW", "Taiwan"},
};

/* In the language of the device, or the two letters of one that has no name here. */
static const char *country(const char *code)
{
    if (!code[0]) return ui_word("Country unknown");
    for (size_t i = 0; i < sizeof COUNTRIES / sizeof *COUNTRIES; i++) if (!strcmp(COUNTRIES[i].code, code)) return ui_word(COUNTRIES[i].name);
    return code;
}

/* The same place showing something else. */
static void turn(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_turn();
#endif
    ui_again();
}

static int count(void) { return v.starred ? foil_radio_find_stars() : foil_radio_find_count(); }
static bool at(int index)
{
    if (v.starred && index >= PAST) return foil_radio_find_past_at(index - PAST, &one);
    return v.starred ? foil_radio_find_star_at(index, &one) : foil_radio_find_at(index, &one);
}

/* After a restart the radio still has the one that was found: it is ours again. */
static void adopt(void)
{
    if (v.asked) return;
    v.asked = true;
    const foil_station_t *s = foil_station(foil_station_count() - 1);
    if (v.on[0] || !s || strcmp(s->key, "found") || !foil_radio_found(v.on, sizeof v.on)) return;
    memset(&given, 0, sizeof given);
    snprintf(given.name, sizeof given.name, "%s", s->name);
    if (strlen(s->maker) == 2) memcpy(given.country, s->maker, 3);
    snprintf(given.url, sizeof given.url, "%s", v.on);
    v.on_starred = foil_radio_find_starred(&given);
}

/* Is the radio tuned to the one that was found elsewhere? */
static bool tuned(const foil_radio_now_t *n)
{
    adopt();
    const foil_station_t *s = foil_station(n->at);
    return v.on[0] && s && !strcmp(s->key, "found");
}

static uint32_t stamp(void)
{
    foil_radio_now_t n;
    foil_radio_now(&n);
    return (uint32_t) foil_radio_find_state() | (uint32_t) foil_radio_find_count() << 4 | (uint32_t) foil_radio_find_stars() << 12 | (uint32_t) foil_radio_find_pasts() << 25
        | (uint32_t) (tuned(&n) << 20 | n.playing << 21 | n.waiting << 22 | n.failed << 23 | v.gave_up << 24);
}

static void give(bool alone)
{
    v.gave_up = v.noted = false;
    if (!foil_radio_play_found(one.name, one.country, one.url)) return ui_fail("Could not play it");
    snprintf(v.on, sizeof v.on, "%s", one.url);
    given = one;
    v.on_starred = v.starred && !alone;
    v.on_alone = alone;
}

/* ------------------------------------------------------------------ the page */

static void kinds(lv_obj_t *list)
{
    lv_obj_t *band = ui_band(list, 10);
    lv_obj_set_height(band, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(band, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(band, ui_wide() ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (ui_wide()) lv_obj_set_width(band, lv_pct(100)), lv_obj_set_style_margin_left(band, 0, 0);
    lv_obj_set_style_pad_row(band, P(8), 0);
    lv_obj_set_style_pad_column(band, P(8), 0);
    lv_obj_set_style_bg_opa(band, LV_OPA_TRANSP, 0);
    for (int i = 0; i < FOIL_FIND_PICKS; i++) {
        const bool lit = i == v.kind;
        lv_obj_t *chip = ui_chip(band, foil_radio_find_pick_name(i), lit ? BUTTER : ui.T->card, lit ? INK : ui.T->ink);
        lv_obj_set_style_pad_ver(chip, P(9), 0);
        ui_press(chip, lit ? BUTTER_DOWN : ui.T->line, ACT(A_TOOL, F_KIND + i));
    }
}

static void station(lv_obj_t *list, int index, const foil_radio_now_t *n)
{
    const bool on = tuned(n) && !strcmp(v.on, one.url);
    const char *doing = !on ? "" : v.gave_up || n->failed ? "Could not play it" : n->waiting ? "Connecting" : n->playing ? "On air" : "";
    const char *value = doing[0] ? ui_word(doing) : ui_wide() ? "" : "            "; /* room for the star at its end */
    ui_lead(on && n->playing ? &foil_icon_play : &foil_icon_radio);
    lv_obj_t *row;
    UI_AS_IS(row = ui_row(list, one.name, value, ACT(A_TOOL, F_PLAY + index)));
    /* The end of the row is its star; the rest of it plays. */
    lv_obj_t *key = ui_wide() ? ui_slab(row, 0, 0, 60, 60, ui.T->card, WIDE_KEY_ROUND) : ui_box(row, 0, 0, 74, 62, ui.T->card, R_LARGE);
    lv_obj_add_flag(key, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_style_bg_opa(key, LV_OPA_TRANSP, 0);
    if (ui_wide()) lv_obj_align(key, LV_ALIGN_TOP_RIGHT, 10, -10); /* a card, with the name at its foot */
    else lv_obj_align(key, LV_ALIGN_RIGHT_MID, 0, 0);
    ui_press(key, ui.T->line, ACT(A_TOOL, F_STAR + index));
    if (!doing[0] || ui_wide()) lv_obj_center(ui_icon(key, &foil_icon_star, (v.starred && index < PAST) || foil_radio_find_starred(&one) ? GOLD : ui.T->quiet));
}

void ui_radio_find_screen(void)
{
    if (!v.starred && foil_radio_find_state() == FOIL_FIND_IDLE) foil_radio_find_pick(v.kind = 0);
    v.seen = stamp();
    foil_radio_now_t n;
    foil_radio_now(&n);
    lv_obj_t *l = ui_list(v.starred ? "Starred stations" : "Find stations");
    if (!v.starred) {
        kinds(l);
        ui_lead(&foil_icon_search);
        ui_row(l, "Search by name", v.typed, ACT(A_TOOL, F_TYPE));
        const foil_find_state_t state = foil_radio_find_state();
        if (state == FOIL_FIND_ASKING) ui_section(l, "Looking for stations");
        else if (state == FOIL_FIND_NONE) ui_section(l, "No station found");
        else if (state == FOIL_FIND_FAILED) ui_section(l, "The station list did not answer.\nTry again in a moment");
    } else {
        ui_lead(&foil_icon_link);
        ui_row(l, "Listen to an address", "", ACT(A_TOOL, F_ADDRESS));
        if (!count()) ui_section(l, "Tap the star of a station\nand it gathers here");
    }
    char group[3] = "?";
    for (int i = 0; i < count() && at(i); i++) {
        if (!v.starred && strcmp(group, one.country)) {
            memcpy(group, one.country, sizeof group);
            UI_AS_IS(ui_section(l, country(group)));
        }
        station(l, i, &n);
    }
    if (v.starred && foil_radio_find_pasts()) ui_section(l, "Listened to");
    for (int i = 0; v.starred && at(PAST + i); i++) station(l, PAST + i, &n);
    ui_rim_tab(false, v.starred ? &foil_icon_search : &foil_icon_star, ACT(A_TOOL, F_VIEW));
}

static void typed(const char *text)
{
    ui_back();
    snprintf(v.typed, sizeof v.typed, "%s", text ? text : "");
    v.kind = v.typed[0] ? -1 : 0;
    foil_radio_find_text(v.typed);
}

static void address(const char *text)
{
    ui_back();
    if (!text || !text[0]) return;
    if (!foil_radio_find_address(text, &one)) return ui_fail("That address cannot be played");
    give(true);
}

/* ------------------------------------------------------------------ its keys */

void ui_radio_find_show(void)
{
    v.open = true;
    v.starred = false;
    turn();
}

bool ui_radio_find_open(void) { return v.open; }

bool ui_radio_find_back(void)
{
    if (!v.open) return false;
    v.open = false;
    turn();
    return true;
}

void ui_radio_find_key(int key)
{
    if (key == F_TYPE) {
        ui_keys_begin("Search by name", v.typed, typed);
        return ui_go(S_KEYS);
    }
    if (key == F_ADDRESS) {
        ui_keys_begin_long("Listen to an address", "", address); /* that of a stream is longer than a line */
        ui_keys_english();
        return ui_go(S_KEYS);
    }
    if (key == F_VIEW) {
        v.starred = !v.starred;
        return turn();
    }
    if (key >= F_KIND && key < F_KIND + FOIL_FIND_PICKS) {
        v.typed[0] = 0;
        foil_radio_find_pick(v.kind = key - F_KIND);
    } else if (key >= F_STAR) {
        if (at(key - F_STAR) && !foil_radio_find_star(&one)) return ui_fail("No room for more stars");
    } else if (key >= F_PLAY && at(key - F_PLAY)) {
        foil_radio_now_t n;
        foil_radio_now(&n);
        /* The one that plays, once more: silence. */
        if (tuned(&n) && !strcmp(v.on, one.url) && !n.failed && !v.gave_up) foil_radio_toggle();
        else give(v.starred && key - F_PLAY >= PAST);
    }
    ui_again();
}

bool ui_radio_find_now(foil_found_t *out)
{
    foil_radio_now_t n;
    foil_radio_now(&n);
    if (!tuned(&n)) return false;
    *out = given;
    return true;
}

/* A notch of the rim rolls the list by a row. */
void ui_radio_find_turn(int by)
{
    if (!ui.root || !lv_obj_get_child_count(ui.root)) return;
    lv_obj_t *list = lv_obj_get_child(ui.root, 0);
    const int room = by > 0 ? lv_obj_get_scroll_bottom(list) : lv_obj_get_scroll_top(list), row = P(76);
    if (room > 0) lv_obj_scroll_by(list, 0, by > 0 ? -LV_MIN(row, room) : LV_MIN(row, room), LV_ANIM_ON);
}

/* Called all the time. One that cannot be had makes room for the next, also while another page is on the glass. */
void ui_radio_find_tick(bool showing)
{
    foil_radio_now_t n;
    foil_radio_now(&n);
    if (tuned(&n) && !v.gave_up) {
        if (n.failed) {
            const bool starred = v.starred;
            v.starred = v.on_starred;
            if (!v.on_alone && foil_radio_find_blocked(v.on, v.on_starred, &one)) give(false);
            else v.gave_up = true;
            v.starred = starred;
        } else if (n.playing && !n.waiting) {
            foil_radio_find_heard();
            if (!v.noted) foil_radio_find_listened(&given);
            v.noted = true;
        }
    }
    if (showing && v.open && stamp() != v.seen) ui_again();
}
