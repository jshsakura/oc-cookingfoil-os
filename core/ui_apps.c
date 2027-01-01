/*
 * The apps that come with the system: small tools drawn with the same pieces as every
 * other screen. Each is a ui_app_t in a file of its own, and a row in APPS here.
 */
#include <stdio.h>
#include <string.h>

#include "chime.h"
#include "ha.h"
#include "recorder.h"
#include "ui_kit.h"
#include "music.h"
#ifdef FOIL_TABLET
#include "../ui/assets/icons_big.h"
#endif

/* A place on the ring is one app, or several ways of using one that change over on its foot. */
enum { WAYS = 4, APP_SLOTS = 10 };
/* The tablet has one more, which no ring shows. */
#ifdef FOIL_TABLET
enum { PLACES = APP_SLOTS + 1 };
#else
enum { PLACES = APP_SLOTS };
#endif
static const struct {
    const char *name; /* NULL for the app's own */
    const lv_image_dsc_t *image;
    const ui_app_t *way[WAYS];
} RING[PLACES] = {
    {"Notes", &foil_icon_note, {&ui_app_note, &ui_app_rec, &ui_app_todo}},
    {"Clock", &foil_icon_alarm, {&ui_app_alarm, &ui_app_days, &ui_app_world}},
    {"Timer", &foil_icon_timer, {&ui_app_timer, &ui_app_watch, &ui_app_pomo, &ui_app_count}},
    {.way = {&ui_app_weather}},
    {.way = {&ui_app_calc}},
    {.way = {&ui_app_ftp}},
    {.way = {&ui_app_term}},
    {.way = {&ui_app_utils}},
    {"Music and radio", &foil_icon_music, {&ui_app_music, &ui_app_radio}},
    {.way = {&ui_app_house}},
#ifdef FOIL_TABLET
    {.way = {&ui_app_news}},
#endif
};
#ifdef FOIL_TABLET
enum { K_WIDE = 100 }; /* A_APP from here on is a place in WIDE */
/* What they are for, down the left of their page. An app of the store stands by its foil_shelf_t with those of the device. */
typedef enum { FOR_ALL, FOR_NOTES, FOR_TIME, FOR_LIFE, FOR_MEDIA, FOR_LEARN, FOR_PETS, FOR_EXPLORE, FOR_TOOLS, USES } use_t;
static const struct {
    const char *name;
    const lv_image_dsc_t *image;
} USE[USES] = {
    {"All", &foil_icon_apps}, {"Notes", &foil_icon_note}, {"Time", &foil_icon_alarm}, {"Daily life", &foil_icon_sky}, {"Media", &foil_icon_music},
    {"Education", &foil_icon_globe}, {"Pets", &foil_icon_cat_chat}, {"Explore", &foil_icon_aim}, {"Tools", &foil_icon_term},
};
static use_t use_of(const foil_game_t *app)
{
    static const use_t OF[FOIL_SHELVES] = {[FOIL_SHELF_LEARN] = FOR_LEARN, [FOIL_SHELF_PET] = FOR_PETS, [FOIL_SHELF_EXPLORE] = FOR_EXPLORE, [FOIL_SHELF_MEDIA] = FOR_MEDIA, [FOIL_SHELF_LIFE] = FOR_LIFE};
    return app->shelf < FOIL_SHELVES ? OF[app->shelf] : FOR_TOOLS;
}
enum { K_USE = 300 }; /* A_APP from here on is one of those */
static use_t use; /* the one that is looked at; it outlives the page, as does how far it was pushed */
static int32_t pushed;
#define APP(app, picture, what) {&ui_app_##app, &foil_big_##picture, &foil_bigspot_##picture, what}
static const struct {
    const ui_app_t *app;
    const lv_image_dsc_t *ink, *spot;
    use_t what;
} WIDE[] = {
    APP(note, note, FOR_NOTES),
    APP(rec, wave, FOR_NOTES),
    APP(todo, todo, FOR_NOTES),
    APP(alarm, alarm, FOR_TIME),
    APP(days, cal, FOR_TIME),
    APP(world, world, FOR_TIME),
    APP(timer, timer, FOR_TIME),
    APP(watch, watch, FOR_TIME),
    APP(pomo, tomato, FOR_TIME),
    APP(count, count, FOR_TOOLS),
    APP(weather, sky, FOR_LIFE),
    APP(calc, calc, FOR_TOOLS),
    APP(news, news, FOR_LIFE),
    APP(ftp, files, FOR_TOOLS),
    APP(term, term, FOR_TOOLS),
    APP(dice, dice, FOR_TOOLS),
    APP(paint, paint, FOR_MEDIA),
    APP(piano, piano, FOR_MEDIA),
};
#undef APP
#endif
static uint8_t used[PLACES]; /* the way each was used last */
/* Behind the apps of the device stand those the store brought: the last place on the ring opens their list. */
enum { K_GET = 90, K_MORE = 91, MORE_AT = APP_SLOTS };
static bool more; /* that list is on the glass */

