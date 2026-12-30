#include "share.h"

#include <stdio.h>
#include <string.h>

static char address[64], last[64];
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
bool foil_share_ask(void) { return false; }
bool foil_share_told(char where[FOIL_SHARE_ADDRESS], char token[FOIL_SHARE_TOKEN]) { (void) where, (void) token; return false; }
void foil_share_reply(char how) { (void) how; }
#else

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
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

/* Asking for Home Assistant: what the address ends in, and what was typed until the interface takes it. */
static bool asking; /* set before the thread begins */
static char key[20];
static FOIL_FAR struct { char where[FOIL_SHARE_ADDRESS], token[FOIL_SHARE_TOKEN]; } typed;
static _Atomic bool there_is;
static _Atomic char reply;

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

static const char HOME[] =
    "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n"
    "<!doctype html><meta name=viewport content='width=device-width'><title>CookingFoil</title>"
    "<style>body{font:17px/1.5 system-ui;background:#141418;color:#eee;margin:0 auto;padding:28px 24px;max-width:460px}h2{margin:0}p{color:#aaa;margin:6px 0 12px}"
    "b{display:block;margin-top:26px}input{box-sizing:border-box;width:100%;font:16px ui-monospace,monospace;padding:15px;border-radius:14px;border:2px solid #34343c;background:#1e1e24;color:#fff}"
    "input:focus{outline:0;border-color:#ffc23d}a,button{display:block;box-sizing:border-box;width:100%;text-align:center;font:700 17px system-ui;padding:16px;border-radius:14px;border:0;text-decoration:none;margin:12px 0}"
    "a{background:#2b2b33;color:#fff}button{background:#ffc23d;color:#16161a;margin-top:26px}#r{text-align:center;color:#ffc23d;min-height:2em}</style>"
    "<h2 id=h></h2><p id=p></p><b id=a></b><p id=f></p><input id=u inputmode=url autocapitalize=off autocomplete=off placeholder='http://192.168.0.10:8123'>"
    "<b id=t></b><p id=q></p><a id=o target=_blank rel=noreferrer></a><input id=k type=password autocomplete=off autocapitalize=off><button id=s></button><p id=r></p>"
    "<script>const ko=navigator.language.startsWith('ko')?0:1,$=i=>document.getElementById(i),say=(i,...w)=>$(i).textContent=w[ko],me=location.pathname,W={none:['\\ucc3e\\uc9c0 \\ubabb\\ud588\\uc5b4\\uc694. \\uc8fc\\uc18c\\ub97c \\uc9c1\\uc811 \\uc801\\uc5b4 \\uc8fc\\uc138\\uc694.','Not found. Please type the address.'],got:['\\ucc3e\\uc558\\uc5b4\\uc694','Found it'],short:['\\ud1a0\\ud070\\uc744 \\ubd99\\uc5ec \\ub123\\uc5b4 \\uc8fc\\uc138\\uc694.','Please paste the token.'],w:['\\uc5f0\\uacb0\\ud558\\ub294 \\uc911...','Connecting...'],y:['\\uc5f0\\uacb0\\ub410\\uc5b4\\uc694. \\uc774 \\ucc3d\\uc744 \\ub2eb\\uc544\\ub3c4 \\ub3fc\\uc694.','Connected. You can close this page.'],n:['\\ud1a0\\ud070\\uc774 \\ub9de\\uc9c0 \\uc54a\\uc544\\uc694. \\ub2e4\\uc2dc \\ubcf5\\uc0ac\\ud574 \\uc8fc\\uc138\\uc694.','The token was refused. Please copy it again.'],a:['\\uadf8 \\uc8fc\\uc18c\\uc5d0\\uc11c \\ub2f5\\uc774 \\uc5c6\\uc5b4\\uc694. \\uc8fc\\uc18c\\ub97c \\ud655\\uc778\\ud574 \\uc8fc\\uc138\\uc694.','Nobody answers there. Please check the address.'],x:['\\uc8fc\\uc18c\\ub098 \\ud1a0\\ud070\\uc774 \\uc62c\\ubc14\\ub974\\uc9c0 \\uc54a\\uc544\\uc694.','That is not an address or a token.'],gone:['\\uae30\\uae30\\uc5d0\\uc11c \\ud654\\uba74\\uc744 \\ub2e4\\uc2dc \\uc5f4\\uc5b4 \\uc8fc\\uc138\\uc694.','Please open the page on the device again.']};say('h','\\uc6b0\\ub9ac \\uc9d1 \\uc5f0\\uacb0','Connect your home');say('p','Home Assistant\\uc758 \\uc870\\uba85\\uacfc \\uc628\\ub3c4\\ub97c \\uc774 \\uae30\\uae30\\uc5d0\\uc11c \\ub2e4\\ub904\\uc694','Lights and climate of Home Assistant, on your device');say('a','1. \\uc8fc\\uc18c','1. Address');say('f','\\uc9d1\\uc5d0\\uc11c \\ucc3e\\ub294 \\uc911...','Looking for it at home...');say('t','2. \\ud1a0\\ud070','2. Token');say('q','\\uc544\\ub798 \\ub2e8\\ucd94\\ub85c \\uc5f4\\uace0, \\ub9e8 \\uc544\\ub798\\uc758 \"\\uc7a5\\uae30 \\uc561\\uc138\\uc2a4 \\ud1a0\\ud070\"\\uc5d0\\uc11c \\ud1a0\\ud070\\uc744 \\ub9cc\\ub4e4\\uc5b4 \\ubcf5\\uc0ac\\ud558\\uc138\\uc694.','Open the page below, and at its very end under \"Long-lived access tokens\" create one and copy it.');say('o','\\ud1a0\\ud070 \\ub9cc\\ub4e4\\ub7ec \\uac00\\uae30','Make a token');say('s','\\uc5f0\\uacb0\\ud558\\uae30','Connect');"
    "const full=()=>{let v=$('u').value.trim().replace(/\\/+$/,'');if(!v)return'';if(!/^https?:/.test(v))v='http://'+v+(/:\\d+$/.test(v)?'':':8123');return v},link=()=>{const v=full();v?$('o').href=v+'/profile/security':$('o').removeAttribute('href')};"
    "$('u').oninput=link;fetch(me+'/find').then(r=>r.text()).then(t=>{say('f',...W[t?'got':'none']);if(t&&!$('u').value)$('u').value=t,link()}).catch(()=>say('f',...W.none));"
    "$('s').onclick=async()=>{const u=full(),k=$('k').value.trim();if(!u)return say('r',...W.x);if(k.length<30)return say('r',...W.short);say('r',...W.w);"
    "try{const r=await fetch(me,{method:'POST',body:u+'\\n'+k});if(!r.ok)throw 0;for(let i=0;i<40;i++){await new Promise(d=>setTimeout(d,800));const t=await(await fetch(me+'/state')).text();if(!W[t])throw 0;say('r',...W[t]);if(t!='w')return}}"
    "catch(e){say('r',...W.gone)}}</script>";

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

