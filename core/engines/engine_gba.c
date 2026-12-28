/* Game Boy Advance, through gpSP (GPL-2.0, see third_party/gpsp). */
#include <stdlib.h>

#include "keep.h"
#include "rom.h"

#include "common.h"
#include "bios.h"
#include "squeeze.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#define ROM_MOST (32u << 20)
/* The most sound one frame can bring: a frame of 535 and what the core holds back. */
#define SOUND_MOST 800

/* What the core asks of its host. */
u32 idle_loop_target_pc = 0xFFFFFFFF;
u32 idle_loop_cond;
u32 translation_gate_target_pc[MAX_TRANSLATION_GATES];
u32 translation_gate_targets;
boot_mode selected_boot_mode = boot_game;
u32 skip_next_frame;
int sprite_limit = 1;

static char save_path[260];
static foil_battery_t battery;
static foil_rom_t *rom;
static bool opened;

u32 gpsp_rom_size(void) { return rom ? (u32) foil_rom_size(rom) : 0; }
u32 gpsp_rom_read(u32 at, void *out, u32 size) { return rom ? (u32) foil_rom_read(rom, at, out, size) : 0; }

void *gpsp_rom_room(u32 size, bool first)
{
#ifdef ESP_PLATFORM
    /* The screen, the network and a spot being written need some too. The core brings in the
       parts of a larger game as they are used. */
    if (!first && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < size + (3u << 20)) return NULL;
#else
    (void) first;
#endif
    return foil_big_alloc(size);
}

void gpsp_rom_free(void *room) { foil_big_free(room); }

static void gba_close(void)
{
    memory_term();
    foil_rom_close(rom);
    foil_big_free(gpsp_memory);
    rom = NULL;
    gpsp_memory = NULL;
    opened = false;
}

static bool fail(const char *why)
{
    gba_close();
    foil_engine_fail("%s", why);
    return false;
}

static void power_on(void)
{
    memset(gamepak_backup, 0xff, sizeof gamepak_backup);
    foil_battery_load(&battery, save_path, gamepak_backup, sizeof gamepak_backup);
    init_sound();
    reset_gba();
}

static bool gba_open(const char *path, const char *save)
{
    u8 head[4];
    snprintf(save_path, sizeof save_path, "%s", save);
    rom = foil_rom_open(path);
    /* Every cartridge begins with a jump over its header. */
    if (!rom || foil_rom_size(rom) < 0xc0 || foil_rom_size(rom) > ROM_MOST || foil_rom_read(rom, 0, head, 4) != 4 || head[3] != 0xea) {
        return fail("The game file could not be read");
    }
    gpsp_memory = foil_big_alloc(sizeof *gpsp_memory);
    if (gpsp_memory) init_gamepak_buffer();
    if (!gpsp_memory || !gamepak_buffer_count) return fail("Out of memory");
    if (foil_inflate(open_gba_bios, sizeof open_gba_bios, bios_rom, sizeof bios_rom) != sizeof bios_rom) return fail("Out of memory");
    if (load_gamepak(FEAT_AUTODETECT, FEAT_DISABLE, SERIAL_MODE_DISABLED) != 0) return fail("The game file could not be read");
    if (!gamepak_must_swap()) {
        foil_rom_close(rom);
        rom = NULL;
    }
    power_on();
    opened = true;
    return true;
}

static u32 pad_bits(uint32_t pad)
{
    static const struct { uint32_t pad; u32 gba; } MAP[] = {
        {FOIL_PAD_UP, BUTTON_UP}, {FOIL_PAD_DOWN, BUTTON_DOWN}, {FOIL_PAD_LEFT, BUTTON_LEFT}, {FOIL_PAD_RIGHT, BUTTON_RIGHT},
        {FOIL_PAD_A, BUTTON_A}, {FOIL_PAD_B, BUTTON_B}, {FOIL_PAD_START, BUTTON_START}, {FOIL_PAD_SELECT, BUTTON_SELECT},
        {FOIL_PAD_L, BUTTON_L}, {FOIL_PAD_R, BUTTON_R}};
    u32 out = 0;
    for (size_t i = 0; i < sizeof MAP / sizeof *MAP; i++) out |= pad & MAP[i].pad ? MAP[i].gba : 0;
    return out;
}

static int gba_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    if (!opened) return -1;
    gba_set_keys(pad_bits(in->pad));
    clear_gamepak_stickybits();
    skip_next_frame = fb == NULL;
    if (fb) gba_screen_pixels = fb;
    execute_arm(execute_cycles);
    return (int) sound_read_samples(audio, SOUND_MOST);
}

/* Known only once the game has used it. */
static size_t battery_size(void)
{
    switch (backup_type) {
    case BACKUP_SRAM: return 32 * 1024;
    case BACKUP_FLASH: return flash_bank_cnt == FLASH_SIZE_128KB ? 128 * 1024 : 64 * 1024;
    case BACKUP_EEPROM: return eeprom_size * 512;
    default: return 0;
    }
}

static bool gba_store(bool spot)
{
    if (!opened) return false;
    bool ok = foil_battery_store(&battery, gamepak_backup, sizeof gamepak_backup, battery_size());
    if (spot) {
        u8 *state = foil_big_alloc(GBA_STATE_MEM_SIZE);
        if (!state) return false;
        gba_save_state(state);
        ok = foil_spot_store(save_path, "gba", state, GBA_STATE_MEM_SIZE) && ok;
        foil_big_free(state);
    }
    return ok;
}

static bool gba_resume(void)
{
    size_t size = 0;
    u8 *state = opened ? foil_spot_fetch(save_path, "gba", &size) : NULL;
    if (!state) return false;
    const bool ok = size == GBA_STATE_MEM_SIZE && gba_load_state(state);
    foil_big_free(state);
    if (ok) rtc_follow_clock();
    else power_on();
    return ok;
}

const foil_engine_t foil_engine_gba = {
    .id = "gba",
    .label = "Game Boy Advance",
    .extensions = "gba",
    .width = GBA_SCREEN_WIDTH,
    .height = GBA_SCREEN_HEIGHT,
    .frame_us = 16743,
    .keys = FOIL_PAD_START | FOIL_PAD_SELECT | FOIL_PAD_L | FOIL_PAD_R,
    .open = gba_open,
    .frame = gba_frame,
    .store = gba_store,
    .resume = gba_resume,
    .close = gba_close,
};
