/* Recordings of programs: heard the same whether they are read ahead or not, and without the file while it is busy. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port.h"
#include "sounds.h"

static bool is_full;
void *foil_big_alloc(size_t size) { return is_full ? NULL : malloc(size); }
void foil_big_free(void *p) { free(p); }

static int failures, checks;
#define CHECK(good, what) do { checks++; if (!(good)) failures++, printf("line %d: %s\n", __LINE__, what); } while (0)

enum { BLOCK = 512, TICKS = 400, FRAMES = 1067 };
static int16_t want[TICKS][FRAMES * 2], got[TICKS][FRAMES * 2];

static void number(uint8_t *at, uint32_t v, int n) { for (int i = 0; i < n; i++) at[i] = (uint8_t) (v >> 8 * i); }

static FILE *wave(uint32_t size)
{
    uint8_t head[48] = "RIFF....WAVEfmt ";
    number(head + 4, size + 40, 4), number(head + 16, 20, 4), number(head + 20, 0x11, 2), number(head + 22, 1, 2);
    number(head + 24, 32000, 4), number(head + 32, BLOCK, 2), number(head + 34, 4, 2);
    memcpy(head + 40, "data", 4), number(head + 44, size, 4);
    FILE *f = tmpfile();
    fwrite(head, 1, sizeof head, f);
    for (uint32_t i = 0; i < size; i++) fputc(i % BLOCK == 2 ? 30 : i % BLOCK == 3 ? 0 : rand() & 255, f);
    return f;
}

static void play(FILE *f, uint32_t size, bool again, int ahead_every, int16_t out[TICKS][FRAMES * 2])
{
    foil_sounds_reset();
    CHECK(foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, size + 48, 80, again), "it is played");
    for (int i = 0; i < TICKS; i++) {
        if (ahead_every && i % ahead_every == 3) foil_sounds_ahead();
        foil_sounds_mix(out[i], FRAMES);
    }
}

int main(void)
{
    static const uint32_t SIZES[] = {9, BLOCK, 3000, 4096, 32768, 70001, 200000};
    for (size_t k = 0; k < sizeof SIZES / sizeof *SIZES; k++) for (int again = 0; again < 2; again++) {
        FILE *f = wave(SIZES[k]);
        is_full = true; /* nothing is held: each block from its own place */
        play(f, SIZES[k], again, 7, want);
        is_full = false;
        for (int every = 0; every < 40; every += 13) {
            play(f, SIZES[k], again, every, got);
            CHECK(!memcmp(want, got, sizeof want), "the same sound");
        }
        /* The memory comes in the middle of it. */
        is_full = true;
        foil_sounds_reset();
        foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, SIZES[k] + 48, 80, again);
        for (int i = 0; i < TICKS; i++) is_full = i < 20, foil_sounds_mix(got[i], FRAMES);
        CHECK(!memcmp(want, got, sizeof want), "the same sound, with memory from the middle on");
        fclose(f);
    }
    /* A second and a half without the file. */
    const uint32_t size = 200000;
    FILE *f = wave(size);
    play(f, size, true, 0, want);
    foil_sounds_reset();
    foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, size + 48, 80, true);
    for (int i = 0; i < 50; i++) foil_sounds_mix(got[i], FRAMES);
    foil_sounds_ahead();
    fseek(f, 0, SEEK_SET);
    for (int i = 50; i < 95; i++) foil_sounds_mix(got[i], FRAMES);
    CHECK(ftell(f) == 0, "the file is left alone");
    CHECK(!memcmp(want, got, sizeof *want * 95), "and the sound goes on");
    foil_sounds_reset();
    fclose(f);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
