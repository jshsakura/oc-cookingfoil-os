#include "zones.h"

typedef enum { NONE, EUROPE, AMERICA } summer_t;

static const struct {
    const char *name;
    int minutes; /* ahead of Greenwich, in winter */
    summer_t summer;
} ZONES[FOIL_ZONES] = {
    {"Seoul", 540, NONE}, {"Tokyo", 540, NONE}, {"Beijing", 480, NONE}, {"Singapore", 480, NONE}, {"Bangkok", 420, NONE}, {"Dubai", 240, NONE},
    {"Paris", 60, EUROPE}, {"London", 0, EUROPE}, {"New York", -300, AMERICA}, {"Chicago", -360, AMERICA}, {"Los Angeles", -480, AMERICA}, {"Honolulu", -600, NONE},
};

const char *foil_zone_name(int which) { return ZONES[which].name; }

int foil_weekday(int year, int month, int day)
{
    static const int SHIFT[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    const int y = month < 2 ? year - 1 : year;
    return (y + y / 4 - y / 100 + y / 400 + SHIFT[month] + day) % 7;
}

int foil_month_days(int year, int month)
{
    static const int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return DAYS[month] + (month == 1 && leap);
}

/* Which day the `nth` Sunday of a month is; 0 asks for the last. */
static int sunday(int year, int month, int nth)
{
    const int first = 1 + (7 - foil_weekday(year, month, 1)) % 7;
    if (nth) return first + (nth - 1) * 7;
    const int days = foil_month_days(year, month);
    return first + (days - first) / 7 * 7;
}

/* Whether a date and hour lies between the change in one month and the change back in another. */
static int between(const struct tm *t, int from_month, int from_day, int from_hour, int to_month, int to_day, int to_hour)
{
    const int now = (t->tm_mon * 32 + t->tm_mday) * 24 + t->tm_hour;
    return now >= (from_month * 32 + from_day) * 24 + from_hour && now < (to_month * 32 + to_day) * 24 + to_hour;
}

static struct tm at(int64_t seconds)
{
    const time_t t = (time_t) seconds;
    struct tm tm;
    gmtime_r(&t, &tm);
    return tm;
}

struct tm foil_zone_time(int which, int64_t now)
{
    const int64_t winter = now + ZONES[which].minutes * 60;
    const struct tm there = at(winter), greenwich = at(now);
    const int year = there.tm_year + 1900;
    int summer = 0;
    /* All of Europe changes at one moment; each part of America at two by its own clock, one in the winter's on the way back. */
    if (ZONES[which].summer == EUROPE) summer = between(&greenwich, 2, sunday(year, 2, 0), 1, 9, sunday(year, 9, 0), 1);
    if (ZONES[which].summer == AMERICA) summer = between(&there, 2, sunday(year, 2, 2), 2, 10, sunday(year, 10, 1), 1);
    return summer ? at(winter + 3600) : there;
}
