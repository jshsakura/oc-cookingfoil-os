/* Between the Lynx core and the player. Ours, under the licence of the core. */
#include "handy.h"

static CSystem *lynx;
static struct pictures {
   UWORD drawn[LYNX_W * LYNX_H], whole[LYNX_W * LYNX_H];
   bool fresh;
} *screen;

bool lynx_open(const uint8_t *data, size_t size)
{
   screen = (struct pictures *) lynx_alloc(sizeof *screen);
   if (!screen) return false;
   gPrimaryFrameBuffer = (UBYTE *) screen->drawn;
   gAudioEnabled = TRUE;
   gCPUWakeupTime = gIRQEntryCycle = 0;
   lynx = new CSystem(data, (ULONG) size);
   return lynx->mFileType != HANDY_FILETYPE_ILLEGAL;
}

void lynx_close(void)
{
   delete lynx;
   lynx = NULL;
   lynx_free(screen);
   screen = NULL;
   gPrimaryFrameBuffer = NULL;
}

uint32_t lynx_run(uint32_t cycles, uint32_t buttons, int16_t *sound, int have, int *made)
{
   gAudioBuffer = sound;
   gAudioBufferPointer = (ULONG) have * 2;
   lynx->SetButtonData(buttons);
   const uint32_t ran = lynx->Run(cycles);
   *made = (int) (gAudioBufferPointer / 2) - have;
   return ran;
}

void lynx_shown(void)
{
   memcpy(screen->whole, screen->drawn, sizeof screen->whole);
   screen->fresh = true;
}

bool lynx_picture(uint16_t *out)
{
   const bool fresh = screen->fresh;
   memcpy(out, screen->whole, sizeof screen->whole);
   screen->fresh = false;
   return fresh;
}

void *lynx_memory(size_t *size)
{
   *size = lynx->mEEPROM->Available() ? (size_t) lynx->mEEPROM->Size() : 0;
   return lynx->mEEPROM->Data();
}

size_t lynx_state(int way, void *data)
{
   LynxState s = {way == 0 ? LynxState::SIZE : way == 1 ? LynxState::SAVE : LynxState::LOAD, (UBYTE *) data, 0};
   lynx->State(s);
   s.part(screen->whole, sizeof screen->whole);
   if (way == 2) screen->fresh = true;
   return s.size;
}
