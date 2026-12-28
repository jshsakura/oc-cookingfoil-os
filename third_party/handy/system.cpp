//
// Copyright (c) 2004 K. Wilkins
//
// This software is provided 'as-is', without any express or implied warranty.
// In no event will the authors be held liable for any damages arising from
// the use of this software.
//
// Permission is granted to anyone to use this software for any purpose,
// including commercial applications, and to alter it and redistribute it
// freely, subject to the following restrictions:
//
// 1. The origin of this software must not be misrepresented; you must not
//    claim that you wrote the original software. If you use this software
//    in a product, an acknowledgment in the product documentation would be
//    appreciated but is not required.
//
// 2. Altered source versions must be plainly marked as such, and must not
//    be misrepresented as being the original software.
//
// 3. This notice may not be removed or altered from any source distribution.
//

//////////////////////////////////////////////////////////////////////////////
//                       Handy - An Atari Lynx Emulator                     //
//                          Copyright (c) 1996,1997                         //
//                                 K. Wilkins                               //
//////////////////////////////////////////////////////////////////////////////
// System object class                                                      //
//////////////////////////////////////////////////////////////////////////////
//                                                                          //
// This class provides the glue to bind of of the emulation objects         //
// together via peek/poke handlers and pass thru interfaces to lower        //
// objects, all control of the emulator is done via this class. Update()    //
// does most of the work and each call emulates one CPU instruction and     //
// updates all of the relevant hardware if required. It must be remembered  //
// that if that instruction involves setting SPRGO then, it will cause a    //
// sprite painting operation and then a corresponding update of all of the  //
// hardware which will usually involve recursive calls to Update, see       //
// Mikey SPRGO code for more details.                                       //
//                                                                          //
//    K. Wilkins                                                            //
// August 1997                                                              //
//                                                                          //
//////////////////////////////////////////////////////////////////////////////
// Revision History:                                                        //
// -----------------                                                        //
//                                                                          //
// 01Aug1997 KW Document header added & class documented.                   //
//                                                                          //
//////////////////////////////////////////////////////////////////////////////

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "system.h"

//
// Define the global variable list
//
ULONG   gSystemCycleCount=0;
ULONG   gNextTimerEvent=0;
ULONG   gCPUWakeupTime=0;
ULONG   gIRQEntryCycle=0;
ULONG   gCPUBootAddress=0;
ULONG   gSystemIRQ=FALSE;
ULONG   gSystemNMI=FALSE;
ULONG   gSystemCPUSleep=FALSE;
ULONG   gSystemCPUSleep_Saved=FALSE;
ULONG   gSystemHalt=FALSE;
ULONG   gTimerCount=0;

ULONG   gAudioEnabled=FALSE;
SWORD   *gAudioBuffer;//[HANDY_AUDIO_BUFFER_SIZE];
ULONG   gAudioBufferPointer=0;
ULONG   gAudioLastUpdateCycle=0;
UBYTE   *gPrimaryFrameBuffer=NULL;


extern void lynx_decrypt(unsigned char * result, const unsigned char * encrypted, const int length);

CSystem::CSystem(const UBYTE* filedata, ULONG filesize)
{
   Init(filedata, filesize);
}

