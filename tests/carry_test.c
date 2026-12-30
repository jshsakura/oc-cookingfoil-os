/* A game goes to the card and back, and nothing is lost when it does not get there. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card.h"
#include "carry.h"
#include "engine.h"
#include "port.h"

static const char *card = "carry.tmp/card";
static uint64_t inside = 1u << 30, outside = 1u << 30;
static int checks, failed;
static void check(bool good, const char *what)
{
    checks++;
    if (!good) failed++, printf("FAIL %s\n", what);
}
const char *port_data_dir(void) { return "carry.tmp/own"; }
const char *port_card_dir(void) { return card; }
void port_storage_usage(uint64_t *all, uint64_t *left) { *all = 1u << 30, *left = inside; }
void port_card_usage(uint64_t *all, uint64_t *left) { *all = 1u << 30, *left = outside; }

static bool there(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}
static foil_carry_end_t finish(void)
{
    foil_carry_end_t end;
    while ((end = foil_carry_end()) == FOIL_CARRY_NONE) usleep(1000);
    return end;
}
static bool same(const char *path, const uint8_t *data, size_t size)
{
    uint8_t *is = malloc(size + 1);
    FILE *f = fopen(path, "rb");
    const bool good = f && fread(is, 1, size + 1, f) == size && !memcmp(is, data, size);
    if (f) fclose(f);
    free(is);
    return good;
}

int main(void)
{
    enum { SIZE = 700001 };
    static uint8_t data[SIZE];
    if (system("rm -rf carry.tmp && mkdir -p carry.tmp/own/games carry.tmp/own/config carry.tmp/own/saves carry.tmp/card/games")) return 1;
    for (int i = 0; i < SIZE; i++) data[i] = (uint8_t) (i * 31 >> 3);
    foil_write_file("carry.tmp/own/games/a.foil", data, SIZE);
    foil_write_file("carry.tmp/own/games/a.foil.name", "Ay", 2);
    foil_write_file("carry.tmp/own/saves/a.foil.disk", "save", 4);
    foil_game_t g = {.file = "a.foil"};

    check(foil_carry_percent() == -1 && !foil_carry_is("a.foil"), "nothing is moved at first");
    check(!foil_carry_start(&g), "it sets out");
    check(foil_carry_start(&g) != NULL, "one at a time");
    check(finish() == FOIL_CARRY_DONE, "it arrives");
    check(foil_carry_end() == FOIL_CARRY_NONE && foil_carry_percent() == -1, "that is said once");
    check(same("carry.tmp/card/games/a.foil", data, SIZE) && same("carry.tmp/card/games/a.foil.name", (const uint8_t *) "Ay", 2), "whole, with its name");
    check(!there("carry.tmp/own/games/a.foil") && !there("carry.tmp/own/games/a.foil.name") && !there("carry.tmp/card/games/a.foil.part"), "and nothing is left behind");
    check(there("carry.tmp/own/saves/a.foil.disk") && !foil_card_missed(), "the save stays inside");
    card = NULL;
    check(foil_card_missed(), "with the card out it is known that games may be missing");
    g.card = true;
    check(foil_carry_start(&g) != NULL, "from a card that is out nothing sets out");
    card = "carry.tmp/card";

    inside = SIZE;
    check(foil_carry_start(&g) != NULL && there("carry.tmp/card/games/a.foil"), "without room it stays");
    inside = 1u << 30;
    foil_write_file("carry.tmp/own/games/a.foil", "old", 3);
    check(!foil_carry_start(&g) && finish() == FOIL_CARRY_DONE, "it comes back");
    check(same("carry.tmp/own/games/a.foil", data, SIZE) && !there("carry.tmp/card/games/a.foil"), "over one that lay there");

    g.card = false;
    if (system("rm -rf carry.tmp/card/games")) return 1;
    check(!foil_carry_start(&g) && finish() == FOIL_CARRY_FAILED, "a card that takes nothing fails it");
    check(same("carry.tmp/own/games/a.foil", data, SIZE) && there("carry.tmp/own/games/a.foil.name"), "and the game is where it was");
    if (system("mkdir carry.tmp/card/games && ln -s /dev/full carry.tmp/card/games/a.foil.part")) return 1;
    check(!foil_carry_start(&g) && finish() == FOIL_CARRY_FAILED, "a card that is full fails it");
    check(same("carry.tmp/own/games/a.foil", data, SIZE) && !there("carry.tmp/card/games/a.foil"), "and the game is where it was");
    if (system("rm -rf carry.tmp")) return 1;
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
