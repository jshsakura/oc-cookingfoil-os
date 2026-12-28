/*
 * Lightweight Wi-Fi FTP server (port 2121, passive mode) for /storage.
 * Lets a computer or phone upload games and download saves/recordings over LAN without USB.
 * Stops cleanly when toggled off or when leaving the app, and rescans the game library if files changed.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef ESP_PLATFORM
#include "esp_netif.h"
#endif

#include "app.h"
#include "hub.h"
#include "port.h"
#include "ui_kit.h"

enum { FTP_PORT = 2121, K_TOGGLE = 1 };

static atomic_bool want_on;
static atomic_bool running;
static atomic_int transfers;
static atomic_bool dirty;
static pthread_t worker;
static bool worker_up;
static char ip_text[32] = "0.0.0.0";
static uint8_t ip_octets[4] = {127, 0, 0, 1};

static void refresh_ip(void)
{
#ifdef ESP_PLATFORM
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (sta && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
        const uint32_t a = info.ip.addr;
        ip_octets[0] = (uint8_t) (a & 0xff);
        ip_octets[1] = (uint8_t) ((a >> 8) & 0xff);
        ip_octets[2] = (uint8_t) ((a >> 16) & 0xff);
        ip_octets[3] = (uint8_t) ((a >> 24) & 0xff);
        snprintf(ip_text, sizeof ip_text, "%u.%u.%u.%u", ip_octets[0], ip_octets[1], ip_octets[2], ip_octets[3]);
        return;
    }
#endif
    ip_octets[0] = 127; ip_octets[1] = 0; ip_octets[2] = 0; ip_octets[3] = 1;
    snprintf(ip_text, sizeof ip_text, "127.0.0.1");
}

/* The file system takes "Config. " for the same folder. */
static bool is_private(const char *name)
{
    size_t n = strlen(name);
    while (n && (name[n - 1] == '.' || name[n - 1] == ' ')) n--;
    return (n == 6 && !strncasecmp(name, "config", 6)) || (n == 5 && !strncasecmp(name, "cores", 5)); /* programs come from the hub alone */
}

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
    if (is_private(parts[0])) {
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
    if (!strcmp(vpath, "/")) snprintf(out, size, "%s", port_data_dir());
    else snprintf(out, size, "%s%s", port_data_dir(), vpath);
}

static void send_str(int fd, const char *s)
{
    const size_t len = strlen(s);
    (void) send(fd, s, len, 0);
}

static int accept_data(int pasv_fd)
{
    if (pasv_fd < 0) return -1;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(pasv_fd, &rfds);
    struct timeval tv = {.tv_sec = 5, .tv_usec = 0};
    if (select(pasv_fd + 1, &rfds, NULL, NULL, &tv) <= 0) return -1;
    return accept(pasv_fd, NULL, NULL);
}

