/* core/hub_feed.c against tests/fake_feed.py: addresses that lead elsewhere, stories, pictures, and what is kept. */
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "art.h"
#include "feed.h"
#include "hub_internal.h"

hub_net_t net = {.lock = PTHREAD_MUTEX_INITIALIZER};
static char data[200];
const char *port_data_dir(void) { return data; }
foil_wifi_state_t foil_wifi_state(void) { return FOIL_WIFI_UP; }

int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int bad;
#define CHECK(what) do { if (!(what)) bad++, printf("%s:%d: %s\n", __FILE__, __LINE__, #what); } while (0)

/* The network's turn, then the interface's. */
static void work(int turns)
{
    for (int i = 0; i < turns; i++) step_feed();
    foil_feed_tick();
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    snprintf(data, sizeof data, "%s/feed-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(data)) return 1;
    char path[260], base[64], url[128];
    snprintf(path, sizeof path, "%s/config", data);
    mkdir(path, 0777);
    int out[2], port = 0;
    if (pipe(out)) return 1;
    const pid_t server = fork();
    if (!server) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        dup2(out[1], 1);
        execlp("python3", "python3", FOIL_TESTS "/fake_feed.py", (char *) NULL);
        _exit(1);
    }
    FILE *said = fdopen(out[0], "r");
    if (fscanf(said, "%d", &port) != 1) return 1;
    snprintf(base, sizeof base, "http://127.0.0.1:%d", port);

    foil_feed_open();
    CHECK(foil_feed_count() == 0 && foil_story_count() == 0);
    CHECK(!foil_feed_add("") && !foil_feed_add("no address") && !foil_feed_add("ftp://example.com/") && !foil_feed_add("javascript:x.y"));

    /* The site itself is enough: its page names a feed that has moved. */
    CHECK(foil_feed_add(base) && !foil_feed_add(base));
    CHECK(foil_feed(0)->state == FOIL_FEED_WAITING);
    work(1);
    snprintf(url, sizeof url, "%s/rss/", base);
    CHECK(foil_feed(0)->state == FOIL_FEED_READY && !strcmp(foil_feed(0)->url, url) && !strcmp(foil_feed(0)->name, "가짜 신문"));
    CHECK(foil_story_count() == FOIL_FEED_STORIES);
    foil_story_t s = {0};
    CHECK(foil_story(0, &s) && !strcmp(s.title, "글 1") && !strncmp(s.text, "요약 1\n\n본문 1", 18));
    CHECK(foil_story(9, &s) && !strcmp(s.title, "글 10") && !foil_story(10, &s));

    /* The small picture is asked for, and one that is not there is asked for once. */
    foil_story(0, &s);
    CHECK(s.art[0] && !foil_art_has(s.art));
    foil_story_art_want(0);
    foil_story_art_want(0);
    const int seen = foil_feed_seen();
    work(2);
    CHECK(foil_art_has(s.art) && foil_feed_seen() > seen);
    foil_story_art_want(1);
    work(1);
    foil_story_art_want(1);
    const int after = foil_feed_seen();
    work(1);
    CHECK(foil_feed_seen() == after);

    /* No feed, a circle, and a server that is away for a moment. */
    snprintf(url, sizeof url, "%s/plain", base);
    CHECK(foil_feed_add(url));
    snprintf(url, sizeof url, "%s/loop", base);
    CHECK(foil_feed_add(url));
    snprintf(url, sizeof url, "%s/flaky", base);
    CHECK(foil_feed_add(url));
    work(3);
    CHECK(foil_feed(1)->state == FOIL_FEED_NOT_ONE && foil_feed(2)->state == FOIL_FEED_AWAY && foil_feed(3)->state == FOIL_FEED_AWAY);
    foil_feed_refresh();
    work(4);
    CHECK(foil_feed(3)->state == FOIL_FEED_READY && foil_story_count() == 2 * FOIL_FEED_STORIES);
    CHECK(foil_story(0, &s) && foil_story(1, &s) && !strcmp(s.title, "글 1"));

    /* One that is removed takes its stories with it, and what is left is kept. */
    foil_feed_remove(0);
    CHECK(foil_feed_count() == 3 && foil_story_count() == FOIL_FEED_STORIES && foil_story(0, &s) && s.feed == 2);
    snprintf(path, sizeof path, "%s/config/feeds.txt", data);
    FILE *f = fopen(path, "r");
    char line[400] = "";
    int lines = 0;
    while (f && fgets(line, sizeof line, f)) lines++;
    if (f) fclose(f);
    CHECK(lines == 3 && strstr(line, "/flaky\t가짜 신문\n"));
    for (int i = 0; i < 12; i++) snprintf(url, sizeof url, "%s/x%d", base, i), foil_feed_add(url);
    CHECK(foil_feed_count() == FOIL_FEEDS);

    kill(server, SIGTERM);
    waitpid(server, NULL, 0);
    printf(bad ? "%d bad\n" : "all good\n", bad);
    return bad != 0;
}
