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
    static const char *const WORDS[8] = {"맑음", "맑은 밤", "구름 조금", "흐림", "안개", "비", "눈", "뇌우"};
    return WORDS[sky & 7];
}

static void weather_screen(void)
{
    foil_weather_t w;
    char words[64];
    const foil_city_t *city = &foil_cities[foil_settings.city];
    seen = foil_weather_seen();
    ui_head(city->name);
    ui_rim_tab(false, &foil_icon_globe, ACT(A_TOOL, K_CITY));
    if (!foil_weather(&w)) {
        lv_obj_align(ui_picture(ui.root, ui_sky(SKY_PARTLY, false)), LV_ALIGN_TOP_MID, 0, ui.y + P(130));
        const bool up = foil_wifi_state() == FOIL_WIFI_UP;
        ui_line(226, 320, up ? "날씨를 불러오고 있습니다" : "아직 날씨 정보가 없습니다", &foil_bold_25, ui.T->ink);
        if (!up) ui_words(268, 300, "와이파이에 연결되면\n바로 나타납니다", ui.T->quiet);
        return;
    }
    lv_obj_t *now = ui_group(ui.root, 14);
    ui_picture(now, ui_sky(w.sky, false));
    snprintf(words, sizeof words, "%d°", w.temp);
    ui_text(now, words, ui_font(84), ui.T->ink);
    lv_obj_align(now, LV_ALIGN_TOP_MID, 0, ui.y + P(84));
    snprintf(words, sizeof words, ui_word("%s, 체감 %d°"), ui_word(ui_sky_words(w.sky)), w.feels);
    ui_line(190, 340, words, &foil_bold_25, ui.T->ink);
    lv_obj_t *row = ui_group(ui.root, 6);
    snprintf(words, sizeof words, "%d° / %d°", w.low, w.high);
    ui_chip(row, words, ui.T->card, ui.T->ink);
    snprintf(words, sizeof words, ui_word("비 %d%%"), w.rain);
    ui_chip(row, words, ui.T->card, ui.T->quiet);
    snprintf(words, sizeof words, ui_word("습도 %d%%"), w.humidity);
    ui_chip(row, words, ui.T->card, ui.T->quiet);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(228));
    lv_obj_t *card = ui_box(ui.root, 73, 278, 320, 110, ui.T->card, R_LARGE);
    for (int i = 0; i < FOIL_HOURS; i++) {
        const int x = 80 * i + 40 - 160;
        snprintf(words, sizeof words, ui_word("%d시"), w.next[i].hour);
        lv_obj_align(ui_text(card, words, &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_MID, P(x), P(10));
        lv_obj_align(ui_picture(card, ui_sky(w.next[i].sky, true)), LV_ALIGN_TOP_MID, P(x), P(38));
        snprintf(words, sizeof words, "%d°", w.next[i].temp);
        lv_obj_align(ui_text(card, words, &foil_text_20, ui.T->ink), LV_ALIGN_TOP_MID, P(x), P(74));
    }
    lv_obj_align(ui_text(ui.root, "Open-Meteo", &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_MID, 0, ui.y + P(400));
}

static void weather_key(int n)
{
    if (n != K_CITY) return;
    foil_settings.city = (foil_settings.city + 1) % FOIL_CITIES;
    foil_settings_save();
    foil_weather_drop();
    ui_again();
}

static void weather_tick(bool showing)
{
    if (showing && seen != foil_weather_seen()) ui_again();
}

const ui_app_t ui_app_weather = {&foil_icon_sky, "날씨", weather_screen, weather_key, weather_tick, NULL, NULL, NULL};
