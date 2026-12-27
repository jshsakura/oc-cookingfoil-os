/*
** Nofrendo (c) 1998-2000 Matthew Conte (matt@conte.com)
**
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of version 2 of the GNU Library General
** Public License as published by the Free Software Foundation.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
** Library General Public License for more details.  To obtain a
** copy of the GNU Library General Public License, write to the Free
** Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
**
** Any permitted reproduction of these routines, in whole or in part,
** must bear this legend.
**
**
** map005.c: Mapper 5 (MMC5) interface
** Implemented by ducalex
**
*/

#include "nes/nes.h"

static uint8 prg_mode;
static uint8 chr_mode;
static uint8 nametable_mapping;
static uint8 multiplication[2];

static uint8 prg_ram_bank;
static uint16 prg_banks[4];
static uint16 chr_banks[12];
static uint16 chr_upper_bits;
static uint16 chr_banks_count;

static rom_t *rom;
static ppu_ext_t ext;

#define IN_FRAME    0x40
#define IRQ_PENDING 0x80
#define SPLIT_ENABLED 0x80
#define SPLIT_RIGHT 0x40
#define SPLIT_TILE 0x1F

static struct
{
    uint8 *data;
    uint8 mode;
} exram;

static struct
{
    uint8 *data;
    uint8 mode;
    uint8 protect1;
    uint8 protect2;
} prgram;

static struct
{
    uint8 enabled;
    uint8 rightside;
    uint8 delimiter;
    uint8 scroll;
    uint8 bank;
} vert_split;

static struct
{
    short scanline;
    uint8 enabled;
    uint8 status;
} irq;

static struct
{
    uint8 color;
    uint8 tile;
} fill_mode;


static void prg_setbank(int size, uint32 address, int bank)
{
    bool rom = (bank & 0x80) || address == 0xE000 || (address == 0xC000 && size == 16) || size == 32;

    bank &= 0x7F;

    if (size == 32) bank >>= 2;
    if (size == 16) bank >>= 1;

    mmc_bankprg(size, address, bank, rom ? PRG_ROM : PRG_RAM);
}

static void prg_update()
{
    switch (prg_mode)
    {
    case 0: /* 1x32K */
        prg_setbank(32, 0x8000, prg_banks[3]);
        break;

    case 1: /* 2x16K */
        prg_setbank(16, 0x8000, prg_banks[1]);
        prg_setbank(16, 0xC000, prg_banks[3]);
        break;

    case 2: /* 1x16K+2x8K */
        prg_setbank(16, 0x8000, prg_banks[1]);
        prg_setbank(8, 0xC000, prg_banks[2]);
        prg_setbank(8, 0xE000, prg_banks[3]);
        break;

    case 3: /* 4x8K */
        prg_setbank(8, 0x8000, prg_banks[0]);
        prg_setbank(8, 0xA000, prg_banks[1]);
        prg_setbank(8, 0xC000, prg_banks[2]);
        prg_setbank(8, 0xE000, prg_banks[3]);
        break;
    }
}

/* Both sets of pattern banks: 0-7 for sprites, 8-11 for the background while sprites are 8x16.
 * With 8x8 sprites the first set serves both; the PPU chooses (see ppu_ext_t). */
static void chr_update()
{
    const int span = 8 >> chr_mode; /* KB that one register covers; the last register of each span counts */

    for (int i = 0; i < 8; i++)
    {
        const int last = i | (span - 1);
        const uint32 sprites = chr_banks[last] * span + (i & (span - 1));
        const uint32 ground = chr_banks[8 + (last & 3)] * span + (i & (span - 1));
        mmc_bankvrom(1, i * 0x400, sprites);
        ext.bg[i] = (rom->chr_rom_banks ? rom->chr_rom : rom->chr_ram) + ground % (chr_banks_count * 8) * 0x400;
    }
}

static inline void chr_switch(int reg, int value)
{
    chr_banks[reg] = value | chr_upper_bits;
    ext.bg_last = reg >= 8;
    chr_update();
}

/* What the extra memory and the split screen add to the background. */
static void ext_update(void)
{
    ext.exram = exram.mode < 2 ? exram.data : NULL;
    ext.attributes = exram.mode == 1;
    ext.upper = (chr_upper_bits >> 8) << 6;
    ext.split = exram.mode < 2 && vert_split.enabled;
    ext.split_right = vert_split.rightside;
    ext.split_tile = vert_split.delimiter;
    ext.split_scroll = vert_split.scroll;
    ext.split_bank = vert_split.bank;
}

static inline void nametable_update(uint8 value)
{
    nametable_mapping = value;
    ppu_setnametable(0, (value >> 0) & 3);
    ppu_setnametable(1, (value >> 2) & 3);
    ppu_setnametable(2, (value >> 4) & 3);
    ppu_setnametable(3, (value >> 6) & 3);
}

