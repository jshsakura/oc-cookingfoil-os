# gpSP

Game Boy Advance core (GPL-2.0, see COPYING), glued in by `core/engines/engine_gba.c`.

| what | from |
|---|---|
| the core, its open BIOS | https://github.com/jshsakura/gpsp (`gnw-port`), commit 0820deebad9b569cd592c6879e296c42dc2b6dc4, itself from libretro's gpSP |
| `m4a_*`, `gba_bios_hle.*`, `idle.h` | https://github.com/jshsakura/game-and-watch-retro-go-sd, commit 5d3379467fe5eee77ec9ecacff2e038f8362ead8 |

The ESP32-P4 port in https://github.com/jshsakura/oc-esp32-p4-wifi-gba carries an older gpSP and an
unfinished translator to RISC-V (`gbsp/components/jit_dev`). This one was taken instead: its
interpreter has the later fixes, and it runs the sound mixer and the BIOS calls that most games
spend their time in as native code. The interpreter does the rest; there is no translator.

`bios/open_gba_bios.bin` is the replacement BIOS of Normmatt and the VBA-M team, with its source.
Nothing of the console maker's is here, and no BIOS file is asked for.

Changed here: the cartridge is read through `gpsp_rom_*` (packed games, and blocks of a game that
does not fit into memory), the large memories come and go with the game, the palette is cleared
when a game starts, the cartridge's clock follows the time of day after a stored spot, the mixer's
blocks are known by a hash instead of by a copy of their bytes, functions used in one file are
static, and cheats are gone. Left out: the translators for other chips, the link cable and
the wireless adapter (`rfu.c`, `serial_proto.c`), and everything of libretro's.
`m4a_hle.c` leaves and comes back in one place in each routine, a fourth of its size before.
`foil_names.h` is made by `tools/core_names.py`.
