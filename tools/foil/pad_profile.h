/* Shared, fixed-size Wasm ABI. No pointers or filesystem paths cross this boundary. */
#pragma once
#include <stdint.h>

enum { PP_BLE, PP_USB, PP_NEXT, PP_SAVE, PP_DELETE, PP_GAME_READ, PP_GAME_SAVE, PP_GAME_DELETE, PP_EXPORT, PP_IMPORT };
enum { PP_KEYS = 23, PP_NONE = 255 };
typedef struct {
    uint8_t id[8];              /* opaque, zero starts enumeration */
    char name[40];              /* user alias */
    uint8_t map[PP_KEYS];       /* source -> FOIL_HOLD bit number, 255 unassigned */
    uint8_t bus, shared, saved; /* shared: no serial available */
    uint8_t deadzone, reserved; /* stick engagement percent: 0 default, 30, 60, 75 */
    uint32_t down;              /* before profile remapping */
    char device[40];
} foil_profile_t;

#ifdef FOIL_IN
/* 1 success, 0 absent/end, -1 SD error, -2 invalid, -3 not authorized, -4 device changed */
FOIL_IN(pad_profile) int foil_pad_profile(int op, foil_profile_t *profile, uint32_t size);
#endif
