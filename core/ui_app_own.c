/* Setting up a widget with something from the web (own.h): one that is known to answer, or an address, then which value of its answer, and what it is called. */
#ifdef FOIL_TABLET

#include <stdio.h>
#include <string.h>

#include "own.h"
#include "ui_kit.h"

enum { K_FIELD = 0, K_ASK = 20, K_CLEAR, K_SHARE, K_CHOICE = 100, CHOICES = 40, K_READY = 200 };
static int which;
static foil_own_field_t typing;
static int seen;
static bool is_refused;

void ui_own_show(int index)
{
    which = index;
    is_refused = false;
    if (foil_own_get(index, FOIL_OWN_URL)[0]) foil_own_ask(index);
    ui_app_show(&ui_app_own);
}

static void typed(const char *text)
{
    is_refused = !foil_own_set(which, typing, text);
    if (!is_refused && typing != FOIL_OWN_NAME && typing != FOIL_OWN_UNIT) foil_own_ask(which);
    ui_app_show(&ui_app_own);
}

static void typed_share(const char *text)
{
    is_refused = text[0] && !foil_own_take_share(which, text);
    if (!is_refused && text[0]) foil_own_ask(which);
    ui_app_show(&ui_app_own);
}

static void key(int n)
{
    static const char *const TITLES[FOIL_OWN_FIELDS] = {"Web address", "Path of the value", "Name", "Unit", "Token"};
    char path[96], value[80];
    if (n >= K_READY) {
        const char *group, *name = foil_own_ready(n - K_READY, &group, path, sizeof path);
        if (!name) return;
        foil_own_take_ready(which, n - K_READY, ui_word(name));
        foil_own_ask(which);
        ui_again();
    } else if (n >= K_CHOICE) {
        if (foil_own_choice(which, n - K_CHOICE, path, sizeof path, value, sizeof value)) foil_own_set(which, FOIL_OWN_PATH, path);
        ui_again();
    } else if (n == K_SHARE) {
        ui_keys_begin_long("Stock code", "", typed_share);
        ui_keys_english();
        ui_go(S_KEYS);
    } else if (n == K_ASK) {
        foil_own_ask(which);
        ui_again();
    } else if (n == K_CLEAR) {
        if (ui_app_sure()) foil_own_clear(which);
        ui_again();
    } else if (n < FOIL_OWN_FIELDS) {
        typing = (foil_own_field_t) n;
        const bool is_words = n == FOIL_OWN_NAME || n == FOIL_OWN_UNIT;
        ui_keys_begin_long(TITLES[n], n == FOIL_OWN_TOKEN ? "" : foil_own_get(which, typing), typed);
        if (!is_words) ui_keys_english();
        ui_go(S_KEYS);
    }
}

/* What was typed is shown as it is; what is ours to say is looked up. */
static void field(lv_obj_t *l, const lv_image_dsc_t *image, const char *title, foil_own_field_t f, const char *none)
{
    const char *has = f == FOIL_OWN_TOKEN && foil_own_get(which, f)[0] ? ui_word("Set") : foil_own_get(which, f);
    ui_lead(image);
    UI_AS_IS(ui_row(l, ui_word(title), has[0] ? has : ui_word(none), ACT(A_TOOL, K_FIELD + f)));
}

static void screen(void)
{
    static const char *const STATES[] = {"", "Asking", "", "Pick a value below", "The server refused", "Not reachable"};
    char head[40], path[96], value[80], words[120];
    seen = foil_own_seen();
    snprintf(head, sizeof head, "%s %d", ui_word("From the web"), which + 1);
    lv_obj_t *l;
    UI_AS_IS(l = ui_list(head));
    const foil_own_state_t state = foil_own_state(which);
    if (state != FOIL_OWN_UNSET) {
        field(l, &foil_icon_globe, "Web address", FOIL_OWN_URL, is_refused ? "That is no address" : "Tap to type");
        field(l, &foil_icon_note, "Name", FOIL_OWN_NAME, "None");
        field(l, &foil_icon_count, "Unit", FOIL_OWN_UNIT, "None");
        field(l, &foil_icon_keys, "Token", FOIL_OWN_TOKEN, "None");
        field(l, &foil_icon_aim, "Path of the value", FOIL_OWN_PATH, "None");
        snprintf(words, sizeof words, "%s%s", state == FOIL_OWN_READY ? foil_own_value(which) : ui_word(STATES[state]), state == FOIL_OWN_READY ? foil_own_get(which, FOIL_OWN_UNIT) : "");
        for (char *c = words; (c = strchr(c, '\n'));) *c = ' ';
        ui_lead(&foil_icon_again);
        UI_AS_IS(ui_row(l, ui_word("Now"), words, ACT(A_TOOL, K_ASK)));
        if (foil_own_choice(which, 0, path, sizeof path, value, sizeof value)) {
            ui_section(l, "Pick what to show");
            for (int i = 0; i < CHOICES && foil_own_choice(which, i, path, sizeof path, value, sizeof value); i++) {
                lv_obj_t *r;
                UI_AS_IS(r = ui_row_switch(l, path, !strcmp(path, foil_own_get(which, FOIL_OWN_PATH)), ACT(A_TOOL, K_CHOICE + i)));
                if (!ui_wide()) continue;
                lv_obj_t *v = lv_label_create(lv_obj_get_child(r, 0));
                lv_label_set_text(v, value);
                lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_size(v, lv_pct(100), lv_font_get_line_height(&foil_text_20));
                lv_obj_set_style_text_font(v, &foil_text_20, 0);
                lv_obj_set_style_text_color(v, lv_color_hex(ui.T->quiet), 0);
                lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 0);
            }
        }
        ui_app_trash(K_CLEAR);
    } else {
        static const lv_image_dsc_t *const ICONS[] = {&foil_icon_sky, &foil_icon_bars, &foil_icon_bars, &foil_icon_world, &foil_icon_note, &foil_icon_cal, &foil_icon_games};
        const char *group, *name;
        size_t groups = 0;
        for (int i = 0; (name = foil_own_ready(i, &group, path, sizeof path)); i++) {
            if (group) ui_section(l, group), groups++;
            if (group && !strcmp(group, "Stocks")) {
                ui_lead(&foil_icon_search);
                ui_row(l, "Any stock by its code", "Samsung 005930, Apple AAPL", ACT(A_TOOL, K_SHARE));
            }
            ui_lead(ICONS[(groups - 1) % (sizeof ICONS / sizeof *ICONS)]);
            UI_AS_IS(ui_row(l, ui_word(name), path, ACT(A_TOOL, K_READY + i)));
        }
        ui_section(l, "An address of your own");
        field(l, &foil_icon_globe, "Web address", FOIL_OWN_URL, is_refused ? "That is no address" : "Tap to type");
    }
}

static void tick(bool showing)
{
    foil_own_tick();
    if (showing && seen != foil_own_seen()) ui_again();
}

const ui_app_t ui_app_own = {.image = &foil_icon_globe, .name = "From the web", .screen = screen, .key = key, .tick = tick};

#endif
