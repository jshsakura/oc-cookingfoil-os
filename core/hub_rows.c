/* The short rows of the hub's games on the tablet's home, on the network thread of hub.c. */
#ifdef FOIL_TABLET

#include "feed.h"
#include "hub_internal.h"

#define EVERY_US 1800000000LL
#define AGAIN_US 60000000LL
/* Asked system by system: among the newest of all systems there may be none that this device can run. */
static const char *const SYSTEMS[] = {"gb", "gbc", "nes",
#if defined(FOIL_CORES) || defined(FOIL_CORE_FILES)
    "gba", "snes", "sms", "gg", "pce", "lynx",
#endif
};
enum { ASKS = sizeof SYSTEMS / sizeof *SYSTEMS, UNITS = FOIL_ROWS * ASKS };

static struct {
    pthread_mutex_t lock;
    bool wanted[FOIL_ROWS], read[UNITS];
    int64_t due[UNITS];
    int epoch;
    foil_store_item_t came[FOIL_ROWS][FOIL_ROW_GAMES];
    int count[FOIL_ROWS], arrivals;
} rows = {.lock = PTHREAD_MUTEX_INITIALIZER};

/* What each system answered; only the network thread looks at it. */
static FOIL_FAR struct {
    foil_store_item_t item[FOIL_ROW_GAMES];
    int count;
} parts[UNITS];

/* The interface's own, taken over when it asks how many arrivals there were. */
static struct {
    foil_store_item_t item[FOIL_ROWS][FOIL_ROW_GAMES];
    int count[FOIL_ROWS], seen;
} own;

static void path_of(int unit, char *out, size_t size) { snprintf(out, size, "%s/config/row-%d-%s.json", port_home_dir(), unit / ASKS, SYSTEMS[unit % ASKS]); }

/* The best of each system by turns, then the second of each, until the row is full. */
static void mix(int row)
{
    int n = 0;
    pthread_mutex_lock(&rows.lock);
    for (int rank = 0; rank < FOIL_ROW_GAMES; rank++) {
        for (int k = 0; k < ASKS && n < FOIL_ROW_GAMES; k++) {
            if (rank < parts[row * ASKS + k].count) rows.came[row][n++] = parts[row * ASKS + k].item[rank];
        }
    }
    rows.count[row] = n;
    rows.arrivals++;
    pthread_mutex_unlock(&rows.lock);
}

static bool arrive(int unit, const char *json)
{
    if (!foil_json_member(json, "games")) return false;
    parts[unit].count = hub_games(json, parts[unit].item, FOIL_ROW_GAMES);
    mix(unit / ASKS);
    return true;
}

void step_rows(void)
{
    char path[200];
    for (int unit = 0; unit < UNITS; unit++) {
        pthread_mutex_lock(&rows.lock);
        const bool wanted = rows.wanted[unit / ASKS], first = wanted && !rows.read[unit];
        rows.read[unit] |= wanted;
        const int64_t due = rows.due[unit];
        pthread_mutex_unlock(&rows.lock);
        path_of(unit, path, sizeof path);
        if (first) {
            size_t n = 0;
            char *kept = (char *) foil_read_file(path, 256 * 1024, &n);
            char *text = kept ? malloc(n + 1) : NULL;
            if (text) memcpy(text, kept, n), text[n] = 0, arrive(unit, text);
            free(text);
            foil_big_free(kept);
        }
        lock();
        const bool ready = net.saved.token[0] && net.hub == FOIL_HUB_READY && !net.resting && !net.rest_wanted;
        const int epoch = net.epoch;
        unlock();
        if (epoch != rows.epoch) rows.epoch = epoch, memset(rows.due, 0, sizeof rows.due);
        if (!wanted || !ready || foil_wifi_state() != FOIL_WIFI_UP || (due && epoch == rows.epoch && port_us() < due)) continue;
        const call_t c = call_now();
        answer_t a = {.epoch = c.epoch};
        char ask[96];
        snprintf(ask, sizeof ask, "/api/retro/games?system=%s&sort=%s&pageSize=%d", SYSTEMS[unit % ASKS], unit / ASKS == FOIL_ROW_NEW ? "added" : "rating", FOIL_ROW_GAMES);
        const int status = hub_call(&c, "GET", ask, NULL, collect, stop_stale, &a);
        const bool good = status == 200 && a.length && arrive(unit, a.text);
        if (good) foil_write_file(path, a.text, a.length);
        free(a.text);
        pthread_mutex_lock(&rows.lock);
        rows.due[unit] = port_us() + (good ? EVERY_US : AGAIN_US);
        pthread_mutex_unlock(&rows.lock);
        return; /* one at a time */
    }
}

void foil_row_want(foil_row_t row)
{
    pthread_mutex_lock(&rows.lock);
    rows.wanted[row] = true;
    pthread_mutex_unlock(&rows.lock);
}

int foil_row_seen(void)
{
    pthread_mutex_lock(&rows.lock);
    if (own.seen != rows.arrivals) {
        memcpy(own.item, rows.came, sizeof own.item);
        memcpy(own.count, rows.count, sizeof own.count);
        own.seen = rows.arrivals;
    }
    pthread_mutex_unlock(&rows.lock);
    return own.seen;
}

int foil_row_count(foil_row_t row) { return own.count[row]; }
const foil_store_item_t *foil_row_item(foil_row_t row, int index) { return index >= 0 && index < own.count[row] ? &own.item[row][index] : NULL; }
bool foil_row_lay(foil_row_t row) { return own.count[row] && hub_store_lay(own.item[row], own.count[row]); }

#endif
