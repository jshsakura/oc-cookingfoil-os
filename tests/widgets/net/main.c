/* Does what the letter in "targets.0.id" says and keeps what came of it. */
#include <string.h>
#include "foil.h"

static struct { int first, handles[3], state, status, copied, total, auth, length; char text[200]; } said;
static char body[70000], base[200], url[260];
static int h, stream;

FOIL_OUT(start)
{
    char what[8] = "";
    foil_config_get("targets.0.id", what, sizeof what);
    said.length = foil_config_get("base_url", base, sizeof base);
    said.auth = foil_config_has_auth("api_token");
    if (foil_config_get("api_token", said.text, sizeof said.text) >= 0) strcpy(said.text, "LEAK");
    strcpy(url, base);
    strcat(url, what[0] == 'b' ? "/big" : what[0] == 'c' ? "/cut" : what[0] == 'r' ? "/away" : what[0] == 's' ? "/slow" : "/api?x=1");
    stream = what[0] == 'c';
    if (what[0] == 'w') said.first = foil_wol("0a:1B:2c:3D:4e:5F") * 10 + foil_wol("0a:1B:2c:3D:4e") + foil_wol("0g:1B:2c:3D:4e:5F");
    else if (what[0] == 'p') said.first = h = foil_http_start("PUT", url, "api_token", "X-Room: 1\nAccept: text/plain", "hello", 5);
    else if (what[0] == 's') for (int i = 0; i < 3; i++) said.handles[i] = foil_http_start("GET", url, "", "", "", 0);
    else if (what[0] == 'c') {
        said.auth = 0;
        said.handles[0] = 0;
        said.copied = 0;
        said.first = h = foil_http_open("GET", url, "api_token", "", "", 0);
    }
    else said.first = h = foil_http_start("GET", url, what[0] == 'n' ? "" : "api_token", "", "", 0);
}

FOIL_OUT(update)
{
    foil_http_res_t res;
    int state, i;
    if (h <= 0) return;
    if (stream) {
        if (said.state == 1 || said.state < 0) return;
        state = foil_http_poll(h, &res, sizeof res, body, sizeof body);
        if (state == FOIL_HTTP_PENDING) return;
        if (state == FOIL_HTTP_MORE) {
            if (res.copied_len > 0) {
                said.auth++;
                said.copied += res.copied_len;
                said.text[0] = body[0];
                for (i = 0; i < res.copied_len; i++) said.handles[0] += (unsigned char) body[i];
            }
            said.total = res.total_len;
            return;
        }
        said.state = state;
        said.status = res.status;
        said.total = res.total_len;
        foil_http_close(h);
        h = 0;
        return;
    }
    if (said.state) return;
    said.state = foil_http_poll(h, &res, sizeof res, body, sizeof body);
    if (!said.state) return;
    said.status = res.status, said.copied = res.copied_len, said.total = res.total_len;
    memcpy(said.text, body, res.copied_len < 199 ? res.copied_len : 199);
    foil_http_close(h);
}
FOIL_OUT(draw) { foil_box(0, 0, 9, 9, 0, 1, 255); }
FOIL_OUT(leave) { foil_keep(&said, sizeof said); }