static const ui_app_t *shown = &ui_app_note;
static const ui_app_t *stands; /* the one whose page was built last */

static const lv_image_dsc_t *image_of(int i) { return RING[i].image ? RING[i].image : RING[i].way[0]->image; }

/* The place on the ring `app` is in, or -1 for the talk, which has its own on the hub. */
static int place_of(const ui_app_t *app)
{
    for (int i = 0; i < PLACES; i++) {
        for (int w = 0; w < WAYS; w++) {
            if (RING[i].way[w] == app) return i;
        }
    }
    return -1;
}

static void show(const ui_app_t *app)
{
    shown = app;
    const int place = place_of(app);
    for (int w = 0; place >= 0 && w < WAYS; w++) {
        if (RING[place].way[w] == app) used[place] = (uint8_t) w;
    }
}

void ui_apps_pick(int which)
{
#ifdef FOIL_TABLET
    if (which >= K_WIDE && which < K_WIDE + (int) (sizeof WIDE / sizeof *WIDE)) return show(WIDE[which - K_WIDE].app);
#endif
    if (which < 0 || which >= PLACES) which = 0;
    if (!ui_wide() && which < APP_SLOTS) which = foil_settings.apps[which];
    show(RING[which].way[used[which]]);
}

void ui_app_show(const ui_app_t *app)
{
    show(app);
#ifdef FOIL_TABLET
    if (ui_wide() && ui_now() == S_APP) return ui_turn();
#endif
    if (ui_now() == S_APP) ui_again();
    else ui_go(S_APP);
}

_Static_assert((int) APP_SLOTS == (int) FOIL_APPS, "the order is kept for as many as there are");

/*
 * The same ring as the settings. Pressing the lens, or the picked one again, opens it.
 * Turning the rim walks round.
 */
static int at;

/* What has to be set up first is not among them until it is (settings, network). */
static bool is_out(int place) { return place < APP_SLOTS && RING[foil_settings.apps[place]].way[0] == &ui_app_house && !foil_ha_has_token(); }

void ui_apps_step(int by)
{
    if (ui_arranging(NULL)) return;
    do at = (at + by + APP_SLOTS + 1) % (APP_SLOTS + 1); while (is_out(at));
    ui_again();
}

/* To the shelf of the store that has the apps. */
static void get(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) {
        ui_store_tools();
        return ui_go(S_STORE);
    }
#endif
    ui_shop_tools();
    ui_go(S_SHOP);
}

bool ui_apps_back(void)
{
    if (!more) return false;
    more = false;
    ui_again();
    return true;
}

/* True when the press picked one and there is nothing to open yet. */
bool ui_apps_choose(int which)
{
    if (which == K_GET) return get(), true;
#ifdef FOIL_TABLET
    if (which >= K_USE && which < K_USE + USES) {
        use = (use_t) (which - K_USE);
        pushed = 0;
        return ui_turn(), true;
    }
#endif
    if (which == K_MORE) {
        if (at == MORE_AT || ui_square()) more = true;
        at = MORE_AT;
        return ui_again(), true;
    }
    if (ui_wide() || ui_square() || which == at || which < 0 || which >= APP_SLOTS) return false;
    at = which;
    ui_again();
    return true;
}

