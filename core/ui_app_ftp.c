/*
 * Lightweight Wi-Fi FTP server (port 2121, passive mode) for /storage.
 * Lets a computer or phone upload games and download saves/recordings over LAN without USB.
 * Stops cleanly when toggled off or when leaving the app, and rescans the game library if files changed.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef ESP_PLATFORM
#include "esp_netif.h"
#endif

#include "app.h"
#include "hub.h"
#include "port.h"
#include "port_net.h"
#include "ui_kit.h"

enum { FTP_PORT = 2121, K_TOGGLE = 1,
#ifdef ESP_PLATFORM
       STACK = 6144,
#else
       STACK = 256 * 1024,
#endif
};

static atomic_bool want_on;
static atomic_bool failed; /* the port was taken */
static atomic_int transfers;
static atomic_bool dirty;
static pthread_t worker;
static bool worker_up;
static char ip_text[32] = "0.0.0.0";

static void refresh_ip(void)
{
#ifdef ESP_PLATFORM
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (sta && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
        const uint8_t *ip = (const uint8_t *) &info.ip.addr;
        snprintf(ip_text, sizeof ip_text, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        return;
    }
#endif
    snprintf(ip_text, sizeof ip_text, "127.0.0.1");
}

/* The file system takes "Config. " for the same folder. */
static bool is_private(const char *name)
{
    size_t n = strlen(name);
    while (n && (name[n - 1] == '.' || name[n - 1] == ' ')) n--;
    return (n == 6 && !strncasecmp(name, "config", 6)) || (n == 5 && (!strncasecmp(name, "cores", 5) || !strncasecmp(name, "shell", 5))); /* programs come from the hub alone, and the key of this device goes nowhere */
}

/* The memory card is a folder of this name beside the others. */
#define CARD_NAME "sd"

/* Normalizes a virtual FTP path under "/" so ".." can never escape port_data_dir(). */
static void norm_path(const char *cwd, const char *arg, char *out, size_t size)
{
    char joined[320];
    if (!arg || !arg[0]) snprintf(joined, sizeof joined, "%s", cwd);
    else if (arg[0] == '/') snprintf(joined, sizeof joined, "%s", arg);
    else snprintf(joined, sizeof joined, "%s/%s", strcmp(cwd, "/") ? cwd : "", arg);

    char *parts[24];
    int depth = 0;
    char *save = NULL;
    for (char *tok = strtok_r(joined, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
        if (!strcmp(tok, ".")) continue;
        if (!strcmp(tok, "..")) {
            if (depth > 0) depth--;
        } else if (depth < 24) {
            parts[depth++] = tok;
        }
    }
    if (!depth) {
        snprintf(out, size, "/");
        return;
    }
    /* The settings hold passwords and tokens, and whoever is in this network can log in here. */
    const bool is_card = !strcmp(parts[0], CARD_NAME);
    if (is_private(parts[0]) || (is_card && depth > 1 && is_private(parts[1]))) {
        snprintf(out, size, "/.private/none"); /* there is no such folder, so nothing works with it */
        return;
    }
    size_t n = 0;
    for (int i = 0; i < depth && n + 2 < size; i++) {
        n += (size_t) snprintf(out + n, size - n, "/%s", parts[i]);
    }
}

static void real_path(const char *vpath, char *out, size_t size)
{
    const size_t n = sizeof CARD_NAME;
    if (!strncmp(vpath, "/" CARD_NAME, n) && (!vpath[n] || vpath[n] == '/')) {
        const char *card = port_card_dir();
        snprintf(out, size, "%s%s", card ? card : "/gone", vpath + n);
    } else if (!strcmp(vpath, "/")) snprintf(out, size, "%s", port_data_dir());
    else snprintf(out, size, "%s%s", port_data_dir(), vpath);
}

/* All of it, or false when whoever listens is gone. */
static bool send_all(int fd, const void *bytes, size_t size)
{
    const uint8_t *p = bytes;
    while (size) {
        const ssize_t n = send(fd, p, size, MSG_NOSIGNAL);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) && atomic_load(&want_on)) continue;
        if (n <= 0) return false;
        p += n, size -= (size_t) n;
    }
    return true;
}
static bool reply(int fd, const char *s) { return send_all(fd, s, strlen(s)); }

