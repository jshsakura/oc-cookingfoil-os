// pce-go.c - Entry file to start/stop/reset/save emulation
//
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "pce-go.h"
#include "gfx.h"
#include "psg.h"
#include "pce.h"
#include "keep.h"

#define TWO_PART_ROM 0x0001
#define ONBOARD_RAM  0x0100
#define US_ENCODED   0x0010

static const struct {
	const uint32_t CRC;
	const char *Name;
	const uint32_t Flags;
} romFlags[] = {
	{0xF0ED3094, "Blazing Lazers", TWO_PART_ROM},
	{0xB4A1B0F6, "Blazing Lazers", TWO_PART_ROM},
	{0x55E9630D, "Legend of Hero Tonma", US_ENCODED},
	{0x083C956A, "Populous", ONBOARD_RAM},
	{0x0A9ADE99, "Populous", ONBOARD_RAM},
	{0x00000000, "Unknown", 0},
};

/**
 * Load card into memory and set its memory map
 * NOTE: This function takes ownership of `data`
 */
int
LoadCard(uint8_t *data, size_t size)
{
	if (data == NULL || size < 0x2000 || size > 0x1000000)
	{
		MESSAGE_ERROR("Invalid rom data received\n");
		return -1;
	}

	if (PCE.ROM != NULL)
		osd_free(PCE.ROM);

	int offset = size & 0x1fff;

	// read ROM
	PCE.ROM = data;
	PCE.ROM_SIZE = (size - offset) / 0x2000;
	PCE.ROM_DATA = PCE.ROM + offset;
	PCE.ROM_CRC = foil_crc32(PCE.ROM, size);

	uint32_t IDX = 0;
	uint32_t ROM_MASK = 1;

	while (ROM_MASK < PCE.ROM_SIZE) ROM_MASK <<= 1;
	ROM_MASK--;

	MESSAGE_INFO("ROM LOADED: OFFSET=%d, BANKS=%d, MASK=%03X, CRC=%08X\n",
		offset, (int)PCE.ROM_SIZE, (int)ROM_MASK, (int)PCE.ROM_CRC);

	while (romFlags[IDX].CRC) {
		if (PCE.ROM_CRC == romFlags[IDX].CRC)
			break;
		IDX++;
	}

	MESSAGE_INFO("Game Name: %s\n", romFlags[IDX].Name);

	// US Encrypted
	if ((romFlags[IDX].Flags & US_ENCODED) || PCE.ROM_DATA[0x1FFF] < 0xE0)
	{
		MESSAGE_INFO("This rom is probably US encrypted, decrypting...\n");

		unsigned char inverted_nibble[16] = {
			0, 8, 4, 12, 2, 10, 6, 14,
			1, 9, 5, 13, 3, 11, 7, 15
		};

		for (int x = 0; x < PCE.ROM_SIZE * 0x2000; x++) {
			unsigned char temp = PCE.ROM_DATA[x] & 15;

			PCE.ROM_DATA[x] &= ~0x0F;
			PCE.ROM_DATA[x] |= inverted_nibble[PCE.ROM_DATA[x] >> 4];

			PCE.ROM_DATA[x] &= ~0xF0;
			PCE.ROM_DATA[x] |= inverted_nibble[temp] << 4;
		}
	}

	// For example with Devil Crush 512Ko
	if (romFlags[IDX].Flags & TWO_PART_ROM)
		PCE.ROM_SIZE = 0x30;

	// Game ROM
	for (int i = 0; i < 0x80; i++) {
		if (PCE.ROM_SIZE == 0x30) {
			switch (i & 0x70) {
			case 0x00:
			case 0x10:
			case 0x50:
				PCE.MemoryMapR[i] = PCE.ROM_DATA + (i & ROM_MASK) * 0x2000;
				break;
			case 0x20:
			case 0x60:
				PCE.MemoryMapR[i] = PCE.ROM_DATA + ((i - 0x20) & ROM_MASK) * 0x2000;
				break;
			case 0x30:
			case 0x70:
				PCE.MemoryMapR[i] = PCE.ROM_DATA + ((i - 0x10) & ROM_MASK) * 0x2000;
				break;
			case 0x40:
				PCE.MemoryMapR[i] = PCE.ROM_DATA + ((i - 0x20) & ROM_MASK) * 0x2000;
				break;
			}
		} else {
			PCE.MemoryMapR[i] = PCE.ROM_DATA + (i & ROM_MASK) * 0x2000;
		}
		PCE.MemoryMapW[i] = PCE.NULLRAM;
	}

	// Allocate the card's onboard ram
	if (romFlags[IDX].Flags & ONBOARD_RAM) {
		if (!PCE.ExRAM)
			PCE.ExRAM = osd_alloc(0x8000);
		if (!PCE.ExRAM)
			return -1;
		PCE.MemoryMapR[0x40] = PCE.MemoryMapW[0x40] = PCE.ExRAM;
		PCE.MemoryMapR[0x41] = PCE.MemoryMapW[0x41] = PCE.ExRAM + 0x2000;
		PCE.MemoryMapR[0x42] = PCE.MemoryMapW[0x42] = PCE.ExRAM + 0x4000;
		PCE.MemoryMapR[0x43] = PCE.MemoryMapW[0x43] = PCE.ExRAM + 0x6000;
	}

	// Mapper for roms >= 1.5MB (SF2, homebrews)
	if (PCE.ROM_SIZE >= 192)
		PCE.MemoryMapW[0x00] = PCE.IOAREA;

	ResetPCE(0);

	return 0;
}


