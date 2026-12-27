# nofrendo

NES core (GPL-2.0, see COPYING and CREDITS), taken from the retro-go port of nofrendo.
Changed here: `nes/rom.c` reads the memory sizes of a NES 2.0 header, `mappers/map005.c` and
`nes/ppu.c` draw what the MMC5 adds to the background (its own banks under 8x16 sprites, a bank
and palette per tile, the split screen), and `nes/state.c` writes the true length of a
cartridge's memory. The two things retro-go supplied (logging and CRC32) come from
`core/shim/rg_system.h`, and the glue is `core/engine_nes.c`.

Left out: the retro-go build files and the documentation folder.
