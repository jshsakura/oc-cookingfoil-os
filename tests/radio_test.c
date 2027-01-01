/* core/radio.c against stations that are not there: radio_test <empty folder>. */
#undef NDEBUG /* what is asserted here also does something */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../core/radio.c"

static const char *home;
static char asked[300], streamed[URL];
static const char *answer = "";
static int state, opened, closed, music_quiet, refuse, loud, chimes;
static bool speaker;
static int64_t written;
static foil_wifi_state_t wifi = FOIL_WIFI_UP;
static int woken, dropped;
static size_t left = 8 << 20;

void (*foil_music_comes)(void);
foil_settings_t foil_settings = {.volume = 100};
void foil_music_quiet(void) { music_quiet++; if (foil_music_comes) foil_music_comes(); }
void foil_net_use(void) { if (wifi == FOIL_WIFI_ASLEEP) wifi = FOIL_WIFI_UP, woken++; }
foil_wifi_state_t foil_wifi_state(void) { return wifi; }
void foil_music_drop(void) { dropped++; foil_music_quiet(); }
size_t foil_big_left(void) { return left; }
bool music_thread(void *(*run)(void *), int prio) { assert(prio == SOUND_SPEAKS); return port_net_spawn(run); }
void foil_chime(foil_chime_t which) { (void) which; chimes++; }
bool foil_speaker_open(void) { if (refuse) return false; assert(!speaker); opened++; return speaker = true; }
void foil_speaker_close(void) { assert(speaker); closed++; speaker = false; }
void port_audio_write(const int16_t *stereo, int frames)
{
    assert(speaker);
    loud = 0;
    for (int i = 0; i < frames * 2; i++) loud = abs(stereo[i]) > loud ? abs(stereo[i]) : loud;
    written += frames;
    usleep(1000);
}
const char *port_data_dir(void) { return home; }
int64_t port_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
void *foil_big_alloc(size_t size) { return calloc(1, size); }
void foil_big_free(void *p) { free(p); }
uint8_t *foil_read_file(const char *path, size_t max, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *all = malloc(max);
    *size = fread(all, 1, max, f);
    fclose(f);
    return all;
}
bool foil_write_file(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    const bool good = f && fwrite(data, 1, size, f) == size;
    return f && fclose(f) == 0 && good;
}
bool port_net_spawn(void *(*run)(void *)) { pthread_t t; return pthread_create(&t, NULL, run, NULL) == 0 && pthread_detach(t) == 0; }
bool port_http(const port_http_request_t *q, port_http_response_t *a)
{
    snprintf(asked, sizeof asked, "%s", q->url);
    a->status = 200;
    return q->sink(q->ctx, (const uint8_t *) answer, strlen(answer));
}
bool foil_guard_url(const char *url) { return !strncmp(url, "https://", 8); }
bool foil_guard_goes_on(const char *from, const char *to) { (void) from; return !strstr(to, "192.168."); }
bool foil_stream_start(const char *url, const char *hosts) { assert(!hosts); snprintf(streamed, sizeof streamed, "%s", url); state = FOIL_STREAM_PLAYS; return true; }
void foil_stream_stop(void) { state = FOIL_STREAM_OFF; }
int foil_stream_state(void) { return state; }
void foil_stream_mix(int16_t *stereo, int frames) { if (state == FOIL_STREAM_PLAYS) for (int i = 0; i < frames * 2; i++) stereo[i] = i & 32 ? 16000 : -16000; }

static bool starred;
bool foil_radio_find_starred(const foil_found_t *s) { assert(s->url[0]); return starred; }
bool foil_radio_find_star(const foil_found_t *s) { assert(s->name[0]); starred = !starred; return true; }

static foil_radio_now_t now(void) { foil_radio_now_t n; foil_radio_now(&n); return n; }
#define UNTIL(what) do { for (int i = 0; !(what); i++) { if (i > 600) { foil_radio_now_t n = now(); printf("line %d: %s never came (playing %d waiting %d failed %d open %d busy %d on %d epoch %d stream %d %s)\n", __LINE__, #what, n.playing, n.waiting, n.failed, r.open, r.busy, r.on, r.epoch, state, streamed); return 1; } usleep(5000); } } while (0)

/* `unsaved` falls before the file is written, and a busy disk takes its time. */
static bool on_disk(const char *line)
{
    char path[200], text[2048];
    path_of(path);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    return strstr(text, line) != NULL;
}

