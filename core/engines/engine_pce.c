/* PC Engine and TurboGrafx-16 cards, through PCE-GO (see third_party/pce-go). */
#include <string.h>

#include "keep.h"
#include "rom.h"

#include "pce.h"
#include "psg.h"

#define ROM_MOST (4u << 20)
#define PAGE 0x2000
#define LINES 263
#define FRAME_US 16716 /* 263 lines of 1365 clocks at 21.48 MHz */
#define SOUND_LINES 26 /* sound is made ten times in a frame */
#define OUT_W 256
#define OUT_H 224

static char save_path[260];
static uint8_t *screen;
static uint16_t colours[256];
static int16_t *sound;
static int made, due; /* frames of sound: so far in this picture, and to its end */
static uint32_t rest; /* of a frame of sound, in millionths */
static int seen_w, seen_h;
static bool opened, wanted, drew;

void *osd_alloc(size_t size) { return foil_big_alloc(size); }
void osd_free(void *data) { foil_big_free(data); }

uint8_t *osd_gfx_framebuffer(int width, int height)
{
    seen_w = width;
    seen_h = height;
    return wanted ? screen + 16 : NULL;
}

void osd_line(int scanline)
{
    if (scanline % SOUND_LINES != SOUND_LINES - 1 && scanline != LINES - 1) return;
    const int to = due * (scanline + 1) / LINES;
    if (to > made) psg_update(sound + made * 2, (size_t) (to - made), 0xff);
    made = to;
}

static void pce_close(void)
{
    ShutdownPCE();
    foil_big_free(screen);
    screen = NULL;
    memset(&PCE, 0, sizeof PCE);
    opened = false;
}

static bool fail(const char *why)
{
    pce_close();
    foil_engine_fail("%s", why);
    return false;
}

static bool pce_open(const char *path, const char *save)
{
    snprintf(save_path, sizeof save_path, "%s", save);
    memset(&PCE, 0, sizeof PCE);
    rest = 0;
    seen_w = seen_h = 0;
    drew = false;
    foil_rom_t *rom = foil_rom_open(path);
    const size_t size = rom ? foil_rom_size(rom) : 0;
    if (size < PAGE || size > ROM_MOST) {
        foil_rom_close(rom);
        return fail("The game file could not be read");
    }
    const size_t room = LoadCardRoom(size);
    uint8_t *data = foil_big_alloc(room);
    const bool whole = data && foil_rom_read(rom, 0, data, size) == size;
    foil_rom_close(rom);
    screen = foil_big_alloc(XBUF_SIZE);
    if (!data || !screen || InitPCE(FOIL_RATE, true)) {
        foil_big_free(data);
        return fail("Out of memory");
    }
    if (whole) {
        memset(data + size, 0xff, room - size);
        for (int i = 0; i < 256; i++) colours[i] = (uint16_t) PalettePCE(i);
    }
    if (!whole || LoadCard(data, size)) {
        if (PCE.ROM != data) foil_big_free(data);
        return fail("The game file could not be read");
    }
    ResetPCE(true);
    opened = true;
    return true;
}

static uint16_t between(uint16_t a, uint16_t b) { return (uint16_t) ((a & b) + (((a ^ b) & 0xf7de) >> 1)); }

/* The picture's middle. A broader one is made narrower: each dot is what lies half a dot to either side. */
static void show(uint16_t *fb)
{
    const int w = seen_w, h = seen_h;
    const int step = (w << 16) / OUT_W, left = w < OUT_W ? (OUT_W - w) / 2 : 0;
    for (int y = 0; y < OUT_H; y++, fb += OUT_W) {
        const int from = y + (h - OUT_H) / 2;
        memset(fb, 0, OUT_W * 2);
        if (from < 0 || from >= h) continue;
        const uint8_t *line = screen + 16 + from * XBUF_WIDTH;
        if (w <= OUT_W) {
            for (int x = 0; x < w; x++) fb[left + x] = colours[line[x]];
            continue;
        }
        for (int x = 0, at = step / 4; x < OUT_W; x++, at += step) fb[x] = between(colours[line[at >> 16]], colours[line[(at + step / 2) >> 16]]);
    }
}

static int pce_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    static const struct { uint32_t pad; uint8_t own; } MAP[] = {
        {FOIL_PAD_UP, JOY_UP}, {FOIL_PAD_DOWN, JOY_DOWN}, {FOIL_PAD_LEFT, JOY_LEFT}, {FOIL_PAD_RIGHT, JOY_RIGHT},
        {FOIL_PAD_A, JOY_A}, {FOIL_PAD_B, JOY_B}, {FOIL_PAD_START, JOY_RUN}, {FOIL_PAD_SELECT, JOY_SELECT}};
    if (!opened) return -1;
    PCE.Joypad.regs[0] = 0;
    for (size_t i = 0; i < sizeof MAP / sizeof *MAP; i++) PCE.Joypad.regs[0] |= in->pad & MAP[i].pad ? MAP[i].own : 0;
    rest += (uint32_t) (FOIL_RATE * (uint64_t) FRAME_US % 1000000);
    due = (int) (FOIL_RATE * (uint64_t) FRAME_US / 1000000) + (int) (rest / 1000000);
    rest %= 1000000;
    made = 0;
    sound = audio;
    wanted = fb != NULL;
    pce_run();
    drew = fb && seen_w > 0;
    if (drew) show(fb);
    return made;
}

static bool pce_changed(void) { return drew; }

static bool pce_store(bool spot)
{
    if (!opened) return false;
    if (!spot) return true; /* no card keeps anything of its own */
    const size_t size = StateSizePCE();
    uint8_t *state = foil_big_alloc(size + 4);
    if (!state) return false;
    SaveStatePCE(state);
    memcpy(state + size, &rest, 4);
    const bool ok = foil_spot_store(save_path, "pce", state, size + 4);
    foil_big_free(state);
    return ok;
}

static bool pce_resume(void)
{
    size_t size = 0;
    uint8_t *state = opened ? foil_spot_fetch(save_path, "pce", &size) : NULL;
    if (!state) return false;
    const bool ok = size > 4 && LoadStatePCE(state, size - 4);
    if (ok) {
        memcpy(&rest, state + size - 4, 4);
        rest %= 1000000;
    }
    foil_big_free(state);
    return ok;
}

const foil_engine_t foil_engine_pce = {
    .id = "pce",
    .label = "PC Engine",
    .extensions = "pce",
    .width = OUT_W,
    .height = OUT_H,
    .frame_us = FRAME_US,
    .keys = FOIL_PAD_START | FOIL_PAD_SELECT,
    .open = pce_open,
    .frame = pce_frame,
    .changed = pce_changed,
    .store = pce_store,
    .resume = pce_resume,
    .close = pce_close,
};
