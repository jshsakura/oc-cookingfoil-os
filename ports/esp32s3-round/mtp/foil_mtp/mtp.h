/*
 * The device's data folder, handed to a computer as an MTP device over USB.
 *
 * MTP works on files, not on the flash underneath: the computer asks for a file or sends
 * one and the device does the reading and writing through its own file system. So a game
 * can keep running and saving while the cable is in, which a USB drive would not allow.
 *
 * The chip has one USB port and two things that want it. Until foil_mtp_start() the port
 * is the serial line that flashing and the test commands use. After it the port is the
 * file device, until foil_mtp_stop() or a restart. When to do which is main/mtp_hook.h.
 */
#pragma once

#include <stdbool.h>

/* Turns the USB port into the file device. False when it could not; the serial line is
 * then still there. Call from the interface thread. */
bool foil_mtp_start(void);
bool foil_mtp_active(void);
/* Gives the port back to the serial line, a moment later. */
void foil_mtp_stop(void);

/* True once after the computer added, replaced, renamed or removed files and has been
 * quiet for a moment since. Safe from any thread; the answer is meant for one caller. */
bool foil_mtp_changed(void);

/* Between the two source files. */
bool mtp_store_open(void);
/* The cable went, or the computer started over: whatever was half done is dropped. */
void mtp_store_reset(void);
/* The same letters the USB descriptors give as the serial number. */
const char *mtp_serial(void);
