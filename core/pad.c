#include "pad.h"

#include <string.h>

#include "engine.h"

enum { BUTTON, HAT, ACROSS, ALONG, TRIGGER, ONE_KEY, KEY_LIST };
enum { DESKTOP = 0x01, SIMULATION = 0x02, KEYBOARD = 0x07, BUTTONS = 0x09, CONSUMER = 0x0c };
enum { USAGES = 24, REPORTS = 12, NESTED = 4 };

void foil_pad_forget(foil_pad_t *pad) { memset(pad, 0, sizeof *pad); }

/* The order Android asks for, which has room for keys nobody has; and that of pads with no more than ten. */
static uint32_t button(int n, int all)
{
    static const uint32_t WIDE[] = {FOIL_HOLD_SOUTH, FOIL_HOLD_EAST, 0, FOIL_HOLD_WEST, FOIL_HOLD_NORTH, 0, FOIL_HOLD_L, FOIL_HOLD_R,
                                    FOIL_HOLD_L2, FOIL_HOLD_R2, FOIL_HOLD_SELECT, FOIL_HOLD_START, FOIL_HOLD_HOME};
    static const uint32_t CLOSE[] = {FOIL_HOLD_SOUTH, FOIL_HOLD_EAST, FOIL_HOLD_WEST, FOIL_HOLD_NORTH, FOIL_HOLD_L, FOIL_HOLD_R, FOIL_HOLD_SELECT, FOIL_HOLD_START};
    if (all <= 10) return n >= 1 && n <= 8 ? CLOSE[n - 1] : 0;
    return n >= 1 && n <= 13 ? WIDE[n - 1] : 0;
}

static uint32_t key(uint32_t page, uint32_t usage)
{
    static const struct { uint16_t page, usage; uint32_t held; } KEYS[] = {
        {DESKTOP, 0x90, FOIL_HOLD_UP}, {DESKTOP, 0x91, FOIL_HOLD_DOWN}, {DESKTOP, 0x92, FOIL_HOLD_RIGHT}, {DESKTOP, 0x93, FOIL_HOLD_LEFT},
        {DESKTOP, 0x85, FOIL_HOLD_HOME}, {DESKTOP, 0x3d, FOIL_HOLD_START}, {DESKTOP, 0x3e, FOIL_HOLD_SELECT},
        {CONSUMER, 0x223, FOIL_HOLD_HOME}, {CONSUMER, 0x224, FOIL_HOLD_SELECT}, {CONSUMER, 0x40, FOIL_HOLD_START},
        {CONSUMER, 0x41, FOIL_HOLD_SOUTH}, {CONSUMER, 0x42, FOIL_HOLD_UP}, {CONSUMER, 0x43, FOIL_HOLD_DOWN}, {CONSUMER, 0x44, FOIL_HOLD_LEFT}, {CONSUMER, 0x45, FOIL_HOLD_RIGHT},
        {CONSUMER, 0xb0, FOIL_HOLD_PLAY}, {CONSUMER, 0xb1, FOIL_HOLD_PLAY}, {CONSUMER, 0xcd, FOIL_HOLD_PLAY}, {CONSUMER, 0xb5, FOIL_HOLD_NEXT}, {CONSUMER, 0xb6, FOIL_HOLD_PREV},
        {KEYBOARD, 0x28, FOIL_HOLD_SOUTH}, {KEYBOARD, 0x29, FOIL_HOLD_EAST}, {KEYBOARD, 0x4f, FOIL_HOLD_RIGHT}, {KEYBOARD, 0x50, FOIL_HOLD_LEFT}, {KEYBOARD, 0x51, FOIL_HOLD_DOWN}, {KEYBOARD, 0x52, FOIL_HOLD_UP},
    };
    for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) {
        if (KEYS[i].page == page && KEYS[i].usage == usage) return KEYS[i].held;
    }
    return 0;
}