/* In the order of the ring. */
static const char *const ABOUT[PLACES] = {
    "Notes, voice memos\nand to-do list",
    "Alarms, calendar\nand world clocks",
    "Timer, stopwatch,\npomodoro, counter",
    "The sky now and\nin a few hours",
    "Standard and\nscientific calculator",
    "Transfer files over\nWi-Fi FTP",
    "Sign in to\nanother computer",
    "Dice and flashlight",
    "Your songs, and\nradio stations",
    "Lights and climate\nof your home",
#ifdef FOIL_TABLET
    "Reads what is new\nin your RSS feeds",
#endif
};

/* On the tablet every app has a tile of its own: its picture on it, its name under it. */
#ifdef FOIL_TABLET
enum { APP_SIDE = 84, APP_STEP = 123 /* four rows, with their names, are on the glass that lies */ };
/* The tile of the n-th app and its name; the picture is put on it by who calls. */
static lv_obj_t *app_card(lv_obj_t *shelf, int n, const char *name, void *action)
{
    const int room = (int) lv_obj_get_style_width(shelf, 0), across = ui_tall() ? 3 : 6, wide = room / across;
    const int x = n % across * wide, y = 14 + n / across * APP_STEP;
    lv_obj_t *b = ui_box(shelf, 0, 0, 1, 1, ui.T->line, 0);
    lv_obj_set_style_radius(b, 20, 0);
    lv_obj_set_size(b, APP_SIDE, APP_SIDE);
    lv_obj_set_pos(b, x + (wide - APP_SIDE) / 2, y);
    ui_press(b, ui.T->card, action);
    lv_obj_t *t = ui_text(shelf, name, &foil_text_20, ui.T->ink);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(t, wide - 6, lv_font_get_line_height(&foil_text_20));
    lv_obj_set_pos(t, x + 3, y + APP_SIDE + 5);
    return b;
}

static void on_push(lv_event_t *e) { pushed = lv_obj_get_scroll_y(lv_event_get_target_obj(e)); }

/* As the store: what they are for down the left, and beside it those that are for it. */
static void apps_wide(void)
{
    enum { HERE = sizeof WIDE / sizeof *WIDE };
    int held[USES] = {0};
    for (int i = 0; i < HERE; i++) held[WIDE[i].what]++, held[FOR_ALL]++;
    for (int g = foil_plays(); g < foil_game_count; g++) held[use_of(&foil_games[g])]++, held[FOR_ALL]++;
    if (!held[use]) use = FOR_ALL; /* the last of them was taken away */
    const lv_image_dsc_t *images[USES];
    const char *names[USES];
    int keys[USES], count = 0, on = 0;
    for (int u = 0; u < USES; u++) {
        if (!held[u]) continue;
        if (u == (int) use) on = count;
        images[count] = USE[u].image;
        names[count] = USE[u].name;
        keys[count++] = K_USE + u;
    }
    ui_on_card();
    lv_obj_t *shelf = ui_tab_menu(images, names, keys, count, on, use == FOR_ALL ? "Apps" : USE[use].name, held[use]);
    int n = 0;
    /* The tools of the device. */
    for (int i = 0; i < HERE; i++) {
        if (use != FOR_ALL && WIDE[i].what != use) continue;
        lv_obj_t *ink = ui_icon(app_card(shelf, n++, WIDE[i].app->name, ACT(A_APP, K_WIDE + i)), WIDE[i].ink, ui.T->ink);
        lv_obj_center(ink);
        lv_obj_center(ui_icon(ink, WIDE[i].spot, BUTTER));
    }
    /* Then, on the same rows, those the store brought, each with a key for what can be done with it, and the way to more
       of them. */
    for (int g = foil_plays(); g < foil_game_count; g++) {
        if (use != FOR_ALL && use_of(&foil_games[g]) != use) continue;
        lv_obj_t *card;
        UI_AS_IS(card = app_card(shelf, n++, foil_games[g].name, ACT(A_PLAY, g)));
        /* Its own picture is the whole tile. */
        lv_obj_t *tile = ui_tile(card, &foil_games[g], 0, 0, 1, 25);
        lv_obj_set_size(tile, APP_SIDE, APP_SIDE);
        lv_obj_set_style_radius(tile, 20, 0);
        ui_tile_art(tile, foil_games[g].file);
        lv_obj_center(tile);
        lv_obj_t *key = ui_box(card, 0, 0, 34, 34, ui.T->paper, R_PILL);
        lv_obj_align(key, LV_ALIGN_TOP_RIGHT, 8, -6);
        lv_obj_set_ext_click_area(key, 8);
        ui_press(key, ui.T->line, ACT(A_DETAIL, g));
        lv_obj_center(ui_icon(key, &foil_icon_info, ui.T->ink));
    }
    lv_obj_center(ui_icon(app_card(shelf, n++, "Get apps", ACT(A_APP, K_GET)), &foil_icon_store, ui.T->quiet));
    lv_obj_update_layout(shelf);
    const int32_t most = lv_obj_get_scroll_bottom(shelf);
    lv_obj_scroll_to_y(shelf, pushed < most ? pushed : most > 0 ? most : 0, LV_ANIM_OFF);
    lv_obj_add_event_cb(shelf, on_push, LV_EVENT_SCROLL, NULL);
}
#endif