void CSystem::Init(const UBYTE* filedata, ULONG filesize)
{
   // Now try and determine the filetype we have opened
   if (!filedata || filesize < 16) {
      mFileType = HANDY_FILETYPE_ILLEGAL;
      mCart = new CCart(0, 0);
      mRam = new CRam(0, 0);
   } else if (!memcmp(filedata + 6, "BS93", 4)) {
      mFileType = HANDY_FILETYPE_HOMEBREW;
      mCart = new CCart(0, 0);
      mRam = new CRam(filedata, filesize);
   } else {
      mFileType = memcmp(filedata, "LYNX", 4) ? HANDY_FILETYPE_RAW : HANDY_FILETYPE_LNX;
      mCart = new CCart(filedata, filesize);
      mRam = new CRam(0, 0);
   }

   // Setup BIOS
   memset(mBiosRom, 0x88, sizeof(mBiosRom));
   mBiosRom[0x00] = 0x8d;
   mBiosRom[0x01] = 0x97;
   mBiosRom[0x02] = 0xfd;
   mBiosRom[0x03] = 0x60; // RTS
   mBiosRom[0x19] = 0x8d;
   mBiosRom[0x1A] = 0x97;
   mBiosRom[0x1B] = 0xfd;
   mBiosRom[0x4A] = 0x8d;
   mBiosRom[0x4B] = 0x97;
   mBiosRom[0x4C] = 0xfd;
   mBiosRom[0x180] = 0x8d;
   mBiosRom[0x181] = 0x97;
   mBiosRom[0x182] = 0xfd;

   // Vectors
   mBiosVectors[0] = 0x00;
   mBiosVectors[1] = 0x30;
   mBiosVectors[2] = 0x80;
   mBiosVectors[3] = 0xFF;
   mBiosVectors[4] = 0x80;
   mBiosVectors[5] = 0xFF;

   mRamPointer = mRam->GetRamPointer();
   mMemMapReg = 0x00;

   mCycleCountBreakpoint = 0xffffffff;
   mpDebugCallback = NULL;
   mDebugCallbackObject = 0;

   mMikie = new CMikie(*this);
   mSusie = new CSusie(*this);
   mCpu = new C65C02(*this);
   mEEPROM = new CEEPROM(mCart->CartGetEEPROMType());

   // Now init is complete do a reset, this will cause many things to be reset twice
   // but what the hell, who cares, I don't.....

   Reset();
}

CSystem::~CSystem()
{
   // Cleanup all our objects

   if(mEEPROM!=NULL) delete mEEPROM;
   if(mCart!=NULL) delete mCart;
   if(mRam!=NULL) delete mRam;
   if(mCpu!=NULL) delete mCpu;
   if(mMikie!=NULL) delete mMikie;
   if(mSusie!=NULL) delete mSusie;
}

void CSystem::HLE_BIOS_FE00(void)
{
    // Select Block in A
    C6502_REGS regs;
    mCpu->GetRegs(regs);
    mCart->SetShifterValue(regs.A);
    // we just put an RTS behind in fake ROM!
}

void CSystem::HLE_BIOS_FE19(void)
{
   // (not) initial jump from reset vector
   // Clear full 64k memory!
   memset(mRamPointer, 0x00, RAM_SIZE);

   // The boot ROM leaves the screen and its two timers running, and small programs count on that
   mMikie->PresetForHomebrew();
   mMikie->Poke(0xfd94,0x00);
   mMikie->Poke(0xfd95,0x20); // the picture at 2000
   mSusie->Poke(0xfc83,0xf3);
   mSusie->Poke(0xfc90,0x01);
   mSusie->Poke(0xfc09,0x20); // and the sprites go there
   for (int i = 1; i < 15; i++) mMikie->Poke(0xfda0+i,0xff), mMikie->Poke(0xfdb0+i,0xff);
   mMemMapReg=0x08;

   // Set Load adresse to $200 ($05,$06)
   Poke_CPU(0x0005,0x00);
   Poke_CPU(0x0006,0x02);
   // Call to $FE00
   mCart->SetShifterValue(0);
   // Fallthrough $FE4A
   HLE_BIOS_FE4A();
}

void CSystem::HLE_BIOS_FE4A(void)
{
   UWORD addr=PeekW_CPU(0x0005);

   // Load from Cart (loader blocks)
   unsigned char buff[256];// maximum 5 blocks
   unsigned char res[256];

   buff[0]=mCart->Peek0();
   int blockcount = 0x100 -  buff[0];
   if (blockcount > 5) { blockcount = 5; buff[0] = 0x100 - 5; } // no cart; its own test comes next

   for (int i = 1; i < 1+51*blockcount; ++i) { // first encrypted loader
      buff[i] = mCart->Peek0();
   }

   lynx_decrypt(res, buff, 51);

   for (int i = 0; i < 50*blockcount; ++i) {
      Poke_CPU(addr++, res[i]);
   }

   // Load Block(s), decode to ($05,$06)
   // jmp $200

   C6502_REGS regs;
   mCpu->GetRegs(regs);
   regs.A=regs.X=0;
   regs.Y=2;
   regs.PC=0x0200;
   mCpu->SetRegs(regs);
}

