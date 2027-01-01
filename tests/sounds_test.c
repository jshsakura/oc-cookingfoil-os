/* Recordings of programs: heard the same whether they are read ahead or not, and without the file while it is busy. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "port.h"
#include "sounds.h"

static bool is_full;
void *foil_big_alloc(size_t size) { return is_full ? NULL : malloc(size); }
void foil_big_free(void *p) { free(p); }
static size_t left = 1u << 30;
size_t foil_big_left(void) { return left; }

static int failures, checks;
#define CHECK(good, what) do { checks++; if (!(good)) failures++, printf("line %d: %s\n", __LINE__, what); } while (0)

enum { BLOCK = 512, TICKS = 400, FRAMES = 1067 };
static int16_t want[TICKS][FRAMES * 2], got[TICKS][FRAMES * 2];

static void number(uint8_t *at, uint32_t v, int n) { for (int i = 0; i < n; i++) at[i] = (uint8_t) (v >> 8 * i); }

static char path[] = "/tmp/foil-sounds-XXXXXX";
static foil_source_t *wave(uint32_t size)
{
    uint8_t head[48] = "RIFF....WAVEfmt ";
    number(head + 4, size + 40, 4), number(head + 16, 20, 4), number(head + 20, 0x11, 2), number(head + 22, 1, 2);
    number(head + 24, 32000, 4), number(head + 32, BLOCK, 2), number(head + 34, 4, 2);
    memcpy(head + 40, "data", 4), number(head + 44, size, 4);
    static foil_source_t source;
    FILE *f = fopen(path, "wb");
    fwrite(head, 1, sizeof head, f);
    for (uint32_t i = 0; i < size; i++) fputc(i % BLOCK == 2 ? 30 : i % BLOCK == 3 ? 0 : rand() & 255, f);
    fclose(f);
    CHECK(foil_source_open(&source, path), "it opens");
    return &source;
}

static void play(foil_source_t *f, uint32_t size, bool again, int ahead_every, int16_t out[TICKS][FRAMES * 2])
{
    foil_sounds_reset();
    CHECK(foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, size + 48, 80, again), "it is played");
    for (int i = 0; i < TICKS; i++) {
        if (ahead_every && i % ahead_every == 3) foil_sounds_ahead();
        foil_sounds_feed();
        foil_sounds_mix(out[i], FRAMES);
    }
}

/* The speaker's thread takes it while the game's is held up by a picture now and then. */
static void *listen(void *out)
{
    for (int i = 0; i < TICKS; i++) foil_sounds_mix(((int16_t (*)[FRAMES * 2]) out)[i], FRAMES), usleep(1000);
    return NULL;
}

