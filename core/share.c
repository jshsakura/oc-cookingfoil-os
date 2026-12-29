#include "share.h"

#include <stdio.h>
#include <string.h>

static char address[40], last[64];
const char *foil_share_last(void) { return last; }
const char *foil_share_address(void) { return address; }

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <sys/stat.h>

/* The device on the page has the person's own browser round it, which can simply ask for a file. */
static bool is_open;
EM_JS(void, pick, (), {
    Module.shared = 0;
    const ask = document.createElement('input');
    ask.type = 'file', ask.accept = 'image/*', ask.multiple = true;
    ask.onchange = async () => {
        for (const f of ask.files) {
            const is_gif = f.type === 'image/gif';
            let data = f, name = f.name.replace(/[^A-Za-z0-9._-]/g, '_').slice(-50);
            if (!is_gif) {
                const im = await createImageBitmap(f), by = Math.min(1, 1600 / Math.max(im.width, im.height));
                const c = document.createElement('canvas');
                c.width = im.width * by, c.height = im.height * by;
                c.getContext('2d').drawImage(im, 0, 0, c.width, c.height);
                data = await new Promise((done) => c.toBlob(done, 'image/jpeg', 0.85));
                name = name.replace(/\.[^.]*$/, '') + '.jpg';
            }
            FS.writeFile('/data/photos/' + name, new Uint8Array(await data.arrayBuffer()));
            Module.shared++;
        }
    };
    ask.click();
});
EM_JS(int, shared, (), { return Module.shared | 0; });
bool foil_share_open(void)
{
    mkdir("/data/photos", 0775);
    is_open = true;
    pick();
    return true;
}
void foil_share_close(void) { is_open = false; }
bool foil_share_is_open(void) { return is_open; }
int foil_share_count(void) { return shared(); }
#else

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "engine.h"
#include "hub.h"
#include "port.h"
#ifdef ESP_PLATFORM
#include "esp_netif.h"
enum { PORT = 80 };
#else
enum { PORT = 8380 };
#endif

enum { ROOM = 8192, STACK = 6144 };
#ifdef FOIL_TABLET
enum { MOST_MB = 12 };
#else
enum { MOST_MB = 5 }; /* it has to fit into memory whole */
#endif
#define FILE_MOST ((long) MOST_MB << 20)

static _Atomic bool wanted, running;
static atomic_int count;

/* A photo is made as large as the glass by the phone itself; a GIF goes as it is. */
static const char PAGE[] =
    "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
    "<!doctype html><meta name=viewport content='width=device-width'><title>CookingFoil</title>"
    "<style>body{font:18px system-ui;background:#141418;color:#eee;margin:0;padding:32px 24px;text-align:center}"
    "label{display:block;background:#ffc23d;color:#16161a;font-weight:700;padding:22px;border-radius:18px;margin:28px 0}"
    "input{display:none}p{color:#aaa}li{list-style:none;padding:6px}ul{padding:0}</style>"
    "<h2 id=h></h2><p id=p></p><label><input type=file accept='image/*' multiple id=f><span id=b></span></label><ul id=l></ul>"
    "<script>const ko=navigator.language.startsWith('ko'),$=i=>document.getElementById(i),say=(i,k,e)=>$(i).textContent=ko?k:e;"
    "say('h','\\uc0ac\\uc9c4\\uacfc GIF \\ubcf4\\ub0b4\\uae30','Send photos and GIFs');say('p','\\uc2dc\\uacc4 \\ud654\\uba74\\uc758 \\ubc30\\uacbd\\uc73c\\ub85c \\uc4f8 \\uc218 \\uc788\\uc5b4\\uc694','They can stand behind the clock');say('b','\\uace0\\ub974\\uae30','Choose');"
    "$('f').onchange=async()=>{for(const f of $('f').files){const li=document.createElement('li');li.textContent=f.name+' ...';$('l').append(li);"
    "try{let d=f,n=f.name.replace(/[^A-Za-z0-9._-]/g,'_').slice(-50);if(f.type!='image/gif'){const im=await createImageBitmap(f),k=Math.min(1,1600/Math.max(im.width,im.height)),c=document.createElement('canvas');"
    "c.width=im.width*k;c.height=im.height*k;c.getContext('2d').drawImage(im,0,0,c.width,c.height);d=await new Promise(r=>c.toBlob(r,'image/jpeg',.85));n=n.replace(/\\.[^.]*$/,'')+'.jpg'}"
    "const r=await fetch('/put/'+n,{method:'POST',body:d});if(!r.ok)throw await r.text();li.textContent=f.name+' \\u2713'}catch(e){li.textContent=f.name+' \\u2717 '+e}}}</script>";

static void answer(int fd, const char *status, const char *words)
{
    char out[160];
    const int n = snprintf(out, sizeof out, "HTTP/1.1 %s\r\nContent-Type: text/plain\r\nConnection: close\r\nContent-Length: %d\r\n\r\n%s", status, (int) strlen(words), words);
    send(fd, out, (size_t) n, 0);
}

