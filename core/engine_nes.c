/* NES and Famicom, through nofrendo (GPL-2.0, see third_party/nofrendo). */
#include "engine.h"
#include "rom.h"

#include <stdio.h>
#include <string.h>

#include "nofrendo.h"
#include "nes/state.h"

#define ROM_MAX (2u << 20)
#define VIDEO_BYTES (NES_SCREEN_PITCH * NES_SCREEN_HEIGHT)

static char sram_path[280], spot_path[280];
static uint8_t *image, *video;
static uint16_t *colors;
static nes_t *nes;
/* What the battery save held when last written, so an unchanged one is not written again. */
static uint32_t sram_crc;

/* The core trusts the header's sizes and would read past the end of a cut file. */
static bool whole_cartridge(const uint8_t *data, size_t size)
{
    if (size < 16 || memcmp(data, "NES\x1a", 4) != 0 || data[4] == 0) return false;
    const size_t trainer = (data[6] & 4) ? 512 : 0;
    return size >= 16 + trainer + data[4] * 0x4000u + data[5] * 0x2000u;
}

static size_t sram_size(void)
{
    return nes->cart->battery ? (size_t) nes->cart->prg_ram_banks * ROM_PRG_BANK_SIZE : 0;
}

static void load_sram(void)
{
    if (sram_size()) rom_loadsram(sram_path);
    sram_crc = CRC32(0, nes->cart->prg_ram, sram_size());
}

static void nes_close(void)
{
    if (nes) nes_shutdown();
    nes = NULL;
    foil_big_free(image);
    foil_big_free(video);
    free(colors);
    image = video = NULL;
    colors = NULL;
}

/* A freshly powered machine with this cartridge in it, or false. */
static bool insert(const char *path, size_t size)
{
    rom_t *cart = rom_loadmem(image, size);
    if (!cart) return false;
    if (cart->system == SYS_UNKNOWN && (strstr(path, "(E)") || strstr(path, "(Europe)"))) cart->system = SYS_NES_PAL;
    if (nes_insertcart(cart) != 0) return false;
    /* The core needs two frames behind it before a stored spot loads properly. Reset
       also forgets the picture buffer, so it is handed over after. */
    nes_emulate(false);
    nes_emulate(false);
    nes_setvidbuf(video);
    return true;
}

static bool nes_open(const char *path, const char *save)
{
    size_t size = 0;
    image = foil_rom_whole(path, ROM_MAX, &size);
    if (!image || !whole_cartridge(image, size)) {
        nes_close();
        foil_engine_fail("The game file could not be read");
        return false;
    }
    video = foil_big_alloc(VIDEO_BYTES);
    colors = nofrendo_buildpalette(NES_PALETTE_PVM, 16);
    nes = video && colors ? nes_init(SYS_DETECT, FOIL_RATE, true, NULL) : NULL;
    if (!nes) {
        nes_close();
        foil_engine_fail("Out of memory");
        return false;
    }
    if (!insert(path, size)) {
        nes_close();
        foil_engine_fail("This file cannot run");
        return false;
    }
    snprintf(sram_path, sizeof sram_path, "%s.sav", save);
    snprintf(spot_path, sizeof spot_path, "%s.spot", save);
    load_sram();
    return true;
}

static int pad_bits(uint32_t pad)
{
    int out = 0;
    if (pad & FOIL_PAD_UP) out |= NES_PAD_UP;
    if (pad & FOIL_PAD_DOWN) out |= NES_PAD_DOWN;
    if (pad & FOIL_PAD_LEFT) out |= NES_PAD_LEFT;
    if (pad & FOIL_PAD_RIGHT) out |= NES_PAD_RIGHT;
    if (pad & FOIL_PAD_A) out |= NES_PAD_A;
    if (pad & FOIL_PAD_B) out |= NES_PAD_B;
    if (pad & FOIL_PAD_START) out |= NES_PAD_START;
    if (pad & FOIL_PAD_SELECT) out |= NES_PAD_SELECT;
    return out;
}

/* The core draws palette indexes with a margin on both sides of each line. */
static void to_rgb565(uint16_t *fb)
{
    for (int y = 0; y < NES_SCREEN_HEIGHT; y++) {
        const uint8_t *line = NES_SCREEN_GETPTR(video, 0, y);
        for (int x = 0; x < NES_SCREEN_WIDTH; x++) *fb++ = colors[line[x]];
    }
}

static int nes_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    if (!nes) return -1;
    input_update(0, pad_bits(in->pad));
    nes_emulate(fb != NULL);
    if (fb) to_rgb565(fb);
    int frames = nes->apu->samples_per_frame;
    if (frames > FOIL_MAX_AUDIO) frames = FOIL_MAX_AUDIO;
    memcpy(audio, nes->apu->buffer, (size_t) frames * 4);
    return frames;
}

/* The core's state format drops a half written PPU address and the scroll behind it. A
   game stopped between the two writes then scribbles over its own picture, so they go
   after the state, where the core does not read. */
typedef struct {
    uint32_t vaddr_latch;
    uint8_t flipflop, latch;
} ppu_tail_t;

static bool save_spot(const char *path)
{
    if (state_save(path) != 0) return false;
    const ppu_tail_t tail = {nes->ppu->vaddr_latch, nes->ppu->flipflop, nes->ppu->latch};
    FILE *f = fopen(path, "ab");
    if (!f) return false;
    const bool wrote = fwrite(&tail, sizeof tail, 1, f) == 1;
    return fclose(f) == 0 && wrote;
}

extern bool mmc5_restored; /* mappers/map005.c */

static bool load_spot(const char *path)
{
    ppu_tail_t tail;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    const bool found = fseek(f, -(long) sizeof tail, SEEK_END) == 0 && fread(&tail, sizeof tail, 1, f) == 1;
    fclose(f);
    mmc5_restored = true;
    if (!found || state_load(path) != 0 || !mmc5_restored) return false;
    nes->ppu->vaddr_latch = tail.vaddr_latch;
    nes->ppu->flipflop = tail.flipflop;
    nes->ppu->latch = tail.latch;
    return true;
}

static bool nes_store(bool spot)
{
    if (!nes) return false;
    bool ok = true;
    const uint32_t crc = CRC32(0, nes->cart->prg_ram, sram_size());
    if (crc != sram_crc) {
        ok = foil_write_file(sram_path, nes->cart->prg_ram, sram_size());
        if (ok) sram_crc = crc;
    }
    if (spot) {
        char temp[290];
        snprintf(temp, sizeof temp, "%s.new", spot_path);
        if (!(save_spot(temp))) {
            remove(temp); /* half of one must not be taken for a spot */
            return false;
        }
        ok = foil_replace_file(temp, spot_path) && ok;
    }
    return ok;
}

static bool nes_resume(void)
{
    FILE *f = nes ? fopen(spot_path, "rb") : NULL;
    if (!f) return false;
    fclose(f);
    if (load_spot(spot_path)) return true;
    /* A half loaded spot: start over with the battery save. */
    nes_reset(true);
    nes_setvidbuf(video);
    load_sram();
    return false;
}

const foil_engine_t foil_engine_nes = {
    .id = "nes",
    .label = "NES",
    .extensions = "nes",
    .width = NES_SCREEN_WIDTH,
    .height = NES_SCREEN_HEIGHT,
    .frame_us = 16639,
    .keys = FOIL_PAD_START | FOIL_PAD_SELECT,
    .open = nes_open,
    .frame = nes_frame,
    .store = nes_store,
    .resume = nes_resume,
    .close = nes_close,
};
