/* core/radio_find.c against a list that is not there: radio_find_test <empty folder>. The addresses are judged by the
 * real guard. */
#undef NDEBUG
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FIND_PAUSE_MS 100
#include "../core/radio_find.c"

static const char *home;
static int bad;
#define CHECK(what) do { if (!(what)) bad++, printf("%s:%d: %s\n", __FILE__, __LINE__, #what); } while (0)

/* What the list says to each request in turn; the last one stands for all that follow. */
typedef struct {
    const char *body;
    int status;  /* 0 for no answer at all */
    bool cut;    /* the line breaks after the body */
    bool hangs;  /* nothing comes until it is given up */
} answer_t;
static const answer_t *script;
static int scripted, calls, net_used, given_up;
static char asked[8][400];
static size_t piece = 7;

void foil_net_use(void) { net_used++; }
const char *port_data_dir(void) { return home; }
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
    const int at = calls < scripted ? calls : scripted - 1;
    if (calls < 8) snprintf(asked[calls], sizeof asked[calls], "%s", q->url);
    calls++;
    const answer_t *say = &script[at];
    assert(q->headers && !strncmp(q->headers[0], "User-Agent: ", 12));
    if (say->hangs) {
        while (!q->stop(q->ctx)) usleep(1000);
        given_up++;
        return false;
    }
    if (!say->status) return false;
    a->status = say->status;
    if (say->status != 200) return true;
    const size_t size = strlen(say->body);
    for (size_t i = 0; i < size; i += piece)
        if (!q->sink(q->ctx, (const uint8_t *) say->body + i, size - i < piece ? size - i : piece)) return false;
    return !say->cut;
}

static void play(const answer_t *answers, int count)
{
    script = answers, scripted = count, calls = 0;
    memset(asked, 0, sizeof asked);
}

static foil_find_state_t wait_for_it(void)
{
    /* Also the asking that goes on behind a list that was kept. */
    for (int i = 0; i < 5000 && (foil_radio_find_state() == FOIL_FIND_ASKING || f.answered != f.epoch); i++) usleep(1000);
    return foil_radio_find_state();
}

static const char *name_at(int index)
{
    static foil_found_t s;
    return foil_radio_find_at(index, &s) ? s.name : "";
}

#define ROW(name, url, codec, cc, more) "{\"stationuuid\":\"960e0e0c-0601-11e8-ae97-52543be04c81\",\"name\":\"" name "\",\"url\":\"http://old.example/x.pls\",\"url_resolved\":\"" url "\",\"tags\":\"a,b\",\"codec\":\"" codec "\",\"countrycode\":\"" cc "\",\"hls\":0,\"lastcheckok\":1,\"geo\":{\"lat\":[1,2,{\"x\":\"}]\"}]}" more "}"