int main(void)
{
    close(mkstemp(path));
    static const uint32_t SIZES[] = {9, BLOCK, 3000, 4096, 32768, 70001, 200000};
    for (size_t k = 0; k < sizeof SIZES / sizeof *SIZES; k++) for (int again = 0; again < 2; again++) {
        foil_source_t *f = wave(SIZES[k]);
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
        for (int i = 0; i < TICKS; i++) is_full = i < 20, foil_sounds_feed(), foil_sounds_mix(got[i], FRAMES);
        CHECK(!memcmp(want, got, sizeof want), "the same sound, with memory from the middle on");
        foil_source_close(f);
    }
    {
        enum { size = 200000 };
        foil_source_t *f = wave(size);
        play(f, size, true, 0, want);
        foil_sounds_reset();
        foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, size + 48, 80, true);
        for (int i = 0; i < 8; i++) foil_sounds_feed();
        pthread_t ear;
        pthread_create(&ear, NULL, listen, got);
        for (int i = 0; i < 1200; i++) foil_sounds_feed(), foil_sounds_playing(FOIL_SOUND_MUSIC), usleep(i % 40 ? 200 : 15000);
        pthread_join(ear, NULL);
        CHECK(!memcmp(want, got, sizeof want), "the same sound from another thread, with a picture that takes long now and then");
        foil_sounds_reset();
        foil_source_close(f);
    }
    /* A second and a half without the file. */
    enum { size = 200000 };
    foil_source_t *f = wave(size);
    play(f, size, true, 0, want);
    foil_sounds_reset();
    foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, size + 48, 80, true);
    for (int i = 0; i < 50; i++) foil_sounds_feed(), foil_sounds_mix(got[i], FRAMES);
    foil_sounds_ahead();
    fseek(f->file, 0, SEEK_SET);
    for (int i = 50; i < 95; i++) foil_sounds_mix(got[i], FRAMES);
    CHECK(ftell(f->file) == 0, "the file is left alone");
    CHECK(!memcmp(want, got, sizeof *want * 95), "and the sound goes on");
    /* All of it is brought in: it can be played anew, and nobody touches the file. */
    left = size;
    foil_source_load(f, NULL, 0);
    CHECK(!f->memory, "not without memory to spare");
    left = 1u << 30;
    foil_source_load(f, NULL, 0);
    play(f, size, true, 7, got);
    CHECK(!memcmp(want, got, sizeof want), "the same sound while it is brought in");
    for (int i = 0; i < 1000 && !atomic_load(&f->is_in); i++) usleep(2000);
    CHECK(atomic_load(&f->is_in), "it is brought in");
    fseek(f->file, 0, SEEK_SET);
    play(f, size, true, 7, got);
    CHECK(!memcmp(want, got, sizeof want) && ftell(f->file) == 0, "the same sound out of memory");
    foil_sounds_play(FOIL_SOUND_MUSIC, f, 0, size + 48, 80, true), foil_sounds_reset();
    CHECK(foil_source_drop(f) && !foil_source_drop(f), "it gives way");
    play(f, size, true, 0, got);
    CHECK(!memcmp(want, got, sizeof want), "and the file is read again");
    foil_source_load(f, NULL, 0); /* and closed in the middle of it */
    foil_sounds_reset();
    foil_source_close(f);
    /* Too large for that: only the parts that were named, in any order and one of them twice. */
    f = wave(size);
    static uint8_t is[size + 48], out[size + 48];
    CHECK(foil_source_read(f, 0, is, size + 48), "it is read");
    const foil_part_t parts[] = {{.at = 150000, .size = 20000}, {.at = 40, .size = 9000}, {.at = 150000, .size = 20000}, {.at = 9040, .size = 1}};
    left = 3 * 1024 * 1024 + 29000;
    foil_source_load(f, parts, 4);
    CHECK(!f->memory && !f->parts, "nor without the room for these");
    left++;
    foil_source_load(f, parts, 4);
    CHECK(f->memory && f->count == 3, "each of them once");
    for (int i = 0; i < 1000 && !atomic_load(&f->is_in); i++) usleep(2000);
    CHECK(atomic_load(&f->is_in), "they are brought in");
    static const struct { uint32_t at, size; bool held; } READS[] = {
        {40, 9000, true}, {41, 8999, true}, {9039, 1, true}, {9040, 1, true}, {150000, 20000, true}, {169999, 1, true}, {160000, 300, true},
        {39, 2, false}, {0, 40, false}, {9039, 3, false}, {9041, 5, false}, {149999, 2, false}, {169999, 2, false}, {170000, 1, false}, {0, size + 48, false}};
    for (size_t i = 0; i < sizeof READS / sizeof *READS; i++) {
        fseek(f->file, 7, SEEK_SET);
        CHECK(foil_source_read(f, READS[i].at, out, READS[i].size) && !memcmp(out, is + READS[i].at, READS[i].size), "the same bytes");
        CHECK((ftell(f->file) == 7) == READS[i].held, "out of the memory only what is there");
    }
    CHECK(!foil_source_read(f, size + 47, out, 2), "not past the end");
    CHECK(foil_source_drop(f) && !f->parts && foil_source_read(f, 150000, out, 20000) && !memcmp(out, is + 150000, 20000), "and they give way too");
    const foil_part_t past = {.at = size, .size = 49};
    foil_source_load(f, &past, 1);
    CHECK(!f->memory, "a part past the end is none");
    foil_source_close(f);
    remove(path);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