/**
 * Reset the emulator
 */
void
ResetPCE(bool hard)
{
	gfx_reset(hard);
	pce_reset(hard);
}


/**
 * Initialize the emulator (allocate memory, call osd_init* functions)
 */
int
InitPCE(int samplerate, bool stereo)
{
	if (gfx_init())
		return 1;

	if (psg_init(samplerate, stereo))
		return 1;

	if (pce_init())
		return 1;

	return 0;
}


/**
 * One of the 256 colors, as RGB565: three bits of green, three of red, two of blue
 */
uint32_t
PalettePCE(int i)
{
	int g = i >> 5, r = (i >> 2) & 7, b = i & 3;
	return (r << 2 | r >> 1) << 11 | (g << 3 | g) << 5 | (b << 3 | b << 1 | b >> 1);
}


/**
 * How much room a card takes: its banks are looked for by the bits of an address, so they are
 * made up to a power of two, and the largest mapper reaches 2.5 MB.
 */
size_t
LoadCardRoom(size_t size)
{
	size_t banks = 1;
	while (banks * 0x2000 < size) banks <<= 1;
	if (banks < 0x40) banks = 0x40;
	if (size / 0x2000 >= 0xC0 && banks < 0x140) banks = 0x140;
	return banks * 0x2000 + 0x2000;
}


#define STATE_PARTS(DO) \
	DO(&PCE, sizeof PCE) DO(PCE.RAM, 0x2000) DO(PCE.VRAM, 0x10000) DO(PCE.ExRAM, PCE.ExRAM ? 0x8000 : 0)

size_t
StateSizePCE(void)
{
	size_t size = 0;
	#define ADD(p, n) size += (n);
	STATE_PARTS(ADD)
	return size;
}


void
SaveStatePCE(void *data)
{
	uint8_t *to = data;
	#define PUT(p, n) if (n) memcpy(to, p, n); to += (n);
	STATE_PARTS(PUT)
}


/**
 * Where the memories lie is of this run; what is in them comes from the state.
 */
bool
LoadStatePCE(const void *data, size_t size)
{
	const uint8_t *from = data;
	const PCE_t own = PCE, *was = data;

	if (size != StateSizePCE() || was->ROM_CRC != own.ROM_CRC || was->ROM_SIZE != own.ROM_SIZE)
		return false;

	memcpy(&PCE, from, sizeof PCE);
	from += sizeof PCE;
	#define KEEP(name) PCE.name = own.name;
	KEEP(RAM) KEEP(VRAM) KEEP(ExRAM) KEEP(ROM) KEEP(ROM_DATA) KEEP(IOAREA) KEEP(NULLRAM) KEEP(MemoryMapR) KEEP(MemoryMapW)
	memcpy(PCE.RAM, from, 0x2000);
	from += 0x2000;
	memcpy(PCE.VRAM, from, 0x10000);
	from += 0x10000;
	if (PCE.ExRAM)
		memcpy(PCE.ExRAM, from, 0x8000);

	if (PCE.ROM_SIZE >= 0xC0)
		for (int i = 0x40; i < 0x80; i++)
			PCE.MemoryMapR[i] = PCE.ROM_DATA + (PCE.SF2 & 3) * (512 * 1024) + i * 0x2000;
	for (int i = 0; i < 8; i++)
		pce_bank_set(i, PCE.MMR[i]);
	PCE.VDC.mode_chg = 1;
	return true;
}


/**
 * Cleanup and quit (not used in retro-go)
 */
void
ShutdownPCE(void)
{
	gfx_term();
	psg_term();
	pce_term();
}
