/* Fetches the weather now and then, on the network thread of hub.c. */
#include <time.h>

#include "hub_internal.h"
#include "weather.h"

#define EVERY 1800      /* seconds between two answers */
#define AGAIN_US 120000000LL /* after one that failed */

void step_weather(void)
{
    static int64_t next;
    static bool loaded;
    const int64_t now = (int64_t) time(NULL);
    if (now < 1700000000) return; /* the clock is not set: nothing could be told fresh from old */
    if (!loaded) foil_weather_load();
    loaded = true;
    /* Where the network stays on through a game, fetching and writing this down could still hold up its pictures. */
    lock();
    const bool playing = net.rest_wanted;
    unlock();
    if (playing || foil_wifi_state() != FOIL_WIFI_UP || port_us() < next || (foil_weather_at() && now - foil_weather_at() < EVERY)) return;

    char url[640];
    const int which = foil_settings.city;
    const foil_city_t *c = &foil_cities[which];
    snprintf(url, sizeof url,
             "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
             "&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code,is_day"
             "&hourly=temperature_2m,weather_code,is_day,precipitation_probability"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
             "&forecast_days=7&forecast_hours=24&timezone=auto&timeformat=iso8601",
             c->lat / 100.0, c->lon / 100.0);
    lock();
    answer_t a = {.epoch = net.epoch};
    unlock();
    const port_http_request_t request = {.method = "GET", .url = url, .headers = (const char *const[]) {"Accept: application/json", NULL},
                                         .sink = collect, .stop = stop_stale, .ctx = &a};
    port_http_response_t response = {0};
    const bool good = port_http(&request, &response) && response.status == 200 && a.length;
    /* The city may have been changed while its weather was on the way. */
    if (good && which == foil_settings.city) foil_weather_put(a.text, now);
    next = good && which == foil_settings.city ? 0 : port_us() + (good ? 0 : AGAIN_US);
    free(a.text);
}
