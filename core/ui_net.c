/*
 * Getting online and into the store, without a keyboard. The store is the one way in:
 * it shows whichever step is still missing (Wi-Fi from a phone, then the hub by QR code)
 * and turns into the list of games once both are done. Without a network the rest of
 * the device works from what it already holds.
 */
#include <stdio.h>
#include <string.h>

#include "art.h"
#include "chime.h"
#include "hub_art.h"
#include "hub_blue.h"
#include "hub_chat.h"
#include "net_console.h"
#include "rom.h"
#include "ui_kit.h"

static lv_obj_t *rim;
static int stamp_shown;

/* The page of a game shows its download on the same ring. */
void ui_net_rim(void) { rim = foil_store_getting() >= 0 ? ui_rim(foil_store_progress()) : NULL; }

/* Everything a network screen is drawn from, folded into one number. */
static int stamp(void)
{
#ifdef FOIL_TABLET
    if (ui_now() == S_BLUE) return ui_pad_stamp();
#endif
    return (int) foil_wifi_state() | (int) foil_hub_state() << 4 | (int) foil_store_state() << 8 |
           (foil_store_getting() + 1) << 12 | foil_store_count() << 20 | (int) foil_blue_state() << 28;
}

/* Called before it reads: what changes while it is drawn is still seen as new. */
void ui_net_seen(void) { stamp_shown = stamp(); }

bool ui_net_busy(void)
{
    const screen_t s = ui_now();
    if (foil_store_getting() >= 0 || ui_send_busy() || ui_house_asks()) return true;
    /* A list on its way ends with the network, and that goes to sleep with the glass. It fails by itself in the end. */
    if ((s == S_STORE || s == S_SHOP) && foil_store_state() == FOIL_STORE_LOADING) return true;
    if (s == S_SET || s == S_VERSION) {
        /* Whoever asked for the newest version is watching for the answer, and then for how far it has come. */
        foil_update_t u;
        foil_update_state(&u);
        return u.checking || u.progress >= 0;
    }
    if (s == S_APP && foil_chat_state() == FOIL_CHAT_ASKING) return true;
    if (s == S_BLUE) return foil_blue_state() == FOIL_BLUE_PAIRING || foil_blue_state() == FOIL_BLUE_ASKING;
    if (s != S_STORE && s != S_WIFI && s != S_HUB) return false;
    return foil_wifi_state() == FOIL_WIFI_SETUP || foil_wifi_state() == FOIL_WIFI_JOINING ||
           foil_hub_state() == FOIL_HUB_WAITING || foil_hub_state() == FOIL_HUB_ASKING;
}

void ui_qr(const char *data, int y, int size)
{
    lv_obj_t *card = ui_box(ui.root, (BASE - size - 28) / 2, y, size + 28, size + 28, 0xffffff, R_LARGE);
    lv_obj_t *code = lv_qrcode_create(card);
    lv_qrcode_set_size(code, P(size));
    lv_qrcode_set_dark_color(code, C(INK));
    lv_qrcode_set_light_color(code, C(0xffffff));
    lv_qrcode_update(code, data, (uint32_t) strlen(data));
    lv_obj_center(code);
}

static void title(const char *words) { ui_head(words); }

/* A list kept on the device can be looked through while the network is away or still on its way. */
static bool can_browse(void)
{
    const foil_wifi_state_t wifi = foil_wifi_state();
    const foil_hub_state_t hub = foil_hub_state();
    return foil_store_state() == FOIL_STORE_READY && foil_store_count() > 0 &&
           (wifi == FOIL_WIFI_UP || wifi == FOIL_WIFI_JOINING || wifi == FOIL_WIFI_FAILED || wifi == FOIL_WIFI_OFF) &&
           (hub == FOIL_HUB_READY || hub == FOIL_HUB_UNREACHABLE);
}

/* A picture that stands for the whole screen sits in a ring. */
static void ringed(const lv_image_dsc_t *image, int y, uint32_t color)
{
    lv_obj_t *ring = ui_box(ui.root, BASE / 2 - 32, y, 64, 64, ui.T->paper, R_PILL);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(ui.T->line), 0);
    lv_obj_center(ui_icon(ring, image, color));
}

static void waiting(const char *heading, const char *words)
{
    title(heading);
    ringed(&foil_icon_signal, 148, ui.T->ink);
    ui_spinner(BASE / 2 - 46, 134, 92);
    ui_words(244, 300, words, ui.T->quiet);
}

static void done(const char *heading, const char *name, const char *words)
{
    title(heading);
    lv_obj_t *mark = ui_box(ui.root, 193, 112, 80, 80, BUTTER, R_PILL);
    lv_obj_center(ui_icon(mark, &foil_icon_check, INK));
    UI_AS_IS(ui_line(206, 300, name, ui_font(29), ui.T->ink)); /* an address or a radio's name */
    ui_words(248, 300, words, ui.T->quiet);
}

/* When the radio is on, as three segments of one pill. */
static const char *const MODES[FOIL_WIFI_MODES] = {"Auto", "Always", "Turn off"};
static const char *const WHEN[FOIL_WIFI_MODES] = {"On only when needed,\nto save the battery", "Connected as long as\nthe screen is on", "Not connected until\nyou turn it on"};

/* What was asked for by hand did not work, and another was taken instead. */
static const char *missed(void)
{
    static char words[60];
    if (!foil_wifi_missed()[0]) return NULL;
    snprintf(words, sizeof words, ui_word("Could not join\n%s"), foil_wifi_missed());
    return words;
}

#ifdef FOIL_TABLET
/* On the tablet a page of the network has two halves: how it is now, and what can be done about it. */
enum { N_X = 34, N_Y = 94, N_FOOT = 28 /* as far from the line of the head as from the sides */, N_GAP = 16, N_KEY = 60, N_STEP = N_KEY + 10 };
typedef struct {
    int x, y, w, h;
} half_t;

static lv_obj_t *middle(lv_obj_t *on, const char *words, const lv_font_t *font, uint32_t color, int width)
{
    lv_obj_t *l = ui_text(on, words, font, color);
    lv_obj_set_width(l, width);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(l, 4, 0);
    return l;
}

