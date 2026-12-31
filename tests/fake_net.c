#include "port.h"
#include "lvgl.h"
/* Stands in for the network while the screens are drawn: FOIL_FAKE_NET picks the state.
 * On the web page it is a paired hub that has the four games the page carries, and canned answers. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "app.h"
#include "hub.h"
#include "hub_blue.h"
/* FOIL_FAKE_BLUE picks the state of Bluetooth, as foil_blue_state_t counts them. */
static int blue = -1;
foil_blue_state_t foil_blue_state(void)
{
    if (blue < 0) blue = getenv("FOIL_FAKE_BLUE") ? atoi(getenv("FOIL_FAKE_BLUE")) : 0;
    return (foil_blue_state_t) blue;
}
void foil_blue_pair(void) { blue = FOIL_BLUE_PAIRING; }
void foil_blue_ask(void) { blue = FOIL_BLUE_ASKING; }
void foil_blue_stop(void) { blue = FOIL_BLUE_NEW; }
void foil_blue_forget(void) { blue = FOIL_BLUE_NEW; }
bool foil_blue_known(void) { return blue == FOIL_BLUE_IDLE || blue == FOIL_BLUE_LOST; }
bool foil_blue_here(void) { return blue == FOIL_BLUE_IDLE; }
bool foil_blue_alone(void) { return true; }
const char *foil_blue_name(void) { return "CookingFoil-A1B2"; }
int64_t foil_blue_told(void) { return 0; }
#ifdef __EMSCRIPTEN__
#define USUAL 6
#else
#define USUAL 0
#endif
static int mode(void) { const char *m = getenv("FOIL_FAKE_NET"); return m ? atoi(m) : USUAL; }
static foil_store_item_t items[] = {
#ifdef __EMSCRIPTEN__
    {.id = "1", .name = "Libbet and the Magic Floor", .system = "gb", .file = "libbet.gb", .size = 32768, .have = true},
    {.id = "2", .name = "µCity", .system = "gbc", .file = "ucity.gbc", .size = 131072, .have = true},
    {.id = "3", .name = "15 Puzzle", .system = "nes", .file = "nes15.nes", .size = 28688, .have = true},
    {.id = "4", .name = "2048", .system = "w4", .file = "2048.wasm", .size = 12469, .have = true},
};
#else
    {.id = "1", .name = "Libbet and the Magic Floor", .system = "gb", .file = "libbet.gb", .size = 131072, .have = true},
    {.id = "2", .name = "우주 고양이 대모험 디럭스 에디션 (한글 v2)", .system = "gb", .file = "cat.gb", .size = 1048576},
    {.id = "3", .name = "µCity", .system = "gb", .file = "ucity.gbc", .size = 262144, .have = true, .newer = true}, {.id = "4", .name = "2048", .system = "gb", .file = "2048.gb", .size = 20480, .have = true},
    {.id = "5", .name = "Dangerous Dave Revival", .system = "gb", .file = "dave.gb", .size = 61440, .have = true, .newer = true},
    {.id = "6", .name = "TamaTest", .system = "w4", .file = "tama.wasm", .size = 31457, .kind = FOIL_KIND_HOMEBREW},
    {.id = "7", .name = "We Own The Night", .system = "music", .file = "night.opus", .size = 756000, .have = true, .kind = FOIL_KIND_SONG},
    {.id = "8", .name = "창가의 고양이", .system = "music", .file = "window.opus", .size = 640000, .kind = FOIL_KIND_SONG},
};
#endif
enum { ITEMS = sizeof items / sizeof *items };
static char query[64], shop[8] = "gb";
static foil_order_t order;
void foil_store_open(const char *system, const char *q) { snprintf(shop, sizeof shop, "%s", system ? system : ""); snprintf(query, sizeof query, "%s", q ? q : ""); order = FOIL_BY_NAME; }
void foil_store_shelf(const char *system, foil_order_t o) { snprintf(shop, sizeof shop, "%s", system); query[0] = 0; order = o; }
foil_order_t foil_store_order(void) { return order; }
#ifdef __EMSCRIPTEN__
static bool shown(int i) { return !strcmp(shop, "*") || !strcmp(items[i].system, shop); }
#else
static bool shown(int i) { return i >= 0; }
#endif
int foil_store_total(void) { return USUAL ? foil_store_count() : mode() >= 6 ? 128 : 0; }
void foil_store_gone(const char *file) { for (int i = 0; i < ITEMS; i++) if (!strcmp(items[i].file, file)) items[i].have = false; }
const char *foil_store_system(void) { return shop; }
const char *foil_store_query(void) { return query; }
#include <time.h>
#include "weather.h"
/* A cold day in Seoul, hour by hour, and the week after it. */
#define T(h) "\"2026-12-28T" h ":00\""
#define FAKE_SKY "{\"current\":{\"temperature_2m\":3.4,\"apparent_temperature\":0.2,\"relative_humidity_2m\":48,\"wind_speed_10m\":9,\"weather_code\":2,\"is_day\":1}," \
    "\"daily\":{\"time\":[\"2026-12-28\",\"2026-12-29\",\"2026-12-30\",\"2026-12-31\",\"2027-01-01\",\"2027-01-02\",\"2027-01-03\"]," \
    "\"weather_code\":[2,61,71,3,0,1,45],\"temperature_2m_max\":[6.1,4.0,-1.2,0.4,2.8,5.5,4.1],\"temperature_2m_min\":[-2.3,-1.0,-7.8,-8.4,-6.1,-3.0,-2.2]," \
    "\"precipitation_probability_max\":[20,80,70,10,0,0,30],\"sunrise\":[\"2026-12-28T07:46\"],\"sunset\":[\"2026-12-28T17:21\"]}," \
    "\"hourly\":{\"time\":[" T("12") "," T("13") "," T("14") "," T("15") "," T("16") "," T("17") "," T("18") "," T("19") "," T("20") "," T("21") "," T("22") "," T("23") "," \
    T("00") "," T("01") "," T("02") "," T("03") "," T("04") "," T("05") "," T("06") "," T("07") "," T("08") "," T("09") "," T("10") "," T("11") "]," \
    "\"temperature_2m\":[3,4,5,5,4,3,2,1,1,0,0,-1,-1,-1,-2,-2,-2,-2,-1,-1,0,1,2,3]," \
    "\"weather_code\":[2,2,1,1,2,3,3,3,61,61,61,71,71,71,3,3,3,3,3,3,2,2,1,1]," \
    "\"is_day\":[1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,1]," \
    "\"precipitation_probability\":[0,0,0,0,10,20,30,40,60,70,60,50,40,30,20,10,0,0,0,0,0,0,0,0]}}"