/* Programs open a second and a third connection to move files while the first goes on looking at folders. */
enum { CLIENTS = 4, PIECE = 16384, IDLE_S = 600 };
typedef struct {
    atomic_bool busy;
    int fd, waits;            /* the way to it, and the socket a file is fetched from; or -1 */
    struct sockaddr_in calls; /* where it wants to be called instead (PORT), no port without that */
    long from;                /* REST: where in the file the next one goes on */
    char cwd[256], moved[384], line[600], path[256], real[384], out[700];
} client_t;
static client_t *clients; /* CLIENTS of them */

static void quiet(client_t *c)
{
    if (c->waits >= 0) close(c->waits);
    c->waits = -1;
    c->calls.sin_port = 0;
}
static void patient(int fd)
{
    const struct timeval most = {.tv_sec = 20};
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &most, sizeof most);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &most, sizeof most);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
}
/* The connection a file or a list goes over, or -1. */
static int open_data(client_t *c)
{
    int fd = -1;
    if (c->calls.sin_port) {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd >= 0 && connect(fd, (struct sockaddr *) &c->calls, sizeof c->calls)) close(fd), fd = -1;
    } else if (c->waits >= 0) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(c->waits, &set);
        struct timeval most = {.tv_sec = 10};
        if (select(c->waits + 1, &set, NULL, NULL, &most) > 0) fd = accept(c->waits, NULL, NULL);
    }
    quiet(c);
    if (fd >= 0) patient(fd);
    return fd;
}
/* A socket to be called on, and its port; 0 when there is none left. */
static int wait_data(client_t *c)
{
    quiet(c);
    struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = INADDR_ANY};
    socklen_t size = sizeof at;
    c->waits = socket(AF_INET, SOCK_STREAM, 0);
    if (c->waits >= 0 && !bind(c->waits, (struct sockaddr *) &at, sizeof at) && !listen(c->waits, 1) && !getsockname(c->waits, (struct sockaddr *) &at, &size)) return ntohs(at.sin_port);
    quiet(c);
    return 0;
}

static void resolve(client_t *c, const char *arg)
{
    norm_path(c->cwd, arg, c->path, sizeof c->path);
    real_path(c->path, c->real, sizeof c->real);
}
static void day_of(time_t t, struct tm *out)
{
    if (t < 0) t = 0;
    gmtime_r(&t, out);
}

