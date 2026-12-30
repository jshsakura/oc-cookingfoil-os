/*
 * When Bluetooth is on, and what for. A phone that is paired tells the time by itself, so the
 * device looks for it once after it starts, before Wi-Fi is joined, and now and then while there
 * is no Wi-Fi to ask instead. The radio is on only for that, because a game needs its memory.
 * On the round console Wi-Fi goes off meanwhile and comes back after. The tablet keeps both, and a
 * phone it knows stays connected: it is let back in whenever it comes near.
 */
#include <stdatomic.h>
#include <time.h>

#include "hub_blue.h"
#include "hub_internal.h"
#include "port_blue.h"

#define PAIR_US (120 * 1000000LL)
#define ASK_US (20 * 1000000LL)
/* Without a clock it is tried again soon, with one only to keep it from drifting. */
#define SOON_US (5 * 60 * 1000000LL)
#define LATER_US (12 * 3600 * 1000000LL)
#define CLOCK_SET 1735689600 /* 2025; a clock before this was never set */

enum { NOTHING, PAIR, ASK, STOP, FORGET };
static atomic_int wish, state = FOIL_BLUE_NONE;
static atomic_llong told;
static atomic_bool known;
static bool begun, by_hand;
static int job; /* PAIR or ASK while the radio is wanted */
static int64_t until, next_at, stay_at;

foil_blue_state_t foil_blue_state(void)
{
    /* What was just asked for shows at once, before the network thread gets to it. */
    const int w = atomic_load(&wish), s = atomic_load(&state);
    if (s == FOIL_BLUE_NONE) return FOIL_BLUE_NONE;
    return w == PAIR ? FOIL_BLUE_PAIRING : w == ASK ? FOIL_BLUE_ASKING : w == FORGET ? FOIL_BLUE_NEW : (foil_blue_state_t) s;
}

void foil_blue_pair(void) { atomic_store(&wish, PAIR); }
void foil_blue_ask(void) { atomic_store(&wish, ASK); }
void foil_blue_stop(void) { atomic_store(&wish, STOP); }
void foil_blue_forget(void) { atomic_store(&wish, FORGET); }
const char *foil_blue_name(void) { return port_blue_name(); }
bool foil_blue_alone(void) { return !port_blue_shares(); }
bool foil_blue_here(void) { return port_blue_has() && port_blue_here(); }
bool foil_blue_known(void) { return atomic_load(&known); }
int64_t foil_blue_told(void) { return atomic_load(&told); }

/* Days since 1970 of a date in the Gregorian calendar. */
static int64_t days(int y, int m, int d)
{
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

bool foil_blue_time(const uint8_t *now, size_t now_size, const uint8_t *zone, size_t zone_size, int64_t *seconds)
{
    if (now_size < 7) return false;
    const int year = now[0] | now[1] << 8, month = now[2], day = now[3], hour = now[4], minute = now[5], second = now[6];
    if (year < 2025 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 59) return false;
    /* Both parts come in quarters of an hour; -128 and 255 stand for "not known". */
    const int offset = zone_size >= 2 ? (int8_t) zone[0] : -128, summer = zone_size >= 2 ? zone[1] : 255;
    if (offset >= -48 && offset <= 56) {
        *seconds = days(year, month, day) * 86400 + hour * 3600 + minute * 60 + second - (offset + (summer <= 8 ? summer : 0)) * 900LL;
        return true;
    }
    struct tm tm = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_min = minute, .tm_sec = second, .tm_isdst = -1};
    const time_t t = mktime(&tm);
    *seconds = t;
    return t != (time_t) -1;
}

static void settle(foil_blue_state_t as)
{
    if (port_blue_on()) {
        if (port_blue_shares() && port_blue_paired()) port_blue_stay();
        else port_blue_end();
    }
    job = NOTHING;
    atomic_store(&state, as);
}

static foil_blue_state_t quiet(void)
{
    atomic_store(&known, port_blue_paired());
    return atomic_load(&known) ? FOIL_BLUE_IDLE : FOIL_BLUE_NEW;
}

bool blue_wants_radio(int64_t now)
{
    if (!port_blue_has()) return false;
    if (!begun) {
        begun = true;
        atomic_store(&state, quiet());
        next_at = now;
    }
    lock();
    const bool away = !port_blue_shares() && (net.rest_wanted || net.setup_wanted || net.setup_open || net.getting >= 0);
    unlock();

    switch (atomic_exchange(&wish, NOTHING)) {
    case PAIR: settle(quiet()); job = PAIR, by_hand = true; until = 0; break;
    case ASK: settle(quiet()); job = ASK, by_hand = true; until = 0; break;
    case STOP: settle(quiet()); break;
    case FORGET:
        settle(quiet());
        if (port_blue_on()) port_blue_end();
        port_blue_forget();
        atomic_store(&state, quiet());
        break;
    default: break;
    }
    if (away) {
        if (job) settle(quiet());
        return false;
    }
    /* The network has told the time already. */
    if (!job && port_wifi_state() == PORT_WIFI_UP && time(NULL) >= CLOCK_SET) next_at = now + LATER_US;
    /* Both share one aerial. Someone who waits for the network comes before a clock nobody asked about. */
    const bool joining = foil_wifi_state() == FOIL_WIFI_JOINING;
    if (job && !by_hand && joining) settle(quiet()), next_at = now + SOON_US;
    if (!job && now >= next_at && port_wifi_state() != PORT_WIFI_UP && !joining && port_blue_paired()) job = ASK, by_hand = false, until = 0;
    /* What nobody is looking at stays quiet about it. */
    if (job) atomic_store(&state, job == PAIR ? FOIL_BLUE_PAIRING : FOIL_BLUE_ASKING);
    return job != NOTHING || (port_blue_shares() && atomic_load(&known));
}

void step_blue(int64_t now)
{
    /* Where both fit the network only finishes joining first: the radio chip is woken for one at a time. */
    if (port_blue_shares() ? !port_blue_on() && port_wifi_state() == PORT_WIFI_JOINING : port_wifi_state() != PORT_WIFI_OFF) return;
    if (!job) {
        /* Nothing is asked; the phone is only let in. */
        if (port_blue_on() || now < stay_at) return;
        stay_at = now + SOON_US;
        if (port_blue_begin(false)) port_blue_stay();
        return;
    }
    if (!until) {
        /* A phone that is here already is asked over the link it has. */
        if ((job == PAIR || !port_blue_on()) && !port_blue_begin(job == PAIR)) {
            next_at = now + SOON_US;
            settle(FOIL_BLUE_LOST);
            return;
        }
        until = now + (job == PAIR ? PAIR_US : ASK_US);
    }
    /* Not every phone tells the time. One that is here and does not has been waited for long enough. */
    if (port_blue_shares() && port_blue_here() && until > now + ASK_US) until = now + ASK_US;
    port_blue_time_t answer;
    int64_t seconds;
    if (port_blue_time(&answer) && foil_blue_time(answer.now, answer.now_size, answer.zone, answer.zone_size, &seconds)) {
        port_clock_set(seconds);
        atomic_store(&told, seconds);
        printf("CLOCK set from the phone\n");
        next_at = now + LATER_US;
        quiet();
        settle(FOIL_BLUE_IDLE);
    } else if (now >= until) {
        next_at = now + (time(NULL) < CLOCK_SET ? SOON_US : LATER_US);
        const foil_blue_state_t as = quiet();
        settle(by_hand && !foil_blue_here() ? FOIL_BLUE_LOST : as);
    }
}
