/* The home of Home Assistant: read from its answer, pressed, and what is kept of what the owner typed. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "foil_app.h"
#include "ha.h"
#include "port.h"
#include "widget_net.h"

static int failures;
#define CHECK(good, words) ((good) ? (void) 0 : (void) (failures++, printf("WRONG %s\n", words)))
static int64_t now = 1000000;
int64_t port_us(void) { return now; }
static char home[64] = "/tmp/foil-ha-XXXXXX";
const char *port_data_dir(void) { return home; }
foil_settings_t foil_settings;

static struct { char url[300], auth[500], body[2000]; const char *says; int status, state, count; } net = {.status = 200, .state = FOIL_HTTP_DONE};
static foil_fetch_t *start(const char *method, const char *url, const char *lines, const char *auth, const void *body, size_t size, bool stream)
{
    (void) lines;
    CHECK(!strcmp(method, "POST"), "only posts");
    snprintf(net.url, sizeof net.url, "%s", url), snprintf(net.auth, sizeof net.auth, "%s", auth);
    snprintf(net.body, sizeof net.body, "%.*s", (int) size, (const char *) body);
    net.count++;
    return (foil_fetch_t *) &net;
}
static void look(foil_fetch_t *f, foil_http_res_t *out, void *body, size_t max)
{
    (void) f;
    size_t n = net.says ? strlen(net.says) : 0;
    if (n > max) n = max;
    if (n) memcpy(body, net.says, n);
    *out = (foil_http_res_t) {.state = net.state, .status = net.status, .copied_len = (int) n, .total_len = (int) n};
}
static void end(foil_fetch_t *f) { (void) f; }
static const foil_app_net_t NET = {start, look, end, NULL};
const foil_app_net_t *foil_widget_net(void) { return &NET; }

#define T "\t"
static const char HOME[] =
    "sensor.t" T "거실" T "거실 온도" T "21.5" T "temperature" T "°C" T T T T T T T T T T "\n"
    "light.a" T "거실" T "거실 조명" T "on" T T T "128" T "brightness" T T T T T T T T "\n"
    "light.b" T "안방" T "스탠드" T "off" T T T T "onoff" T T T T T T T T "\n"
    "climate.c" T "거실" T "에어컨" T "heat" T T T T T T T T "23" T "21.5" T "16" T "30" T "1" "\n"
    "cover.d" T "거실" T "커튼" T "closed" T T T T T "0" T T T T T T T "\n"
    "switch.e" T T "현관등" T "unavailable" T T T T T T T T T T T T "\n"
    "scene.f" T T "잘 때" T "unknown" T T T T T T T T T T T T "\n"
    "media_player.g" T "거실" T "TV" T "playing" T T T T T T T "0.4" T T T T T "\n"
    "nonsense\n"
    "light.x/../y" T "거실" T "나쁜 이름" T "on" T T T T T T T T T T T T "\n"
    "light.cut" T "거실" T "잘린";

static int find(const char *id)
{
    for (int i = 0; i < foil_ha_count(); i++) if (!strcmp(foil_ha_thing(i)->id, id)) return i;
    return -1;
}
static void turn(void) { now += 100000, foil_ha_want(), foil_ha_tick(); }
static bool sent(const char *path, const char *body)
{
    turn(); /* what came before is done, and this goes out */
    if (strcmp(net.url + strlen(foil_ha_address()), path) || strcmp(net.body, body)) return printf("sent %s %s\n", net.url, net.body), false;
    return true;
}

