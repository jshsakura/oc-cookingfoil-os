/*
 * Joining a network on the device itself: the ones in reach, and the keyboard for the password. A phone can fill in
 * a page instead, which stays a way here too.
 */
#include "ui_kit.h"

#include <stdio.h>
#include <string.h>

#include "hub.h"
#include "net_console.h"

enum { K_AGAIN = 100, K_NAME, K_PHONE };

static const ui_app_t ui_app_wifi;
static char chosen[33];
static foil_look_t shown = FOIL_LOOK_IDLE;

static void on_password(const char *text)
{
    foil_net_join(chosen, text);
    ui_go(S_WIFI);
}

static void ask_password(void)
{
    char title[64];
    /* The round glass is narrow where the title stands. */
    if (ui_wide()) snprintf(title, sizeof title, "%s  %s", chosen, ui_word("Password"));
    else snprintf(title, sizeof title, "%s", ui_word("Password"));
    ui_keys_begin(title, NULL, on_password);
    ui_keys_english();
    ui_go(S_KEYS);
}

static void on_name(const char *text)
{
    if (!text[0]) return ui_app_show(&ui_app_wifi);
    snprintf(chosen, sizeof chosen, "%s", text);
    ask_password();
}

#ifdef FOIL_TABLET
static void on_hub(const char *text)
{
    foil_hub_set_address(text);
    ui_go(S_HUB);
}

void ui_hub_ask(void)
{
    ui_keys_begin_long("Hub address", foil_hub_address(), on_hub);
    ui_keys_english();
    ui_go(S_KEYS);
}
#endif

static void wifi_key(int key)
{
    int strength;
    bool locked;
    switch (key) {
    case K_AGAIN:
        foil_wifi_look();
        ui_again();
        return;
    case K_NAME:
        ui_keys_begin("Network name", NULL, on_name);
        ui_keys_english();
        ui_go(S_KEYS);
        return;
    case K_PHONE:
        foil_wifi_setup_begin();
        ui_go(S_WIFI);
        return;
    default:
        if (!foil_wifi_seen(key, chosen, &strength, &locked)) return;
        if (foil_wifi_state() == FOIL_WIFI_UP && !strcmp(chosen, foil_wifi_name())) return ui_go(S_WIFI);
        if (locked) return ask_password();
        foil_net_join(chosen, "");
        ui_go(S_WIFI);
    }
}

static void wifi_screen(void)
{
    static const char *const REACH[] = {"Weak", "Fair", "Strong"};
    shown = foil_wifi_looking();
    lv_obj_t *l = ui_list("Choose Wi-Fi");
    if (shown == FOIL_LOOK_BUSY) ui_section(l, "Looking for networks");
    else if (shown == FOIL_LOOK_FAILED) ui_section(l, "The radio did not answer");
    else if (!foil_wifi_seen_count()) ui_section(l, "No networks in reach");
    char name[33], value[48];
    int strength;
    bool locked;
    for (int i = 0; foil_wifi_seen(i, name, &strength, &locked); i++) {
        const bool is_ours = foil_wifi_state() == FOIL_WIFI_UP && !strcmp(name, foil_wifi_name());
        snprintf(value, sizeof value, "%s", ui_word(is_ours ? "Connected" : REACH[(strength < 1 ? 1 : strength > 3 ? 3 : strength) - 1]));
        ui_lead(is_ours ? &foil_icon_check : &foil_icon_net);
        UI_AS_IS(ui_row(l, name, value, ACT(A_TOOL, i))); /* the value is said already */
    }
    ui_section(l, "Other ways");
    if (shown != FOIL_LOOK_BUSY) {
        ui_lead(&foil_icon_again);
        ui_row(l, "Look again", NULL, ACT(A_TOOL, K_AGAIN));
    }
    ui_lead(&foil_icon_keys);
    ui_row(l, "Type its name", NULL, ACT(A_TOOL, K_NAME));
    ui_lead(&foil_icon_phone);
    ui_row(l, "Set up by phone", NULL, ACT(A_TOOL, K_PHONE));
}

static void wifi_tick(bool showing)
{
    if (showing && foil_wifi_looking() != shown) ui_again();
}

void ui_wifi_ask(void)
{
    foil_wifi_look();
    ui_app_show(&ui_app_wifi);
}

static const ui_app_t ui_app_wifi = {&foil_icon_net, "Choose Wi-Fi", wifi_screen, wifi_key, wifi_tick, NULL, NULL, NULL};
