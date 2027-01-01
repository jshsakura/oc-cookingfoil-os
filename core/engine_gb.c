/* Game Boy and Game Boy Color, through gnuboy (GPL-2.0, see third_party/gnuboy). */
#include "engine.h"

#include <stdio.h>
#include <string.h>

#include "gnuboy.h"
#include "port.h"

static char sram_path[280], spot_path[280];
static int16_t *sound;
static int sound_frames;
static bool opened;

static void on_audio(void *buffer, size_t length)
{
    /* `length` counts single samples. It can arrive in two parts when a frame runs long. */
    int frames = (int) length / 2;
    if (!sound || buffer == NULL) return;
    if (sound_frames + frames > FOIL_MAX_AUDIO) frames = FOIL_MAX_AUDIO - sound_frames;
    if (frames <= 0) return;
    memcpy(sound + sound_frames * 2, buffer, (size_t) frames * 4);
    sound_frames += frames;
}

static FOIL_FAR int16_t mix[1500];

/* What a Game Boy Color would pick for the game, then the first machine's green, the pocket
   model's grey, and sets the Color has built in, named in ui_play.c after their ground. */
static const gb_palette_t PALETTES[FOIL_GB_PALETTES] = {GB_PALETTE_CGB, GB_PALETTE_DMG, GB_PALETTE_MGB0, (gb_palette_t) 27,
                                                        (gb_palette_t) 28, (gb_palette_t) 12, (gb_palette_t) 5, (gb_palette_t) 2};
static int palette;

void foil_gb_palette(int which)
{
    palette = which >= 0 && which < FOIL_GB_PALETTES ? which : 0;
    if (opened) gnuboy_set_palette(PALETTES[palette]);
}

bool foil_gb_tinted(void) { return opened && gnuboy_get_hwtype() != GB_HW_CGB; }

static bool gb_open(const char *path, const char *save)
{
    if (gnuboy_init(FOIL_RATE, GB_AUDIO_STEREO_S16, GB_PIXEL_565_LE, NULL, on_audio) < 0) {
        foil_engine_fail("Out of memory");
        return false;
    }
    gnuboy_set_soundbuffer(mix, sizeof mix / sizeof *mix);
    if (gnuboy_load_rom_file(path) < 0) {
        gnuboy_free_rom();
        foil_engine_fail("The game file could not be read");
        return false;
    }
    snprintf(sram_path, sizeof sram_path, "%s.sav", save);
    snprintf(spot_path, sizeof spot_path, "%s.spot", save);
    gnuboy_reset(true);
    gnuboy_load_sram(sram_path);
    opened = true;
    foil_gb_palette(palette);
    return true;
}

static int pad_bits(uint32_t pad)
{
    int out = 0;
    if (pad & FOIL_PAD_UP) out |= GB_PAD_UP;
    if (pad & FOIL_PAD_DOWN) out |= GB_PAD_DOWN;
    if (pad & FOIL_PAD_LEFT) out |= GB_PAD_LEFT;
    if (pad & FOIL_PAD_RIGHT) out |= GB_PAD_RIGHT;
    if (pad & FOIL_PAD_A) out |= GB_PAD_A;
    if (pad & FOIL_PAD_B) out |= GB_PAD_B;
    if (pad & FOIL_PAD_START) out |= GB_PAD_START;
    if (pad & FOIL_PAD_SELECT) out |= GB_PAD_SELECT;
    return out;
}

static int gb_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    if (!opened) return -1;
    sound = audio;
    sound_frames = 0;
    gnuboy_set_pad(pad_bits(in->pad));
    if (fb) gnuboy_set_framebuffer(fb);
    gnuboy_run(fb != NULL);
    sound = NULL;
    return sound_frames;
}

static bool gb_store(bool spot)
{
    if (!opened) return false;
    bool ok = true;
    char temp[290];
    if (gnuboy_sram_dirty()) {
        /* Always a full save: the core's quick save truncates the file first and then
           writes only the banks that changed. */
        snprintf(temp, sizeof temp, "%s.new", sram_path);
        ok = gnuboy_save_sram(temp, false) == 0 && foil_replace_file(temp, sram_path);
    }
    if (spot) {
        snprintf(temp, sizeof temp, "%s.new", spot_path);
        if (!(gnuboy_save_state(temp) == 0)) {
            remove(temp); /* half of one must not be taken for a spot */
            return false;
        }
        ok = foil_replace_file(temp, spot_path) && ok;
    }
    return ok;
}

static bool gb_resume(void)
{
    FILE *f = opened ? fopen(spot_path, "rb") : NULL;
    if (!f) return false;
    fclose(f);
    if (gnuboy_load_state(spot_path) == 0) return true;
    gnuboy_reset(true);
    gnuboy_load_sram(sram_path);
    return false;
}

static void gb_close(void)
{
    if (opened) gnuboy_free_rom();
    opened = false;
}

const foil_engine_t foil_engine_gb = {
    .id = "gb",
    .label = "Game Boy",
    .extensions = "gb gbc",
    .width = GB_WIDTH,
    .height = GB_HEIGHT,
    .frame_us = 16743,
    .keys = FOIL_PAD_START | FOIL_PAD_SELECT,
    .open = gb_open,
    .frame = gb_frame,
    .store = gb_store,
    .resume = gb_resume,
    .close = gb_close,
};
