/* Atari Lynx cartridges, through Handy (see third_party/handy). */
#include <string.h>

#include "keep.h"
#include "rom.h"

#include "foil_lynx.h"

#define ROM_MOST (2u << 20)
#define ROM_LEAST 64
/* What the machine and the largest cart come to; the core itself does not look whether it got it. */
#define CORE_ROOM (3u << 20)
#define FRAME_US 16667
#define CYCLES (LYNX_HZ / 1000000 * FRAME_US)

/* A spot is kept in words. */
#define STATE_SIZE() ((lynx_state(0, NULL) + 3) & ~(size_t) 3)

static char save_path[260];
static foil_battery_t battery;
/* One order to draw can keep the machine busy for many frames, and their sound is there at once. */
#define AHEAD_MOST (12 * CYCLES)
static int16_t sound[LYNX_SOUND * 2];
static int have;      /* frames of it that wait */
static int32_t ahead; /* cycles run more than were due */
static uint32_t rest; /* of a frame of sound, in millionths */
static bool opened, drew;

void *lynx_alloc(size_t size) { return foil_big_alloc(size); }
void lynx_free(void *data) { foil_big_free(data); }
uint32_t lynx_crc32(const void *data, size_t size) { return foil_crc32(data, size); }

static void close_game(void)
{
    if (opened) lynx_close();
    opened = false;
}

static bool open_game(const char *path, const char *save)
{
    snprintf(save_path, sizeof save_path, "%s", save);
    ahead = 0;
    have = 0;
    rest = 0;
    drew = false;
    size_t size = 0;
    uint8_t *data = foil_rom_whole(path, ROM_MOST, &size);
    if (!data || size < ROM_LEAST) {
        foil_big_free(data);
        foil_engine_fail("The game file could not be read");
        return false;
    }
    void *asked = foil_big_alloc(CORE_ROOM);
    foil_big_free(asked);
    if (!asked) {
        foil_big_free(data);
        foil_engine_fail("Out of memory");
        return false;
    }
    opened = true;
    const bool good = lynx_open(data, size);
    foil_big_free(data);
    if (!good) {
        close_game();
        foil_engine_fail("The game file could not be read");
        return false;
    }
    size_t room = 0;
    void *kept = lynx_memory(&room);
    foil_battery_load(&battery, save_path, kept, room);
    return true;
}

/* The machine draws as often as the game wants, 50 to 78 times a second. Its time is what is kept to:
 * each call runs a sixtieth of a second of it, whether a picture was finished in it or not. */
static int run_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    static const struct { uint32_t pad; uint32_t own; } MAP[] = {
        {FOIL_PAD_UP, LYNX_UP}, {FOIL_PAD_DOWN, LYNX_DOWN}, {FOIL_PAD_LEFT, LYNX_LEFT}, {FOIL_PAD_RIGHT, LYNX_RIGHT},
        {FOIL_PAD_A, LYNX_A}, {FOIL_PAD_B, LYNX_B}, {FOIL_PAD_START, LYNX_PAUSE}, {FOIL_PAD_L, LYNX_OPT1}, {FOIL_PAD_R, LYNX_OPT2}};
    if (!opened) return -1;
    uint32_t buttons = 0;
    for (size_t i = 0; i < sizeof MAP / sizeof *MAP; i++) buttons |= in->pad & MAP[i].pad ? MAP[i].own : 0;
    int made = 0;
    if (ahead < CYCLES) ahead += (int32_t) lynx_run((uint32_t) (CYCLES - ahead), buttons, sound, have, &made);
    have += made;
    ahead -= CYCLES;
    if (ahead > AHEAD_MOST) ahead = AHEAD_MOST;
    rest += (uint32_t) (FOIL_RATE * (uint64_t) FRAME_US % 1000000);
    int due = (int) (FOIL_RATE * (uint64_t) FRAME_US / 1000000 + rest / 1000000);
    rest %= 1000000;
    if (due > have) due = have;
    have -= due;
    memcpy(audio, sound, (size_t) due * 4);
    memmove(sound, sound + due * 2, (size_t) have * 4);
    drew = fb && lynx_picture(fb);
    return due;
}

static bool is_new(void) { return drew; }

static bool store_game(bool spot)
{
    if (!opened) return false;
    size_t room = 0;
    void *kept = lynx_memory(&room);
    bool ok = foil_battery_store(&battery, kept, room, room);
    if (spot) {
        const size_t size = STATE_SIZE();
        uint8_t *state = foil_big_alloc(size + 4);
        if (!state) return false;
        lynx_state(1, state);
        memcpy(state + size, &ahead, 4);
        ok = foil_spot_store(save_path, "lynx", state, size + 4) && ok;
        foil_big_free(state);
    }
    return ok;
}

static bool resume_game(void)
{
    size_t size = 0;
    uint8_t *state = opened ? foil_spot_fetch(save_path, "lynx", &size) : NULL;
    if (!state) return false;
    const bool ok = size == STATE_SIZE() + 4;
    if (ok) {
        lynx_state(2, state);
        memcpy(&ahead, state + size - 4, 4);
        have = 0;
        if (ahead < 0 || ahead > AHEAD_MOST) ahead = 0;
    }
    foil_big_free(state);
    return ok;
}

const foil_engine_t foil_engine_lynx = {
    .id = "lynx",
    .label = "Atari Lynx",
    .extensions = "lnx lyx",
    .width = LYNX_W,
    .height = LYNX_H,
    .frame_us = FRAME_US,
    .keys = FOIL_PAD_START | FOIL_PAD_L | FOIL_PAD_R,
    .open = open_game,
    .frame = run_frame,
    .changed = is_new,
    .store = store_game,
    .resume = resume_game,
    .close = close_game,
};