void foil_net_start(void)
{
    if (mode() < 3) return;
    foil_weather_put(getenv("FOIL_FAKE_SKY") ? getenv("FOIL_FAKE_SKY") : FAKE_SKY, time(NULL));
}
bool foil_net_rest(bool rest) { (void) rest; return false; }
foil_wifi_state_t foil_wifi_state(void) { const int m = mode(); return m == 0 ? FOIL_WIFI_NONE : m == 1 ? FOIL_WIFI_SETUP : m == 2 ? FOIL_WIFI_JOINING : foil_settings.wifi == FOIL_WIFI_NEVER ? FOIL_WIFI_OFF : getenv("FOIL_FAKE_ASLEEP") ? FOIL_WIFI_ASLEEP : FOIL_WIFI_UP; }
void foil_net_use(void) {}
const char *foil_wifi_name(void) { return mode() >= 3 ? "우리집 와이파이" : ""; }
void foil_wifi_setup_begin(void) {}
void foil_wifi_setup_end(void) {}
const char *foil_wifi_setup_qr(void) { return "WIFI:T:WPA;S:CookingFoil-1A2B;P:48213370;;"; }
const char *foil_wifi_setup_name(void) { return "CookingFoil-1A2B"; }
const char *foil_wifi_setup_key(void) { return "48213370"; }
const char *foil_wifi_setup_page(void) { return "http://4.3.2.1"; } /* as on the board, privacy-ok */
void foil_wifi_forget(void) {}
static uint32_t look_began;
void foil_wifi_look(void) { look_began = lv_tick_get(); }
foil_look_t foil_wifi_looking(void) { return !look_began ? FOIL_LOOK_IDLE : lv_tick_elaps(look_began) < 700 ? FOIL_LOOK_BUSY : FOIL_LOOK_DONE; }
int foil_wifi_seen_count(void) { return foil_wifi_looking() == FOIL_LOOK_DONE ? 5 : 0; }
bool foil_wifi_seen(int i, char name[33], int *strength, bool *locked)
{
    static const char *const NAMES[] = {"우리집 와이파이", "home-5G", "Upstairs", "cafe-guest", "printer"};
    if (i < 0 || i >= foil_wifi_seen_count()) return false;
    snprintf(name, 33, "%s", NAMES[i]);
    *strength = 3 - i / 2;
    *locked = i != 3;
    return true;
}
void foil_net_join(const char *name, const char *password) { printf("JOIN %s %s\n", name, password); }