int main(int argc, char **argv)
{
    if (argc > 1) { /* an answer from a file, as it is read */
        static char text[65536];
        FILE *f = fopen(argv[1], "rb");
        if (!f) return 1;
        text[fread(text, 1, sizeof text - 1, f)] = 0;
        fclose(f);
        foil_ha_read(text);
        for (int i = 0; i < foil_ha_count(); i++) {
            const foil_ha_thing_t *t = foil_ha_thing(i);
            printf("%s | %s | %s | %s%s | on %d level %d/%d want %.1f now %.1f\n", foil_ha_room(t->room), t->id, t->name, t->state, t->unit, t->on, t->has_level, t->level, (double) t->want, (double) t->now);
        }
        return 0;
    }
    if (!mkdtemp(home)) return 1;
    char path[200];
    snprintf(path, sizeof path, "%s/config", port_home_dir());
    mkdir(path, 0755);

    CHECK(foil_ha_state() == FOIL_HA_UNSET, "nothing was typed");
    turn();
    CHECK(net.count == 0, "nothing is asked of nobody");
    CHECK(!foil_ha_set_address("") && !foil_ha_set_address("ftp://a") && !foil_ha_set_address("http://me@evil") && !foil_ha_set_address("a\"b"), "what is no address");
    CHECK(foil_ha_set_address("192.168.0.9") && !strcmp(foil_ha_address(), "http://192.168.0.9:8123"), "the usual port");
    CHECK(foil_ha_set_address("https://home.example/lovelace/0") && !strcmp(foil_ha_address(), "https://home.example"), "of a page only the server");
    CHECK(foil_ha_set_address("http://ha.local:80/") && !strcmp(foil_ha_address(), "http://ha.local:80"), "a port of its own");
    CHECK(!foil_ha_set_token("short") && !foil_ha_set_token("aaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"x"), "what is no token");
    CHECK(foil_ha_set_token(" abcdefghijklmnopqrstuvwxyz.0123\n") && foil_ha_has_token(), "a token");
    CHECK(foil_ha_state() == FOIL_HA_WAITING, "it is asked soon");

    net.says = HOME;
    turn();
    CHECK(!strcmp(net.url, "http://ha.local:80/api/template") && !strcmp(net.auth, "Authorization: Bearer abcdefghijklmnopqrstuvwxyz.0123"), "who is asked, and with what");
    turn();
    CHECK(foil_ha_state() == FOIL_HA_READY && foil_ha_count() == 8, "all that can be read");
    CHECK(foil_ha_rooms() == 3 && !strcmp(foil_ha_room(0), "거실") && !strcmp(foil_ha_room(1), "안방") && !foil_ha_room(2)[0], "the rooms, and what is in none last");
    const foil_ha_thing_t *t = foil_ha_thing(0);
    CHECK(!strcmp(t->id, "light.a") && !strcmp(t->name, "조명") && t->on && t->has_level && t->level == 50, "a lamp that dims");
    CHECK(!foil_ha_thing(find("light.b"))->has_level, "one that does not");
    t = foil_ha_thing(find("climate.c"));
    CHECK(t->on && t->want == 23 && t->now == 21.5f && t->least == 16 && t->most == 30, "the climate");
    CHECK(!foil_ha_thing(find("switch.e"))->there && foil_ha_thing(find("media_player.g"))->level == 40, "one that is away, and how loud");

    foil_ha_press(find("light.a"));
    CHECK(!foil_ha_thing(0)->on, "shown at once");
    foil_ha_press(find("scene.f"));
    foil_ha_level(find("cover.d"), 30), foil_ha_level(find("cover.d"), 55);
    foil_ha_warmth(find("climate.c"), 99);
    foil_ha_press(find("switch.e")), foil_ha_press(find("sensor.t")), foil_ha_press(-1), foil_ha_press(999);
    CHECK(sent("/api/services/light/turn_off", "{\"entity_id\":\"light.a\"}"), "the first");
    CHECK(sent("/api/services/scene/turn_on", "{\"entity_id\":\"scene.f\"}"), "another right after is not lost");
    CHECK(sent("/api/services/cover/set_cover_position", "{\"entity_id\":\"cover.d\",\"position\":55}"), "of a finger that moves only the last");
    CHECK(sent("/api/services/climate/set_temperature", "{\"entity_id\":\"climate.c\",\"temperature\":30.0}"), "no warmer than it goes");
    const int before = net.count;
    turn();
    CHECK(net.count == before, "it gets a moment to happen");
    now += 2000000, turn(), turn();
    CHECK(net.count == before + 1 && foil_ha_thing(0)->on, "then what is so is shown again");

    /* A network that comes and goes. */
    net.state = FOIL_HTTP_ERROR, now += 6000000, turn(), turn();
    CHECK(foil_ha_state() == FOIL_HA_READY, "one answer that did not come is not worth a word");
    now += 5000000, turn(), turn();
    CHECK(foil_ha_state() == FOIL_HA_AWAY && foil_ha_count() == 8, "two are, and what was read stays");
    for (int i = 0; i < 8; i++) now += 15000000, turn(), turn();
    const int tries = net.count;
    now += 15000000, turn(), turn();
    CHECK(net.count == tries + 1, "it never waits long to ask again");
    net.state = FOIL_HTTP_DONE, now += 15000000, turn(), turn();
    CHECK(foil_ha_state() == FOIL_HA_READY, "back on its own");

    net.state = FOIL_HTTP_ERROR, foil_ha_press(find("light.b")), turn(), turn();
    net.state = FOIL_HTTP_DONE, now += 5000000;
    CHECK(sent("/api/services/light/turn_on", "{\"entity_id\":\"light.b\"}"), "what did not get there is said again");
    turn();
    net.state = FOIL_HTTP_ERROR, foil_ha_press(find("media_player.g")), turn(), turn();
    const int played = net.count;
    net.state = FOIL_HTTP_DONE, now += 5000000, turn();
    CHECK(net.count == played + 1 && strstr(net.url, "/api/template"), "to play or to pause is not said twice");
    turn();
    net.state = FOIL_HTTP_ERROR, foil_ha_press(find("scene.f")), turn(), now += 20000000, turn();
    net.state = FOIL_HTTP_DONE, now += 20000000, turn();
    CHECK(strstr(net.url, "/api/template"), "what was pressed long ago is let go");
    turn();

    net.status = 401, now += 20000000, turn(), turn();
    CHECK(foil_ha_state() == FOIL_HA_REFUSED && foil_ha_count() == 8, "a token that is no good");
    now += 60000000;
    const int quiet = net.count;
    foil_ha_tick();
    CHECK(net.count == quiet, "nobody looks, nobody asks");
    CHECK(foil_ha_set_address("other.local") && !foil_ha_has_token() && !foil_ha_count(), "another server does not get the token");
    foil_ha_forget();
    CHECK(!foil_ha_address()[0], "forgotten");

    snprintf(path, sizeof path, "rm -r %s", home);
    if (system(path)) return 1;
    puts(failures ? "the home of Home Assistant is wrong" : "the home of Home Assistant is sound");
    return failures != 0;
}