/* Only letters, digits and . _ - , and it is a picture. */
static bool is_name(const char *name)
{
    const char *dot = strrchr(name, '.');
    return name[0] != '.' && strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == strlen(name) && strlen(name) < 60 &&
           dot && (!strcasecmp(dot, ".gif") || !strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg"));
}

/* By how it begins, whatever it is called. */
static bool is_picture(const char *path)
{
    unsigned char head[4] = {0};
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    const size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    return n == sizeof head && (!memcmp(head, "GIF8", 4) || (head[0] == 0xff && head[1] == 0xd8 && head[2] == 0xff));
}

static void take(int fd, const char *name, long size, char *buf, size_t held)
{
    char path[330], part[340];
    if (!is_name(name)) return answer(fd, "400 Bad Request", "not a photo or GIF");
    if (size < 16 || size > FILE_MOST) {
        char words[32];
        snprintf(words, sizeof words, "larger than %d MB", MOST_MB);
        return answer(fd, "413 Too Large", words);
    }
    snprintf(path, sizeof path, "%s/photos", port_data_dir());
    mkdir(path, 0775);
    snprintf(path + strlen(path), sizeof path - strlen(path), "/%s", name);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    if (!f) return answer(fd, "507 Full", "no room");
    long left = size;
    bool good = true;
    while (good && left > 0 && atomic_load(&wanted)) {
        if (!held) {
            const ssize_t n = recv(fd, buf, ROOM, 0);
            if (n <= 0) break;
            held = (size_t) n;
        }
        if ((long) held > left) held = (size_t) left;
        good = fwrite(buf, 1, held, f) == held;
        left -= (long) held, held = 0;
    }
    if (fclose(f) != 0) good = false;
    if (good && !left && !is_picture(part)) {
        remove(part);
        return answer(fd, "400 Bad Request", "not a photo or GIF");
    }
    if (!good || left) {
        remove(part);
        return answer(fd, "507 Full", good ? "it broke off" : "no room");
    }
    remove(path);
    if (rename(part, path) != 0) return answer(fd, "500 Error", "not kept");
    snprintf(last, sizeof last, "%s", name);
    atomic_fetch_add(&count, 1);
    answer(fd, "200 OK", "ok");
}

static void serve(int fd, char *buf)
{
    const struct timeval patience = {.tv_sec = 8};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof patience);
    size_t n = 0;
    char *end = NULL;
    while (!end && n < ROOM - 1) {
        const ssize_t got = recv(fd, buf + n, ROOM - 1 - n, 0);
        if (got <= 0) return;
        n += (size_t) got;
        buf[n] = 0;
        end = strstr(buf, "\r\n\r\n");
    }
    if (!end) return answer(fd, "431 Too Large", "");
    *end = 0;
    char name[64] = "";
    if (sscanf(buf, "POST /put/%63[^ ?\r\n]", name) == 1) {
        long size = -1;
        for (const char *line = strstr(buf, "\r\n"); line; line = strstr(line + 2, "\r\n")) {
            if (!strncasecmp(line + 2, "content-length:", 15)) size = strtol(line + 17, NULL, 10);
        }
        char *body = end + 4;
        const size_t held = n - (size_t) (body - buf);
        memmove(buf, body, held);
        return take(fd, name, size, buf, held);
    }
    if (!strncmp(buf, "GET / ", 6)) send(fd, PAGE, sizeof PAGE - 1, 0);
    else answer(fd, "404 Not Found", "");
}

static void *work(void *unused)
{
    (void) unused;
    char *buf = foil_big_alloc(ROOM);
    const int door = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
    const struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = INADDR_ANY, .sin_port = htons(PORT)};
    if (door >= 0) setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (buf && door >= 0 && bind(door, (const struct sockaddr *) &at, sizeof at) == 0 && listen(door, 3) == 0) {
        while (atomic_load(&wanted)) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(door, &set);
            struct timeval wait = {.tv_usec = 250000};
            if (select(door + 1, &set, NULL, NULL, &wait) <= 0) continue;
            const int fd = accept(door, NULL, NULL);
            if (fd < 0) continue;
            serve(fd, buf);
            close(fd);
        }
    }
    if (door >= 0) close(door);
    foil_big_free(buf);
    atomic_store(&running, false);
    return NULL;
}

static bool find_address(void)
{
#ifdef ESP_PLATFORM
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t is;
    if (!sta || esp_netif_get_ip_info(sta, &is) != ESP_OK || !is.ip.addr) return false;
    snprintf(address, sizeof address, "http://" IPSTR, IP2STR(&is.ip));
#else
    snprintf(address, sizeof address, "http://127.0.0.1:%d", PORT);
#endif
    return true;
}

bool foil_share_open(void)
{
    foil_net_use();
    if (atomic_load(&wanted)) return true;
    if (atomic_load(&running) || foil_wifi_state() != FOIL_WIFI_UP || !find_address()) return false;
    atomic_store(&count, 0);
    atomic_store(&wanted, true);
    atomic_store(&running, true);
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const bool good = pthread_create(&thread, &attr, work, NULL) == 0;
    pthread_attr_destroy(&attr);
    if (!good) atomic_store(&wanted, false), atomic_store(&running, false);
    return good;
}
void foil_share_close(void) { atomic_store(&wanted, false); }
bool foil_share_is_open(void) { return atomic_load(&wanted); }
int foil_share_count(void) { return atomic_load(&count); }
#endif