void foil_store_arrived(char file[112]) { snprintf(file, 112, "%s", getenv("FOIL_FAKE_CAME") ? getenv("FOIL_FAKE_CAME") : ""); }
int foil_wifi_spots(void) { return mode() >= 3 ? 3 : 0; }
bool foil_wifi_spot(int index, char name[33])
{
    static const char *const names[] = {"우리집 와이파이", "내 아이폰", "Office 5G"};
    const bool there = index >= 0 && index < foil_wifi_spots();
    snprintf(name, 33, "%s", there ? names[index] : "");
    return there;
}
void foil_wifi_drop(const char *name) { (void) name; }
const char *foil_wifi_missed(void) { return getenv("FOIL_FAKE_MISSED") ? "내 아이폰" : ""; }
foil_hub_state_t foil_hub_state(void) { const int m = mode(); return m <= 3 ? FOIL_HUB_NONE : m == 4 ? FOIL_HUB_WAITING : m == 5 ? FOIL_HUB_UNREACHABLE : FOIL_HUB_READY; }
const char *foil_hub_address(void) { return getenv("FOIL_FAKE_NOHUB") ? "" : mode() >= 3 ? "hub.example.com" : ""; }
void foil_hub_set_address(const char *a) { (void) a; }
void foil_hub_pair_begin(void) {}
const char *foil_hub_pair_qr(void) { return "https://hub.example.com/pair?code=4821-7730"; }
const char *foil_hub_pair_code(void) { return "4821"; }
void foil_hub_forget(void) {}
const char *foil_hub_error(void) { return mode() == 5 ? "Cannot reach the hub. Check its address and the network." : ""; }
void foil_store_refresh(void) {}
bool foil_store_settle(void) { return false; }
bool foil_store_repair(void) { return getenv("FOIL_FAKE_REPAIR") != NULL; }
void foil_store_asked(int *sent, int *same) { *sent = *same = 0; }
foil_store_state_t foil_store_state(void) { return mode() >= 6 ? FOIL_STORE_READY : FOIL_STORE_IDLE; }
int foil_store_count(void) { int n = 0; for (int i = 0; i < ITEMS && mode() >= 6; i++) n += shown(i); return n; }
const foil_store_item_t *foil_store_item(int index) { for (int i = 0; i < ITEMS; i++) if (shown(i) && index-- == 0) return &items[i]; return NULL; }
bool foil_song_path(const char *file, char *out, size_t size) { (void) out, (void) size; return strstr(file, ".opus") != NULL; }
/* What is newer comes in half a second. */
static int getting = -1, came;
static uint32_t get_began;
bool foil_store_get(int i)
{
    const foil_store_item_t *item = foil_store_item(i);
    if (getting >= 0 || !item || !item->newer) return false;
    printf("GET %s\n", item->file);
    getting = i, get_began = lv_tick_get();
    return true;
}
int foil_store_find(const char *file) { for (int i = 0; i < foil_store_count(); i++) if (!strcmp(foil_store_item(i)->file, file)) return i; return -1; }
int foil_store_next_newer(int from) { for (int i = from; i < foil_store_count(); i++) if (foil_store_item(i)->newer) return i; return -1; }
bool foil_store_app_newer(const char *file) { (void) file; return getenv("FOIL_FAKE_NEWAPP") != NULL; }
bool foil_store_get_to(int i, int place) { (void) place; return foil_store_get(i); }
bool foil_store_to_card(void) { return foil_settings.place != 1 && port_card_dir(); }
int foil_store_getting(void)
{
    if (getting >= 0 && lv_tick_elaps(get_began) > 500) ((foil_store_item_t *) foil_store_item(getting))->newer = false, getting = -1, came++;
    return mode() == 7 ? 1 : getting;
}
int foil_store_progress(void) { return 62; }
void foil_store_cancel(void) { getting = -1; }
/* FOIL_FAKE_CAME names the file of a game that comes a moment after the start. */
int foil_store_arrivals(void) { static int asked; return came + (getenv("FOIL_FAKE_CAME") && ++asked > 20); }
#include "hub_about.h"
static bool told;
void foil_about_open(const char *file, const char *id, const char *name) { (void) id, (void) name; told = !USUAL || !strcmp(file, "libbet.gb"); }
bool foil_about_read(foil_about_t *out)
{
    memset(out, 0, sizeof *out);
    if (!told) return false;
    *out = (foil_about_t) {.developer = "Bub & Bob", .genres = "퍼즐, 액션", .text = "마법 바닥 위에서 상자를 밀어 길을 여는 퍼즐 게임입니다. 서른 개의 방을 지나며 조금씩 어려워집니다.", .released = 20201104, .players = 2, .rating = 84};
    return false;
}
int foil_about_seen(void) { return 0; }
void foil_about_keep(const char *file) { (void) file; }
/* Posters: a WebP named after the game's file in $FOIL_FAKE_ART is what the hub would have sent. */
#include "art.h"
static int art_count;
void foil_art_want(const char *key, const char *id)
{
    (void) id;
    const char *dir = getenv("FOIL_FAKE_ART");
    char path[300];
    static uint8_t body[65536];
    if (!dir || foil_art_has(key)) return;
    snprintf(path, sizeof path, "%s/%s.webp", dir, key);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    const size_t n = fread(body, 1, sizeof body, f);
    fclose(f);
    if (foil_art_store(key, body, n)) art_count++;
}
int foil_art_arrivals(void) { return art_count; }
bool foil_art_waiting(const char *key) { return getenv("FOIL_FAKE_WAIT") && !foil_art_has(key); }