static inline void nametable_fill()
{
    memset(ppu_getnametable(3), fill_mode.tile, 32 * 30); // 32 tiles per row, 30 rows
    memset(ppu_getnametable(3) + 32 * 30, (fill_mode.color & 3) * 0x55, 64);
}

static void map_hblank(nes_t *nes)
{
    if (nes->scanline >= 241)
    {
        irq.status &= ~IN_FRAME; // (IN_FRAME|IRQ_PENDING)
    }
    else
    {
        irq.status |= IN_FRAME;

        if (nes->scanline == irq.scanline)
        {
            if (irq.enabled) nes6502_irq();
            irq.status |= IRQ_PENDING;
        }
    }
}

static void map_write(uint32 address, uint8 value)
{
    // MESSAGE_INFO("MMC5 write: $%02X to $%04X\n", value, address);

    switch (address)
    {
    case 0x5100:
        /* PRG mode */
        prg_mode = value & 3;
        prg_update();
        break;

    case 0x5101:
        /* CHR mode */
        chr_mode = value & 3;
        chr_update();
        break;

    case 0x5102:
        /* PRG RAM Protect 1 */
        /* Allow write = 0b10 */
        prgram.protect1 = value & 3;
        prg_update();
        break;

    case 0x5103:
        /* PRG RAM Protect 2 */
        /* Allow write = 0b01 */
        prgram.protect2 = value & 3;
        prg_update();
        break;

    case 0x5104:
        /* Extended RAM mode */
        exram.mode = value & 3;
        ext_update();
        break;

    case 0x5105:
        /* Nametable mapping */
        nametable_update(value);
        break;

    case 0x5106:
        /* Fill-mode tile */
        fill_mode.tile = value;
        nametable_fill();
        break;

    case 0x5107:
        /* Fill-mode color */
        fill_mode.color = value;
        nametable_fill();
        break;

    case 0x5113:
        /* PRG RAM at $6000 */
        prg_ram_bank = value & 7;
        mmc_bankprg(8, 0x6000, prg_ram_bank, PRG_RAM);
        break;

    case 0x5114:
    case 0x5115:
    case 0x5116:
    case 0x5117:
        /* PRG Bankswitching */
        prg_banks[address - 0x5114] = value;
        prg_update();
        break;

    case 0x5120:
    case 0x5121:
    case 0x5122:
    case 0x5123:
    case 0x5124:
    case 0x5125:
    case 0x5126:
    case 0x5127:
    case 0x5128:
    case 0x5129:
    case 0x512A:
    case 0x512B:
        /* CHR Bankswitching */
        chr_switch(address - 0x5120, value);
        break;

    case 0x5130:
        /* Upper CHR Bank bits */
        chr_upper_bits = (uint16)(value & 3) << 8;
        ext_update();
        break;

    case 0x5200:
        /* Vertical Split Mode */
        vert_split.enabled   = (value >> 7) & 1;
        vert_split.rightside = (value >> 6) & 1;
        vert_split.delimiter = (value & 0x1F);
        ext_update();
        break;

    case 0x5201:
        /* Vertical Split Scroll */
        vert_split.scroll = value;
        ext_update();
        break;

    case 0x5202:
        /* Vertical Split Bank */
        vert_split.bank = value;
        ext_update();
        break;

    case 0x5203:
        /* IRQ Scanline Compare Value */
        irq.scanline = value;
        break;

    case 0x5204:
        /* Scanline IRQ Status */
        irq.enabled = value >> 7;
        break;

    case 0x5205:
    case 0x5206:
        /* Unsigned u8*u8 to u16 multiplication */
        multiplication[address & 1] = value;
        break;

    default:
        MESSAGE_DEBUG("Invalid MMC5 write: $%02X to $%04X\n", value, address);
        break;
    }
}

static uint8 map_read(uint32 address)
{
    switch(address)
    {
    case 0x5204:
        /* Scanline IRQ Status */
        {
            uint8 x = irq.status;
            irq.status &= ~IRQ_PENDING;
            return x;
        }

    case 0x5205:
        /* Unsigned 8x8 to 16 Multiplier (low byte) */
        return (multiplication[0] * multiplication[1]) & 0xFF;

    case 0x5206:
        /* Unsigned 8x8 to 16 Multiplier (high byte) */
        return (multiplication[0] * multiplication[1]) >> 8;

    default:
        MESSAGE_DEBUG("Invalid MMC5 read: $%04X", address);
        return 0xFF;
    }
}

static uint8 map_exram_read(uint32 address)
{
    return exram.data[address - 0x5C00];
}

static void map_exram_write(uint32 address, uint8 value)
{
    if (exram.mode != 3)
    {
        exram.data[address - 0x5C00] = value;
    }
}