/* What a field that is always there means, or -1. `in` is what the part of the device it belongs to calls itself. */
static int kind_of(uint32_t in, uint32_t usage)
{
    const uint32_t page = usage >> 16, id = usage & 0xffff;
    const bool is_pad = in == 0x10004 || in == 0x10005 || in == 0x10008;
    if (page == BUTTONS) return is_pad ? BUTTON : -1; /* those of a mouse are no keys of a pad */
    if (page == DESKTOP && id == 0x39) return HAT;
    if (is_pad && page == DESKTOP && id == 0x30) return ACROSS;
    if (is_pad && page == DESKTOP && id == 0x31) return ALONG;
    if (is_pad && page == SIMULATION && (id == 0xc4 || id == 0xc5)) return TRIGGER;
    return key(page, id) ? ONE_KEY : -1;
}

bool foil_pad_learn(foil_pad_t *pad, uint8_t map, const uint8_t *words, size_t size)
{
    struct { uint32_t page, bits, count, id; int32_t low, high; } g = {0}, kept[NESTED];
    struct { uint8_t id; uint32_t bits; } report[REPORTS];
    uint32_t usage[USAGES], from = 0, to = 0, in = 0;
    int usages = 0, reports = 0, depth = 0;
    const int before = pad->count;
    for (size_t at = 0; at < size;) {
        const uint8_t head = words[at++];
        const size_t n = head == 0xfe ? (at < size ? words[at] + 2u : 0) : (head & 3) == 3 ? 4 : head & 3;
        if (n > size - at) break;
        uint32_t v = 0;
        for (size_t i = 0; i < n && i < 4; i++) v |= (uint32_t) words[at + i] << 8 * i;
        at += n;
        if (head == 0xfe) continue;
        const int32_t s = n == 1 ? (int8_t) v : n == 2 ? (int16_t) v : (int32_t) v;
        const uint32_t full = n == 4 ? v : g.page << 16 | v;
        switch (head & 0xfc) {
        case 0x04: g.page = v & 0xffff; continue;
        case 0x14: g.low = s; continue;
        /* 255 in one byte is meant as 255 when nothing here is below zero. */
        case 0x24: g.high = s < g.low ? (int32_t) v : s; continue;
        case 0x74: g.bits = v; continue;
        case 0x84: g.id = v & 0xff; continue;
        case 0x94: g.count = v; continue;
        case 0xa4: if (depth < NESTED) kept[depth] = g; depth++; continue;
        case 0xb4: if (depth && --depth < NESTED) g = kept[depth]; continue;
        case 0x08: if (usages < USAGES) usage[usages++] = full; continue;
        case 0x18: from = full; continue;
        case 0x28: to = full; continue;
        case 0xa0: if (v == 1 && usages) in = usage[0]; break;
        case 0x80: {
            int r = 0;
            while (r < reports && report[r].id != g.id) r++;
            if (r == REPORTS || g.count > 512 || g.bits > 512) return pad->count > before;
            if (r == reports) report[reports].id = (uint8_t) g.id, report[reports++].bits = 0;
            for (uint32_t i = 0; i < g.count && !(v & 1); i++) {
                if (pad->count == FOIL_PAD_FIELDS || !g.bits || g.bits > 32) break;
                foil_pad_field_t f = {.map = map, .id = (uint8_t) g.id, .size = (uint8_t) g.bits, .bit = (uint16_t) (report[r].bits + i * g.bits), .low = g.low, .high = g.high};
                if (v & 2) {
                    const uint32_t u = usages ? usage[i < (uint32_t) usages ? i : (uint32_t) usages - 1] : from + i <= to ? from + i : to;
                    const int kind = kind_of(in, u);
                    if (kind < 0) continue;
                    f.kind = (uint8_t) kind;
                    f.first = (uint16_t) u;
                    f.held = 0;
                    if (kind == ONE_KEY && (u >> 16) == CONSUMER) f.first |= 0x8000;
                    if (kind == ONE_KEY && (u >> 16) == KEYBOARD) f.first |= 0x4000;
                    if (kind == BUTTON && (int) (u & 0xffff) > pad->buttons) pad->buttons = (int) (u & 0xffff);
                } else {
                    /* A place for the number of whichever key is down. */
                    const uint32_t page = (usages ? usage[0] : from) >> 16;
                    if (usages > 1 || (page != CONSUMER && page != KEYBOARD)) break;
                    f.kind = KEY_LIST;
                    f.first = (uint16_t) ((usages ? usage[0] : from) & 0x3fff) | (page == CONSUMER ? 0x8000 : 0x4000);
                }
                pad->field[pad->count++] = f;
            }
            report[r].bits += g.count * g.bits;
            break;
        }
        default: break;
        }
        usages = 0, from = to = 0; /* those were for this one alone */
    }
    return pad->count > before;
}

