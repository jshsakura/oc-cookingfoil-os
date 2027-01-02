#pragma once
#include "pad.h"

static inline unsigned usb_word(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

/* Separate engage and release thresholds for the stick. */
static inline unsigned usb_axis(int v, unsigned old, unsigned neg, unsigned pos, int zone) {
    const int press = zone ? zone * 32768 / 100 : 15000;
    const int release = zone ? press * 7 / 10 : 9000;
    if (v > ((old & pos) ? release : press)) return pos;
    if (v < -((old & neg) ? release : press)) return neg;
    return 0;
}

static inline unsigned usb_y04(const uint8_t *p, int n, unsigned *stick, unsigned old, int zone) {
    if (n != 20 || p[0] != 0 || p[1] != 20) return old;
    unsigned b = usb_word(p+2);
    *stick = usb_axis((int16_t)usb_word(p+6), *stick, FOIL_HOLD_LEFT, FOIL_HOLD_RIGHT, zone) |
             usb_axis((int16_t)usb_word(p+8), *stick, FOIL_HOLD_DOWN, FOIL_HOLD_UP, zone);
    unsigned h = (b & 15) | ((b >> 8) & 0xf0) | (b & 0x300);
    if (b & 0x10) h |= FOIL_HOLD_START;
    if (b & 0x20) h |= FOIL_HOLD_SELECT;
    if (b & 0x400) h |= FOIL_HOLD_HOME;
    if (p[4] > 30) h |= FOIL_HOLD_L2; /* Y04 C */
    if (p[5] > 30) h |= FOIL_HOLD_R2; /* Y04 Z */
    return h | *stick;
}

/* Only a joystick or gamepad application collection, never a boot keyboard. */
static inline bool usb_game_descriptor(const uint8_t *p, size_t len) {
    unsigned page=0, usage=0;
    bool game=false;
    while (len) {
        unsigned tag=*p++, n=(tag & 3)==3 ? 4 : tag & 3;
        if (tag==0xfe || n>--len) return false;
        unsigned v=0;
        for (unsigned i=0;i<n;i++) v|=(unsigned)p[i]<<(8*i);
        if ((tag & 252)==4) page=v;
        if ((tag & 252)==8) usage=n==4?v:(page<<16)|v;
        if ((tag & 252)==160 && v==1) {
            if (usage!=0x10004 && usage!=0x10005) return false;
            game=true;
        }
        if ((tag & 12)==0) usage=0;
        p+=n; len-=n;
    }
    return game;
}