/* The registers, behind a mark: a state from before they were kept holds zeroes here. */
typedef struct __attribute__((packed))
{
    uint8 mark, prg_mode, chr_mode, prg_ram_bank;
    uint16 prg_banks[4], chr_banks[12], chr_upper_bits;
    uint8 exram_mode, bg_last;
    uint8 split_enabled, split_right, split_delimiter, split_scroll, split_bank;
    uint8 fill_tile, fill_color, irq_enabled, irq_status;
    int16 irq_scanline;
    uint8 multiplication[2];
} saved_t;

static void map_getstate(uint8 *state)
{
    saved_t r = {5, prg_mode, chr_mode, prg_ram_bank};
    memcpy(r.prg_banks, prg_banks, sizeof r.prg_banks);
    memcpy(r.chr_banks, chr_banks, sizeof r.chr_banks);
    r.chr_upper_bits = chr_upper_bits;
    r.exram_mode = exram.mode, r.bg_last = ext.bg_last;
    r.split_enabled = vert_split.enabled, r.split_right = vert_split.rightside, r.split_delimiter = vert_split.delimiter;
    r.split_scroll = vert_split.scroll, r.split_bank = vert_split.bank;
    r.fill_tile = fill_mode.tile, r.fill_color = fill_mode.color;
    r.irq_enabled = irq.enabled, r.irq_status = irq.status, r.irq_scanline = irq.scanline;
    memcpy(r.multiplication, multiplication, 2);
    memcpy(state, &r, sizeof r);
}

/* False after a state without the registers: the picture memory in it is of no use either. */
bool mmc5_restored = true;

static void map_setstate(uint8 *state)
{
    saved_t r;
    memcpy(&r, state, sizeof r);
    mmc5_restored = r.mark == 5;
    if (r.mark != 5)
        return;
    prg_mode = r.prg_mode & 3, chr_mode = r.chr_mode & 3, prg_ram_bank = r.prg_ram_bank;
    memcpy(prg_banks, r.prg_banks, sizeof r.prg_banks);
    memcpy(chr_banks, r.chr_banks, sizeof r.chr_banks);
    chr_upper_bits = r.chr_upper_bits;
    exram.mode = r.exram_mode, ext.bg_last = r.bg_last;
    vert_split.enabled = r.split_enabled, vert_split.rightside = r.split_right, vert_split.delimiter = r.split_delimiter;
    vert_split.scroll = r.split_scroll, vert_split.bank = r.split_bank;
    fill_mode.tile = r.fill_tile, fill_mode.color = r.fill_color;
    irq.enabled = r.irq_enabled, irq.status = r.irq_status, irq.scanline = r.irq_scanline;
    memcpy(multiplication, r.multiplication, 2);
    mmc_bankprg(8, 0x6000, prg_ram_bank, PRG_RAM);
    prg_update();
    chr_update();
    ext_update();
}

static void map_init(rom_t *cart)
{
    rom = cart;
    memset(&ext, 0, sizeof ext);
    memset(&vert_split, 0, sizeof vert_split);
    memset(chr_banks, 0, sizeof chr_banks);
    exram.data = ppu_getnametable(2);
    exram.mode = 0;
    prg_ram_bank = 0;

    irq.scanline = irq.enabled = 0;
    irq.status = 0;

    multiplication[0] = 0xFF;
    multiplication[1] = 0xFF;

    fill_mode.color = 0xFF;
    fill_mode.tile = 0xFF;

    prg_mode = 3;
    chr_mode = 3;

    chr_banks_count = cart->chr_rom ? cart->chr_rom_banks : cart->chr_ram_banks;
    chr_upper_bits = 0;
    ext.chr = cart->chr_rom_banks ? cart->chr_rom : cart->chr_ram;
    ext.chr_mask = 0x2000;
    while (ext.chr_mask * 2 <= (uint32)chr_banks_count * 0x2000)
        ext.chr_mask *= 2;
    ext.chr_mask--;

    for (int i = 0; i < 4; i++)
        prg_banks[i] = MMC_LASTBANK;

    for (int i = 0; i < 8; i++)
        chr_banks[i] = i;

    prg_update();
    chr_update();
    nametable_fill();
    nametable_update(0);

    ext_update();
    ppu_setext(&ext);
}


mapintf_t map5_intf =
{
    .number     = 5,
    .name       = "MMC5",
    .init       = map_init,
    .vblank     = NULL,
    .hblank     = map_hblank,
    .get_state  = map_getstate,
    .set_state  = map_setstate,
    .mem_read   = {
        { 0x5100, 0x5BFF, map_read },
        { 0x5C00, 0x5FFF, map_exram_read },
    },
    .mem_write  = {
        // { 0x5000, 0x50FF, map_sound },
        { 0x5100, 0x5BFF, map_write },
        { 0x5C00, 0x5FFF, map_exram_write },
        { 0x8000, 0xFFFF, map_write },
    },
};
