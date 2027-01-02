/* Making room must take what it says and nothing else: this plays it out on real files. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "art.h"
#include "clean.h"
#include "engine.h"

static char home[] = "/tmp/foil-clean-XXXXXX";
static int failed;
const char *port_data_dir(void) { return home; }
void *foil_big_alloc(size_t size) { return calloc(1, size); }
void foil_big_free(void *p) { free(p); }

#define CHECK(what, ok) do { const bool good = (ok); printf("%-64s %s\n", what, good ? "ok" : "FAILED"); failed += !good; } while (0)

static void put(const char *name, int bytes, bool old)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", home, name);
    FILE *f = fopen(path, "wb");
    for (int i = 0; i < bytes; i++) fputc('x', f);
    fclose(f);
    if (old) utime(path, &(struct utimbuf) {time(NULL) - 7200, time(NULL) - 7200});
}
static bool is(const char *name)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", home, name);
    return access(path, F_OK) == 0;
}
static int left(const char *folder)
{
    char path[300];
    int n = 0;
    snprintf(path, sizeof path, "%s/%s", home, folder);
    DIR *d = opendir(path);
    for (struct dirent *e; (e = readdir(d));) n += e->d_name[0] != '.';
    closedir(d);
    return n;
}

int main(void)
{
    static const char *const FOLDERS[] = {"games", "saves", "config", "art", "info", "notes", "voice"};
    char path[300];
    if (!mkdtemp(home)) return 1;
    for (int i = 0; i < 7; i++) snprintf(path, sizeof path, "%s/%s", home, FOLDERS[i]), mkdir(path, 0777);

    put("games/a.gb", 10, true), put("games/a.gb.name", 1, true);
    put("games/b.gb.part", 100, true), put("games/gone.gb.name", 5, true);
    put("saves/a.gb.sav", 20, true), put("saves/a.gb.spot", 30, true), put("saves/a.gb.spot.was", 40, true);
    put("games/c.gb", 10, true), put("saves/c.gb.spot.was", 41, true); /* cut off while a new one was written */
    put("saves/gone.gb.sav", 50, true), put("saves/gone.nes.spot", 60, true), put("saves/readme", 7, true);
    put("saves/a.gb.sav.new", 3, true);
    put("saves/only.gb.sav.new", 9, true); /* the target went missing: this is the only copy */
    put("config/foil.conf", 11, true), put("config/net.conf", 12, true), put("config/shop-gb-0.bin", 200, true);
    put("config/alarms.txt", 13, true), put("config/net.conf.new", 14, false);
    put("notes/n.txt", 15, true), put("voice/v.wav", 300, true), put("info/a.gb.json", 16, true);

    CHECK("temporary files are counted", foil_clean(FOIL_CLEAN_TEMP, false, false, false) == 100 + 5 + 40 + 3 + 200);
    CHECK("counting takes nothing", is("games/b.gb.part") && is("saves/a.gb.spot.was"));
    CHECK("what a game and a download use is left out", foil_clean(FOIL_CLEAN_TEMP, true, true, true) == 3 + 200);
    CHECK("both are still there", is("games/b.gb.part") && is("saves/a.gb.spot.was") && is("games/gone.gb.name"));
    CHECK("then they go", foil_clean(FOIL_CLEAN_TEMP, true, false, false) == 100 + 5 + 40);
    CHECK("the only copy of a save stays", is("saves/only.gb.sav.new") && is("saves/c.gb.spot.was"));
    CHECK("a file just being written stays", is("config/net.conf.new"));
    CHECK("the game, its name and its saves stay", is("games/a.gb") && is("games/a.gb.name") && is("saves/a.gb.sav") && is("saves/a.gb.spot"));

    put("config/card.used", 2, true);
    CHECK("with a card missing no save counts as left over", foil_clean(FOIL_CLEAN_LOST, true, false, false) == 0 && is("saves/gone.gb.sav"));
    snprintf(path, sizeof path, "%s/config/card.used", home), remove(path);
    CHECK("saves without a game are counted", foil_clean(FOIL_CLEAN_LOST, false, false, false) == 50 + 60 + 9);
    CHECK("and go", foil_clean(FOIL_CLEAN_LOST, true, false, false) == 119 && !is("saves/gone.gb.sav"));
    CHECK("the other saves and unknown files stay", is("saves/a.gb.sav") && is("saves/readme"));

    for (int i = 0; i < 100; i++) snprintf(path, sizeof path, "voice/%03d.wav", i), put(path, 2, true);
    CHECK("more than one batch goes", foil_clean(FOIL_CLEAN_VOICE, true, false, false) == 500 && left("voice") == 0);
    for (int i = 0; i < 30; i++) snprintf(path, sizeof path, "art/p%02d.565", i), put(path, 10, true);
    char longest[256];
    memset(longest, 'L', sizeof longest), strcpy(longest + 230, ".gb");
    char own[2][300], file[240];
    foil_art_file_name("a.gb", file, sizeof file), snprintf(own[0], sizeof own[0], "art/%s", file);
    foil_art_file_name(longest, file, sizeof file), snprintf(own[1], sizeof own[1], "art/%s", file);
    CHECK("a very long name is kept under a number", file[0] == '~');
    snprintf(path, sizeof path, "games/%s", longest), put(path, 1, true);
    put(own[0], 21, true), put(own[1], 22, true);
    put("art/empty.565", 0, true), put("art/incoming.tmp", 7, true);
    CHECK("posters of other games and all game info go", foil_clean(FOIL_CLEAN_ART, true, false, false) == 300 + 7 + 16 && left("art") == 2 && left("info") == 0);
    CHECK("the posters of the games here stay", is(own[0]) && is(own[1]));
    CHECK("no save goes under a game that is open", foil_clean(FOIL_CLEAN_SAVES, true, true, false) == 0 && is("saves/a.gb.sav"));
    CHECK("every save goes", foil_clean(FOIL_CLEAN_SAVES, true, false, false) == 57 + 41 && left("saves") == 0);
    CHECK("settings, alarms, notes and games stay", is("config/foil.conf") && is("config/net.conf") && is("config/alarms.txt") && is("notes/n.txt") && is("games/a.gb"));

    put("saves/a.gb.sav", 20, false), put("saves/a.gb.sav.new", 9, false);
    put("saves/b.gb.sav.new", 30, false), put("saves/c.gb.sav.new", 0, false), put("settings.new", 5, false), put("games/b.gb.part", 4, false);
    CHECK("a newer file that was cut from its name gets it", foil_clean_mend() == 2 && is("saves/b.gb.sav") && is("settings") && !is("saves/b.gb.sav.new"));
    CHECK("an empty one gives no save, and one beside its older one goes", !is("saves/c.gb.sav") && !is("saves/c.gb.sav.new") && is("saves/a.gb.sav") && !is("saves/a.gb.sav.new"));
    CHECK("what else is there stays, and nothing is left to do", is("games/b.gb.part") && is("games/a.gb") && foil_clean_mend() == 0);

    snprintf(path, sizeof path, "rm -r '%s'", home);
    if (system(path)) puts("the test's folder stayed");
    printf("%d failed\n", failed);
    return failed != 0;
}