#include "hub_chat.h"
/* The talk, with nobody there: the same answer a moment later. */
static foil_chat_state_t chat_state;
static int chat_wait;
static const char CHAT_SAYS[] = "허브에 게임보이 게임이 네 개 있습니다. 가장 최근 세이브는 어제 하던 Libbet입니다. 이어서 하시려면 게임 화면에서 고르시면 됩니다.";
bool foil_chat_ask(const char *message, bool korean, const foil_said_t *before, int count) { (void) message; (void) korean; (void) before; (void) count; chat_state = FOIL_CHAT_ASKING; chat_wait = 0; return true; }
foil_chat_state_t foil_chat_state(void) { if (chat_state == FOIL_CHAT_ASKING && ++chat_wait > 700) chat_state = FOIL_CHAT_DONE; return chat_state; }
int foil_chat_partial(char *out, int size) { int n = (chat_wait - 200) / 3; if (n < 0) n = 0; if (n > (int) sizeof CHAT_SAYS - 1) n = sizeof CHAT_SAYS - 1; while (n > 0 && (CHAT_SAYS[n] & 0xc0) == 0x80) n--; return snprintf(out, size, "%.*s", n, CHAT_SAYS); }
const char *foil_chat_reply(void) { return CHAT_SAYS; }
void foil_chat_taken(void) { chat_state = FOIL_CHAT_IDLE; }

