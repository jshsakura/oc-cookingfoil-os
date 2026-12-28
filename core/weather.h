/*
 * The weather of one city, from Open-Meteo (CC BY 4.0, no key). Only the city's own
 * coordinates are ever sent, never where the device is. The last answer is kept, so the
 * sky is there again after a restart and for a while without a network.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { SKY_CLEAR, SKY_NIGHT, SKY_PARTLY, SKY_CLOUDY, SKY_FOG, SKY_RAIN, SKY_SNOW, SKY_STORM } foil_sky_t;
enum { FOIL_HOURS = 4, FOIL_CITIES = 12, FOIL_DAY_HOURS = 24, FOIL_DAYS = 7 };

typedef struct {
    int hour, temp, rain;
    foil_sky_t sky;
} foil_weather_hour_t;
typedef struct {
    int weekday, high, low, rain; /* 0 is Sunday */
    foil_sky_t sky;
} foil_weather_day_t;

typedef struct {
    int temp, feels, humidity, wind, high, low, rain; /* degrees C, percent, km/h, and the day's chance of rain */
    foil_sky_t sky;
    struct {
        int hour, temp;
        foil_sky_t sky;
    } next[FOIL_HOURS]; /* three hours apart */
    /* Hour by hour from now, and day by day from today. An old answer that was kept may not have them: then none. */
    int hours, days;
    foil_weather_hour_t hour[FOIL_DAY_HOURS];
    foil_weather_day_t day[FOIL_DAYS];
    int sunrise, sunset; /* today's, in minutes since midnight; 0 when not known */
} foil_weather_t;

typedef struct {
    const char *name;
    int lat, lon; /* hundredths of a degree */
} foil_city_t;
extern const foil_city_t foil_cities[FOIL_CITIES];

/* Any thread. False when nothing fresh enough is known. */
bool foil_weather(foil_weather_t *out);
/* Goes up each time there is something new to show. */
int foil_weather_seen(void);
/* The city changed: what is known is of another place. */
void foil_weather_drop(void);
/* An answer has come. False when it makes no sense. */
bool foil_weather_put(const char *json, int64_t at);
/* Reads what the last run kept. */
void foil_weather_load(void);
/* When the last answer came, in seconds since 1970; 0 for never. */
int64_t foil_weather_at(void);
