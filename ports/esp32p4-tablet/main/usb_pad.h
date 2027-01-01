#pragma once
#include "pad.h"
void usb_pad_start(void);
uint32_t usb_pad_held(void);
void usb_pad_status(uint32_t ble);
bool usb_pad_command(const char *line);