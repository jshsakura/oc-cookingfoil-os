/* Pictures for the clock, sent from a phone: a code to scan, and what has come. Round glass only. */
#include <stdio.h>
#include <string.h>

#include "backdrop.h"
#include "chime.h"
#include "hub.h"
#include "share.h"
#include "ui_kit.h"

#define STAYS_MS (4 * 60000) /* lit and open for so long with nothing arriving */

static int came;
static bool armed, was_open;
static uint32_t since;

void ui_send_open(void)
{
    came = 0;
    armed = false;
    since = lv_tick_get();
    foil_backdrop_count(true);
}

bool ui_send_busy(void) { return foil_share_is_open() && lv_tick_elaps(since) < STAYS_MS; }

/* The one after this among those there are; the first when it has gone. */
void ui_send_next(void)
{
    const int all = foil_backdrop_count(true);
    if (all) snprintf(foil_settings.gif, sizeof foil_settings.gif, "%s", foil_backdrop_name((foil_backdrop_find(foil_settings.gif) + 1) % all));
}

void ui_send_drop(void)
{
    char path[330];
    if (!armed) { armed = true; return; }
    armed = false;
    if (foil_backdrop_find(foil_settings.gif) < 0) return;
    foil_backdrop_close();
    snprintf(path, sizeof path, "%s/photos/%s", port_data_dir(), foil_settings.gif);
    remove(path);
    foil_settings.gif[0] = 0;
    ui_send_next();
}

void ui_send_screen(void)
{
    char words[96];
    ui_head("Photos and GIFs");
    was_open = foil_share_open();
    if (!was_open) {
        const foil_wifi_state_t wifi = foil_wifi_state();
        const bool comes = wifi == FOIL_WIFI_JOINING || wifi == FOIL_WIFI_ASLEEP || wifi == FOIL_WIFI_UP;
        ui_words(170, 300, comes ? "Connecting" : "Needs Wi-Fi", ui.T->quiet);
        ui_lead(&foil_icon_wifi);
        if (!comes) ui_button(118, 250, 230, 60, "Wi-Fi", ACT(A_GO, S_WIFI));
        return;
    }
    ui_qr(foil_share_address(), 68, 166);
    if (came) snprintf(words, sizeof words, ui_word("%d arrived"), came);
    else snprintf(words, sizeof words, "%s", ui_word("Scan with a phone\non the same Wi-Fi"));
    UI_AS_IS(ui_words(268, 320, words, ui.T->ink));
    if (!came) UI_AS_IS(ui_words(322, 320, foil_share_address(), ui.T->quiet));
    if (foil_backdrop_find(foil_settings.gif) >= 0) {
        ui_lead(&foil_icon_trash);
        ui_link(came ? 326 : 356, armed ? "Press again to delete" : "Delete the one shown now", ACT(A_OWN, 2));
    }
}

void ui_send_tick(void)
{
    static uint32_t looked;
    if (ui_now() != S_SEND) {
        if (foil_share_is_open() && !ui_wide() && !ui_house_asks()) foil_share_close();
        return;
    }
    if (lv_tick_elaps(looked) < 400) return;
    looked = lv_tick_get();
    if (foil_share_is_open() && lv_tick_elaps(since) >= STAYS_MS) return ui_back();
    foil_net_use();
    if (!was_open && foil_wifi_state() == FOIL_WIFI_UP && foil_share_open()) return ui_again();
    const int now = foil_share_count();
    if (now == came) return;
    came = now;
    since = lv_tick_get();
    foil_backdrop_count(true);
    /* What came last is what one wants to see. */
    snprintf(foil_settings.gif, sizeof foil_settings.gif, "%s", foil_share_last());
    foil_settings_save();
    foil_chime(CHIME_DONE);
    ui_again();
}