static void handle_client(int cfd)
{
    char cwd[256] = "/", rnfr[320] = "", line[384];
    int pasv_fd = -1;
    send_str(cfd, "220 CookingFoil FTP ready\r\n");

    struct timeval rtv = {.tv_sec = 2, .tv_usec = 0};
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof rtv);

    size_t fill = 0;
    while (atomic_load(&want_on)) {
        const ssize_t r = recv(cfd, line + fill, sizeof line - 1 - fill, 0);
        if (r < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
            break;
        }
        if (r == 0) break;
        fill += (size_t) r;
        line[fill] = 0;

        char *eol;
        while ((eol = strchr(line, '\n')) != NULL) {
            *eol = 0;
            if (eol > line && eol[-1] == '\r') eol[-1] = 0;

            char *arg = strchr(line, ' ');
            if (arg) {
                *arg++ = 0;
                while (*arg == ' ') arg++;
            } else {
                arg = "";
            }

            char vpath[256], fpath[384], resp[420];
            if (!strcasecmp(line, "USER")) {
                send_str(cfd, "230 Logged in\r\n");
            } else if (!strcasecmp(line, "PASS")) {
                send_str(cfd, "230 Logged in\r\n");
            } else if (!strcasecmp(line, "SYST")) {
                send_str(cfd, "215 UNIX Type: L8\r\n");
            } else if (!strcasecmp(line, "FEAT")) {
                send_str(cfd, "211-Features:\r\n UTF8\r\n SIZE\r\n PASV\r\n211 End\r\n");
            } else if (!strcasecmp(line, "OPTS") || !strcasecmp(line, "TYPE") || !strcasecmp(line, "NOOP")) {
                send_str(cfd, "200 OK\r\n");
            } else if (!strcasecmp(line, "PWD") || !strcasecmp(line, "XPWD")) {
                snprintf(resp, sizeof resp, "257 \"%s\"\r\n", cwd);
                send_str(cfd, resp);
            } else if (!strcasecmp(line, "CWD")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                struct stat st;
                if (stat(fpath, &st) == 0 && S_ISDIR(st.st_mode)) {
                    snprintf(cwd, sizeof cwd, "%s", vpath);
                    send_str(cfd, "250 OK\r\n");
                } else {
                    send_str(cfd, "550 Not a directory\r\n");
                }
            } else if (!strcasecmp(line, "CDUP")) {
                norm_path(cwd, "..", cwd, sizeof cwd);
                send_str(cfd, "250 OK\r\n");
            } else if (!strcasecmp(line, "PASV")) {
                if (pasv_fd >= 0) close(pasv_fd);
                pasv_fd = socket(AF_INET, SOCK_STREAM, 0);
                struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = INADDR_ANY, .sin_port = 0};
                socklen_t alen = sizeof addr;
                if (pasv_fd >= 0 && bind(pasv_fd, (struct sockaddr *) &addr, sizeof addr) == 0 &&
                    listen(pasv_fd, 1) == 0 && getsockname(pasv_fd, (struct sockaddr *) &addr, &alen) == 0) {
                    const uint16_t port = ntohs(addr.sin_port);
                    snprintf(resp, sizeof resp, "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)\r\n",
                             ip_octets[0], ip_octets[1], ip_octets[2], ip_octets[3], port >> 8, port & 0xff);
                    send_str(cfd, resp);
                } else {
                    if (pasv_fd >= 0) close(pasv_fd), pasv_fd = -1;
                    send_str(cfd, "425 Cannot open passive socket\r\n");
                }
            } else if (!strcasecmp(line, "LIST") || !strcasecmp(line, "NLST")) {
                const bool names_only = !strcasecmp(line, "NLST");
                const char *target = (arg[0] && arg[0] != '-') ? arg : "";
                norm_path(cwd, target, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                int dfd = accept_data(pasv_fd);
                if (pasv_fd >= 0) close(pasv_fd), pasv_fd = -1;
                if (dfd < 0) {
                    send_str(cfd, "425 Data connection failed\r\n");
                } else {
                    send_str(cfd, "150 Listing\r\n");
                    DIR *d = opendir(fpath);
                    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
                        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (!strcmp(fpath, port_data_dir()) && is_private(e->d_name))) continue;
                        char full[520];
                        struct stat st;
                        snprintf(full, sizeof full, "%s/%s", fpath, e->d_name);
                        if (stat(full, &st) != 0) continue;
                        if (names_only) snprintf(resp, sizeof resp, "%s\r\n", e->d_name);
                        else snprintf(resp, sizeof resp, "%crw-r--r-- 1 foil foil %10ld Jan 01 00:00 %s\r\n",
                                      S_ISDIR(st.st_mode) ? 'd' : '-', (long) st.st_size, e->d_name);
                        send_str(dfd, resp);
                    }
                    if (d) closedir(d);
                    close(dfd);
                    send_str(cfd, "226 Done\r\n");
                }
            } else if (!strcasecmp(line, "SIZE")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                struct stat st;
                if (stat(fpath, &st) == 0 && S_ISREG(st.st_mode)) {
                    snprintf(resp, sizeof resp, "213 %ld\r\n", (long) st.st_size);
                    send_str(cfd, resp);
                } else {
                    send_str(cfd, "550 Not found\r\n");
                }
            } else if (!strcasecmp(line, "RETR")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                FILE *f = fopen(fpath, "rb");
                int dfd = f ? accept_data(pasv_fd) : -1;
                if (pasv_fd >= 0) close(pasv_fd), pasv_fd = -1;
                if (!f || dfd < 0) {
                    if (f) fclose(f);
                    if (dfd >= 0) close(dfd);
                    send_str(cfd, "550 Cannot open file\r\n");
                } else {
                    send_str(cfd, "150 Sending\r\n");
                    uint8_t *buf = foil_big_alloc(4096);
                    size_t n;
                    while (buf && atomic_load(&want_on) && (n = fread(buf, 1, 4096, f)) > 0) {
                        if (send(dfd, buf, n, 0) <= 0) break;
                    }
                    foil_big_free(buf);
                    fclose(f);
                    close(dfd);
                    atomic_fetch_add(&transfers, 1);
                    send_str(cfd, "226 Complete\r\n");
                }
            } else if (!strcasecmp(line, "STOR")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                FILE *f = fopen(fpath, "wb");
                int dfd = f ? accept_data(pasv_fd) : -1;
                if (pasv_fd >= 0) close(pasv_fd), pasv_fd = -1;
                if (!f || dfd < 0) {
                    if (f) fclose(f);
                    if (dfd >= 0) close(dfd);
                    send_str(cfd, "550 Cannot write file\r\n");
                } else {
                    send_str(cfd, "150 Receiving\r\n");
                    uint8_t *buf = foil_big_alloc(4096);
                    ssize_t n;
                    while (buf && atomic_load(&want_on) && (n = recv(dfd, buf, 4096, 0)) > 0) {
                        if (fwrite(buf, 1, (size_t) n, f) != (size_t) n) break;
                    }
                    foil_big_free(buf);
                    fclose(f);
                    close(dfd);
                    atomic_fetch_add(&transfers, 1);
                    atomic_store(&dirty, true);
                    send_str(cfd, "226 Complete\r\n");
                }
            } else if (!strcasecmp(line, "DELE")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                if (remove(fpath) == 0) {
                    atomic_store(&dirty, true);
                    send_str(cfd, "250 Deleted\r\n");
                } else {
                    send_str(cfd, "550 Delete failed\r\n");
                }
            } else if (!strcasecmp(line, "MKD") || !strcasecmp(line, "XMKD")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                send_str(cfd, mkdir(fpath, 0775) == 0 ? "257 Created\r\n" : "550 Failed\r\n");
            } else if (!strcasecmp(line, "RMD") || !strcasecmp(line, "XRMD")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                send_str(cfd, rmdir(fpath) == 0 ? "250 Removed\r\n" : "550 Failed\r\n");
            } else if (!strcasecmp(line, "RNFR")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, rnfr, sizeof rnfr);
                send_str(cfd, "350 Ready for RNTO\r\n");
            } else if (!strcasecmp(line, "RNTO")) {
                norm_path(cwd, arg, vpath, sizeof vpath);
                real_path(vpath, fpath, sizeof fpath);
                if (rnfr[0] && rename(rnfr, fpath) == 0) {
                    atomic_store(&dirty, true);
                    send_str(cfd, "250 Renamed\r\n");
                } else {
                    send_str(cfd, "550 Rename failed\r\n");
                }
                rnfr[0] = 0;
            } else if (!strcasecmp(line, "QUIT")) {
                send_str(cfd, "221 Bye\r\n");
                break;
            } else {
                send_str(cfd, "502 Not implemented\r\n");
            }

            const size_t rest = fill - (size_t) (eol + 1 - line);
            memmove(line, eol + 1, rest);
            fill = rest;
            line[fill] = 0;
        }
        if (fill >= sizeof line - 1) fill = 0;
    }
    if (pasv_fd >= 0) close(pasv_fd);
    close(cfd);
}

