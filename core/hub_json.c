#include "hub_json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *space(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

/* Past the closing quote of the string that starts at p, or NULL. */
static const char *past_string(const char *p)
{
    for (p++; *p; p++) {
        if (*p == '\\' && p[1]) p++;
        else if (*p == '"') return p + 1;
    }
    return NULL;
}

/* Past the value that starts at p, or NULL when the text ends inside it. No recursion:
   the depth of what a server sends must not decide how much stack is used. */
static const char *past_value(const char *p)
{
    int depth = 0;
    while (*p) {
        if (*p == '"') {
            p = past_string(p);
            if (!p) return NULL;
            if (!depth) return p;
            continue;
        }
        if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') {
            if (!depth) return p;
            if (!--depth) return p + 1;
        } else if (!depth && (*p == ',' || *p == ' ' || *p == '\r' || *p == '\n' || *p == '\t')) return p;
        p++;
    }
    return depth ? NULL : p;
}

const char *foil_json_member(const char *object, const char *key)
{
    if (!object || *(object = space(object)) != '{') return NULL;
    const size_t want = strlen(key);
    const char *p = space(object + 1);
    while (*p == '"') {
        const char *end = past_string(p);
        if (!end) return NULL;
        const bool found = (size_t) (end - p) == want + 2 && !memcmp(p + 1, key, want);
        p = space(end);
        if (*p != ':') return NULL;
        p = space(p + 1);
        if (found) return p;
        p = past_value(p);
        if (!p) return NULL;
        p = space(p);
        if (*p != ',') return NULL;
        p = space(p + 1);
    }
    return NULL;
}

const char *foil_json_first(const char *array)
{
    if (!array || *(array = space(array)) != '[') return NULL;
    const char *p = space(array + 1);
    return *p && *p != ']' ? p : NULL;
}

const char *foil_json_next(const char *element)
{
    const char *p = element ? past_value(element) : NULL;
    if (!p) return NULL;
    p = space(p);
    return *p == ',' ? space(p + 1) : NULL;
}

size_t foil_json_size(const char *value)
{
    const char *end = value ? past_value(value) : NULL;
    return end ? (size_t) (end - value) : 0;
}

bool foil_json_string(const char *value, char *out, size_t size)
{
    out[0] = 0;
    if (!value || *value != '"') return false;
    size_t n = 0;
    for (const char *p = value + 1; *p && *p != '"';) {
        char bytes[4];
        size_t length = 1;
        if (*p == '\\' && p[1] == 'u') {
            char hex[5] = {0};
            strncpy(hex, p + 2, 4);
            if (strlen(hex) != 4) break;
            const unsigned code = (unsigned) strtoul(hex, NULL, 16);
            p += 6;
            /* Surrogate pairs would be emoji, which the fonts cannot draw anyway. */
            if (code >= 0xd800 && code <= 0xdfff) continue;
            if (code < 0x80) bytes[0] = (char) code;
            else if (code < 0x800) {
                bytes[0] = (char) (0xc0 | (code >> 6)), bytes[1] = (char) (0x80 | (code & 63));
                length = 2;
            } else {
                bytes[0] = (char) (0xe0 | (code >> 12)), bytes[1] = (char) (0x80 | ((code >> 6) & 63));
                bytes[2] = (char) (0x80 | (code & 63));
                length = 3;
            }
        } else if (*p == '\\' && p[1]) {
            bytes[0] = p[1] == 'n' || p[1] == 't' || p[1] == 'r' ? ' ' : p[1];
            p += 2;
        } else {
            const unsigned char lead = (unsigned char) *p;
            length = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
            size_t i = 0;
            for (; i < length && *p; i++) bytes[i] = *p++;
            length = i;
        }
        if (n + length >= size) break;
        memcpy(out + n, bytes, length);
        n += length;
    }
    out[n] = 0;
    return true;
}

long long foil_json_number(const char *value) { return value ? strtoll(value, NULL, 10) : 0; }

bool foil_json_true(const char *value) { return value && !strncmp(value, "true", 4); }