/* Those the store brought, on the round glass: a row plays it, the end of the row is what can be done with it. */
static void apps_list(void)
{
    lv_obj_t *l = ui_list("More apps");
    if (!foil_tool_count) ui_section(l, "Apps from the store\ngather here");
    for (int g = foil_plays(); g < foil_game_count; g++) {
        lv_obj_t *row;
        ui_lead_game(&foil_games[g]);
        UI_AS_IS(row = ui_row(l, foil_games[g].name, "      ", ACT(A_PLAY, g)));
        lv_obj_t *key = ui_box(row, 0, 0, 74, 62, ui.T->card, R_LARGE);
        lv_obj_add_flag(key, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_set_style_bg_opa(key, LV_OPA_TRANSP, 0);
        lv_obj_align(key, LV_ALIGN_RIGHT_MID, 0, 0);
        ui_press(key, ui.T->line, ACT(A_DETAIL, g));
        lv_obj_center(ui_icon(key, &foil_icon_info, ui.T->quiet));
    }
    ui_lead(&foil_icon_store);
    ui_row(l, "Get apps", "", ACT(A_APP, K_GET));
}

bool ui_apps_ring(void) { return !more; }

void ui_apps_screen(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return apps_wide();
#endif
    if (more) return apps_list();
    int lifted;
    const bool arranging = ui_arranging(&lifted);
    if (is_out(at)) at = (at + 1) % APP_SLOTS;
    const int on = arranging ? lifted : at;
    if (ui_square()) { /* all of them with their names: one press opens */
        static const ui_tiles_t TWELVE = {.across = 3, .top = 20, .high = 82, .gap = 10};
        int n = 0;
        for (int i = 0; i < APP_SLOTS; i++) {
            if (is_out(i)) continue;
            const int which = foil_settings.apps[i];
            ui_arrange_disc(ui_row_tile(&TWELVE, n++, arranging && i == lifted, image_of(which), RING[which].name ? RING[which].name : RING[which].way[0]->name, arranging ? ACT(A_ARRANGE, i) : ACT(A_APP, i)), i);
        }
        if (!arranging) ui_row_tile(&TWELVE, n, false, &foil_icon_grid, "More", ACT(A_APP, K_MORE));
        else ui_button(163, 392, 140, 52, "Done", ACT(A_ARRANGE, UI_ARRANGED));
        return;
    }
    for (int i = 0, hour = 0; i < APP_SLOTS; i++) if (!is_out(i)) ui_arrange_disc(ui_ring_disc(hour++, i == on, image_of(foil_settings.apps[i]), arranging ? ACT(A_ARRANGE, i) : ACT(A_APP, i)), i);
    if (!arranging) ui_ring_disc(APP_SLOTS, at == MORE_AT, &foil_icon_grid, ACT(A_APP, K_MORE));
    const int which = foil_settings.apps[on < 0 || on >= APP_SLOTS ? (at < APP_SLOTS ? at : 0) : on];
    ui_ring_item_t it = {.image = image_of(which), .name = RING[which].name ? RING[which].name : RING[which].way[0]->name, .value = "", .hint = "Open", .about = ABOUT[which], .action = ACT(A_APP, at)};
    if (!arranging && at == MORE_AT) it = (ui_ring_item_t) {.image = &foil_icon_grid, .name = "More apps", .value = "", .hint = "Open", .about = "Apps from\nthe store", .action = ACT(A_APP, K_MORE)};
    if (arranging) {
        it.hint = "Done";
        it.action = ACT(A_ARRANGE, UI_ARRANGED);
        it.about = lifted < 0 ? "Press the one\nto move" : "Press the place\nit should go to";
        if (lifted < 0) it.image = &foil_icon_grid, it.name = "Order";
    }
    ui_ring_lens(&it, false);
}

static lv_obj_t *modes;

void ui_app_modes(void)
{
    enum { SIDE = 50, STEP = 60, FOOT = 374 };
    const int place = place_of(shown);
    int ways = 0;
    while (ways < WAYS && RING[place].way[ways]) ways++;
#ifdef FOIL_TABLET
    if (ui_wide()) {
        const lv_image_dsc_t *images[WAYS];
        const char *names[WAYS];
        int on = 0;
        for (int w = 0; w < ways; w++) {
            images[w] = RING[place].way[w]->image;
            names[w] = RING[place].way[w]->name;
            on = RING[place].way[w] == shown ? w : on;
        }
        modes = ui_tab_modes(images, names, ways, on, UI_WAY);
        return;
    }
#endif
    ui_foot(FOOT);
    for (int w = 0; w < ways; w++) {
        const ui_app_t *app = RING[place].way[w];
        const bool on = app == shown;
        lv_obj_t *b = ui_box(ui.root, BASE / 2 - (ways * STEP - (STEP - SIDE)) / 2 + w * STEP, FOOT + 12, SIDE, SIDE, on ? BUTTER : ui.T->paper, R_PILL);
        ui_press(b, on ? BUTTER_DOWN : ui.T->card, ACT(A_TOOL, UI_WAY + w));
        lv_obj_center(on ? ui_icon(b, app->image, INK) : ui_icon_duo(b, app->image));
        lv_obj_set_ext_click_area(b, P(5));
    }
}

/* ------------------------------------------------------------------ what the apps share */

static bool armed;
static uint32_t armed_at;

bool ui_app_sure(void)
{
    armed = !armed;
    armed_at = lv_tick_get();
    if (armed) ui_again();
    return !armed;
}

bool ui_app_armed(void) { return armed; }

void ui_app_trash(int key)
{
    lv_obj_t *tab = ui_rim_tab(false, &foil_icon_trash, ACT(A_TOOL, key));
    if (!armed) return;
    lv_obj_set_style_bg_color(tab, C(ALERT), 0);
    lv_obj_set_style_image_recolor(lv_obj_get_child(tab, 0), lv_color_white(), 0);
    ui_foot(392);
    ui_line(410, 250, "Press again to delete", &foil_text_20, ui_wide() ? ui.T->ink : ui_frame_mark());
}

void ui_app_empty(const lv_image_dsc_t *image, const char *head, const char *words)
{
#ifdef FOIL_TABLET
    if (ui_wide()) {
        ui_page_card();
        ui_tab_nothing(image, head ? head : words, head ? words : NULL);
        return;
    }
#endif
    ui_page_card();
    lv_obj_t *badge = ui_box(ui.root, 193, 152, 80, 80, ui.T->card, R_PILL);
    lv_obj_center(ui_icon_duo(badge, image));
    ui_words(262, 300, words ? words : head, ui.T->quiet);
}

bool ui_app_back(void) { return armed = false, shown->back && shown->back(); }

bool ui_app_loose(void) { return shown != &ui_app_chat && place_of(shown) < 0; }

bool ui_app_turn(int by)
{
    if (!shown->turn) return false;
    if (by) shown->turn(by);
    return true;
}

/* A drag to the side, for the app to take. False when it is the way back. */
bool ui_app_swipe(int by) { return shown == &ui_app_house && ui_house_swipe(by); }

bool ui_app_talking(void) { return shown == &ui_app_chat; }
bool ui_app_housing(void) { return shown == &ui_app_house; }
bool ui_app_playing(void) { return shown == &ui_app_music || shown == &ui_app_radio; } /* one place of the dock, with a switch between them */
#ifdef FOIL_TABLET
bool ui_app_hands(void) { return shown == &ui_app_paint || shown == &ui_app_piano; }
bool ui_app_setting(void) { return shown == ui_app_set_page(); }
#endif

void ui_app_screen(void)
{
    stands = shown;
    modes = NULL;
    ui_wide_head_till(NULL);
    shown->screen();
    /* On the wide screen the ways are always in the corner, so that they stay in place from one to the next. */
    if (modes && ui_wide_key()) lv_obj_align_to(ui_wide_key(), modes, LV_ALIGN_OUT_LEFT_MID, -10, 0);
    if (modes) ui_wide_head_till(ui_wide_key() ? ui_wide_key() : modes);
}

void ui_app_key(int n)
{
    if (n >= UI_WAY) {
        show(RING[place_of(shown)].way[n - UI_WAY]);
#ifdef FOIL_TABLET
        if (ui_wide()) return ui_turn();
#endif
        ui_again();
    } else if (shown->key) {
        shown->key(n);
    }
}

static int64_t first; /* the earliest anything wants the device awake */

/* Every app there is, on the ring or not. */
static void each(void (*visit)(const ui_app_t *app, bool showing), bool showing)
{
    for (int i = 0; i < PLACES * WAYS; i++) {
        const ui_app_t *app = RING[i / WAYS].way[i % WAYS];
        if (app) visit(app, showing && app == shown);
    }
    visit(&ui_app_remind, showing && shown == &ui_app_remind);
    visit(&ui_app_light, showing && shown == &ui_app_light);
    visit(&ui_app_dice, showing && shown == &ui_app_dice);
#ifdef FOIL_TABLET
    visit(&ui_app_own, showing && shown == &ui_app_own);
#endif
    visit(&ui_app_chat, showing && shown == &ui_app_chat);
    /* A page of the settings that is made like an app, while it is open. */
#ifdef FOIL_TABLET
    if (shown == &ui_app_own) return;
#endif
    if (showing && shown != &ui_app_chat && shown != &ui_app_light && shown != &ui_app_dice && place_of(shown) < 0) visit(shown, true);
}

static void tick(const ui_app_t *app, bool showing)
{
    if (app->tick) app->tick(showing);
}

static void due(const ui_app_t *app, bool showing)
{
    (void) showing;
    const int64_t when = app->due ? app->due() : 0;
    if (when && (!first || when < first)) first = when;
}

void ui_apps_tick(bool showing)
{
    showing = showing && stands == shown;
    if (armed && (!showing || lv_tick_elaps(armed_at) > 3000)) {
        armed = false;
        if (showing) ui_again();
    }
    each(tick, showing);
}

int64_t ui_apps_due(void)
{
    first = 0;
    each(due, false);
    return first;
}

/* A game owns the speaker while it is open, so then the screen alone calls. */
void ui_app_call(void)
{
    foil_rec_stop(false);
    foil_music_quiet();
    foil_chime(CHIME_CALL);
}

void ui_app_ring(const ui_app_t *app)
{
    show(app);
    lv_display_trigger_activity(NULL);
#ifdef FOIL_TABLET
    if (ui_wide() && ui_now() == S_APP) return ui_turn();
#endif
    if (ui_now() == S_APP) ui_again();
    else ui_go(S_APP);
    ui_app_call();
}

void ui_span_words(int64_t us, char *out, int size)
{
    const int seconds = (int) ((us + 999999) / 1000000);
    snprintf(out, size, "%02d:%02d", seconds / 60 % 100, seconds % 60);
}