enum { LONG, NAMES, FACTS };
static int entry(char *out, size_t size, int how, const char *name, const struct stat *st)
{
    static const char MONTH[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const bool folder = S_ISDIR(st->st_mode);
    struct tm t;
    day_of(st->st_mtime, &t);
    if (how == NAMES) return snprintf(out, size, "%s\r\n", name);
    if (how == FACTS) return snprintf(out, size, "type=%s;size=%lld;modify=%04d%02d%02d%02d%02d%02d; %s\r\n", folder ? "dir" : "file", (long long) st->st_size, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, name);
    return snprintf(out, size, "%crw%cr--r-- 1 foil foil %10lld %s %02d  %04d %s\r\n", folder ? 'd' : '-', folder ? 'x' : '-', (long long) st->st_size, MONTH[t.tm_mon % 12], t.tm_mday, t.tm_year + 1900, name);
}
static void list(client_t *c, const char *arg, int how)
{
    /* "-la" and its like are for the program of a shell. */
    while (*arg == '-') {
        while (*arg && *arg != ' ') arg++;
        while (*arg == ' ') arg++;
    }
    resolve(c, arg);
    struct stat st;
    if (stat(c->real, &st)) {
        quiet(c);
        reply(c->fd, "550 There is no such folder\r\n");
        return;
    }
    reply(c->fd, "150 Here it comes\r\n");
    const int data = open_data(c);
    if (data < 0) {
        reply(c->fd, "425 The data connection did not open\r\n");
        return;
    }
    bool good = true;
    if (S_ISREG(st.st_mode)) {
        const char *name = strrchr(c->path, '/');
        good = send_all(data, c->out, (size_t) entry(c->out, sizeof c->out, how, name ? name + 1 : c->path, &st));
    }
    DIR *d = S_ISDIR(st.st_mode) ? opendir(c->real) : NULL;
    const bool top = !strcmp(c->path, "/"), top_of_card = !strcmp(c->path, "/" CARD_NAME);
    if (top && port_card_dir() && stat(port_card_dir(), &st) == 0) {
        const int n = entry(c->out, sizeof c->out, how, CARD_NAME, &st);
        if (n > 0 && (size_t) n < sizeof c->out) good = send_all(data, c->out, (size_t) n);
    }
    const size_t base = strlen(c->real);
    for (struct dirent *e; good && d && (e = readdir(d)) != NULL;) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || ((top || top_of_card) && is_private(e->d_name)) || (top && !strcmp(e->d_name, CARD_NAME))) continue;
        if ((size_t) snprintf(c->real + base, sizeof c->real - base, "/%s", e->d_name) >= sizeof c->real - base || stat(c->real, &st)) continue;
        const int n = entry(c->out, sizeof c->out, how, e->d_name, &st);
        if (n > 0 && (size_t) n < sizeof c->out) good = send_all(data, c->out, (size_t) n);
    }
    if (d) closedir(d);
    close(data);
    reply(c->fd, good ? "226 That is all\r\n" : "426 The data connection broke\r\n");
}

static void give(client_t *c, const char *arg)
{
    resolve(c, arg);
    const long from = c->from;
    c->from = 0;
    struct stat st;
    FILE *f = !stat(c->real, &st) && S_ISREG(st.st_mode) ? fopen(c->real, "rb") : NULL;
    uint8_t *piece = f ? foil_big_alloc(PIECE) : NULL;
    if (!piece || (from && fseek(f, from, SEEK_SET))) {
        if (f) fclose(f);
        foil_big_free(piece);
        quiet(c);
        reply(c->fd, "550 This file cannot be read\r\n");
        return;
    }
    setvbuf(f, NULL, _IONBF, 0);
    reply(c->fd, "150 Here it comes\r\n");
    const int data = open_data(c);
    bool good = data >= 0;
    for (size_t n; good && (n = fread(piece, 1, PIECE, f)) > 0;) good = atomic_load(&want_on) && send_all(data, piece, n);
    if (ferror(f)) good = false;
    foil_big_free(piece);
    fclose(f);
    if (data >= 0) close(data);
    if (good) atomic_fetch_add(&transfers, 1);
    reply(c->fd, data < 0 ? "425 The data connection did not open\r\n" : good ? "226 That is all\r\n" : "426 It broke off\r\n");
}
static void take(client_t *c, const char *arg, bool at_end)
{
    resolve(c, arg);
    const long from = c->from;
    c->from = 0;
    FILE *f = fopen(c->real, at_end ? "ab" : from ? "r+b" : "wb");
    uint8_t *piece = f ? foil_big_alloc(PIECE) : NULL;
    if (!piece || (from && !at_end && fseek(f, from, SEEK_SET))) {
        if (f) fclose(f);
        foil_big_free(piece);
        quiet(c);
        reply(c->fd, "553 This file cannot be written\r\n");
        return;
    }
    setvbuf(f, NULL, _IONBF, 0);
    reply(c->fd, "150 Go on\r\n");
    const int data = open_data(c);
    bool came = data >= 0, kept = true;
    size_t fill = 0;
    while (came && kept) {
        const ssize_t n = recv(data, piece + fill, PIECE - fill, 0);
        if (n < 0 || !atomic_load(&want_on)) came = false;
        if (n > 0) fill += (size_t) n;
        /* Whole pieces: the card writes those far faster. */
        if (fill == PIECE || (n <= 0 && fill)) kept = fwrite(piece, 1, fill, f) == fill, fill = 0;
        if (n <= 0) break;
    }
    foil_big_free(piece);
    if (fclose(f)) kept = false;
    if (data >= 0) close(data);
    atomic_store(&dirty, true);
    if (came && kept) atomic_fetch_add(&transfers, 1);
    reply(c->fd, data < 0 ? "425 The data connection did not open\r\n" : !kept ? "452 There is no room left\r\n" : came ? "226 It is here\r\n" : "426 It broke off\r\n");
}