static half_t wide_now(const lv_image_dsc_t *image, bool good, const char *name, bool is_word, const char *words)
{
    const bool tall = ui_tall();
    const int all = ui.page_w - 2 * N_X, high = ui.page_h - N_Y - N_FOOT;
    const int w = tall ? all : (all - N_GAP) / 2, h = tall ? 280 : high;
    lv_obj_t *card = ui_slab(ui.root, N_X, N_Y, w, h, ui.T->card, 16);
    lv_obj_t *stack = ui_group(card, 0);
    lv_obj_set_flex_flow(stack, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(stack, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(stack, 14, 0);
    lv_obj_t *mark = ui_slab(stack, 0, 0, 104, 104, good ? BUTTER : ui.T->line, LV_RADIUS_CIRCLE);
    lv_obj_center(ui_icon(mark, image, good ? INK : ui.T->ink));
    if (is_word) middle(stack, name, ui_font(26), ui.T->ink, w - 40);
    else UI_AS_IS(middle(stack, name, ui_font(26), ui.T->ink, w - 40)); /* an address or a radio's name */
    middle(stack, words, &foil_text_20, ui.T->quiet, w - 40);
    lv_obj_center(stack);
    return tall ? (half_t) {N_X, N_Y + h + N_GAP, w, high - h - N_GAP} : (half_t) {N_X + w + N_GAP, N_Y, w, h};
}

/* A key along the foot of the half; the next one stands over it. */
static void wide_key(half_t *at, const lv_image_dsc_t *image, const char *words, bool strong, void *action)
{
    lv_obj_t *k = ui_slab(ui.root, at->x, at->y + at->h - N_KEY, at->w, N_KEY, strong ? BUTTER : ui.T->card, 16);
    lv_obj_t *row = ui_group(k, 10);
    ui_icon(row, image, strong ? INK : ui.T->ink);
    ui_text(row, words, &foil_bold_25, strong ? INK : ui.T->ink);
    lv_obj_center(row);
    ui_press(k, strong ? BUTTER_DOWN : ui.T->quiet, action);
    at->h -= N_STEP;
}

static void wide_wifi(const char *head)
{
    const foil_wifi_state_t wifi = foil_wifi_state();
    const bool up = wifi == FOIL_WIFI_UP, off = wifi == FOIL_WIFI_OFF, known = up || off || wifi == FOIL_WIFI_ASLEEP;
    title(known ? "Wi-Fi" : head);
    half_t at = wide_now(off ? &foil_icon_cut : known ? &foil_icon_net : &foil_icon_signal, up,
                         known ? foil_wifi_name() : wifi == FOIL_WIFI_FAILED ? "Could not join Wi-Fi" : "Wi-Fi is needed", !known,
                         missed() ? missed() : up ? "Connected." : off ? "Off" : known ? "Asleep" :
                         wifi == FOIL_WIFI_FAILED ? "Check the password" : "Games on the device work without it");
    wide_key(&at, &foil_icon_plus, "Add Wi-Fi", !foil_wifi_spots(), ACT(A_WIFI_SETUP, 0));
    /* When it is on. */
    lv_obj_t *all = ui_slab(ui.root, at.x, at.y, at.w, 56, ui.T->card, 16);
    const int one = (at.w - 8) / FOIL_WIFI_MODES;
    for (int i = 0; i < FOIL_WIFI_MODES; i++) {
        const bool on = i == foil_settings.wifi;
        lv_obj_t *k = ui_slab(all, 4 + i * one, 4, one, 48, on ? BUTTER : ui.T->card, 13);
        if (!on) ui_press(k, ui.T->line, ACT(A_RADIO, i));
        lv_obj_center(ui_text(k, MODES[i], &foil_text_20, on ? INK : ui.T->ink));
    }
    lv_obj_set_pos(middle(ui.root, WHEN[foil_settings.wifi], &foil_text_20, ui.T->quiet, at.w), at.x, at.y + 66);
    /* The ones it knows, as many as there are. */
    lv_obj_t *l = ui_slab(ui.root, at.x, at.y + 132, at.w, at.h - 132, ui.T->paper, 16);
    lv_obj_set_style_bg_opa(l, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_OFF);
    char name[33];
    for (int i = 0; foil_wifi_spot(i, name); i++) {
        const bool here = !i && up;
        lv_obj_t *row = ui_slab(l, 0, i * N_STEP, at.w, N_KEY, ui.T->card, 16), *words;
        ui_press(row, ui.T->line, ACT(A_SPOT, i));
        lv_obj_align(ui_icon(row, &foil_icon_net, here ? ui.T->good : ui.T->quiet), LV_ALIGN_LEFT_MID, 16, 0);
        UI_AS_IS(words = ui_text(row, name, &foil_text_20, ui.T->ink));
        lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(words, at.w - 64 - (here ? 120 : 20), lv_font_get_line_height(&foil_text_20));
        lv_obj_align(words, LV_ALIGN_LEFT_MID, 60, 0);
        if (here) lv_obj_align(ui_text(row, "Connected", &foil_text_20, ui.T->quiet), LV_ALIGN_RIGHT_MID, -18, 0);
    }
}

static void wide_hub(void)
{
    static const struct {
        const lv_image_dsc_t *image;
        const char *words;
    } GIVES[] = {{&foil_icon_store, "Games, apps and music\nfrom the store"}, {&foil_icon_save, "A copy of every save"}, {&foil_icon_again, "New versions of the device"}};
    const foil_hub_state_t hub = foil_hub_state();
    const bool ready = hub == FOIL_HUB_READY, none = hub == FOIL_HUB_NONE, named = foil_hub_address()[0];
    title("Hub");
    half_t at = wide_now(ready ? &foil_icon_check : &foil_icon_link, ready,
                         ready || (none && named) ? foil_hub_address() : none ? "No hub address" : hub == FOIL_HUB_DENIED ? "Pairing was refused" : "The hub is out of reach",
                         !(ready || (none && named)),
                         ready ? "This device is paired" : !none ? foil_hub_error() : named ? "Connect this device to the hub" : "Type the address of the hub\nyour games come from");
    if (ready) {
        wide_key(&at, &foil_icon_stop, "Disconnect", false, ACT(A_HUB_FORGET, 0));
        wide_key(&at, &foil_icon_store, "Open store", true, ACT(A_GO, S_STORE));
    } else {
        wide_key(&at, &foil_icon_keys, named ? "Change address" : "Type address", !named, ACT(A_HUB_ADDRESS, 0));
        if (named) wide_key(&at, none ? &foil_icon_link : &foil_icon_again, none ? "Pair device" : "Try again", true, ACT(A_PAIR, 0));
    }
    lv_obj_t *card = ui_slab(ui.root, at.x, at.y, at.w, at.h, ui.T->card, 16);
    enum { MANY = sizeof GIVES / sizeof *GIVES };
    for (int i = 0; i < MANY; i++) {
        const int step = (at.h - 20) / MANY;
        lv_obj_t *row = ui_slab(card, 0, 10 + i * step, at.w, step, ui.T->card, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0); /* or it squares the corners of the card */
        lv_obj_t *mark = ui_slab(row, 0, 0, 48, 48, ui.T->line, 14);
        lv_obj_align(mark, LV_ALIGN_LEFT_MID, 20, 0);
        lv_obj_t *sign = ui_icon_duo(mark, GIVES[i].image);
        lv_image_set_scale(sign, 256 * 28 / GIVES[i].image->header.w); /* they come in sizes of their own */
        lv_obj_center(sign);
        lv_obj_t *words = ui_text(row, GIVES[i].words, &foil_text_20, ui.T->ink);
        lv_obj_set_width(words, at.w - 104);
        lv_obj_align(words, LV_ALIGN_LEFT_MID, 84, 0);
    }
}
#endif

static void radio_modes(int y)
{
    lv_obj_t *all = ui_box(ui.root, 73, y, 320, 56, ui.T->card, KEY_ROUND);
    for (int i = 0; i < FOIL_WIFI_MODES; i++) {
        const bool on = i == foil_settings.wifi;
        lv_obj_t *one = ui_box(all, 4 + i * 104, 4, 104, 48, on ? BUTTER : ui.T->card, KEY_ROUND);
        if (!on) ui_press(one, ui.T->line, ACT(A_RADIO, i));
        lv_obj_center(ui_text(one, MODES[i], &foil_text_20, on ? INK : ui.T->ink));
    }
}

/* A network is saved: whether it is on right now, and when it should be. */
static void saved_network(foil_wifi_state_t wifi)
{
    title("Wi-Fi");
    lv_obj_t *mark = ui_box(ui.root, 201, 92, 64, 64, wifi == FOIL_WIFI_UP ? BUTTER : ui.T->card, R_PILL);
    lv_obj_center(ui_icon(mark, wifi == FOIL_WIFI_OFF ? &foil_icon_cut : &foil_icon_net, wifi == FOIL_WIFI_UP ? INK : ui.T->quiet));
    UI_AS_IS(ui_line(168, 300, foil_wifi_name(), ui_font(29), ui.T->ink));
    ui_words(208, 300, wifi == FOIL_WIFI_UP ? "Connected." : wifi == FOIL_WIFI_ASLEEP ? "Asleep" : "Off", ui.T->quiet);
    radio_modes(244);
    ui_words(312, 300, missed() ? missed() : WHEN[foil_settings.wifi], ui.T->quiet);
    ui_lead(&foil_icon_net);
    ui_link(378, "Saved Wi-Fi", ACT(A_GO, S_SPOTS));
}

void ui_spots_screen(void)
{
    lv_obj_t *l = ui_list("Saved Wi-Fi");
    char name[33];
    for (int i = 0; foil_wifi_spot(i, name); i++) {
        const foil_wifi_state_t wifi = foil_wifi_state();
        ui_lead(&foil_icon_net);
        ui_row(l, name, i ? "" : wifi == FOIL_WIFI_UP ? "Connected" : wifi == FOIL_WIFI_JOINING ? "Connecting" : "", ACT(A_SPOT, i));
    }
    ui_lead(&foil_icon_plus);
    ui_row(l, "Add Wi-Fi", "", ACT(A_WIFI_SETUP, 0));
}

static char spot[33]; /* by name: the order changes while they are tried */

void ui_spot_pick(int index) { foil_wifi_spot(index, spot); }

void ui_spot_act(bool use)
{
    if (use) foil_net_join(spot, "");
    else foil_wifi_drop(spot);
}

void ui_spot_screen(void)
{
    const bool here = foil_wifi_state() == FOIL_WIFI_UP && !strcmp(spot, foil_wifi_name());
    title("Wi-Fi");
    ringed(&foil_icon_net, 104, here ? ui.T->good : ui.T->quiet);
    ui_line(184, 320, spot, ui_font(29), ui.T->ink);
    ui_words(224, 300, here ? "Connected." : "Joined by itself\nwhen it is near", ui.T->quiet);
    if (!here) {
        ui_lead(&foil_icon_net);
        ui_button(118, 300, 230, 60, "Join now", ACT(A_SPOT_USE, 0));
    }
    ui_lead(&foil_icon_trash);
    ui_link(376, "Remove", ACT(A_SPOT_DROP, 0));
}

void ui_wifi_screen(const char *head)
{
    rim = NULL;
#ifdef FOIL_TABLET
    if (ui_wide() && foil_wifi_state() != FOIL_WIFI_SETUP && foil_wifi_state() != FOIL_WIFI_JOINING) return wide_wifi(head);
#endif
    switch (foil_wifi_state()) {
    case FOIL_WIFI_SETUP:
        title("Wi-Fi setup");
        ui_qr(foil_wifi_setup_qr(), 86, 164);
        /* The phone's own camera: the hub's page has one too, which knows only the code of the next step. */
        char how[120];
        const char *page = foil_wifi_setup_page();
        snprintf(how, sizeof how, ui_word("Scan with the phone's own camera\nIf nothing opens, go to %s"), !strncmp(page, "http://", 7) ? page + 7 : page);
        ui_words(290, 330, how, ui.T->quiet);
        lv_obj_t *names = ui_group(ui.root, 6);
        UI_AS_IS(ui_chip(names, foil_wifi_setup_name(), ui.T->card, ui.T->ink), ui_chip(names, foil_wifi_setup_key(), ui.T->card, ui.T->quiet));
        lv_obj_set_flex_flow(names, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(names, P(4), 0);
        lv_obj_align(names, LV_ALIGN_TOP_MID, 0, ui.y + P(366));
        break;
    case FOIL_WIFI_JOINING: waiting(head, "Joining Wi-Fi"); break;
    case FOIL_WIFI_UP: case FOIL_WIFI_ASLEEP: case FOIL_WIFI_OFF: saved_network(foil_wifi_state()); break;
    default:
        title(head);
        ringed(&foil_icon_signal, 88, ui.T->quiet);
        ui_line(166, 320, foil_wifi_state() == FOIL_WIFI_FAILED ? "Could not join Wi-Fi" : "Wi-Fi is needed",
                &foil_bold_25, ui.T->ink);
        ui_words(208, 300, foil_wifi_state() == FOIL_WIFI_FAILED ? "Check the password" : "Pick one from the list", ui.T->quiet);
        ui_lead(&foil_icon_net);
        ui_button(108, 300, 250, 60, "Choose Wi-Fi", ACT(A_WIFI_SETUP, 0));
        if (foil_wifi_spots()) {
            ui_lead(&foil_icon_net);
            ui_link(378, "Saved Wi-Fi", ACT(A_GO, S_SPOTS));
        } else {
            ui_words(376, 260, "Games on the device work without it", ui.T->quiet);
        }
        break;
    }
}

const char *ui_blue_word(void)
{
    switch (foil_blue_state()) {
    case FOIL_BLUE_NONE: return "None";
    case FOIL_BLUE_PAIRING: case FOIL_BLUE_ASKING: return "Connecting";
    default: return foil_blue_here() ? "Connected" : foil_blue_known() ? "Paired" : "Not connected";
    }
}

void ui_blue_act(int which)
{
    switch (which) {
    case BLUE_PAIR: foil_blue_pair(); break;
    case BLUE_ASK: foil_blue_ask(); break;
    case BLUE_FORGET: foil_blue_forget(); break;
    default: foil_blue_stop(); break;
    }
}

/* A picture, a line, two quiet lines and one thing to press. */
static void blue_offer(const char *line, const char *words, const char *press, int which)
{
    title("Bluetooth");
    ringed(&foil_icon_blue, 88, ui.T->quiet);
    ui_line(166, 340, line, &foil_bold_25, ui.T->ink);
    ui_words(208, 320, words, ui.T->quiet);
    ui_lead(&foil_icon_phone);
    ui_button(108, 300, 250, 60, press, ACT(A_BLUE, which));
}

void ui_blue_screen(void)
{
    rim = NULL;
    switch (foil_blue_state()) {
    case FOIL_BLUE_PAIRING:
        title("Pair by Bluetooth");
        ringed(&foil_icon_blue, 104, ui.T->ink);
        ui_spinner(BASE / 2 - 46, 90, 92);
        UI_AS_IS(ui_line(200, 340, foil_blue_name(), &foil_bold_25, ui.T->ink));
        ui_words(244, 340, "Open Bluetooth in the phone's\nSettings and tap this name", ui.T->quiet);
        ui_words(312, 300, "Allow pairing\nwhen it asks", ui.T->quiet);
        ui_lead(&foil_icon_stop);
        ui_link(380, "Cancel", ACT(A_BLUE, BLUE_STOP));
        break;
    case FOIL_BLUE_ASKING:
        title("Bluetooth");
        ringed(&foil_icon_blue, 148, ui.T->ink);
        ui_spinner(BASE / 2 - 46, 134, 92);
        ui_words(244, 300, foil_blue_alone() ? "Asking the phone the time.\nWi-Fi is off until then" : "Asking the phone the time", ui.T->quiet);
        break;
    case FOIL_BLUE_IDLE:
        done("Bluetooth", foil_blue_told() ? ui_word("The clock is set") : ui_word("Paired with a phone"), "Set again at every start");
        ui_lead(&foil_icon_clock);
        ui_button(118, 300, 230, 60, "Sync time", ACT(A_BLUE, BLUE_ASK));
        ui_lead(&foil_icon_stop);
        ui_link(372, "Forget the phone", ACT(A_BLUE, BLUE_FORGET));
        break;
    case FOIL_BLUE_LOST:
        blue_offer("No time came", "Turn on the phone's Bluetooth\nand keep it close", "Try again", foil_blue_known() ? BLUE_ASK : BLUE_PAIR);
        if (!foil_blue_known()) break;
        ui_lead(&foil_icon_again);
        ui_link(372, "Pair anew", ACT(A_BLUE, BLUE_PAIR));
        break;
    case FOIL_BLUE_NONE:
        title("Bluetooth");
        ringed(&foil_icon_blue, 148, ui.T->quiet);
        ui_words(244, 300, "This device has no Bluetooth", ui.T->quiet);
        break;
    default:
        blue_offer("Pair your phone", foil_blue_alone() ? "It tells the device the time.\nWi-Fi is off while pairing" : "It tells the device the time,\nno Wi-Fi needed", "Pair", BLUE_PAIR);
        break;
    }
}

static void hub_typed(const char *text)
{
    foil_hub_set_address(text);
    if (foil_hub_address()[0]) foil_hub_pair_begin();
    ui_go(S_HUB);
}

void ui_hub_type(void)
{
    ui_keys_begin_latin("Hub address", foil_hub_address(), hub_typed);
    ui_go(S_KEYS);
}

void ui_hub_screen(void)
{
    rim = NULL;
    if (foil_wifi_state() != FOIL_WIFI_UP) return ui_wifi_screen("Hub");
#ifdef FOIL_TABLET
    if (ui_wide() && foil_hub_state() != FOIL_HUB_ASKING && foil_hub_state() != FOIL_HUB_WAITING) return wide_hub();
#endif
    switch (foil_hub_state()) {
    case FOIL_HUB_ASKING: waiting("Hub", "Asking the hub"); break;
    case FOIL_HUB_WAITING:
        title("Pair device");
        ui_qr(foil_hub_pair_qr(), 90, 168);
        ui_words(296, 300, "Scan with your phone to allow", ui.T->quiet);
        lv_obj_align(ui_text(ui.root, foil_hub_pair_code(), ui_font(42), ui.T->ink), LV_ALIGN_TOP_MID, 0, ui.y + P(332));
        ui_lead(&foil_icon_stop);
        ui_link(394, "Cancel", ACT(A_HUB_FORGET, 0));
        break;
    case FOIL_HUB_READY:
        done("Hub", foil_hub_address(), "This device is paired");
        ui_lead(&foil_icon_store);
        ui_button(118, 300, 230, 60, "Open store", ACT(A_GO, S_STORE));
        ui_lead(&foil_icon_stop);
        ui_link(372, "Disconnect", ACT(A_HUB_FORGET, 0));
        break;
    case FOIL_HUB_NONE:
        title("Hub");
        if (!foil_hub_address()[0]) {
            ui_line(160, 320, "No hub address", &foil_bold_25, ui.T->ink);
            ui_words(202, 300, "Type the address of the hub\nyour games come from", ui.T->quiet);
            ui_lead(&foil_icon_keys);
            ui_button(118, 300, 230, 60, "Type address", ACT(A_HUB_ADDRESS, 0));
            ui_lead(&foil_icon_phone);
            ui_link(372, "Set up by phone", ACT(A_WIFI_SETUP, 0));
            break;
        }
        ui_line(160, 320, "Connect this device to the hub", &foil_bold_25, ui.T->ink);
        lv_obj_align(ui_chip(ui.root, foil_hub_address(), ui.T->card, ui.T->quiet), LV_ALIGN_TOP_MID, 0, ui.y + P(208));
        ui_lead(&foil_icon_link);
        ui_button(128, 300, 210, 60, "Pair device", ACT(A_PAIR, 0));
        ui_link(372, "Change address", ACT(A_HUB_ADDRESS, 0));
        break;
    default:
        title("Hub");
        ui_line(160, 320, foil_hub_state() == FOIL_HUB_DENIED ? "Pairing was refused" : "The hub is out of reach", &foil_bold_25,
                ui.T->ink);
        ui_words(202, 300, foil_hub_error(), ui.T->quiet);
        ui_lead(&foil_icon_again);
        ui_button(128, 300, 210, 60, "Try again", ACT(A_PAIR, 0));
        ui_link(372, "Change address", ACT(A_HUB_ADDRESS, 0));
        break;
    }
}

/* What the hub can hold that this device can run. */
static const struct {
    const char *id, *name;
    const lv_image_dsc_t *image;
} SYSTEMS[] = {{"gb", "Game Boy", &foil_sys_gb}, {"gbc", "Game Boy Color", &foil_sys_gbc}, {"nes", "NES", &foil_sys_nes}, {"apps", "Apps", &foil_sys_apps}, {"music", "Music", &foil_sys_music}};
enum { SYSTEM_COUNT = sizeof SYSTEMS / sizeof *SYSTEMS };
static int shop; /* which of them is open */
static int page, art_seen;

void ui_shop_pick(int system)
{
    shop = system >= 0 && system < SYSTEM_COUNT ? system : 0;
    page = 0;
    foil_store_open(SYSTEMS[shop].id, "");
}

void ui_shop_tools(void)
{
    for (int i = 0; i < SYSTEM_COUNT; i++) if (!strcmp(SYSTEMS[i].id, "apps")) ui_shop_pick(i);
}

/* -1 is every system at once, which is what a search from the store's first screen asks. */
static const char *shop_id(void) { return shop < 0 ? "*" : SYSTEMS[shop].id; }

static void found(const char *text)
{
    page = 0;
    /* Searching everything for nothing would be the whole hub: that goes back to the systems. */
    if (shop < 0 && !text[0]) return ui_go(S_STORE);
    foil_store_open(shop_id(), text);
    ui_go(S_SHOP);
}

void ui_store_find(void)
{
    shop = -1;
    ui_keys_begin("Search", "", found);
    ui_go(S_KEYS);
}

void ui_shop_find(int clear)
{
    if (clear) {
        page = 0;
        if (shop < 0) return ui_go(S_STORE);
        foil_store_open(shop_id(), "");
        ui_again();
        return;
    }
    ui_keys_begin("Search", foil_store_query(), found);
    ui_go(S_KEYS);
}

/*
 * The store's first page. The upper half of the rim holds the systems, the middle says which
 * one is picked and leads to all of its games, and under it lies a shelf of a few of them:
 * the best rated or the newest, three at a time. The dial turns the systems, a swipe the shelf.
 */
enum { ON_SHELF = 3, SHELF_SIDE = 106, SHELF_STEP = 116 };
static int store_at, shelf_at;
static foil_order_t shelf_order = FOIL_BY_RATING;

void ui_store_step(int by)
{
    store_at = (store_at + by + SYSTEM_COUNT) % SYSTEM_COUNT;
    shelf_at = 0;
    ui_again();
}

/* True when the press picked a system and there is nothing to open yet. */
bool ui_store_choose(int system)
{
    if (system == store_at || system < 0 || system >= SYSTEM_COUNT) return false;
    store_at = system;
    shelf_at = 0;
    ui_again();
    return true;
}

void ui_store_kind(int newest)
{
    shelf_order = newest ? FOIL_BY_AGE : FOIL_BY_RATING;
    shelf_at = 0;
    ui_again();
}

/* What the shelf holds: the hub's games, or when it has none, those already on this device. */
static int own_games(int nth)
{
    int found = 0;
    for (int i = 0; i < foil_game_count; i++) {
        const char *system = foil_games[i].system, *id = SYSTEMS[store_at].id;
        const bool color = strstr(foil_games[i].file, ".gbc") != NULL;
        if (strcmp(system, !strcmp(id, "gbc") ? "gb" : id) || (!strcmp(system, "gb") && color != !strcmp(id, "gbc"))) continue;
        if (found++ == nth) return i;
    }
    return nth < 0 ? found : -1;
}

static bool shelf_ready(void) { return !strcmp(foil_store_system(), SYSTEMS[store_at].id) && foil_store_order() == shelf_order && !foil_store_query()[0]; }

static int shelf_count(void) { return foil_store_count() ? foil_store_count() : own_games(-1); }

void ui_store_shelf(int by)
{
    const int pages = (shelf_count() + ON_SHELF - 1) / ON_SHELF;
    if (pages < 2) return;
    shelf_at = (shelf_at + by + pages) % pages;
    ui_again();
}

enum { SHELF_TOP = 200 };
static void shelf_game(int slot, int x)
{
    foil_game_t g = {0};
    const foil_store_item_t *item = foil_store_count() ? foil_store_item(slot) : NULL;
    const int own = item ? -1 : own_games(slot);
    if (item) {
        snprintf(g.name, sizeof g.name, "%s", item->name);
        snprintf(g.file, sizeof g.file, "%s", item->file);
    } else {
        g = foil_games[own];
    }
    lv_obj_t *poster = ui_tile(ui.root, &g, x, SHELF_TOP, SHELF_SIDE, 46);
    ui_press(poster, ui.T->line, item ? ACT(A_ITEM, slot) : ACT(A_DETAIL, own));
    if (!ui_tile_art(poster, g.file) && item) {
        foil_art_want(item->file, item->id);
        if (foil_art_waiting(item->file)) ui_spinner(x + SHELF_SIDE / 2 - 20, SHELF_TOP + SHELF_SIDE / 2 - 20, 40);
    }
    if (!item || item->have) {
        const bool newer = item && item->newer;
        lv_obj_t *here = ui_box(poster, SHELF_SIDE - 36, SHELF_SIDE - 36, 30, 30, newer ? BUTTER : ui.T->card, R_PILL);
        lv_obj_add_flag(here, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_center(ui_icon(here, newer ? &foil_icon_again : &foil_icon_check, newer ? INK : ui.T->good));
    }
    lv_obj_t *name;
    UI_AS_IS(name = ui_text(ui.root, g.name, &foil_text_20, ui.T->ink));
    lv_obj_set_pos(name, ui.x + P(x), ui.y + P(SHELF_TOP + SHELF_SIDE + 6));
    lv_obj_set_size(name, P(SHELF_SIDE), lv_font_get_line_height(&foil_text_20));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
}

static bool music(int system) { return system >= 0 && !strcmp(SYSTEMS[system].id, "music"); }
static bool tools(int system) { return system >= 0 && !strcmp(SYSTEMS[system].id, "apps"); }
static bool repair(int system) { return system >= 0 && (tools(system) || music(system)) && foil_store_repair(); }

static void small_button(lv_obj_t *in, bool on, const char *words, void *action)
{
    lv_obj_t *b = ui_box(in, 0, 0, 96, 40, on ? BUTTER : ui.T->card, R_PILL);
    lv_obj_set_width(b, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(b, P(16), 0);
    ui_press(b, on ? BUTTER_DOWN : ui.T->line, action);
    lv_obj_center(ui_text(b, words, &foil_text_20, on ? INK : ui.T->ink));
}

/* Which come first: two words and no more, the one that holds is underlined. */
static void order_word(lv_obj_t *in, bool on, const char *words, void *action)
{
    lv_obj_t *t = ui_text(in, words, &foil_text_20, on ? ui.T->ink : ui.T->quiet);
    if (on) lv_obj_set_style_text_decor(t, LV_TEXT_DECOR_UNDERLINE, 0);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(t, P(12));
    lv_obj_add_event_cb(t, ui_on_action, LV_EVENT_CLICKED, action);
}

void ui_store_screen(void)
{
    /* One shelf at a time: the picked one, and faint beside it the two a swipe or a press leads to. */
    static const struct { int16_t x, y, side; } PLACE[] = {{116, 92, 64}, {233, 62, 88}, {350, 92, 64}};
    enum { PLACES = sizeof PLACE / sizeof *PLACE };
    rim = NULL;
    if (!shelf_ready()) foil_store_shelf(SYSTEMS[store_at].id, shelf_order);
    if (!shelf_ready() || !can_browse()) {
        if (foil_wifi_state() != FOIL_WIFI_UP) return ui_wifi_screen("Store");
        if (foil_hub_state() != FOIL_HUB_READY) return ui_hub_screen();
    }
    art_seen = foil_art_arrivals();
    /* A change of shelf waits for a game on its way; until then there is nothing of it to show. */
    const bool ready = shelf_ready() && foil_store_state() == FOIL_STORE_READY, failed = shelf_ready() && foil_store_state() == FOIL_STORE_FAILED;
    for (int at = 0; at < PLACES; at++) {
        const int i = (store_at + at - PLACES / 2 + SYSTEM_COUNT) % SYSTEM_COUNT;
        const bool on = i == store_at;
        const int side = PLACE[at].side;
        lv_obj_t *disc = ui_box(ui.root, PLACE[at].x - side / 2, PLACE[at].y - side / 2, side, side, on ? BUTTER : ui.T->paper, R_PILL);
        ui_press(disc, on ? BUTTER_DOWN : ui.T->card, ACT(A_SHOP, i));
        lv_obj_t *mark = ui_picture(disc, SYSTEMS[i].image);
        lv_obj_center(mark);
        if (!on) lv_obj_set_style_opa(mark, LV_OPA_60, 0);
    }
    ui_line(114, 230, SYSTEMS[store_at].name, &foil_bold_25, ui.T->ink);
    if (shelf_ready() && !repair(store_at)) {
        /* All of the shelf, under the few that stand on it. */
        lv_obj_t *all = ui_box(ui.root, 0, 0, 100, 44, ui.T->card, R_PILL);
        lv_obj_set_width(all, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_hor(all, P(22), 0);
        ui_press(all, BUTTER, ACT(A_SHOP, store_at));
        lv_obj_set_ext_click_area(all, P(8));
        char words[48];
        if (ready && foil_store_total()) snprintf(words, sizeof words, ui_word("List %d"), foil_store_total());
        else snprintf(words, sizeof words, "%s", ui_word("List"));
        lv_obj_center(ui_text(all, words, &foil_text_20, ui.T->ink));
        lv_obj_align(all, LV_ALIGN_TOP_MID, 0, ui.y + P(362));
    }

    const bool again = repair(store_at);
    const int count = again ? own_games(-1) : ready ? shelf_count() : 0;
    if (again) {
        lv_obj_t *line = ui_group(ui.root, 8);
        small_button(line, true, "Pair again", ACT(A_PAIR, 1));
        lv_obj_align(line, LV_ALIGN_TOP_MID, 0, ui.y + P(count ? 150 : 330));
        if (!count) ui_words(232, 300, "Pair with the hub once more\nto get homebrew", ui.T->quiet);
    } else if (ready && foil_store_count()) {
        lv_obj_t *kinds = ui_group(ui.root, 26);
        order_word(kinds, shelf_order == FOIL_BY_RATING, "Top rated", ACT(A_SHELF, 0));
        order_word(kinds, shelf_order == FOIL_BY_AGE, music(store_at) ? "New songs" : tools(store_at) ? "New apps" : "New", ACT(A_SHELF, 1));
        lv_obj_align(kinds, LV_ALIGN_TOP_MID, 0, ui.y + P(152));
    } else if (count) {
        ui_line(158, 300, "On this device", &foil_text_20, ui.T->quiet);
    }
    if (foil_store_getting() >= 0) rim = ui_rim(foil_store_progress());
    if (!count && !again) {
        if (!ready && !failed) ui_spinner(BASE / 2 - 28, 262, 56);
        ui_words(ready || failed ? 268 : 336, 300, failed ? "The list did not arrive" : ready ? music(store_at) ? "The hub has no songs\nfor you yet" : tools(store_at) ? "The hub has no apps\nfor you yet" : "Add Game Boy or custom\ngames on the hub" : foil_store_getting() >= 0 ? "The list loads when\nthe download is done" : "Getting the list", ui.T->quiet);
    }
    const int pages = (count + ON_SHELF - 1) / ON_SHELF;
    if (shelf_at >= pages) shelf_at = 0;
    const int here = count - shelf_at * ON_SHELF < ON_SHELF ? count - shelf_at * ON_SHELF : ON_SHELF;
    for (int i = 0; i < here; i++) shelf_game(shelf_at * ON_SHELF + i, BASE / 2 - SHELF_SIDE / 2 - (here - 1) * SHELF_STEP / 2 + i * SHELF_STEP);
    /* The right rim looks through every system at once. */
    ui_rim_tab(false, &foil_icon_search, ACT(A_FIND, 2));
}

/*
 * The games of a system come four to a page, two by two, not as one long scroll: a page
 * turns at once and only the four posters in sight are held.
 */
enum { PER_PAGE = 4, CELL_W = 150, CELL_H = 150, CELL_GAP = 8, CELL_TOP = 79, POSTER = 100 };

static int pages(void) { return (foil_store_count() + PER_PAGE - 1) / PER_PAGE; }

void ui_shop_page(int by)
{
    const int to = page + by;
    if (ui_now() != S_SHOP || to < 0 || to >= pages()) return;
    page = to;
    ui_again();
}

/* One game: its poster with what a press does marked in its corner, and its name on two lines. */
static void card(int slot, int i, int getting)
{
    const foil_store_item_t *item = foil_store_item(i);
    foil_game_t g = {0};
    snprintf(g.name, sizeof g.name, "%s", item->name);
    const int x = BASE / 2 + (slot % 2 ? CELL_GAP / 2 : -CELL_GAP / 2 - CELL_W), y = CELL_TOP + slot / 2 * (CELL_H + CELL_GAP);
    /* No card round it: the page is the screen cut in four through its middle. */
    lv_obj_t *r = ui_box(ui.root, x, y, CELL_W, CELL_H, ui.T->paper, R_CARD);
    const bool mine = i == getting, free_now = getting < 0 && (!item->have || item->newer);
    /* A press opens the game's own page; getting it is asked for there. */
    ui_press(r, ui.T->line, ACT(A_ITEM, i));
    lv_obj_t *poster = ui_tile(r, &g, (CELL_W - POSTER) / 2, 8, POSTER, 46);
    lv_obj_add_flag(poster, LV_OBJ_FLAG_EVENT_BUBBLE);
    if (!ui_tile_art(poster, item->file)) {
        foil_art_want(item->file, item->id);
        /* A poster on its way turns a small ring over the letter; one the hub does not have leaves the letter alone. */
        if (foil_art_waiting(item->file)) ui_spinner(x + CELL_W / 2 - 20, y + 8 + POSTER / 2 - 20, 40);
    }
    lv_obj_t *mark = ui_box(r, (CELL_W + POSTER) / 2 - 22, 8 + POSTER - 36, 38, 38, mine || free_now ? BUTTER : ui.T->card, R_PILL);
    lv_obj_add_flag(mark, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_center(ui_icon(mark, mine ? &foil_icon_stop : item->newer ? &foil_icon_again : item->have ? &foil_icon_check : &foil_icon_down,
                          mine || free_now ? INK : item->have ? ui.T->good : ui.T->quiet));
    /* One line under the poster; a name too long for it travels. */
    lv_obj_t *name;
    UI_AS_IS(name = ui_text(r, item->name, &foil_text_20, ui.T->ink));
    lv_obj_set_pos(name, P(10), P(8 + POSTER + 6));
    lv_obj_set_size(name, P(CELL_W - 20), lv_font_get_line_height(&foil_text_20));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_anim_duration(name, lv_anim_speed_clamped(P(36), 1500, 12000), 0);
}

void ui_shop_screen(void)
{
    rim = NULL;
    /* Read first: a poster that lands while the cards are built must still bring a redraw. */
    art_seen = foil_art_arrivals();

    /* A search heads the page with what was typed, which is shown as it is. */
    const int searched = foil_store_query()[0] != 0;
    const char *head = searched ? foil_store_query() : shop < 0 ? "Store" : SYSTEMS[shop].name;
    if (!can_browse()) {
        if (foil_wifi_state() != FOIL_WIFI_UP) return ui_wifi_screen("Store");
        if (foil_hub_state() != FOIL_HUB_READY) return ui_hub_screen();
    }
    if (repair(shop)) {
        ui_as_is(searched);
        title(head);
        ui_as_is(-searched);
        ui_line(160, 320, SYSTEMS[shop].name, &foil_bold_25, ui.T->ink);
        ui_words(202, 300, "Pair with the hub once more\nto get homebrew", ui.T->quiet);
        ui_lead(&foil_icon_link);
        ui_button(128, 300, 210, 60, "Connect again", ACT(A_PAIR, 1));
        return;
    }
    switch (foil_store_state()) {
    case FOIL_STORE_IDLE:
        foil_store_refresh();
        /* fall through */
    case FOIL_STORE_LOADING:
        ui_as_is(searched);
        waiting(head, ui_word("Getting the list"));
        ui_as_is(-searched);
        return;
    case FOIL_STORE_FAILED:
        ui_as_is(searched);
        title(head);
        ui_as_is(-searched);
        ui_line(160, 320, "The list did not arrive", &foil_bold_25, ui.T->ink);
        ui_words(202, 300, foil_hub_error(), ui.T->quiet);
        ui_lead(&foil_icon_again);
        ui_button(128, 300, 210, 60, "Try again", ACT(A_REFRESH, 0));
        return;
    default: break;
    }
    const int getting = foil_store_getting(), count = foil_store_count();
    title(head);
    if (count > 0) {
        if (page >= pages()) page = pages() - 1;
        for (int slot = 0; slot < PER_PAGE && page * PER_PAGE + slot < count; slot++) card(slot, page * PER_PAGE + slot, getting);
        if (getting >= 0) rim = ui_rim(foil_store_progress());
        /* Under the cards: the page before, where one is, and the page after. */
        char where[32];
        snprintf(where, sizeof where, "%d / %d", page + 1, pages());
        ui_foot(392);
        lv_obj_t *row = ui_group(ui.root, 10);
        for (int side = 0; side < 2; side++) {
            const bool can = side ? page + 1 < pages() : page > 0;
            /* Before the first page there is none: that key asks the hub for the newest list. */
            const bool again = !side && !page && getting < 0 && foil_wifi_state() == FOIL_WIFI_UP;
            if (side) ui_chip(row, where, ui_frame_tone(), ui_frame_mark());
            lv_obj_t *turn = ui_box(row, 0, 0, 62, 46, can || again ? ui.T->paper : ui_frame_tone(), R_PILL);
            if (can || again) {
                ui_press(turn, BUTTER, again ? ACT(A_REFRESH, 0) : ACT(A_PAGE, side ? 1 : -1));
                lv_obj_set_ext_click_area(turn, P(10));
            }
            if (again) lv_obj_center(ui_icon(turn, &foil_icon_again, ui.T->ink));
            else if (can) lv_obj_center(ui_icon(turn, side ? &foil_icon_low : &foil_icon_up, ui.T->ink));
        }
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(400));
    } else if (foil_store_query()[0]) {
        ui_line(190, 320, music(shop) ? "No song by that name" : tools(shop) ? "No app by that name" : "No game by that name", &foil_bold_25, ui.T->ink);
    } else {
        ui_line(180, 320, music(shop) ? "No songs to get" : tools(shop) ? "No apps to get" : "No games to get", &foil_bold_25, ui.T->ink);
        ui_words(222, 300, music(shop) ? "The hub has no songs\nfor you yet" : tools(shop) ? "The hub has no apps\nfor you yet" : "Add Game Boy or custom\ngames on the hub", ui.T->quiet);
        ui_lead(&foil_icon_again);
        ui_button(128, 306, 210, 60, "Refresh", ACT(A_REFRESH, 0));
    }
    /* The right rim looks for a game by name; with words in, the same tab takes them out again. */
    const bool found = foil_store_query()[0] != 0;
    ui_rim_tab(false, found ? &foil_icon_stop : &foil_icon_search, ACT(A_FIND, found));
}

static struct { bool on; int arrivals; } up; /* bringing the apps that are here up to date */

void ui_upgrade_stop(void) { up.on = false; }

void ui_upgrade(int game)
{
    char file[112] = "";
    if (foil_store_getting() >= 0) return ui_fail("Wait for the download\nto finish first");
    if (game != UI_ALL_APPS) {
        if (game < 0 || game >= foil_game_count) return;
        snprintf(file, sizeof file, "%s", foil_games[game].file);
    }
    /* The whole list, in which each has its place. */
    foil_store_open("w4", "");
    const int at = foil_store_state() != FOIL_STORE_READY ? -1 : file[0] ? foil_store_find(file) : foil_store_next_newer(0);
    up.arrivals = foil_store_arrivals();
    if (at < 0 || !ui_item_get(at)) return ui_fail(foil_hub_error()[0] ? foil_hub_error() : "Cannot get it right now");
    up.on = game == UI_ALL_APPS;
    ui_item_pick(at);
    if (ui_now() == S_ITEM) ui_again();
    else ui_go(S_ITEM);
}

/* The next one, once the last is in. */
static void upgrade_tick(void)
{
    if (!up.on || foil_store_getting() >= 0) return;
    const int next = foil_store_arrivals() == up.arrivals || foil_store_state() != FOIL_STORE_READY ? -1 : foil_store_next_newer(0);
    up.arrivals = foil_store_arrivals();
    if (next < 0 || !ui_item_get(next)) {
        up.on = false;
        return;
    }
    if (ui_now() != S_ITEM) return;
    ui_item_pick(next);
    ui_again();
}

void ui_net_tick(void)
{
    static int arrivals;
    if (foil_store_arrivals() != arrivals) {
        arrivals = foil_store_arrivals();
        foil_library_scan();
        /* The covers on the page stand for places in the list, and those have moved. */
        if (ui_wide() && ui_now() == S_HOME) ui_again();
        char file[112];
        foil_store_arrived(file);
        if (foil_song_path(file, NULL, 0)) ui_notice(&foil_icon_music, "Song added", ui_word("It is in Music, among the apps"), ACT(A_SONG, 2), CHIME_DONE, false);
        for (int i = 0; i < foil_game_count; i++) {
            /* Of many that come one after another only the last is told of. */
            if (!strcmp(foil_games[i].file, file) && !(up.on && foil_store_next_newer(0) >= 0)) ui_notice(foil_games[i].tool ? &foil_icon_grid : &foil_icon_games, up.on ? "All apps are up to date" : foil_games[i].tool ? "App added" : "Game added", foil_games[i].name, ACT(A_DETAIL, i), CHIME_DONE, false);
        }
    }
    upgrade_tick();
    /* Games were packed, or a picture was found in one. */
    static int packed;
    if (foil_shrink_done() != packed && ui_now() != S_PLAY) {
        packed = foil_shrink_done();
        foil_library_scan();
        if (ui_now() == S_HOME) ui_again();
    }
    const screen_t s = ui_now();
    /* A list that did not come is asked for again as soon as there is somebody to ask, and then a little less often. */
    static uint32_t failed_at;
    static int fails;
    if (foil_store_state() == FOIL_STORE_READY) fails = 0;
    if ((s == S_STORE || s == S_SHOP) && foil_store_state() == FOIL_STORE_FAILED) {
        if (!failed_at) failed_at = lv_tick_get() | 1;
        const uint32_t after = 3000u << (fails < 4 ? fails : 4);
        if (foil_wifi_state() == FOIL_WIFI_UP && foil_hub_state() == FOIL_HUB_READY && lv_tick_elaps(failed_at) > after) {
            fails++, failed_at = 0;
            foil_store_refresh();
        }
    } else failed_at = 0;
    if (s != S_STORE && s != S_SHOP && s != S_ITEM && s != S_WIFI && s != S_SPOTS && s != S_SPOT && s != S_HUB && s != S_BLUE && s != S_GROUP) {
        stamp_shown = stamp();
        return;
    }
    /* The page of one game holds its place in the list, so there the list stays as it is. */
    const bool newer = (s == S_STORE || s == S_SHOP) && foil_store_settle();
    if (newer || stamp() != stamp_shown) {
        stamp_shown = stamp();
        ui_again();
        return;
    }
    if (rim && foil_store_getting() >= 0) ui_rim_set(rim, foil_store_progress());
    /* The tablet lays a poster that lands on its own tile. */
    if (!ui_wide() && (s == S_SHOP || s == S_STORE) && foil_art_arrivals() != art_seen) ui_again();
}
