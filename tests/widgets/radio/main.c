/* Plays what "what" says: an address, a path at "base_url", or "@" and the path of a list whose first address it is. */
#include <string.h>
#include "foil.h"

static struct { int started, state, waited, played, fetched; } said;
static char body[66000], url[1400], what[1100];
static int h;

FOIL_OUT(start)
{
    foil_config_get("what", what, sizeof what);
    foil_config_get("base_url", url, sizeof url);
    said.started = 99;
    if (what[0] == '@') {
        strcat(url, what + 1);
        h = foil_http_start("GET", url, "", "", "", 0);
        return;
    }
    if (what[0] == '/') strcat(url, what);
    else strcpy(url, what);
    said.started = foil_stream_start(url);
}

FOIL_OUT(update)
{
    foil_http_res_t res;
    if (h > 0 && (said.fetched = foil_http_poll(h, &res, sizeof res, body, sizeof body)) != 0) {
        foil_http_close(h);
        h = 0;
        char *at = strstr(body, "http");
        int n = 0;
        while (at && at[n] > ' ') n++;
        if (at) at[n] = 0, said.started = foil_stream_start(at);
    }
    said.state = foil_stream_state();
    said.waited += said.state == FOIL_STREAM_WAITS;
    said.played += said.state == FOIL_STREAM_PLAYS;
}
FOIL_OUT(draw) { foil_box(0, 0, 9, 9, 0, 1, 255); }
FOIL_OUT(leave) { foil_keep(&said, sizeof said); }