/* One order. False when it was the last. */
static bool obey(client_t *c, char *line)
{
    char *arg = strchr(line, ' ');
    if (arg) for (*arg++ = 0; *arg == ' '; arg++) {}
    else arg = line + strlen(line);
#define IS(word) (!strcasecmp(line, word))
    const int fd = c->fd;
    struct stat st;
    if (IS("USER")) return reply(fd, "331 Any password will do\r\n");
    if (IS("PASS")) return reply(fd, "230 Come in\r\n");
    if (IS("SYST")) return reply(fd, "215 UNIX Type: L8\r\n");
    if (IS("FEAT")) return reply(fd, "211-What there is\r\n UTF8\r\n SIZE\r\n MDTM\r\n EPSV\r\n PASV\r\n REST STREAM\r\n MLST type*;size*;modify*;\r\n211 End\r\n");
    if (IS("OPTS") || IS("TYPE") || IS("NOOP") || IS("MODE") || IS("STRU") || IS("ALLO") || IS("SITE") || IS("MFMT") || IS("CLNT")) return reply(fd, "200 Good\r\n");
    if (IS("ABOR")) return quiet(c), reply(fd, "226 Nothing is under way\r\n");
    if (IS("AUTH") || IS("PBSZ") || IS("PROT")) return reply(fd, "502 Without encryption only\r\n");
    if (IS("QUIT")) return reply(fd, "221 Goodbye\r\n"), false;
    if (IS("PWD") || IS("XPWD")) return snprintf(c->out, sizeof c->out, "257 \"%s\" is where you are\r\n", c->cwd), reply(fd, c->out);
    if (IS("CWD") || IS("XCWD") || IS("CDUP") || IS("XCUP")) {
        resolve(c, IS("CDUP") || IS("XCUP") ? ".." : arg);
        if (stat(c->real, &st) || !S_ISDIR(st.st_mode)) return reply(fd, "550 There is no such folder\r\n");
        memcpy(c->cwd, c->path, sizeof c->cwd);
        return reply(fd, "250 There you are\r\n");
    }
    if (IS("PASV") || IS("EPSV")) {
        const int port = wait_data(c);
        struct sockaddr_in me = {0};
        socklen_t size = sizeof me;
        /* The address it reached us at is the one it can reach. */
        if (!port || getsockname(fd, (struct sockaddr *) &me, &size)) return reply(fd, "425 No connection is free\r\n");
        const uint8_t *ip = (const uint8_t *) &me.sin_addr.s_addr;
        if (IS("EPSV")) snprintf(c->out, sizeof c->out, "229 Call me (|||%d|)\r\n", port);
        else snprintf(c->out, sizeof c->out, "227 Call me (%u,%u,%u,%u,%d,%d)\r\n", ip[0], ip[1], ip[2], ip[3], port >> 8, port & 255);
        return reply(fd, c->out);
    }
    if (IS("PORT")) {
        unsigned v[6];
        struct sockaddr_in it = {0};
        socklen_t size = sizeof it;
        if (sscanf(arg, "%u,%u,%u,%u,%u,%u", v, v + 1, v + 2, v + 3, v + 4, v + 5) != 6 || getpeername(fd, (struct sockaddr *) &it, &size)) return reply(fd, "501 That is no address\r\n");
        quiet(c);
        /* Only itself is called, never somebody else on its word. */
        it.sin_port = htons((uint16_t) ((v[4] & 255) << 8 | (v[5] & 255)));
        c->calls = it;
        return reply(fd, "200 I will call\r\n");
    }
    if (IS("LIST")) return list(c, arg, LONG), true;
    if (IS("NLST")) return list(c, arg, NAMES), true;
    if (IS("MLSD")) return list(c, arg, FACTS), true;
    if (IS("MLST")) {
        resolve(c, arg);
        if (stat(c->real, &st)) return reply(fd, "550 There is no such file\r\n");
        int n = snprintf(c->out, sizeof c->out, "250-Here it is\r\n ");
        n += entry(c->out + n, sizeof c->out - (size_t) n, FACTS, c->path, &st);
        return send_all(fd, c->out, strlen(c->out)) && reply(fd, "250 End\r\n");
    }
    if (IS("SIZE") || IS("MDTM")) {
        resolve(c, arg);
        if (stat(c->real, &st) || !S_ISREG(st.st_mode)) return reply(fd, "550 There is no such file\r\n");
        struct tm t;
        day_of(st.st_mtime, &t);
        if (IS("SIZE")) snprintf(c->out, sizeof c->out, "213 %lld\r\n", (long long) st.st_size);
        else snprintf(c->out, sizeof c->out, "213 %04d%02d%02d%02d%02d%02d\r\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
        return reply(fd, c->out);
    }
    if (IS("REST")) return c->from = strtol(arg, NULL, 10), reply(fd, "350 From there on\r\n");
    if (IS("RETR")) return give(c, arg), true;
    if (IS("STOR") || IS("APPE")) return take(c, arg, IS("APPE")), true;
    if (IS("DELE") || IS("RMD") || IS("XRMD") || IS("MKD") || IS("XMKD")) {
        resolve(c, arg);
        const bool makes = IS("MKD") || IS("XMKD"), file = IS("DELE");
        if (!strcmp(c->path, "/")) return reply(fd, "550 Not this one\r\n");
        if (makes ? mkdir(c->real, 0775) : file ? remove(c->real) : rmdir(c->real)) return reply(fd, errno == ENOTEMPTY || errno == EEXIST ? (makes ? "550 It is there already\r\n" : "550 It is not empty\r\n") : "550 That did not work\r\n");
        atomic_store(&dirty, true);
        if (!makes) return reply(fd, "250 It is gone\r\n");
        snprintf(c->out, sizeof c->out, "257 \"%s\" is there\r\n", c->path);
        return reply(fd, c->out);
    }
    if (IS("RNFR")) {
        resolve(c, arg);
        if (stat(c->real, &st) || !strcmp(c->path, "/")) return reply(fd, "550 There is no such file\r\n");
        memcpy(c->moved, c->real, sizeof c->moved);
        return reply(fd, "350 And its new name\r\n");
    }
    if (IS("RNTO")) {
        resolve(c, arg);
        const bool good = c->moved[0] && !rename(c->moved, c->real);
        c->moved[0] = 0;
        if (good) atomic_store(&dirty, true);
        return reply(fd, good ? "250 Done\r\n" : "550 That did not work\r\n");
    }
#undef IS
    return reply(fd, "502 I do not know that\r\n");
}

static void *serve(void *arg)
{
    client_t *c = arg;
    const struct timeval turn = {.tv_sec = 1};
    size_t fill = 0;
    int idle = 0;
    patient(c->fd);
    setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &turn, sizeof turn);
    bool on = reply(c->fd, "220 CookingFoil\r\n");
    while (on && atomic_load(&want_on)) {
        const ssize_t n = recv(c->fd, c->line + fill, sizeof c->line - 1 - fill, 0);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            if (++idle > IDLE_S) break;
            continue;
        }
        if (n <= 0) break;
        idle = 0, fill += (size_t) n;
        c->line[fill] = 0;
        for (char *end; on && (end = strchr(c->line, '\n')) != NULL;) {
            *end = 0;
            if (end > c->line && end[-1] == '\r') end[-1] = 0;
            /* What goes before ABOR on some lines are bytes of telnet. */
            char *start = c->line;
            while ((uint8_t) *start >= 0xf0) start++;
            on = !*start || obey(c, start);
            fill -= (size_t) (end + 1 - c->line);
            memmove(c->line, end + 1, fill + 1);
        }
        if (fill >= sizeof c->line - 1) fill = 0;
    }
    quiet(c);
    close(c->fd);
    atomic_store(&c->busy, false);
    return NULL;
}

