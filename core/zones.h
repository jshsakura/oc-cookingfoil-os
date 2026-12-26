/* What time it is elsewhere, summer time included; no table on the device to go stale. */
#pragma once

#include <stdint.h>
#include <time.h>

enum { FOIL_ZONES = 12 };
const char *foil_zone_name(int which);
/* The wall clock there at `now`, in seconds since 1970. */
struct tm foil_zone_time(int which, int64_t now);
/* The day of the week, 0 for Sunday, and the number of days in a month from 0 to 11. */
int foil_weekday(int year, int month, int day);
int foil_month_days(int year, int month);
