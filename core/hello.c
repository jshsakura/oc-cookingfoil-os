#include <string.h>

#include "hello.h"

#define HEAD 5

static size_t two(const uint8_t *p) { return (size_t) p[0] << 8 | p[1]; }

/* Where the middle of the name is, or 0. Every length is the sender's word and is held against the end. */
static size_t middle(const uint8_t *in, size_t size)
{
    if (size < HEAD + 4 + 2 + 32 + 1 || in[0] != 0x16 || in[1] != 3 || in[HEAD] != 1 || HEAD + two(in + 3) != size) return 0;
    size_t at = HEAD + 4 + 2 + 32;
    at += 1 + in[at]; /* session */
    if (at + 2 > size) return 0;
    at += 2 + two(in + at); /* ciphers */
    if (at + 1 > size) return 0;
    at += 1 + in[at]; /* compressions */
    if (at + 2 > size) return 0;
    const size_t end = at + 2 + two(in + at);
    if (end > size) return 0;
    for (at += 2; at + 4 <= end; at += 4 + two(in + at + 2)) {
        if (two(in + at)) continue;
        /* the list, the kind, the length, the name */
        const size_t name = at + 4 + 2 + 1 + 2;
        if (name > end || in[name - 3]) return 0;
        const size_t n = two(in + name - 2);
        return n < 2 || name + n > end ? 0 : name + n / 2;
    }
    return 0;
}

size_t hello_cut(const uint8_t *in, size_t size, uint8_t *out)
{
    const size_t cut = middle(in, size);
    if (!cut) return 0;
    const size_t first = cut - HEAD, second = size - cut;
    memcpy(out, in, cut);
    out[3] = (uint8_t) (first >> 8), out[4] = (uint8_t) first;
    memcpy(out + cut, in, 3);
    out[cut + 3] = (uint8_t) (second >> 8), out[cut + 4] = (uint8_t) second;
    memcpy(out + cut + HEAD, in + cut, second);
    return cut;
}