static bool serves(void)
{
    for (int i = 0; i < CLIENTS; i++) if (atomic_load(&clients[i].busy)) return true;
    return false;
}
static void welcome(int fd)
{
    for (int i = 0; i < CLIENTS; i++) {
        client_t *c = clients + i;
        if (atomic_load(&c->busy)) continue;
        *c = (client_t) {.fd = fd, .waits = -1, .cwd = "/"};
        atomic_store(&c->busy, true);
        pthread_attr_t how;
        pthread_attr_init(&how);
        pthread_attr_setstacksize(&how, STACK);
        pthread_attr_setdetachstate(&how, PTHREAD_CREATE_DETACHED);
        pthread_t it;
        const bool up = !pthread_create(&it, &how, serve, c);
        pthread_attr_destroy(&how);
        if (up) return;
        atomic_store(&c->busy, false);
        break;
    }
    reply(fd, "421 Too many at once\r\n");
    close(fd);
}

static void *ftp_loop(void *unused)
{
    (void) unused;
    const int sfd = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
    const struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = INADDR_ANY, .sin_port = htons(FTP_PORT)};
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (sfd < 0 || bind(sfd, (const struct sockaddr *) &at, sizeof at) || listen(sfd, CLIENTS)) {
        if (sfd >= 0) close(sfd);
        atomic_store(&failed, true);
        return NULL;
    }
    while (atomic_load(&want_on)) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(sfd, &set);
        struct timeval turn = {.tv_usec = 300000};
        if (select(sfd + 1, &set, NULL, NULL, &turn) > 0) {
            const int fd = accept(sfd, NULL, NULL);
            if (fd >= 0) welcome(fd);
        }
    }
    close(sfd);
    while (serves()) usleep(20000);
    return NULL;
}