static char big[9000], many[40 * 200];

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) return 2;
    home = argv[1];

    /* ---- one kind: what cannot be played is left out, the countries stand together, Korea first */
    snprintf(big, sizeof big, "{\"name\":\"Too long\",\"codec\":\"MP3\",\"url_resolved\":\"https://long.example/a\",\"favicon\":\"%0*d\"}", 7000, 0);
    static char list[20000];
    snprintf(list, sizeof list, " [%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,7,\"x\",[{\"name\":\"In a list\"}],%s] trailing",
        ROW("Jazz One", "https://one.example/live.mp3", "MP3", "US", ""),
        ROW("  \\tParis Caf\\u00e9 ", "http://paris.example:8000/stream", "AAC", "FR", ""),
        ROW("Vorbis", "https://ogg.example/a", "OGG", "US", ""),
        ROW("High efficiency", "https://he.example/a", "AAC+", "US", ""),
        ROW("Soma", "https://ice1.somafm.com/groovesalad-128-mp3", "MP3", "US", ""),
        ROW("Not Soma", "https://notsomafm.com/a.mp3", "MP3", "US", ""),
        ROW("Radioho", "https://a.b.radioho.st/x", "MP3", "DE", ""),
        ROW("With a pass", "https://cdn.example/a.m3u8?x=1&Token=abc", "AAC", "KR", ""),
        ROW("Signed", "https://cdn.example/b.m3u8?Policy=p&Signature=s", "AAC", "KR", ""),
        ROW("The same again", "https://one.example/live.mp3", "MP3", "US", ""),
        ROW("   ", "https://nameless.example/a", "MP3", "US", ""),
        ROW("At home", "http://192.168.0.5:8000/a", "MP3", "US", ""),
        ROW("With a key", "https://me:secret@key.example/a", "MP3", "US", ""),
        "{\"name\":\"Dead\",\"codec\":\"MP3\",\"url_resolved\":\"https://dead.example/a\",\"lastcheckok\":0}",
        big,
        "{\"stationuuid\":\"960e0e0c-0601-11e8-ae97-52543be04c81\",\"name\":\"Seoul Wave\",\"url_resolved\":\"https://seoul.example/hls.m3u8\",\"codec\":\"aac\",\"countrycode\":\"KR\",\"hls\":1}",
        "{\"name\":\"Nowhere\",\"codec\":\"MP3\",\"url_resolved\":\"\",\"url\":\"https://nowhere.example/a\",\"countrycode\":\"\",\"stationuuid\":\"nope\"}");
    const answer_t kind[] = {{.body = list, .status = 200}};
    play(kind, 1);
    CHECK(foil_radio_find_state() == FOIL_FIND_IDLE && !foil_radio_find_count());
    foil_radio_find_pick(2);
    CHECK(wait_for_it() == FOIL_FIND_DONE);
    CHECK(calls == 1 && net_used == 1);
    CHECK(strstr(asked[0], "all.api.radio-browser.info/json/stations/search?tag=jazz&") && strstr(asked[0], "limit=40"));
    CHECK(foil_radio_find_count() == 5);
    CHECK(!strcmp(name_at(0), "Seoul Wave") && !strcmp(name_at(1), "Jazz One") && !strcmp(name_at(2), "Not Soma"));
    CHECK(!strcmp(name_at(3), "Paris Caf\xc3\xa9") && !strcmp(name_at(4), "Nowhere"));
    foil_found_t s;
    CHECK(foil_radio_find_at(0, &s) && s.hls && !strcmp(s.country, "KR") && !strcmp(s.id, "960e0e0c-0601-11e8-ae97-52543be04c81"));
    CHECK(foil_radio_find_at(3, &s) && !s.hls && !strcmp(s.url, "http://paris.example:8000/stream"));
    CHECK(foil_radio_find_at(4, &s) && !s.id[0] && !s.country[0] && !strcmp(s.url, "https://nowhere.example/a"));
    CHECK(!foil_radio_find_at(5, &s) && !foil_radio_find_at(-1, &s));

    /* ---- the same in one piece, and a byte at a time */
    for (piece = 1; piece < 40000; piece *= 40000) {
        play(kind, 1);
        foil_radio_find_pick(0);
        CHECK(wait_for_it() == FOIL_FIND_DONE && foil_radio_find_count() == 5);
        CHECK(strstr(asked[0], "?countrycode=KR&"));
    }
    piece = 7;

    /* ---- a name: two questions, the names first, nothing twice, and nothing typed is the first kind */
    const answer_t typed[] = {
        {.body = "[" ROW("Named", "https://named.example/a", "MP3", "JP", "") "]", .status = 200},
        {.body = "[" ROW("Named too", "https://named.example/a", "MP3", "JP", "") "," ROW("Of the kind", "https://kind.example/a", "MP3", "JP", "") "]", .status = 200},
    };
    play(typed, 2);
    foil_radio_find_text("  K-Pop \xec\x9e\xac\xec\xa6\x88&x=1 ");
    CHECK(wait_for_it() == FOIL_FIND_DONE && calls == 2);
    CHECK(strstr(asked[0], "?name=K-Pop%20%EC%9E%AC%EC%A6%88%26x%3D1&hidebroken"));
    CHECK(strstr(asked[1], "?tag=k-pop%20%EC%9E%AC%EC%A6%88%26x%3D1&hidebroken"));
    CHECK(foil_radio_find_count() == 2 && !strcmp(name_at(0), "Named") && !strcmp(name_at(1), "Of the kind"));
    f.top_day = 0;
    play(kind, 1);
    foil_radio_find_text(" \t ");
    CHECK(wait_for_it() == FOIL_FIND_DONE && strstr(asked[0], "?countrycode=KR&"));
    f.top_day = 0;
    play(kind, 1);
    foil_radio_find_text(NULL);
    CHECK(wait_for_it() == FOIL_FIND_DONE && strstr(asked[0], "?countrycode=KR&"));
    /* What is typed is cut between two letters, and stays one question. */
    char longer[200] = "";
    for (int i = 0; i < 40; i++) strcat(longer, "\xea\xb0\x80");
    play(kind, 1);
    foil_radio_find_text(longer);
    wait_for_it();
    CHECK(strlen(asked[0]) < 380 && strstr(asked[0], "%EA%B0%80&hidebroken") && !strstr(asked[0], "%EA%B0&") && !strstr(asked[0], "%EA&"));

    /* ---- the list does not answer: it is asked again some times, then it has failed, and what was found is gone */
    const answer_t silent[] = {{.status = 0}};
    play(silent, 1);
    foil_radio_find_pick(1);
    CHECK(foil_radio_find_count() == 0);
    CHECK(wait_for_it() == FOIL_FIND_FAILED && calls == TRIES && foil_radio_find_count() == 0);
    const answer_t broken[] = {{.body = "", .status = 500}};
    play(broken, 1);
    foil_radio_find_pick(1);
    CHECK(wait_for_it() == FOIL_FIND_FAILED && calls == TRIES);
    const answer_t page[] = {{.body = "<html><body>[{\"name\":\"x\"}]</body></html>", .status = 200}};
    play(page, 1);
    foil_radio_find_pick(1);
    CHECK(wait_for_it() == FOIL_FIND_FAILED && foil_radio_find_count() == 0);
    const answer_t empty[] = {{.body = "", .status = 200}};
    play(empty, 1);
    foil_radio_find_pick(1);
    CHECK(wait_for_it() == FOIL_FIND_FAILED);
    /* It answers the second time. */
    const answer_t late[] = {{.status = 0}, {.body = list, .status = 200}};
    play(late, 2);
    foil_radio_find_pick(1);
    CHECK(wait_for_it() == FOIL_FIND_DONE && calls == 2 && foil_radio_find_count() == 5);
    /* One of two questions is enough. */
    const answer_t half[] = {{.status = 0}, {.body = "[" ROW("Of the kind", "https://kind.example/a", "MP3", "JP", "") "]", .status = 200}};
    play(half, 2);
    foil_radio_find_text("x");
    CHECK(wait_for_it() == FOIL_FIND_DONE && calls == 2 && foil_radio_find_count() == 1);

    /* ---- it has nothing, or nothing for us */
    const answer_t nothing[] = {{.body = " [ ] ", .status = 200}};
    play(nothing, 1);
    foil_radio_find_pick(3);
    CHECK(wait_for_it() == FOIL_FIND_NONE && calls == 1 && foil_radio_find_count() == 0);
    const answer_t unplayable[] = {{.body = "[" ROW("Vorbis", "https://ogg.example/a", "OGG", "US", "") ",{},{\"name\":5,\"codec\":null,\"url_resolved\":[]},null]", .status = 200}};
    play(unplayable, 1);
    foil_radio_find_pick(3);
    CHECK(wait_for_it() == FOIL_FIND_NONE && foil_radio_find_count() == 0);

    /* ---- the answer breaks off: the whole stations of it are kept */
    const answer_t part[] = {{.body = "[" ROW("Whole", "https://whole.example/a", "MP3", "US", "") ",{\"name\":\"Half\",\"codec\":\"MP3\",\"url_resol", .status = 200, .cut = true}};
    play(part, 1);
    foil_radio_find_pick(4);
    CHECK(wait_for_it() == FOIL_FIND_DONE && calls == 1 && foil_radio_find_count() == 1 && !strcmp(name_at(0), "Whole"));
    /* The same without the end of the line being noticed. */
    const answer_t open[] = {{.body = "[" ROW("Whole", "https://whole.example/a", "MP3", "US", "") ",{\"name\":\"Half", .status = 200}};
    play(open, 1);
    foil_radio_find_pick(4);
    CHECK(wait_for_it() == FOIL_FIND_DONE && foil_radio_find_count() == 1);

    /* ---- more than there is room for */
    size_t n = 0;
    many[n++] = '[';
    for (int i = 0; i < 40; i++) n += (size_t) snprintf(many + n, sizeof many - n, "%s{\"name\":\"N%02d\",\"codec\":\"MP3\",\"countrycode\":\"%s\",\"url_resolved\":\"https://n%d.example/a\"}", i ? "," : "", i, i % 3 ? "DE" : "AT", i);
    strcat(many, "]");
    const answer_t lots[] = {{.body = many, .status = 200}};
    play(lots, 1);
    foil_radio_find_pick(4);
    CHECK(wait_for_it() == FOIL_FIND_DONE && foil_radio_find_count() == FOIL_FIND_MOST);
    CHECK(!strcmp(name_at(0), "N01") && !strcmp(name_at(1), "N02") && !strcmp(name_at(19), "N29") && !strcmp(name_at(20), "N00") && !strcmp(name_at(29), "N27"));

    /* ---- a new wish while the list is slow: the old one is given up, and its answer never shows */
    const answer_t slow[] = {{.hangs = true}, {.body = list, .status = 200}};
    play(slow, 2);
    foil_radio_find_pick(1);
    usleep(30000);
    CHECK(foil_radio_find_state() == FOIL_FIND_ASKING && calls == 1);
    foil_radio_find_pick(2);
    CHECK(wait_for_it() == FOIL_FIND_DONE && given_up == 1 && calls == 2 && strstr(asked[1], "tag=jazz") && foil_radio_find_count() == 5);

    /* ---- a station that cannot be had: the next one, round the list, and after four in a row no more */
    CHECK(foil_radio_find_at(4, &s) && foil_radio_find_blocked(s.url, false, &s) && !strcmp(s.name, "Seoul Wave"));
    CHECK(foil_radio_find_blocked(s.url, false, &s) && !strcmp(s.name, "Jazz One"));
    CHECK(foil_radio_find_blocked(s.url, false, &s) && !strcmp(s.name, "Not Soma"));
    CHECK(!foil_radio_find_blocked(s.url, false, &s) && !strcmp(s.name, "Not Soma"));
    /* One that is heard in between: counted anew. */
    CHECK(foil_radio_find_blocked(s.url, false, &s) && foil_radio_find_blocked(s.url, false, &s));
    foil_radio_find_heard();
    CHECK(foil_radio_find_blocked(s.url, false, &s) && foil_radio_find_blocked(s.url, false, &s) && foil_radio_find_blocked(s.url, false, &s));
    CHECK(!foil_radio_find_blocked(s.url, false, &s));
    /* One that is not in the list, and a list of one. */
    CHECK(!foil_radio_find_blocked("https://elsewhere.example/a", false, &s) && !foil_radio_find_blocked(s.url, true, &s));

    /* ---- stars: kept in a file, the newest last, and no more than there is room for */
    foil_found_t a, b;
    CHECK(foil_radio_find_at(0, &a) && foil_radio_find_at(3, &b));
    CHECK(foil_radio_find_stars() == 0 && !foil_radio_find_starred(&a));
    CHECK(foil_radio_find_star(&a) && foil_radio_find_star(&b));
    CHECK(foil_radio_find_stars() == 2 && foil_radio_find_starred(&a) && foil_radio_find_starred(&b));
    f.loaded = false, f.stars = 0; /* as after the device started again */
    memset(f.star, 0, sizeof f.star);
    CHECK(foil_radio_find_stars() == 2);
    CHECK(foil_radio_find_star_at(0, &s) && !memcmp(&s, &a, sizeof s));
    CHECK(foil_radio_find_star_at(1, &s) && !memcmp(&s, &b, sizeof s) && !foil_radio_find_star_at(2, &s));
    CHECK(foil_radio_find_blocked(a.url, true, &s) && !strcmp(s.url, b.url) && foil_radio_find_blocked(b.url, true, &s) && !strcmp(s.url, a.url));
    foil_radio_find_heard();
    CHECK(foil_radio_find_star(&a) && foil_radio_find_stars() == 1 && !foil_radio_find_starred(&a) && foil_radio_find_starred(&b));
    foil_found_t one = {.name = "Filler"};
    for (int i = 1; i < FOIL_FIND_STARS; i++) {
        snprintf(one.url, sizeof one.url, "https://fill%d.example/a", i);
        CHECK(foil_radio_find_star(&one));
    }
    CHECK(foil_radio_find_stars() == FOIL_FIND_STARS && !foil_radio_find_star(&a) && !foil_radio_find_starred(&a));
    /* One that cannot be played gets none, and a name cannot end a line of the file. */
    CHECK(foil_radio_find_star(&one) && foil_radio_find_stars() == FOIL_FIND_STARS - 1);
    foil_found_t odd = {.name = "Two\nlines\tof it", .url = "http://10.0.0.7/a"};
    CHECK(!foil_radio_find_star(&odd));
    strcpy(odd.url, "https://odd.example/a");
    CHECK(foil_radio_find_star(&odd));
    f.loaded = false, f.stars = 0;
    CHECK(foil_radio_find_stars() == FOIL_FIND_STARS && foil_radio_find_star_at(FOIL_FIND_STARS - 1, &s) && !strcmp(s.name, "Two lines of it") && !strcmp(s.url, odd.url));
    /* A file that is not ours, or broken in the middle. */
    char path[200];
    snprintf(path, sizeof path, "%s/radio_found", home);
    FILE *file = fopen(path, "wb");
    fputs("found 1\n-\tUS\t0\thttps://kept.example/a\tKept\ngarbage without tabs\n-\tUS\t0\thttp://192.168.1.1/a\tAt home\n-\tKR\t1\thttps://also.example/a\tAlso kept\n-\tUS\t0\thttps://cut.exam", file);
    fclose(file);
    f.loaded = false, f.stars = 0;
    CHECK(foil_radio_find_stars() == 2 && foil_radio_find_star_at(1, &s) && s.hls && !strcmp(s.country, "KR") && !strcmp(s.name, "Also kept"));
    file = fopen(path, "wb");
    fputs("radio 1\nat kbs1\n", file);
    fclose(file);
    f.loaded = false, f.stars = 0;
    CHECK(foil_radio_find_stars() == 0);

    /* ---- those that were listened to: the last one first, each once, no more than there is room for, kept in a file */
    CHECK(foil_radio_find_pasts() == 0);
    foil_found_t heard = {.name = "Heard 0", .country = "FR", .hls = true};
    for (int i = 0; i < FOIL_FIND_PASTS + 2; i++) {
        snprintf(heard.name, sizeof heard.name, "Heard %d", i);
        snprintf(heard.url, sizeof heard.url, "https://heard%d.example/a", i);
        foil_radio_find_listened(&heard);
    }
    CHECK(foil_radio_find_pasts() == FOIL_FIND_PASTS && foil_radio_find_past_at(0, &s) && !strcmp(s.name, "Heard 7"));
    CHECK(foil_radio_find_past_at(FOIL_FIND_PASTS - 1, &s) && !strcmp(s.name, "Heard 2") && !foil_radio_find_past_at(FOIL_FIND_PASTS, &s));
    snprintf(heard.url, sizeof heard.url, "https://heard4.example/a");
    snprintf(heard.name, sizeof heard.name, "Heard 4 again");
    foil_radio_find_listened(&heard);
    CHECK(foil_radio_find_pasts() == FOIL_FIND_PASTS && foil_radio_find_past_at(0, &s) && !strcmp(s.name, "Heard 4 again"));
    CHECK(foil_radio_find_past_at(1, &s) && !strcmp(s.name, "Heard 7") && foil_radio_find_past_at(FOIL_FIND_PASTS - 1, &s) && !strcmp(s.name, "Heard 2"));
    foil_radio_find_listened(&heard); /* the one in front once more: nothing moves */
    CHECK(foil_radio_find_past_at(1, &s) && !strcmp(s.name, "Heard 7"));
    snprintf(heard.url, sizeof heard.url, "http://192.168.0.9/a");
    foil_radio_find_listened(&heard);
    CHECK(foil_radio_find_past_at(0, &s) && !strcmp(s.name, "Heard 4 again"));
    f.loaded = false, f.stars = f.pasts = 0;
    CHECK(foil_radio_find_pasts() == FOIL_FIND_PASTS && foil_radio_find_past_at(0, &s) && !strcmp(s.name, "Heard 4 again") && s.hls && !strcmp(s.country, "FR"));

    /* ---- an address somebody typed */
    CHECK(foil_radio_find_address("  http://Stream.Example:8000/live.mp3?x=1 \n", &s) && !strcmp(s.url, "http://Stream.Example:8000/live.mp3?x=1") && !strcmp(s.name, "Stream.Example") && !s.hls);
    CHECK(foil_radio_find_address("radio.example/hls/list.M3U8?a=b", &s) && !strcmp(s.url, "https://radio.example/hls/list.M3U8?a=b") && s.hls);
    CHECK(!foil_radio_find_address("", &s) && !foil_radio_find_address(NULL, &s) && !foil_radio_find_address("   ", &s));
    CHECK(!foil_radio_find_address("ftp://radio.example/a", &s) && !foil_radio_find_address("http://192.168.0.5/a", &s) && !foil_radio_find_address("https://ice1.somafm.com/a", &s));
    CHECK(!foil_radio_find_address("https://a.example/x?token=1", &s) && !foil_radio_find_address("https://me:key@a.example/x", &s) && !foil_radio_find_address("two words", &s));
    memset(longer, 'a', sizeof longer - 1);
    CHECK(!foil_radio_find_address(longer, &s));
    static char very[700];
    memset(very, 'a', sizeof very - 1);
    CHECK(!foil_radio_find_address(very, &s));

    /* ---- the first kind is kept: it is there at once the next time, and stays when the list does not answer */
    play(kind, 1);
    foil_radio_find_pick(1);
    CHECK(wait_for_it() == FOIL_FIND_DONE);
    f.top_day = 0;
    char top[200];
    snprintf(top, sizeof top, "%s/radio_top", home);
    remove(top);
    play(kind, 1);
    foil_radio_find_pick(0);
    CHECK(foil_radio_find_state() == FOIL_FIND_ASKING && foil_radio_find_count() == 0);
    CHECK(wait_for_it() == FOIL_FIND_DONE && calls == 1 && foil_radio_find_count() == 5);
    /* The same day: it is not asked again. */
    play(silent, 1);
    foil_radio_find_pick(2);
    CHECK(wait_for_it() == FOIL_FIND_FAILED && foil_radio_find_count() == 0);
    play(silent, 1);
    foil_radio_find_pick(0);
    CHECK(foil_radio_find_state() == FOIL_FIND_DONE && foil_radio_find_count() == 5 && !strcmp(name_at(0), "Seoul Wave"));
    usleep(50000);
    CHECK(calls == 0);
    /* After the device started again: there at once, asked anew, and what was kept stays when nobody answers. */
    f.top_day = 0;
    play(silent, 1);
    foil_radio_find_pick(0);
    CHECK(foil_radio_find_state() == FOIL_FIND_DONE && foil_radio_find_count() == 5);
    for (int i = 0; i < 3000 && calls < TRIES; i++) usleep(1000);
    usleep(50000);
    CHECK(calls == TRIES && foil_radio_find_state() == FOIL_FIND_DONE && foil_radio_find_count() == 5);
    /* It answers with others: they take the place of those that were kept, also in the file. */
    play(typed, 1);
    foil_radio_find_pick(0);
    for (int i = 0; i < 3000 && foil_radio_find_count() != 1; i++) usleep(1000);
    CHECK(foil_radio_find_state() == FOIL_FIND_DONE && foil_radio_find_count() == 1 && !strcmp(name_at(0), "Named"));
    f.top_day = 0;
    play(silent, 1);
    foil_radio_find_pick(0);
    CHECK(foil_radio_find_count() == 1 && !strcmp(name_at(0), "Named"));
    for (int i = 0; i < 3000 && calls < TRIES; i++) usleep(1000);

    printf(bad ? "%d failed\n" : "radio_find_test: all good\n", bad);
    return bad != 0;
}