static void *ftp_loop(void *unused)
{
    (void) unused;
    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) {
        atomic_store(&running, false);
        return NULL;
    }
    int yes = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = INADDR_ANY, .sin_port = htons(FTP_PORT)};
    if (bind(sfd, (struct sockaddr *) &addr, sizeof addr) != 0 || listen(sfd, 2) != 0) {
        close(sfd);
        atomic_store(&running, false);
        return NULL;
    }
    atomic_store(&running, true);
    while (atomic_load(&want_on)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sfd, &rfds);
        struct timeval tv = {.tv_sec = 0, .tv_usec = 300000};
        if (select(sfd + 1, &rfds, NULL, NULL, &tv) > 0) {
            int cfd = accept(sfd, NULL, NULL);
            if (cfd >= 0) handle_client(cfd);
        }
    }
    close(sfd);
    atomic_store(&running, false);
    return NULL;
}

static void stop_ftp(void)
{
    if (!worker_up) return;
    atomic_store(&want_on, false);
    pthread_join(worker, NULL);
    worker_up = false;
    if (atomic_exchange(&dirty, false)) foil_library_scan();
}

static void start_ftp(void)
{
    if (worker_up || foil_wifi_state() != FOIL_WIFI_UP) return;
    refresh_ip();
    atomic_store(&want_on, true);
    atomic_store(&transfers, 0);
    if (pthread_create(&worker, NULL, ftp_loop, NULL) == 0) worker_up = true;
    else atomic_store(&want_on, false);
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

const ui_app_t ui_app_ftp = {&foil_icon_save, "File server", ftp_screen, ftp_key, ftp_tick, NULL, ftp_back, NULL};