void CSystem::HLE_BIOS_FF80(void)
{
    // initial jump from reset vector ... calls FE19
    HLE_BIOS_FE19();
}

void CSystem::Reset(void)
{
   gSystemCycleCount=0;
   gNextTimerEvent=0;
   gCPUBootAddress=0;
   gSystemIRQ=FALSE;
   gSystemNMI=FALSE;
   gSystemCPUSleep=FALSE;
   gSystemHalt=FALSE;


   gTimerCount=0;

   gAudioBufferPointer=0;
   gAudioLastUpdateCycle=0;
   //	memset(gAudioBuffer,128,HANDY_AUDIO_BUFFER_SIZE); // only for unsigned 8bit
   // memset(gAudioBuffer,0,HANDY_AUDIO_BUFFER_SIZE); // for unsigned 8/16 bit

#ifdef _LYNXDBG
   gSystemHalt=TRUE;
#endif

   mCart->Reset();
   mEEPROM->Reset();
   mRam->Reset();
   mMikie->Reset();
   mSusie->Reset();
   mCpu->Reset();

   // Homebrew hashup
   if(mFileType==HANDY_FILETYPE_HOMEBREW) {
      mMikie->PresetForHomebrew();
      C6502_REGS regs;
      mCpu->GetRegs(regs);
      regs.PC=(UWORD)gCPUBootAddress;
      mCpu->SetRegs(regs);
   }
}

void CSystem::State(LynxState &s)
{
   ULONG *const own[] = {&gSystemCycleCount, &gNextTimerEvent, &gCPUWakeupTime, &gIRQEntryCycle, &gCPUBootAddress, &gSystemIRQ, &gSystemNMI,
      &gSystemCPUSleep, &gSystemCPUSleep_Saved, &gSystemHalt, &gTimerCount, &gAudioLastUpdateCycle};
   for (ULONG *one : own) s.part(one, sizeof *one);
   s.part(&mMemMapReg, 1);
   mCart->State(s);
   mRam->State(s);
   mMikie->State(s);
   mSusie->State(s);
   mCpu->State(s);
   mEEPROM->State(s);
}

ULONG CSystem::Run(ULONG cycles)
{
   ULONG done = 0;

   // A machine that sleeps and will not be woken stops here too
   for (ULONG steps = 0; done < cycles && steps < 1000000; steps++)
   {
      const ULONG was = gSystemCycleCount;

      if(gSystemCycleCount>=gNextTimerEvent) mMikie->Update();
      if(gSystemCycleCount<was) done += 0x80000000; // Update() keeps the count from running over

      mCpu->Update();
      if(gSystemCPUSleep && gSystemCycleCount<gNextTimerEvent) {
         gSystemCycleCount=gNextTimerEvent-gSystemCycleCount<cycles ? gNextTimerEvent : gSystemCycleCount+cycles;
      }
      done += gSystemCycleCount-was;
   }
   return done;
}

#ifdef _LYNXDBG

void CSystem::DebugTrace(int address)
{
   char message[1024+1];
   int count=0;

   log_printf(message,"%08x - DebugTrace(): ",gSystemCycleCount);
   count=strlen(message);

   if(address) {
      if(address==0xffff) {
         C6502_REGS regs;
         char linetext[1024];
         // Register dump
         mCpu->GetRegs(regs);
         log_printf(linetext,"PC=$%04x SP=$%02x PS=0x%02x A=0x%02x X=0x%02x Y=0x%02x",regs.PC,regs.SP, regs.PS,regs.A,regs.X,regs.Y);
         strcat(message,linetext);
         count=strlen(message);
      } else {
         // The RAM address contents should be dumped to an open debug file in this function
         do {
            message[count++]=Peek_RAM(address);
         } while(count<1024 && Peek_RAM(address++)!=0);
      }
   } else {
      strcat(message,"CPU Breakpoint");
      count=strlen(message);
   }
   message[count]=0;

   // Callback to dump the message
   if(mpDebugCallback) {
      (*mpDebugCallback)(mDebugCallbackObject,message);
   }
}

void CSystem::DebugSetCallback(void (*function)(ULONG objref,char *message),ULONG objref)
{
   mDebugCallbackObject=objref;
   mpDebugCallback=function;
}

#endif
