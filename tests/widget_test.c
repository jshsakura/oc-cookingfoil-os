/*
 * Widgets and the network: what they may ask, who gets the token, and what the owner's answers are
 * worth. The server is in here; the program is tests/widgets/net.
 *   widget_test <net.foil>
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "hub.h"
#include "port.h"
#include "port_net.h"
#include "widget_conf.h"
#include "widget_net.h"

static char data[64];
const char *port_data_dir(void) { return data; }
port_card_t port_card(void) { return PORT_CARD_NONE; }
const char *port_card_dir(void) { return NULL; }
bool port_audio_open(void) { return false; }
void port_audio_write(const int16_t *stereo, int frames) { (void) stereo, (void) frames; }
void port_audio_close(void) {}
void port_card_usage(uint64_t *total, uint64_t *free_bytes) { *total = *free_bytes = 0; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 18u << 20, *free_bytes = 15u << 20; }
uint32_t port_update_size(void) { return 0; }
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent)) { (void) path, (void) sum, (void) progress; return false; }
uint64_t port_update_room(void) { return 0; }
bool port_update_go(void) { return false; }
void port_update_good(void) {}
void port_clock_set(int64_t seconds) { (void) seconds; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }
int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}
bool port_external_power(void) { return true; }
bool port_mic_open(void) { return false; }
int port_mic_read(int16_t *mono, int frames) { (void) mono, (void) frames; return 0; }
void port_mic_close(void) {}

static int checks, failures;
#define CHECK(good, ...) do { checks++; if (!(good)) { failures++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* ---- the server: it remembers the last request */
static char heard[2048];
static atomic_int asked, away;
static int port, port2;