#include "hub_voice.h"
/* A voice that is heard for a few seconds and written down. */
static foil_voice_state_t voice;
static int voice_at;
bool foil_voice_begin(bool korean) { (void) korean; voice = FOIL_VOICE_STARTING; voice_at = 0; return true; }
void foil_voice_end(void) { voice = FOIL_VOICE_WRITING; voice_at = 600; }
void foil_voice_cancel(void) { voice = FOIL_VOICE_IDLE; }
foil_voice_state_t foil_voice_state(void)
{
    if (voice == FOIL_VOICE_IDLE || voice >= FOIL_VOICE_DONE) return voice;
    voice_at++;
    return voice = voice_at < 60 ? FOIL_VOICE_STARTING : voice_at < 600 ? FOIL_VOICE_LISTENING : voice_at < 800 ? FOIL_VOICE_WRITING : FOIL_VOICE_DONE;
}
int foil_voice_level(void) { static const int L[] = {20, 65, 90, 40, 75, 30, 100, 55}; return L[voice_at / 12 % 8]; }
int foil_voice_used(void) { return voice_at / 15; }
const char *foil_voice_words(void) { return "어제 하던 게임 뭐였지?"; }
void foil_voice_taken(void) { voice = FOIL_VOICE_IDLE; }

#include "hub_speak.h"
/* Read out for a few seconds. */
static foil_speak_state_t speaks;
static int speak_at;
void foil_speak(const char *text, bool korean) { (void) text; (void) korean; speaks = FOIL_SPEAK_WAITING; speak_at = 0; }
void foil_speak_stop(void) { speaks = FOIL_SPEAK_IDLE; }
foil_speak_state_t foil_speak_state(void) { if (speaks != FOIL_SPEAK_IDLE && ++speak_at > 60) speaks = speak_at < 600 ? FOIL_SPEAK_TALKING : FOIL_SPEAK_IDLE; return speaks; }
const char *foil_speak_why(void) { return ""; }

/* The hub here has nothing newer. */
void foil_update_check(void) { puts("asked for a new version"); }
/* FOIL_FAKE_PROGRESS=37 stands there; =-20 goes from 0 to 100, one in 20 ms. */
static int fake_progress(void)
{
    static int64_t since;
    const char *at = getenv("FOIL_FAKE_PROGRESS");
    if (!at || atoi(at) >= 0) return at ? atoi(at) : -1;
    if (!since) since = port_us();
    const int64_t gone = (port_us() - since) / (atoi(at) * -1000LL);
    return gone > 100 ? 100 : (int) gone;
}
void foil_update_state(foil_update_t *out) { *out = (foil_update_t) {.ready = !getenv("FOIL_FAKE_CHECKING"), .checking = getenv("FOIL_FAKE_CHECKING") != NULL, .progress = fake_progress(), .staged = getenv("FOIL_FAKE_STAGED") != NULL, .available = getenv("FOIL_FAKE_NEWER") != NULL, .error = getenv("FOIL_FAKE_ERROR"), .broken = getenv("FOIL_FAKE_BROKEN") != NULL}; if (out->available) snprintf(out->version, sizeof out->version, "%s", getenv("FOIL_FAKE_NEWER")); }
bool foil_update_start(void) { return false; }
bool foil_update_go(void) { return false; }
const char *foil_update_settle(void) { return getenv("FOIL_FAKE_UPDATED") ? "The update is in" : NULL; }
