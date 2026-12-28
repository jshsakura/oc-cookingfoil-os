/* The weather: now, today's reach, and the hours ahead. The right tab walks through the cities. */
#include <stdio.h>

#include "hub.h"
#include "ui_kit.h"
#include "weather.h"

enum { K_CITY };
static int seen;

const lv_image_dsc_t *ui_sky(int sky, bool small)
{
#define SKY(n) LV_IMAGE_DECLARE(foil_sky_##n); LV_IMAGE_DECLARE(foil_sky_##n##_s);
    SKY(clear) SKY(night) SKY(partly) SKY(cloudy) SKY(fog) SKY(rain) SKY(snow) SKY(storm)
#undef SKY
    static const lv_image_dsc_t *const PICTURES[8][2] = {
        {&foil_sky_clear, &foil_sky_clear_s}, {&foil_sky_night, &foil_sky_night_s}, {&foil_sky_partly, &foil_sky_partly_s},
        {&foil_sky_cloudy, &foil_sky_cloudy_s}, {&foil_sky_fog, &foil_sky_fog_s}, {&foil_sky_rain, &foil_sky_rain_s},
        {&foil_sky_snow, &foil_sky_snow_s}, {&foil_sky_storm, &foil_sky_storm_s}};
    return PICTURES[sky & 7][small];
}

const char *ui_sky_words(int sky)
{
    static const char *const WORDS[8] = {"Clear", "Clear night", "Partly cloudy", "Cloudy", "Fog", "Rain", "Snow", "Storm"};
    return WORDS[sky & 7];
}

/* A number whose picture says what it is of. */
static void sign_chip(lv_obj_t *row, const lv_image_dsc_t *icon, uint32_t color, const char *words)
{
    lv_obj_t *chip = ui_chip(row, words, ui.T->card, ui.T->quiet);
    lv_obj_set_flex_flow(chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(chip, P(5), 0);
    lv_obj_move_to_index(ui_icon(chip, icon, color), 0);
}

static foil_wifi_state_t wifi_seen;

static void weather_screen(void)
{
    foil_weather_t w;
    char words[64];
#ifdef FOIL_TABLET
    if (ui_wide()) {
        seen = foil_weather_seen();
        foil_net_use();
        wifi_seen = foil_wifi_state();
        return ui_tab_sky();
    }
#endif
    const foil_city_t *city = &foil_cities[foil_settings.city];
    seen = foil_weather_seen();
    foil_net_use();
    wifi_seen = foil_wifi_state();
    ui_head(city->name);
    ui_rim_tab(false, &foil_icon_globe, ACT(A_TOOL, K_CITY));
    if (!foil_weather(&w)) {
        lv_obj_align(ui_picture(ui.root, ui_sky(SKY_PARTLY, false)), LV_ALIGN_TOP_MID, 0, ui.y + P(130));
        const bool up = wifi_seen == FOIL_WIFI_UP || wifi_seen == FOIL_WIFI_JOINING;
        ui_line(226, 320, up ? "Getting the weather" : "No weather yet", &foil_bold_25, ui.T->ink);
        if (!up) ui_words(268, 300, "It appears once\nWi-Fi is connected", ui.T->quiet);
        return;
    }
    lv_obj_t *now = ui_group(ui.root, 14);
    ui_picture(now, ui_sky(w.sky, false));
    snprintf(words, sizeof words, "%d°", w.temp);
    ui_text(now, words, ui_font(84), ui.T->ink);
    lv_obj_align(now, LV_ALIGN_TOP_MID, 0, ui.y + P(84));
    snprintf(words, sizeof words, ui_word("%s, feels %d°"), ui_word(ui_sky_words(w.sky)), w.feels);
    ui_line(190, 340, words, &foil_bold_25, ui.T->ink);
    lv_obj_t *row = ui_group(ui.root, 6);
    snprintf(words, sizeof words, "%d° / %d°", w.low, w.high);
    ui_chip(row, words, ui.T->card, ui.T->ink);
    snprintf(words, sizeof words, "%d%%", w.rain);
    sign_chip(row, &foil_icon_rain, 0x3f9be0, words);
    snprintf(words, sizeof words, "%d%%", w.humidity);
    sign_chip(row, &foil_icon_drop, 0x35a877, words);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(228));
    lv_obj_t *card = ui_box(ui.root, 73, 278, 320, 110, ui.T->card, R_LARGE);
    for (int i = 0; i < FOIL_HOURS; i++) {
        const int x = 80 * i + 40 - 160;
        snprintf(words, sizeof words, ui_word("%d:00"), w.next[i].hour);
        lv_obj_align(ui_text(card, words, &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_MID, P(x), P(10));
        lv_obj_align(ui_picture(card, ui_sky(w.next[i].sky, true)), LV_ALIGN_TOP_MID, P(x), P(38));
        snprintf(words, sizeof words, "%d°", w.next[i].temp);
        lv_obj_align(ui_text(card, words, &foil_text_20, ui.T->ink), LV_ALIGN_TOP_MID, P(x), P(74));
    }
    lv_obj_align(ui_text(ui.root, "Open-Meteo", &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_MID, 0, ui.y + P(400));
}

static void weather_key(int n)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_sky_key(n);
#endif
    if (n != K_CITY) return;
    foil_settings.city = (foil_settings.city + 1) % FOIL_CITIES;
    foil_settings_save();
    foil_weather_drop();
    ui_again();
}

static bool weather_back(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_sky_back();
#endif
    return false;
}

static void weather_tick(bool showing)
{
    if (!showing) return;
    foil_net_use();
    foil_weather_t w;
    if (seen != foil_weather_seen() || (!foil_weather(&w) && wifi_seen != foil_wifi_state())) ui_again();
}

const ui_app_t ui_app_weather = {&foil_icon_sky, "Weather", weather_screen, weather_key, weather_tick, NULL, weather_back, NULL};