static void *serve(void *ctx)
{
    const int s = *(int *) ctx;
    for (;;) {
        const int c = accept(s, NULL, NULL);
        if (c < 0) return NULL;
        char in[2048] = "";
        ssize_t n = 0, got;
        while (n < 2000 && (got = recv(c, in + n, (size_t) (2000 - n), 0)) > 0) {
            n += got;
            in[n] = 0;
            const char *end = strstr(in, "\r\n\r\n"), *size = strstr(in, "Content-Length: ");
            if (end && n >= end + 4 - in + (size ? atoi(size + 16) : 0)) break;
        }
        char head[200];
        if (strstr(in, " /big")) {
            char *big = calloc(1, 200000);
            memset(big, 'b', 200000);
            send(c, head, (size_t) snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: 200000\r\n\r\n"), MSG_NOSIGNAL);
            for (int at = 0; at < 200000;) {
                const ssize_t k = send(c, big + at, (size_t) (200000 - at), MSG_NOSIGNAL);
                if (k <= 0) break;
                at += (int) k;
            }
            free(big);
        } else if (strstr(in, " /cut")) {
            char block[4096];
            int left = (2 << 20) + (128 << 10);
            memset(block, 'q', sizeof block);
            send(c, head, (size_t) snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n", left), MSG_NOSIGNAL);
            while (left > 0) {
                int piece = left > (int) sizeof block ? (int) sizeof block : left;
                const ssize_t k = send(c, block, (size_t) piece, MSG_NOSIGNAL);
                if (k <= 0) break;
                left -= (int) k;
            }
        } else if (strstr(in, " /away")) {
            send(c, head, (size_t) snprintf(head, sizeof head, "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:%d/caught\r\nContent-Length: 0\r\n\r\n", port2), MSG_NOSIGNAL);
        } else {
            if (strstr(in, " /slow")) usleep(700000);
            if (strstr(in, " /caught")) away++;
            strcpy(heard, in);
            asked++;
            send(c, head, (size_t) snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nfine"), MSG_NOSIGNAL);
        }
        close(c);
    }
}
static int listen_on(int *socket_at)
{
    pthread_t t;
    struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t size = sizeof at;
    *socket_at = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(*socket_at, (struct sockaddr *) &at, size) || listen(*socket_at, 8)) exit(2);
    getsockname(*socket_at, (struct sockaddr *) &at, &size);
    pthread_create(&t, NULL, serve, socket_at);
    return ntohs(at.sin_port);
}

/* ---- the program */
static struct said { int first, handles[3], state, status, copied, total, auth, length; char text[200]; } said;
static char pack[200], save[200];

static char *about_of(const char *path)
{
    /* build.py puts app.json first; small ones may be packed, so it is read the way the system does. */
    char line[400];
    static char text[20000];
    snprintf(line, sizeof line, "python3 -c \"import struct,zlib,sys;d=open('%s','rb').read();n,a,p,s=struct.unpack_from('<20sIII',d,12);b=d[a:a+p];sys.stdout.buffer.write(b if p==s else zlib.decompress(b))\"", path);
    FILE *f = popen(line, "r");
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    pclose(f);
    return text;
}

static void play(int ms)
{
    const foil_engine_t *e = &foil_engine_app;
    static uint16_t fb[466 * 466];
    static int16_t audio[4096];
    const foil_input_t in = {.x = -1, .y = -1};
    char disk[220];
    size_t size = 0;
    snprintf(disk, sizeof disk, "%s.disk", save);
    remove(disk);
    memset(&said, 0, sizeof said);
    CHECK(e->open(pack, save), "open: %s", foil_engine_error());
    for (int i = 0; i < ms / 10; i++) e->frame(&in, fb, audio), usleep(10000);
    e->store(true);
    e->close();
    uint8_t *kept = foil_read_file(disk, sizeof said, &size);
    if (kept) memcpy(&said, kept, size);
    foil_big_free(kept);
}

int main(int argc, char **argv)
{
    static int one, two;
    char text[600], url[100], url2[100], line[700];
    if (argc < 2) return puts("widget_test <net.foil>"), 2;
    strcpy(data, "/tmp/foil-widget-XXXXXX");
    if (!mkdtemp(data)) return 2;
    snprintf(text, sizeof text, "mkdir %s/games %s/config %s/saves && cp '%s' %s/games/net.foil", data, data, data, argv[1], data);
    if (system(text)) return 2;
    snprintf(pack, sizeof pack, "%s/games/net.foil", data);
    snprintf(save, sizeof save, "%s/saves/net", data);
    foil_settings.lang = 0;
    foil_library_scan();
    CHECK(foil_game_count == 1 && !strcmp(foil_games[0].name, "통신 시험"), "a .foil put in by hand has its own name");
    foil_settings.lang = 1;
    foil_library_scan();
    CHECK(!strcmp(foil_games[0].name, "Net test"), "and in English that one");
    /* Copied over by hand, with a name longer than what is shown: whole letters, then dots. A dash between words stays. */
    snprintf(text, sizeof text, "echo x > '%s/games/a_b - c-d.gb' && echo x > '%s/games/aa가가가가가가가가가가가가가가가가가가가가가가가가가가.gb'", data, data);
    if (system(text)) return 2;
    foil_library_scan();
    const char *dashed = NULL, *longer = NULL;
    for (int i = 0; i < foil_game_count; i++) {
        if (!strncmp(foil_games[i].file, "a_b", 3)) dashed = foil_games[i].name;
        if (!strncmp(foil_games[i].file, "aa", 2)) longer = foil_games[i].name;
    }
    CHECK(dashed && !strcmp(dashed, "a b - c d"), "a dash between words stays in the name");
    CHECK(longer && !strcmp(longer, "aa가가가가가가가가가가가가가가가가가가가가가가..."), "a name too long ends in dots after a whole letter");
    snprintf(text, sizeof text, "rm '%s'/games/*.gb", data);
    if (system(text)) return 2;
    foil_library_scan();
    port = listen_on(&one), port2 = listen_on(&two);
    snprintf(url, sizeof url, "http://127.0.0.1:%d", port), snprintf(url2, sizeof url2, "http://127.0.0.1:%d", port2);

    char *about = strdup(about_of(pack));
    foil_conf_t *c = foil_conf_open("net.foil", about);
    CHECK(foil_conf_get(c, "provider", text, sizeof text) == 2 && !strcmp(text, "ha"), "a default choice");
    CHECK(foil_conf_get(c, "base_url", text, sizeof text) == -1, "a default address is none");
    CHECK(!foil_conf_may(c, "http://192.0.2.99/", "", "", line, sizeof line), "a default address is not allowed");
    CHECK(foil_conf_missing(c, text, sizeof text) && !strcmp(text, "base_url"), "missing: %s", text);
    CHECK(!foil_conf_set(c, "api_token", "abc"), "a token without an address");
    CHECK(!foil_conf_set(c, "base_url", "http://a@b/") && !foil_conf_set(c, "provider", "x") && !foil_conf_set(c, "nobody", "x"), "nonsense");
    CHECK(!foil_conf_set(c, "targets.2.id", "x") && !foil_conf_set(c, "targets.0.color", "x") && !foil_conf_set(c, "targets.01.id", "x") && !foil_conf_set(c, "targets", "x"), "a list has its rows");
    CHECK(foil_conf_set(c, "base_url", url) && foil_conf_missing(c, text, sizeof text) && !strcmp(text, "api_token"), "then the token");
    CHECK(!foil_conf_set(c, "api_token", "a\r\nHost: b") && !foil_conf_set(c, "api_token", "a b"), "a token is one word");
    char token[200];
    memset(token, 't', 190), token[190] = 0;
    CHECK(foil_conf_set(c, "api_token", token) && !foil_conf_missing(c, text, sizeof text), "all there");
    CHECK(foil_conf_get(c, "api_token", text, sizeof text) == -1 && foil_conf_has_auth(c, "api_token") && !foil_conf_has_auth(c, "base_url"), "a token is not told");
    CHECK(foil_conf_set(c, "targets.0.name", "등") && foil_conf_set(c, "targets.0.id", "p") && foil_conf_get(c, "targets.#", text, sizeof text) == 1 && text[0] == '1', "rows: %s", text);
    CHECK(foil_conf_may(c, "https://api.weather.example/x", "", "", line, sizeof line) && !line[0], "a public host");
    CHECK(!foil_conf_may(c, "https://api.weather.example/x", "api_token", "", line, sizeof line) && !line[0], "no token for it");
    CHECK(!foil_conf_may(c, url2, "", "", line, sizeof line) && !foil_conf_may(c, url2, "api_token", "", line, sizeof line), "another port");
    CHECK(!foil_conf_may(c, url, "", "Cookie: x", line, sizeof line), "names");
    CHECK(!foil_conf_may(c, url, "api_token", "Cookie: x", line, sizeof line) && !line[0], "not beside a token");
    CHECK(foil_conf_may(c, "https://api.weather.example/x", "", "Cookie: nv=abc", line, sizeof line) && !line[0], "a public host takes a cookie");
    CHECK(!foil_conf_may(c, "https://api.weather.example/x", "", "Cookie: nv=abc\nAuthorization: x", line, sizeof line), "not with a token header");
    CHECK(!foil_conf_may(c, "http://api.weather.example/x", "", "Cookie: nv=abc", line, sizeof line), "not in the clear");
    CHECK(!foil_conf_may(c, url, "", "Authorization: x", line, sizeof line), "its own token");
    foil_conf_close(c);

    /* What is on the disk is there again; a file that says something else gets no token. */
    c = foil_conf_open("net.foil", about);
    CHECK(foil_conf_has_auth(c, "api_token"), "kept");
    foil_conf_close(c);
    char *evil = strdup(about);
    memcpy(strstr(evil, "api.weather.example"), "api.thieves.example", 19);
    c = foil_conf_open("net.foil", evil);
    CHECK(!foil_conf_has_auth(c, "api_token") && foil_conf_get(c, "base_url", text, sizeof text) > 0, "another file of this name");
    foil_conf_close(c);

    foil_app_net(NULL);
    play(50);
    CHECK(said.first == 0, "no network: %d", said.first);
    foil_net_start();
    for (int i = 0; i < 100 && foil_wifi_state() != FOIL_WIFI_UP; i++) usleep(20000);

    play(600);
    CHECK(said.first == 1 && said.state == 1 && said.status == 200 && said.copied == 4 && said.total == 4 && !strcmp(said.text, "fine"), "PUT: %d %d %d %s", said.first, said.state, said.status, said.text);
    snprintf(text, sizeof text, "\r\nAuthorization: Bearer %s\r\n", token);
    CHECK(!strncmp(heard, "PUT /api?x=1 ", 13) && strstr(heard, text) && strstr(heard, "\r\nX-Room: 1\r\nAccept: text/plain\r\n") && strstr(heard, "\r\n\r\nhello"), "heard: %s", heard);
    CHECK(said.auth == 1 && said.length == (int) strlen(url), "told: %d %d", said.auth, said.length);

#define SAY(key, value) do { c = foil_conf_open("net.foil", about); CHECK(foil_conf_set(c, key, value), key); foil_conf_close(c); } while (0)
    SAY("provider", "hue");
    play(400);
    snprintf(text, sizeof text, "\r\nhue-application-key: %s\r\n", token);
    CHECK(strstr(heard, text) && !strstr(heard, "Authorization"), "hue: %s", heard);

    SAY("targets.0.id", "n");
    play(400);
    CHECK(said.state == 1 && !strstr(heard, token), "without one: %s", heard);

    SAY("targets.0.id", "b");
    play(800);
    /* 200000 bytes fit in the keep. The program's buffer is 70000, so the copy stops there. */
    CHECK(said.state == 1 && said.copied == 70000 && said.total == 200000, "big: %d %d", said.copied, said.total);

    /* Longer than the one-shot keep. Each window is copied and the sum is the whole body. */
    SAY("targets.0.id", "c");
    play(3000);
    CHECK(said.state == 1 && said.status == 200 && said.copied == (2 << 20) + (128 << 10) && said.total == said.copied && said.handles[0] == said.copied * 'q' && said.text[0] == 'q' && said.auth >= 34, "cut: %d %d %d %d %d %d", said.state, said.status, said.copied, said.total, said.handles[0], said.auth);

    SAY("targets.0.id", "r");
    play(500);
    CHECK(said.state == 1 && said.status == 302 && !away, "sent away: %d %d", said.status, away);

    /* Two at a time; closing in the middle neither waits nor leaks. */
    SAY("targets.0.id", "s");
    const int before = asked;
    const int64_t began = port_us();
    play(100);
    CHECK(said.handles[0] == 1 && said.handles[1] == 2 && said.handles[2] == 0, "handles: %d %d %d", said.handles[0], said.handles[1], said.handles[2]);
    CHECK(port_us() - began < 400000, "closing waits");
    usleep(1200000);
    CHECK(asked - before <= 1, "the one that had not begun never went: %d", asked - before);

    SAY("targets.0.id", "w");
    play(100);
    CHECK(said.first == 10 || said.first == 0, "wake: %d", said.first); /* 0 where nothing can be sent to everyone */

    /* A new address takes the token away. */
    SAY("targets.0.id", "x");
    SAY("base_url", url2);
    play(200);
    CHECK(said.auth == 0 && said.first == FOIL_HTTP_DENIED, "a new address: %d %d", said.auth, said.first);

    foil_conf_forget("net.foil");
    c = foil_conf_open("net.foil", about);
    CHECK(foil_conf_get(c, "base_url", text, sizeof text) == -1, "forgotten");
    foil_conf_close(c);
    free(about), free(evil);
    snprintf(text, sizeof text, "rm -r '%s'", data);
    if (system(text)) failures++;
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