int main(int count, char **args)
{
    if (count < 2) return 2;
    home = args[1];
    assert(foil_station_count() == 17 && !foil_station(17) && !foil_station(-1));
    assert(!foil_radio_known()); /* nobody has tuned it yet */
    for (int i = 0; i < COUNT; i++) {
        assert(called(KNOWN[i].is.key) == i && foil_guard_url(KNOWN[i].url));
        assert(!KNOWN[i].is.mhz || (KNOWN[i].is.mhz >= FOIL_DIAL_FROM && KNOWN[i].is.mhz <= FOIL_DIAL_TO));
    }

    /* Silent it is only tuned; with stars it goes round those. */
    assert(now().at == 0 && !now().playing);
    foil_radio_step(-1);
    assert(now().at == COUNT - 1 && !now().playing && !opened);
    foil_radio_star(3), foil_radio_star(7), foil_radio_tune(3);
    foil_radio_step(1);
    assert(now().at == 7);
    foil_radio_step(1);
    assert(now().at == 3);

    /* KBS says it in JSON, with its signs escaped. */
    answer = "{\"channel_item\":[{\"service_url\" : \"https:\\/\\/a.example\\/x.m3u8?a=1\\u0026b=2\"},{\"service_url\":\"https://b.example\"}]}";
    foil_radio_play(3);
    assert(foil_radio_known());
    UNTIL(now().playing && !now().waiting && now().level > 30);
    assert(strstr(asked, "/24") && !strcmp(streamed, "https://a.example/x.m3u8?a=1&b=2") && speaker && music_quiet);

    assert(!dropped);

    /* After songs of the device the Wi-Fi sleeps and there is little memory: both are seen to before anyone is asked. */
    foil_radio_quiet();
    wifi = FOIL_WIFI_ASLEEP, left = 1 << 20, asked[0] = 0;
    foil_radio_play(3);
    UNTIL(now().playing && !now().waiting);
    assert(woken == 1 && dropped == 1 && asked[0]);
    left = 8 << 20;

    /* A hand beside the station: only the empty place is heard, and it is quieter. */
    foil_radio_between(100);
    UNTIL(loud < 9000);
    foil_radio_between(0);
    UNTIL(loud > 15000);
    foil_radio_notch();
    assert(!chimes);

    /* From one station to the next the speaker stays open. */
    answer = "\r\nhttps://c.example/y.m3u8\n";
    const int before = opened;
    foil_radio_play(6);
    UNTIL(!strcmp(streamed, "https://c.example/y.m3u8") && !now().waiting);
    assert(opened == before);

    /* Whoever wants the speaker has it when that returns. */
    for (int i = 0; i < 50; i++) {
        foil_radio_quiet();
        assert(!speaker && state == FOIL_STREAM_OFF && !now().playing);
        foil_radio_play(i % COUNT);
        if (i % 3) usleep((useconds_t) (i * 300));
    }
    foil_music_quiet();
    assert(!speaker && !now().playing && opened == closed);
    foil_radio_notch();
    assert(chimes == 1);

    /* A station that would lead into the home is not followed, and it says so in the end. */
    answer = "https://192.168.0.1/z";
    streamed[0] = 0;
    foil_radio_play(7);
    UNTIL(now().failed);
    assert(!now().playing && !streamed[0]);
    UNTIL(opened == closed);
    /* No speaker: the same. */
    refuse = 1;
    foil_radio_play(12);
    UNTIL(now().failed);
    refuse = 0;

    /* One that was found stands behind the last and is played like the others; its star is kept elsewhere. */
    assert(!foil_radio_play_found("x", "x", "ftp://no") && foil_station_count() == COUNT);
    assert(foil_radio_play_found("Radio Jazz", "FR", "https://d.example/jazz.mp3") && foil_station_count() == COUNT + 1);
    UNTIL(!strcmp(streamed, "https://d.example/jazz.mp3") && now().playing && !now().waiting);
    assert(now().at == COUNT && !strcmp(foil_station(COUNT)->name, "Radio Jazz") && !foil_station(COUNT + 1));
    assert(!(now().stars >> COUNT));
    foil_radio_step(1);
    assert(now().at == 0);
    foil_radio_quiet();
    foil_radio_star(3);
    const uint32_t stars = now().stars;
    UNTIL(!r.unsaved);
    usleep(100000);
    r.loaded = false, r.stars = 0, r.at = 5;
    assert(now().at == 0 && now().stars == stars);

    /* It is kept: after a restart it stands there again, and is the one tuned to when it was the last one heard. */
    assert(foil_radio_play_found("Radio Jazz", "FR", "https://d.example/jazz.mp3"));
    assert(foil_radio_play_found("Radio Soul", "", "https://e.example/soul.mp3"));
    UNTIL(!strcmp(streamed, "https://e.example/soul.mp3") && now().playing && !now().waiting);
    foil_radio_quiet();
    /* Its star is kept with those of the whole world. */
    foil_radio_star(COUNT);
    assert(starred && now().stars >> COUNT & 1);
    foil_radio_star(COUNT);
    assert(!starred && !(now().stars >> COUNT & 1));
    UNTIL(!r.unsaved && on_disk("\nat found\n")); /* it is written behind the scenes */
    r.loaded = false, r.at = 0;
    memset(&guest, 0, sizeof guest);
    assert(now().at == COUNT && !now().playing && foil_station_count() == COUNT + 1);
    assert(!strcmp(foil_station(COUNT)->name, "Radio Soul") && !foil_station(COUNT)->maker[0]);
    char kept[64];
    assert(foil_radio_found(kept, sizeof kept) && !strcmp(kept, "https://e.example/soul.mp3") && !foil_radio_found(kept, 8));
    foil_radio_tune(3);
    {
        char line[64];
        snprintf(line, sizeof line, "\nat %s\n", foil_station(3)->key);
        UNTIL(!r.unsaved && on_disk(line));
    }
    r.loaded = false, r.at = 0;
    memset(&guest, 0, sizeof guest);
    assert(now().at == 3 && foil_station_count() == COUNT + 1 && !strcmp(foil_station(COUNT)->name, "Radio Soul"));
    memset(&guest, 0, sizeof guest);

    /* What is kept is read again, and stations that are gone are passed over. */
    char path[200];
    path_of(path);
    UNTIL(!r.unsaved); /* it is written behind the scenes */
    usleep(100000);
    static const char OLD[] = "radio 1\nat cbsmusic\nstar gone\nstar ebsfm\n";
    assert(foil_write_file(path, OLD, sizeof OLD - 1));
    r.loaded = false, r.stars = 0;
    assert(now().at == called("cbsmusic") && now().stars == 1u << called("ebsfm"));
    puts("radio: good");
    return 0;
}