static uint32_t key_at(uint32_t place) { return key(place & 0x8000 ? CONSUMER : place & 0x4000 ? KEYBOARD : DESKTOP, place & 0x3fff); }

/* Half way out it is pressed, and it stays so until it is a third of the way back in. */
static uint32_t leaning(const foil_pad_field_t *f, int32_t v, uint32_t less, uint32_t more)
{
    const int64_t half = ((int64_t) f->high - f->low) / 2, off = (int64_t) v - f->low - half;
    if (off < -half * (f->held & less ? 35 : 50) / 100) return less;
    return off > half * (f->held & more ? 35 : 50) / 100 ? more : 0;
}

uint32_t foil_pad_hear(foil_pad_t *pad, uint8_t map, uint8_t id, const uint8_t *report, size_t size)
{
    static const uint8_t HATS[] = {1, 9, 8, 10, 2, 6, 4, 5}; /* up, and on clockwise */
    uint32_t held = 0;
    for (int i = 0; i < pad->count; i++) {
        foil_pad_field_t *f = &pad->field[i];
        if (f->map == map && f->id == id && f->bit + f->size <= size * 8) {
            uint32_t raw = 0;
            for (int b = 0; b < f->size; b++) raw |= (uint32_t) (report[(f->bit + b) / 8] >> (f->bit + b) % 8 & 1) << b;
            if (f->low < 0 && f->size < 32 && raw >> (f->size - 1)) raw |= UINT32_MAX << f->size;
            const int32_t v = (int32_t) raw;
            const int64_t step = (int64_t) v - f->low;
            switch (f->kind) {
            case BUTTON: f->held = v ? button(f->first, pad->buttons) : 0; break;
            case HAT: f->held = step < 0 || v > f->high ? 0 : f->high - f->low == 3 ? HATS[step * 2] : step < 8 ? HATS[step] : 0; break;
            case ACROSS: f->held = leaning(f, v, FOIL_HOLD_LEFT, FOIL_HOLD_RIGHT); break;
            case ALONG: f->held = leaning(f, v, FOIL_HOLD_UP, FOIL_HOLD_DOWN); break;
            case TRIGGER: f->held = leaning(f, v, 0, f->first == 0xc4 ? FOIL_HOLD_R2 : FOIL_HOLD_L2); break;
            case ONE_KEY: f->held = v ? key_at(f->first) : 0; break;
            default: f->held = v && step >= 0 && v <= f->high ? key_at(f->first + (uint32_t) step) : 0; break;
            }
        }
        held |= f->held;
    }
    return held;
}

uint32_t foil_pad_game(uint32_t held)
{
    static const uint16_t KEYS[] = {FOIL_PAD_UP, FOIL_PAD_DOWN, FOIL_PAD_LEFT, FOIL_PAD_RIGHT, FOIL_PAD_B, FOIL_PAD_A, FOIL_PAD_Y, FOIL_PAD_X,
                                    FOIL_PAD_L, FOIL_PAD_R, FOIL_PAD_L, FOIL_PAD_R, FOIL_PAD_SELECT, FOIL_PAD_START};
    uint32_t pad = 0;
    for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) {
        if (held >> i & 1) pad |= KEYS[i];
    }
    return pad;
}
