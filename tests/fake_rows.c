/* The hub's games for the tablet's home, and the real feeds: FOIL_FAKE_FEEDS=1 lets core/hub_feed.c out to
 * the addresses in <data>/config/feeds.txt. For the PC build that has tests/fake_net.c. */
#include <unistd.h>

#include "feed.h"
#include "hub_art.h"
#include "hub_internal.h"

hub_net_t net = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void *feed(void *unused)
{
    for (;; usleep(20000)) step_feed();
    return unused;
}

__attribute__((constructor)) static void start(void)
{
    pthread_t thread;
    if (getenv("FOIL_FAKE_FEEDS")) pthread_create(&thread, NULL, feed, NULL);
}

void foil_row_want(foil_row_t row) { (void) row; }
int foil_row_seen(void) { return 1; }
int foil_row_count(foil_row_t row) { (void) row; return foil_store_count() < FOIL_ROW_GAMES ? foil_store_count() : FOIL_ROW_GAMES; }
const foil_store_item_t *foil_row_item(foil_row_t row, int index)
{
    return foil_store_item(row == FOIL_ROW_NEW ? index : foil_row_count(row) - 1 - index);
}
bool foil_row_lay(foil_row_t row) { (void) row; return true; }

/* No station is reached from there: core/radio.c asks these. */
bool foil_stream_start(const char *url, const char *hosts) { (void) url, (void) hosts; return false; }
void foil_stream_stop(void) {}
int foil_stream_state(void) { return 0; }
void foil_stream_mix(int16_t *stereo, int frames) { (void) stereo, (void) frames; }
