/* A window that begins left of the glass (WX 0 to 6) must stay inside the line buffers. Built with
 * the address sanitizer: gnuboy wrote over its own window position there, and the board fell. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gnuboy.h"
#include "hw.h"
#include "rom.h"

bool foil_spot_write(const void *data, size_t size, FILE *file) { return fwrite(data, 1, size, file) == size; }

/* The cartridge is a plain file here. */
foil_rom_t *foil_rom_open(const char *path) { return (foil_rom_t *) fopen(path, "rb"); }
void foil_rom_close(foil_rom_t *rom) { fclose((FILE *) rom); }
size_t foil_rom_read(foil_rom_t *rom, size_t at, void *out, size_t n) { return fseek((FILE *) rom, (long) at, SEEK_SET) ? 0 : fread(out, 1, n, (FILE *) rom); }

static uint16_t fb[160 * 144];
static int16_t sound[4096];

int main(int argc, char **argv)
{
    (void) argc;
    if (gnuboy_init(32000, GB_AUDIO_STEREO_S16, GB_PIXEL_565_LE, NULL, NULL) < 0) return 1;
    for (int colour = 0; colour < 2; colour++) {
        /* A cartridge that waits for ever, so the registers stay as they are set. */
        uint8_t *rom = calloc(1, 32768);
        rom[0x100] = 0x18, rom[0x101] = 0xfe;
        rom[0x143] = colour ? 0x80 : 0;
        FILE *f = fopen(argv[1], "wb");
        fwrite(rom, 1, 32768, f);
        fclose(f);
        free(rom);
        if (gnuboy_load_rom_file(argv[1]) < 0) return 1;
        gnuboy_set_soundbuffer(sound, 4096);
        gnuboy_reset(true);
        gnuboy_set_framebuffer(fb);
        for (int wx = 0; wx < 180; wx++) {
            memset(GB.vbanks[0], 0xff, 8192);
            memset(GB.vbanks[1], 0x80, 8192);
            for (int i = 0; i < 160; i += 4) GB.oam[i] = 40, GB.oam[i + 1] = (byte) (8 + i);
            R_LCDC = 0xf3, R_WX = (byte) wx, R_WY = 0;
            gnuboy_run(true);
        }
        gnuboy_free_rom();
    }
    puts("window test passed");
    return 0;
}