static void stop_ftp(void)
{
    if (!worker_up) return;
    atomic_store(&want_on, false);
    pthread_join(worker, NULL);
    worker_up = false;
    port_net_awake(false);
    foil_big_free(clients);
    clients = NULL;
    if (atomic_exchange(&dirty, false)) foil_library_scan();
}

static void start_ftp(void)
{
    if (worker_up || foil_wifi_state() != FOIL_WIFI_UP) return;
    refresh_ip();
    if (!clients) clients = foil_big_alloc(CLIENTS * sizeof *clients);
    if (!clients) return;
    memset(clients, 0, CLIENTS * sizeof *clients);
    atomic_store(&want_on, true);
    atomic_store(&failed, false);
    atomic_store(&transfers, 0);
    worker_up = !pthread_create(&worker, NULL, ftp_loop, NULL);
    if (!worker_up) atomic_store(&want_on, false);
    else port_net_awake(true);
}

static int seen_transfers;
static foil_wifi_state_t wifi_seen;

static void ftp_note(lv_obj_t *l, const char *words)
{
    lv_obj_t *t = ui_text(l, words, &foil_text_20, ui.T->quiet);
    lv_obj_set_width(t, ui_wide() ? lv_pct(100) : P(320));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(t, P(8), 0);
}

static void ftp_screen(void)
{
    const bool on = worker_up;
    foil_net_use();
    wifi_seen = foil_wifi_state();
    const bool wifi = wifi_seen == FOIL_WIFI_UP;
    seen_transfers = atomic_load(&transfers);
#ifdef FOIL_TABLET
    if (ui_wide()) {
        char addr[64] = "", cnt[24];
        if (on) snprintf(addr, sizeof addr, "ftp://%s:%d", ip_text, FTP_PORT);
        snprintf(cnt, sizeof cnt, "%d", seen_transfers);
        if (!wifi && !on) {
            const bool joining = wifi_seen == FOIL_WIFI_JOINING;
            return ui_tab_server("", joining ? "Joining Wi-Fi" : "Wi-Fi is off", joining ? "One moment" : "The file server needs it", NULL,
                                 joining ? NULL : "Wi-Fi", ACT(A_GO, S_WIFI), false);
        }
        return ui_tab_server(addr, "The file server is off", on ? "Open this address on a PC or phone on the same Wi-Fi. No name or password" : "Once on, a PC or phone on the same Wi-Fi can move games, saves and music",
                             on ? cnt : NULL, on ? "Stop server" : "Turn on", ACT(A_TOOL, K_TOGGLE), on);
    }
#endif
    lv_obj_t *l = ui_list("File server");

    if (!wifi && !on) {
        ftp_note(l, wifi_seen == FOIL_WIFI_JOINING ? "Joining Wi-Fi" : "Connect to Wi-Fi first\nto start the file server");
        return;
    }

    lv_obj_t *top = ui_band(l, 74);
    lv_obj_t *btn = ui_box(top, 51, 7, 240, 60, on ? ALERT : BUTTER, R_PILL);
    ui_press(btn, on ? ALERT : BUTTER_DOWN, ACT(A_TOOL, K_TOGGLE));
    lv_obj_t *row = ui_group(btn, 8);
    ui_icon(row, on ? &foil_icon_stop : &foil_icon_net, on ? 0xffffff : INK);
    ui_text(row, on ? "Stop server" : "Start FTP", &foil_text_20, on ? 0xffffff : INK);
    lv_obj_center(row);

    if (on) {
        char addr[64], cnt[24];
        snprintf(addr, sizeof addr, "ftp://%s:%d", ip_text, FTP_PORT);
        snprintf(cnt, sizeof cnt, "%d", seen_transfers);
        ui_lead(&foil_icon_net);
        ui_row(l, "Address", addr, NULL);
        ui_lead(&foil_icon_box);
        ui_row(l, "Transfers", cnt, NULL);
        ftp_note(l, "Connect anonymously to access\ngames and saves");
    } else {
        ftp_note(l, "Transfer files from a PC or phone\non the same Wi-Fi without USB");
    }
}

static void ftp_key(int key)
{
    if (key == K_TOGGLE) {
        if (worker_up) stop_ftp();
        else start_ftp();
        ui_again();
    }
}

static void ftp_tick(bool showing)
{
    if (showing || worker_up) foil_net_use();
    if (showing && !worker_up && wifi_seen != foil_wifi_state()) ui_again();
    if (worker_up && atomic_exchange(&failed, false)) {
        stop_ftp();
        ui_fail("The file server\ndid not start");
    }
    if (worker_up) {
        if (showing) lv_display_trigger_activity(NULL);
        else stop_ftp();
    }
    if (showing && worker_up && atomic_load(&transfers) != seen_transfers) ui_again();
}

static bool ftp_back(void)
{
    if (worker_up) stop_ftp();
    return false;
}

const ui_app_t ui_app_ftp = {&foil_icon_disk, "File server", ftp_screen, ftp_key, ftp_tick, NULL, ftp_back, NULL};
