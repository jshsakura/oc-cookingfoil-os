#include "weather.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "engine.h"
#include "hub_json.h"
#include "port.h"

#define GOOD_FOR (6 * 3600) /* older than this it is no longer the weather */

const foil_city_t foil_cities[FOIL_CITIES] = {
    {"Seoul", 3757, 12698}, {"Busan", 3518, 12908}, {"Daegu", 3587, 12860}, {"Incheon", 3746, 12671}, {"Gwangju", 3516, 12685}, {"Daejeon", 3635, 12738},
    {"Ulsan", 3554, 12931}, {"Jeju", 3350, 12653}, {"Tokyo", 3569, 13969}, {"Osaka", 3469, 13550}, {"New York", 4071, -7401}, {"London", 5151, -13},
};

static struct {
    pthread_mutex_t lock;
    foil_weather_t now;
    int64_t at;
    int seen;
} sky = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void kept_path(char *out, size_t size) { snprintf(out, size, "%s/config/weather.json", port_home_dir()); }

static int whole(const char *value)
{
    const double v = value ? strtod(value, NULL) : 0;
    return (int) (v < 0 ? v - 0.5 : v + 0.5);
}

static const char *nth(const char *array, int n)
{
    const char *v = foil_json_first(array);
    while (v && n-- > 0) v = foil_json_next(v);
    return v;
}

/* The WMO's numbers for the weather, folded into the pictures there are. */
static foil_sky_t sky_of(int code, bool day)
{
    if (code <= 1) return day ? SKY_CLEAR : SKY_NIGHT;
    if (code == 2) return day ? SKY_PARTLY : SKY_CLOUDY;
    if (code == 3) return SKY_CLOUDY;
    if (code < 50) return SKY_FOG;
    if (code >= 95) return SKY_STORM;
    return (code >= 71 && code <= 77) || code == 85 || code == 86 ? SKY_SNOW : SKY_RAIN;
}

/* Sakamoto's: 0 is Sunday. */
static int weekday_of(int y, int m, int d)
{
    static const int T[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 1 || m > 12) return 0;
    y -= m < 3;
    return (y + y / 4 - y / 100 + y / 400 + T[m - 1] + d) % 7;
}

/* The minute of the day in "2026-12-28T07:46". */
static int minutes(const char *value)
{
    char when[20] = "";
    return value && foil_json_string(value, when, sizeof when) && strlen(when) >= 16 ? atoi(when + 11) * 60 + atoi(when + 14) : 0;
}

