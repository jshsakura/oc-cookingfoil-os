#include "pad.h"

#include <stdio.h>
#include <string.h>

#include "engine.h"

enum { HAT, ACROSS, ALONG, TRIGGER, KEY_ROW, KEY_LIST };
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

/* As far as two bits of page tell them apart. */
static uint16_t code_of(uint32_t usage)
{
    const uint32_t page = usage >> 16;
    return (uint16_t) ((page == BUTTONS ? FOIL_KEY_BUTTON : page == CONSUMER ? FOIL_KEY_REMOTE : page == KEYBOARD ? FOIL_KEY_BOARD : 0) | (usage & 0x3fff));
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

/* What a field that is always there means, or -1. KEY_ROW is a key of its own. `in` is what the part of the device it belongs to calls itself. */
static int kind_of(uint32_t in, uint32_t usage)
{
    const uint32_t page = usage >> 16, id = usage & 0xffff;
    const bool is_pad = in == 0x10004 || in == 0x10005 || in == 0x10008;
    if (page == BUTTONS) return is_pad && id ? KEY_ROW : -1; /* those of a mouse are no keys of a pad */
    if (page == DESKTOP && id == 0x39) return HAT;
    if (is_pad && page == DESKTOP && id == 0x30) return ACROSS;
    if (is_pad && page == DESKTOP && id == 0x31) return ALONG;
    if (is_pad && page == SIMULATION && (id == 0xc4 || id == 0xc5)) return TRIGGER;
    /* Any key of a keyboard or a remote: one that means nothing here can still be given a meaning. */
    return (page == KEYBOARD || page == CONSUMER) && id ? KEY_ROW : key(page, id) ? KEY_ROW : -1;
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
        /* Physical bounds and units: they say nothing here, but what was named before them still goes for the field after. */
        case 0x34: case 0x44: case 0x54: case 0x64: continue;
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
                if (!g.bits || g.bits > 32) break;
                foil_pad_field_t f = {.map = map, .id = (uint8_t) g.id, .size = (uint8_t) g.bits, .many = 1, .bit = (uint16_t) (report[r].bits + i * g.bits), .low = g.low, .high = g.high};
                if (v & 2) {
                    const uint32_t u = usages ? usage[i < (uint32_t) usages ? i : (uint32_t) usages - 1] : from + i <= to ? from + i : to;
                    const int kind = kind_of(in, u);
                    if (kind < 0) continue;
                    f.kind = (uint8_t) kind;
                    f.first = (uint16_t) u;
                    if (kind == KEY_ROW) {
                        f.first = code_of(u);
                        if (u >> 16 == BUTTONS && (int) (u & 0xffff) > pad->buttons) pad->buttons = (int) (u & 0xffff);
                        /* A keyboard may have a bit for each of its hundred keys: one after the other they are one field. */
                        foil_pad_field_t *last = pad->count > before ? &pad->field[pad->count - 1] : NULL;
                        if (last && last->kind == KEY_ROW && f.size == 1 && last->size == 1 && last->id == f.id && last->bit + last->many == f.bit && last->first + last->many == f.first) {
                            last->many++;
                            continue;
                        }
                    }
                } else {
                    /* A place for the number of whichever key is down. */
                    const uint32_t page = (usages ? usage[0] : from) >> 16;
                    if (usages > 1 || (page != CONSUMER && page != KEYBOARD)) break;
                    f.kind = KEY_LIST;
                    f.first = (uint16_t) ((usages ? usage[0] : from) & 0x3fff) | (page == CONSUMER ? 0x8000 : 0x4000);
                }
                if (pad->count == FOIL_PAD_FIELDS) break;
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

static uint32_t original(const foil_pad_t *pad, uint16_t code)
{
    static const uint16_t PAGES[] = {DESKTOP, KEYBOARD, CONSUMER};
    const uint16_t id = code & ~FOIL_KEY_PAGE;
    return code >> 14 == 3 ? button(id, pad->buttons) : key(PAGES[code >> 14], id);
}

uint32_t foil_pad_sources(const foil_pad_t *pad)
{
    uint32_t sources = 0;
    for (int i = 0; i < pad->count; i++)
        if (pad->field[i].kind <= TRIGGER) sources |= pad->field[i].held;
    for (int i = 0; i < pad->downs; i++) {
        uint16_t code = pad->down[i].code;
        if (code == (FOIL_KEY_BUTTON | 14)) sources |= 1u << 15;
        else if (code == (FOIL_KEY_BUTTON | 15)) sources |= 1u << 16;
        else if (code == (FOIL_KEY_REMOTE | 0xe2)) sources |= 1u << 20;
        else if (code == (FOIL_KEY_REMOTE | 0xea)) sources |= 1u << 21;
        else if (code == (FOIL_KEY_REMOTE | 0xe9)) sources |= 1u << 22;
        else {
            uint32_t h = original(pad, code);
            if (h == FOIL_HOLD_PLAY) sources |= 1u << 17;
            else if (h == FOIL_HOLD_PREV) sources |= 1u << 18;
            else if (h == FOIL_HOLD_NEXT) sources |= 1u << 19;
            else sources |= h & 0x7fff;
        }
    }
    return sources;
}

static uint32_t key_at(const foil_pad_t *pad, uint16_t code)
{
    for (int i = 0; i < pad->keys; i++) if (pad->key[i].code == code) return pad->key[i].held;
    return original(pad, code);
}

typedef struct { uint16_t code[FOIL_PAD_DOWN_MOST]; int count; } downs_t;

/* It is down in this field: what that holds. */
static uint32_t press(foil_pad_t *pad, int field, uint16_t code, const downs_t *before)
{
    bool was = false;
    for (int i = 0; i < before->count; i++) was |= before->code[i] == code;
    if (!was) pad->said = code, pad->says++;
    if (pad->downs < FOIL_PAD_DOWN_MOST) pad->down[pad->downs].code = code, pad->down[pad->downs++].field = (uint8_t) field;
    return key_at(pad, code);
}

static uint32_t bits_at(const uint8_t *report, uint32_t at, int size)
{
    uint32_t raw = 0;
    for (int b = 0; b < size; b++) raw |= (uint32_t) (report[(at + b) / 8] >> (at + b) % 8 & 1) << b;
    return raw;
}

/* Release below engagement to avoid repeated edges near the threshold. */
static uint32_t leaning(const foil_pad_field_t *f, int32_t v, uint32_t less, uint32_t more, int zone)
{
    const int64_t half = ((int64_t) f->high - f->low) / 2, off = (int64_t) v - f->low - half;
    const int press = zone ? zone : 50, release = press * 7 / 10;
    if (off < -half * (f->held & less ? release : press) / 100) return less;
    return off > half * (f->held & more ? release : press) / 100 ? more : 0;
}

/* This report has all of the field in it. */
static bool speaks_of(const foil_pad_field_t *f, uint8_t map, uint8_t id, size_t size)
{
    return f->map == map && f->id == id && (size_t) f->bit + (size_t) f->size * f->many <= size * 8;
}

uint32_t foil_pad_hear(foil_pad_t *pad, uint8_t map, uint8_t id, const uint8_t *report, size_t size)
{
    static const uint8_t HATS[] = {1, 9, 8, 10, 2, 6, 4, 5}; /* up, and on clockwise */
    uint32_t held = 0;
    downs_t before = {.count = pad->downs};
    pad->downs = 0;
    /* What this report speaks of is found anew below; the rest is as it was. */
    for (int i = 0; i < before.count; i++) {
        const foil_pad_field_t *f = &pad->field[pad->down[i].field];
        before.code[i] = pad->down[i].code;
        if (speaks_of(f, map, id, size)) continue;
        pad->down[pad->downs++] = pad->down[i];
    }
    for (int i = 0; i < pad->count; i++) {
        foil_pad_field_t *f = &pad->field[i];
        if (speaks_of(f, map, id, size)) {
            uint32_t raw = bits_at(report, f->bit, f->size);
            if (f->low < 0 && f->size < 32 && raw >> (f->size - 1)) raw |= UINT32_MAX << f->size;
            const int32_t v = (int32_t) raw;
            const int64_t step = (int64_t) v - f->low;
            switch (f->kind) {
            case HAT: f->held = step < 0 || v > f->high ? 0 : f->high - f->low == 3 ? HATS[step * 2] : step < 8 ? HATS[step] : 0; break;
            case ACROSS: f->held = leaning(f, v, FOIL_HOLD_LEFT, FOIL_HOLD_RIGHT, pad->deadzone); break;
            case ALONG: f->held = leaning(f, v, FOIL_HOLD_UP, FOIL_HOLD_DOWN, pad->deadzone); break;
            case TRIGGER: f->held = leaning(f, v, 0, f->first == 0xc4 ? FOIL_HOLD_R2 : FOIL_HOLD_L2, 0); break;
            case KEY_ROW:
                f->held = 0;
                for (int k = 0; k < f->many; k++) if (bits_at(report, f->bit + (uint32_t) k * f->size, f->size)) f->held |= press(pad, i, (uint16_t) (f->first + k), &before);
                break;
            default: {
                const uint32_t usage = (f->first & ~(uint32_t) FOIL_KEY_PAGE) + (uint32_t) step;
                /* The first three numbers of a keyboard say that too many are down. */
                const bool is_key = v && step >= 0 && v <= f->high && usage && usage <= 0x3fff && !((f->first & FOIL_KEY_PAGE) == FOIL_KEY_BOARD && usage < 4);
                f->held = is_key ? press(pad, i, (uint16_t) ((f->first & FOIL_KEY_PAGE) | usage), &before) : 0;
                break;
            }
            }
        }
        held |= f->held;
    }
    return held;
}

bool foil_pad_assign(foil_pad_key_t *key, int *keys, uint16_t code, uint32_t held)
{
    int n = 0;
    for (int i = 0; i < *keys; i++) if (key[i].code != code && key[i].held != held) key[n++] = key[i];
    *keys = n;
    if (!code) return true;
    if (n == FOIL_PAD_KEYS) return false;
    key[(*keys)++] = (foil_pad_key_t) {code, held};
    return true;
}

uint16_t foil_pad_assigned(const foil_pad_key_t *key, int keys, uint32_t held)
{
    for (int i = 0; i < keys; i++) if (key[i].held == held) return key[i].code;
    return 0;
}

void foil_pad_key_name(uint16_t code, char *out, size_t size)
{
    static const struct { uint16_t code; const char *name; } NAMES[] = {
        {FOIL_KEY_BOARD | 0x28, "Enter"}, {FOIL_KEY_BOARD | 0x29, "Esc"}, {FOIL_KEY_BOARD | 0x2a, "Backspace"}, {FOIL_KEY_BOARD | 0x2b, "Tab"}, {FOIL_KEY_BOARD | 0x2c, "Space"},
        {FOIL_KEY_BOARD | 0x4f, "Right"}, {FOIL_KEY_BOARD | 0x50, "Left"}, {FOIL_KEY_BOARD | 0x51, "Down"}, {FOIL_KEY_BOARD | 0x52, "Up"},
        {FOIL_KEY_BOARD | 0xe0, "Ctrl"}, {FOIL_KEY_BOARD | 0xe1, "Shift"}, {FOIL_KEY_BOARD | 0xe2, "Alt"}, {FOIL_KEY_BOARD | 0xe4, "Ctrl"}, {FOIL_KEY_BOARD | 0xe5, "Shift"}, {FOIL_KEY_BOARD | 0xe6, "Alt"},
        {FOIL_KEY_REMOTE | 0xb0, "Play/pause"}, {FOIL_KEY_REMOTE | 0xb1, "Play/pause"}, {FOIL_KEY_REMOTE | 0xcd, "Play/pause"}, {FOIL_KEY_REMOTE | 0xb5, "Next track"}, {FOIL_KEY_REMOTE | 0xb6, "Previous track"},
        {FOIL_KEY_REMOTE | 0xb7, "Stop"}, {FOIL_KEY_REMOTE | 0xe2, "Mute"}, {FOIL_KEY_REMOTE | 0xe9, "Volume up"}, {FOIL_KEY_REMOTE | 0xea, "Volume down"},
        {FOIL_KEY_REMOTE | 0x223, "Home"}, {FOIL_KEY_REMOTE | 0x224, "Back"}, {FOIL_KEY_REMOTE | 0x40, "Menu"},
    };
    const unsigned id = code & ~(unsigned) FOIL_KEY_PAGE, page = code & FOIL_KEY_PAGE;
    for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) if (NAMES[i].code == code) return (void) snprintf(out, size, "%s", NAMES[i].name);
    if (page == FOIL_KEY_BOARD && id >= 0x04 && id <= 0x1d) snprintf(out, size, "%c", (int) ('A' + id - 4));
    else if (page == FOIL_KEY_BOARD && id >= 0x1e && id <= 0x27) snprintf(out, size, "%u", (id - 0x1d) % 10);
    else if (page == FOIL_KEY_BOARD && id >= 0x3a && id <= 0x45) snprintf(out, size, "F%u", id - 0x39);
    else if (page == FOIL_KEY_BUTTON) snprintf(out, size, "Button %u", id);
    else snprintf(out, size, "Key %X", id);
}

size_t foil_pad_air(const uint8_t *data, size_t size)
{
    size_t used = 0;
    while (used < size && data[used]) {
        const size_t span = 1u + data[used];
        if (span > size - used) return 0;
        used += span;
    }
    for (size_t i = used; i < size; i++) if (data[i]) return 0;
    return used;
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
