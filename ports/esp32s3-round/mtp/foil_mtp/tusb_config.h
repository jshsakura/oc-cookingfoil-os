/*
 * What TinyUSB is built with: one device, full speed, the MTP class alone.
 *
 * TinyUSB is used as it is, not through Espressif's esp_tinyusb, which has no MTP and
 * builds this file from its own settings.
 */
#pragma once

#ifndef CFG_TUSB_MCU
#error "CFG_TUSB_MCU comes from the tinyusb component"
#endif
/* The test on a PC builds the same class code without a system under it. */
#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_FREERTOS
#endif
#define CFG_TUSB_DEBUG 0

#define CFG_TUD_ENABLED 1
#define CFG_TUD_MAX_SPEED OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE 64

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif
#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

#define CFG_TUD_MTP 1
#define CFG_TUD_CDC 0
#define CFG_TUD_MSC 0
#define CFG_TUD_HID 0
#define CFG_TUD_MIDI 0
#define CFG_TUD_VENDOR 0

/* The one buffer everything passes through, in the internal memory. A folder's list has
 * to fit it whole, four bytes an entry, so this is also the most one folder can show:
 * 507 entries. The library holds 96 games, each with a name file beside it. A multiple
 * of the 64-byte packet. */
#define CFG_TUD_MTP_EP_BUFSIZE 2048
#define CFG_TUD_MTP_EP_CONTROL_BUFSIZE 16

#define CFG_TUD_MTP_DEVICEINFO_EXTENSIONS "microsoft.com: 1.0; "

#define CFG_TUD_MTP_DEVICEINFO_SUPPORTED_OPERATIONS \
    MTP_OP_GET_DEVICE_INFO, MTP_OP_OPEN_SESSION, MTP_OP_CLOSE_SESSION, MTP_OP_GET_STORAGE_IDS, \
    MTP_OP_GET_STORAGE_INFO, MTP_OP_GET_OBJECT_HANDLES, MTP_OP_GET_OBJECT_INFO, MTP_OP_GET_OBJECT, \
    MTP_OP_GET_PARTIAL_OBJECT, MTP_OP_DELETE_OBJECT, MTP_OP_SEND_OBJECT_INFO, MTP_OP_SEND_OBJECT, \
    MTP_OP_MOVE_OBJECT, MTP_OP_RESET_DEVICE, MTP_OP_GET_DEVICE_PROP_DESC, MTP_OP_GET_DEVICE_PROP_VALUE, \
    MTP_OP_GET_OBJECT_PROPS_SUPPORTED, MTP_OP_GET_OBJECT_PROP_DESC, MTP_OP_GET_OBJECT_PROP_VALUE, \
    MTP_OP_SET_OBJECT_PROP_VALUE

/* The list may not be empty. Nothing sends this event yet. */
#define CFG_TUD_MTP_DEVICEINFO_SUPPORTED_EVENTS MTP_EVENT_OBJECT_ADDED

#define CFG_TUD_MTP_DEVICEINFO_SUPPORTED_DEVICE_PROPERTIES MTP_DEV_PROP_DEVICE_FRIENDLY_NAME

/* Games and saves have no MTP format of their own; "undefined" is a plain file to every
 * computer. "Association" is MTP's word for a folder. */
#define CFG_TUD_MTP_DEVICEINFO_CAPTURE_FORMATS MTP_OBJ_FORMAT_UNDEFINED, MTP_OBJ_FORMAT_ASSOCIATION
#define CFG_TUD_MTP_DEVICEINFO_PLAYBACK_FORMATS \
    MTP_OBJ_FORMAT_UNDEFINED, MTP_OBJ_FORMAT_ASSOCIATION, MTP_OBJ_FORMAT_TEXT, MTP_OBJ_FORMAT_PNG