static bool parse(const char *json, foil_weather_t *w)
{
    const char *current = foil_json_member(json, "current"), *daily = foil_json_member(json, "daily"), *hourly = foil_json_member(json, "hourly");
    if (!current || !foil_json_member(current, "temperature_2m")) return false;
    memset(w, 0, sizeof *w);
    w->temp = whole(foil_json_member(current, "temperature_2m"));
    w->feels = whole(foil_json_member(current, "apparent_temperature"));
    w->humidity = whole(foil_json_member(current, "relative_humidity_2m"));
    w->wind = whole(foil_json_member(current, "wind_speed_10m"));
    w->sky = sky_of(whole(foil_json_member(current, "weather_code")), whole(foil_json_member(current, "is_day")) != 0);
    w->high = whole(nth(foil_json_member(daily, "temperature_2m_max"), 0));
    w->low = whole(nth(foil_json_member(daily, "temperature_2m_min"), 0));
    w->rain = whole(nth(foil_json_member(daily, "precipitation_probability_max"), 0));
    for (int i = 0; i < FOIL_HOURS; i++) {
        char when[20] = "";
        foil_json_string(nth(foil_json_member(hourly, "time"), (i + 1) * 3), when, sizeof when);
        w->next[i].hour = strlen(when) >= 13 ? atoi(when + 11) : 0;
        w->next[i].temp = whole(nth(foil_json_member(hourly, "temperature_2m"), (i + 1) * 3));
        w->next[i].sky = sky_of(whole(nth(foil_json_member(hourly, "weather_code"), (i + 1) * 3)), whole(nth(foil_json_member(hourly, "is_day"), (i + 1) * 3)) != 0);
    }
    const char *times = foil_json_member(hourly, "time"), *rains = foil_json_member(hourly, "precipitation_probability");
    const char *dates = foil_json_member(daily, "time"), *codes = foil_json_member(daily, "weather_code");
    char when[20];
    for (; rains && w->hours < FOIL_DAY_HOURS; w->hours++) {
        const int i = w->hours;
        if (!foil_json_string(nth(times, i), when, sizeof when) || strlen(when) < 13) break;
        w->hour[i].hour = atoi(when + 11);
        w->hour[i].temp = whole(nth(foil_json_member(hourly, "temperature_2m"), i));
        w->hour[i].rain = whole(nth(rains, i));
        w->hour[i].sky = sky_of(whole(nth(foil_json_member(hourly, "weather_code"), i)), whole(nth(foil_json_member(hourly, "is_day"), i)) != 0);
    }
    for (; codes && w->days < FOIL_DAYS; w->days++) {
        const int i = w->days;
        if (!foil_json_string(nth(dates, i), when, sizeof when) || strlen(when) < 10) break;
        w->day[i].weekday = weekday_of(atoi(when), atoi(when + 5), atoi(when + 8));
        w->day[i].high = whole(nth(foil_json_member(daily, "temperature_2m_max"), i));
        w->day[i].low = whole(nth(foil_json_member(daily, "temperature_2m_min"), i));
        w->day[i].rain = whole(nth(foil_json_member(daily, "precipitation_probability_max"), i));
        w->day[i].sky = sky_of(whole(nth(codes, i)), true);
    }
    w->sunrise = minutes(nth(foil_json_member(daily, "sunrise"), 0));
    w->sunset = minutes(nth(foil_json_member(daily, "sunset"), 0));
    return true;
}

static bool take(const char *json, int64_t at)
{
    foil_weather_t w;
    if (!parse(json, &w)) return false;
    pthread_mutex_lock(&sky.lock);
    sky.now = w;
    sky.at = at;
    sky.seen++;
    pthread_mutex_unlock(&sky.lock);
    return true;
}

bool foil_weather_put(const char *json, int64_t at)
{
    char path[260];
    if (!take(json, at)) return false;
    kept_path(path, sizeof path);
    /* Kept inside an object of our own that says when it came. */
    const size_t room = strlen(json) + 48;
    char *text = malloc(room);
    if (text) {
        const int n = snprintf(text, room, "{\"at\":%lld,\"answer\":%s}\n", (long long) at, json);
        foil_write_file(path, text, (size_t) n);
    }
    free(text);
    return true;
}

void foil_weather_load(void)
{
    char path[260];
    size_t size = 0;
    kept_path(path, sizeof path);
    uint8_t *data = foil_read_file(path, 16384, &size);
    char *text = data ? malloc(size + 1) : NULL;
    if (text) {
        memcpy(text, data, size);
        text[size] = 0;
        const char *answer = foil_json_member(text, "answer");
        if (answer) take(answer, foil_json_number(foil_json_member(text, "at")));
    }
    free(text);
    foil_big_free(data);
}

bool foil_weather(foil_weather_t *out)
{
    const int64_t now = (int64_t) time(NULL);
    pthread_mutex_lock(&sky.lock);
    const bool good = sky.at && now - sky.at < GOOD_FOR && sky.at - now < GOOD_FOR;
    *out = sky.now;
    pthread_mutex_unlock(&sky.lock);
    return good;
}

int foil_weather_seen(void)
{
    pthread_mutex_lock(&sky.lock);
    const int seen = sky.seen;
    pthread_mutex_unlock(&sky.lock);
    return seen;
}

int64_t foil_weather_at(void)
{
    pthread_mutex_lock(&sky.lock);
    const int64_t at = sky.at;
    pthread_mutex_unlock(&sky.lock);
    return at;
}

void foil_weather_drop(void)
{
    char path[260];
    pthread_mutex_lock(&sky.lock);
    sky.at = 0;
    sky.seen++;
    pthread_mutex_unlock(&sky.lock);
    kept_path(path, sizeof path);
    remove(path);
}
