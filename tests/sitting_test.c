/* What becomes of a saved spot: sat down to, written over, left with and without saving, and cut off in between. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "sitting.h"

static int checks, failed;
#define CHECK(what, yes) (checks++, (yes) ? (void) 0 : (void) (failed++, printf("FAILED %s\n", what)))

static char save[200], live[220], was[220];

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (f) fputs(text, f), fclose(f);
}
static bool holds(const char *path, const char *text) /* NULL: is not there */
{
    char got[20] = "";
    FILE *f = fopen(path, "rb");
    if (!f) return !text;
    got[fread(got, 1, sizeof got - 1, f)] = 0;
    fclose(f);
    return text && !strcmp(got, text);
}
static bool both(const char *a, const char *b) { return holds(live, a) && holds(was, b); }
static void clear(void) { remove(live), remove(was); }
static void store(const char *text)
{
    foil_sitting_store();
    if (text) put(live, text);
    foil_sitting_stored();
}

int main(void)
{
    char home[] = "/tmp/sitting-XXXXXX";
    if (!mkdtemp(home)) return 1;
    snprintf(save, sizeof save, "%s/a.gb", home);
    snprintf(live, sizeof live, "%s.spot", save);
    snprintf(was, sizeof was, "%s.spot.was", save);

    put(live, "old");
    foil_sitting_begin(save);
    CHECK("opening copies nothing", both("old", NULL));
    foil_sitting_end(false);
    CHECK("left untouched, it stays", both("old", NULL));

    foil_sitting_begin(save), store("one");
    CHECK("the first new one sets the old aside", both("one", "old"));
    store("two");
    CHECK("the next one leaves it there", both("two", "old"));
    foil_sitting_end(false);
    CHECK("left without saving, the old is back", both("old", NULL));

    foil_sitting_begin(save), store("new"), foil_sitting_end(true);
    CHECK("left with saving, the new one stays", both("new", NULL));

    foil_sitting_begin(save), store(NULL);
    CHECK("one that could not be written costs nothing", both("new", NULL));
    store("later");
    CHECK("and the next still sets it aside", both("later", "new"));

    foil_sitting_begin(save);
    CHECK("a cut in power after a store keeps the newest", both("later", NULL));
    foil_sitting_store();
    CHECK("while it is written only the old is there", both(NULL, "later"));
    foil_sitting_begin(save);
    CHECK("a cut in power just then brings it back", both("later", NULL));

    clear();
    foil_sitting_begin(save), store("first"), foil_sitting_end(false);
    CHECK("the first ever, left without saving, goes", both(NULL, NULL));
    foil_sitting_begin(save), store("first"), foil_sitting_end(true);
    CHECK("and with saving stays", both("first", NULL));

    clear(), rmdir(home);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