/* ---- where Home Assistant is: every address of this network is knocked at, a few at a time */
enum { AT_ONCE = 6, KNOCK_MS = 350, HOME_PORT = 8123 };

static int knock(uint32_t ip)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    const struct sockaddr_in to = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(ip), .sin_port = htons(HOME_PORT)};
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    if (connect(fd, (const struct sockaddr *) &to, sizeof to) == 0 || errno == EINPROGRESS) return fd;
    close(fd);
    return -1;
}

/* Another program may sit at that port: it has to say who it is. */
static bool is_home(int fd, char *buf)
{
    static const char ASK[] = "GET /manifest.json HTTP/1.0\r\nHost: homeassistant\r\nConnection: close\r\n\r\n";
    const struct timeval patience = {.tv_sec = 2};
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof patience);
    if (send(fd, ASK, sizeof ASK - 1, 0) < 0) return false;
    size_t n = 0;
    for (ssize_t got; n < ROOM - 1 && (got = recv(fd, buf + n, ROOM - 1 - n, 0)) > 0;) n += (size_t) got;
    buf[n] = 0;
    return strstr(buf, "Home Assistant") != NULL;
}

static void find_home(char *buf, char *out, size_t size)
{
    struct in_addr mine;
    char host[24] = "";
    out[0] = 0;
    sscanf(address, "http://%23[0-9.]", host);
    if (!inet_aton(host, &mine)) return;
    const uint32_t net = ntohl(mine.s_addr) & 0xffffff00u;
    for (int from = 1; from < 255 && !out[0] && atomic_load(&wanted); from += AT_ONCE) {
        int door[AT_ONCE], open = 0, most = -1;
        fd_set set, bad;
        for (int i = 0; i < AT_ONCE; i++) {
            door[i] = from + i < 255 ? knock(net + (uint32_t) (from + i)) : -1;
            open += door[i] >= 0;
        }
        struct timeval wait = {.tv_usec = KNOCK_MS * 1000}; /* select() takes off what it waited, or it is started afresh: both end */
        for (int turns = 0; open && !out[0] && turns < AT_ONCE; turns++) {
            FD_ZERO(&set);
            most = -1;
            for (int i = 0; i < AT_ONCE; i++) {
                if (door[i] < 0) continue;
                FD_SET(door[i], &set);
                if (door[i] > most) most = door[i];
            }
            bad = set;
            if (select(most + 1, NULL, &set, &bad, &wait) <= 0) break;
            for (int i = 0; i < AT_ONCE && !out[0]; i++) {
                if (door[i] < 0 || !(FD_ISSET(door[i], &set) || FD_ISSET(door[i], &bad))) continue;
                int wrong = 0;
                socklen_t len = sizeof wrong;
                if (getsockopt(door[i], SOL_SOCKET, SO_ERROR, &wrong, &len) == 0 && !wrong && is_home(door[i], buf)) {
                    const struct in_addr at = {.s_addr = htonl(net + (uint32_t) (from + i))};
                    snprintf(out, size, "http://%s:%d", inet_ntoa(at), HOME_PORT);
                }
                close(door[i]);
                door[i] = -1, open--;
            }
        }
        for (int i = 0; i < AT_ONCE; i++) if (door[i] >= 0) close(door[i]);
    }
}

/* The body, "address\ntoken", ends up whole in buf. */
static void hear(int fd, char *buf, size_t held, long size)
{
    if (size < 3 || size >= FOIL_SHARE_ADDRESS + FOIL_SHARE_TOKEN || atomic_load(&there_is)) return answer(fd, "400 Bad Request", "x");
    while ((long) held < size) {
        const ssize_t n = recv(fd, buf + held, ROOM - 1 - held, 0);
        if (n <= 0) return;
        held += (size_t) n;
    }
    buf[size] = 0;
    char *token = strchr(buf, '\n');
    if (!token || token - buf >= FOIL_SHARE_ADDRESS || strlen(token + 1) >= FOIL_SHARE_TOKEN) return answer(fd, "400 Bad Request", "x");
    *token++ = 0;
    snprintf(typed.where, sizeof typed.where, "%s", buf);
    snprintf(typed.token, sizeof typed.token, "%s", token);
    memset(buf, 0, ROOM);
    atomic_store(&reply, 'w');
    atomic_store(&there_is, true);
    answer(fd, "200 OK", "ok");
}

/* Only for who has scanned the code. */
static void serve_home(int fd, char *buf, char *end, size_t n, long size)
{
    char way[8] = "", at[40] = "", want[40];
    sscanf(buf, "%7s /%39s", way, at);
    if (!strcmp(at, key) && !strcmp(way, "GET")) {
        send(fd, HOME, sizeof HOME - 1, 0);
        return;
    }
    if (!strcmp(at, key) && !strcmp(way, "POST")) {
        const size_t held = n - (size_t) (end + 4 - buf);
        memmove(buf, end + 4, held);
        return hear(fd, buf, held, size);
    }
    snprintf(want, sizeof want, "%s/find", key);
    if (!strcmp(at, want)) {
        char found[48];
        find_home(buf, found, sizeof found);
        return answer(fd, "200 OK", found);
    }
    snprintf(want, sizeof want, "%s/state", key);
    if (!strcmp(at, want)) return answer(fd, "200 OK", (const char[]) {atomic_load(&reply), 0});
    answer(fd, "404 Not Found", "");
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
    long size = -1;
    for (const char *line = strstr(buf, "\r\n"); line; line = strstr(line + 2, "\r\n")) {
        if (!strncasecmp(line + 2, "content-length:", 15)) size = strtol(line + 17, NULL, 10);
    }
    if (asking) return serve_home(fd, buf, end, n, size);
    if (sscanf(buf, "POST /put/%63[^ ?\r\n]", name) == 1) {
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

static bool begin(bool home)
{
    foil_net_use();
    if (atomic_load(&wanted) && asking == home) return true;
    atomic_store(&wanted, false); /* the other one ends first */
    if (atomic_load(&running) || foil_wifi_state() != FOIL_WIFI_UP || !find_address()) return false;
    asking = home;
    if (home) {
        uint8_t raw[6];
        port_random(raw, sizeof raw);
        snprintf(key, sizeof key, "h%02x%02x%02x%02x%02x%02x", raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
        snprintf(address + strlen(address), sizeof address - strlen(address), "/%s", key);
        memset(&typed, 0, sizeof typed);
        atomic_store(&there_is, false);
        atomic_store(&reply, 'w');
    }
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
bool foil_share_open(void) { return begin(false); }
bool foil_share_ask(void) { return begin(true); }
bool foil_share_told(char where[FOIL_SHARE_ADDRESS], char token[FOIL_SHARE_TOKEN])
{
    if (!atomic_load(&there_is)) return false;
    memcpy(where, typed.where, FOIL_SHARE_ADDRESS);
    memcpy(token, typed.token, FOIL_SHARE_TOKEN);
    memset(&typed, 0, sizeof typed);
    atomic_store(&there_is, false);
    return true;
}
void foil_share_reply(char how) { atomic_store(&reply, how); }
void foil_share_close(void) { atomic_store(&wanted, false); }
bool foil_share_is_open(void) { return atomic_load(&wanted); }
int foil_share_count(void) { return atomic_load(&count); }
#endif
