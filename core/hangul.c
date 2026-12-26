/*
 * The two-set Hangul composer. A syllable in the making is kept as its parts and written
 * out again after every key, always as one three-byte character at the end of the line:
 * a whole syllable once it has a vowel, the bare jamo before that.
 *
 * Parts are numbered as the compatibility jamo are laid out in Unicode: consonants count
 * from U+3131 (30 of them, the compound finals among them), vowels from U+314F (21, in
 * the same order a syllable counts its medials).
 */
#include "hangul.h"

#include <string.h>

#define CONSONANT_0 0x3131
#define VOWEL_0 0x314f
#define VOWEL_LAST 0x3163
#define SYLLABLE_0 0xac00
#define CHUNK 3 /* bytes of any jamo or syllable in UTF-8 */

/* Where each consonant stands among the 19 initials, or -1 when it cannot begin a syllable. */
static const int8_t LEAD[30] = {0, 1, -1, 2, -1, -1, 3, 4, 5, -1, -1, -1, -1, -1, -1, -1, 6, 7, 8, -1, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};
/* Where each stands among the 27 finals, or 0 when it cannot end one. */
static const int8_t TAIL[30] = {1, 2, 3, 4, 5, 6, 7, 0, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 0, 18, 19, 20, 21, 22, 0, 23, 24, 25, 26, 27};

typedef struct {
    int8_t first, second, both;
} pair_t;

/* Finals made of two keys, and the vowels made of two. */
static const pair_t TAILS[] = {{0, 20, 2},  {3, 23, 4},  {3, 29, 5},  {8, 0, 9},   {8, 16, 10}, {8, 17, 11},
                               {8, 20, 12}, {8, 27, 13}, {8, 28, 14}, {8, 29, 15}, {17, 20, 19}};
static const pair_t VOWELS[] = {{8, 0, 9}, {8, 1, 10}, {8, 20, 11}, {13, 4, 14}, {13, 5, 15}, {13, 20, 16}, {18, 20, 19}};
#define COUNT(a) ((int) (sizeof(a) / sizeof(a)[0]))

static int join(const pair_t *pairs, int count, int first, int second)
{
    for (int i = 0; i < count; i++) {
        if (pairs[i].first == first && pairs[i].second == second) return pairs[i].both;
    }
    return -1;
}

static const pair_t *split(const pair_t *pairs, int count, int both)
{
    for (int i = 0; i < count; i++) {
        if (pairs[i].both == both) return &pairs[i];
    }
    return NULL;
}

bool hangul_composing(const hangul_t *h) { return h->lead >= 0 || h->vowel >= 0; }

void hangul_commit(hangul_t *h)
{
    h->base = (int) strlen(h->text);
    h->lead = h->vowel = h->tail = -1;
}

/* Writes the syllable in the making after the settled text. */
static void show(hangul_t *h)
{
    char *at = h->text + h->base;
    if (!hangul_composing(h)) {
        *at = 0;
        return;
    }
    uint32_t code;
    if (h->lead >= 0 && h->vowel >= 0) {
        code = SYLLABLE_0 + (uint32_t) ((LEAD[h->lead] * 21 + h->vowel) * 28 + (h->tail >= 0 ? TAIL[h->tail] : 0));
    } else {
        code = h->lead >= 0 ? (uint32_t) (CONSONANT_0 + h->lead) : (uint32_t) (VOWEL_0 + h->vowel);
    }
    at[0] = (char) (0xe0 | code >> 12);
    at[1] = (char) (0x80 | (code >> 6 & 63));
    at[2] = (char) (0x80 | (code & 63));
    at[3] = 0;
}

/* The syllable as it is settles, and a new one starts from these parts, if both fit. */
static bool follow(hangul_t *h, int lead, int vowel)
{
    const int settled = h->base + (hangul_composing(h) ? CHUNK : 0);
    if (settled + CHUNK >= h->size) return false;
    show(h);
    h->base = settled;
    h->lead = (int8_t) lead;
    h->vowel = (int8_t) vowel;
    h->tail = -1;
    show(h);
    return true;
}

static bool feed_consonant(hangul_t *h, int c)
{
    int both;
    if (h->lead >= 0 && h->vowel >= 0 && h->tail < 0 && TAIL[c]) {
        h->tail = (int8_t) c;
    } else if (h->tail >= 0 && (both = join(TAILS, COUNT(TAILS), h->tail, c)) >= 0) {
        h->tail = (int8_t) both;
    } else {
        return follow(h, c, -1);
    }
    show(h);
    return true;
}

static bool feed_vowel(hangul_t *h, int v)
{
    int both;
    if (h->lead >= 0 && LEAD[h->lead] >= 0 && h->vowel < 0) {
        h->vowel = (int8_t) v;
    } else if (h->vowel >= 0 && h->tail < 0 && (both = join(VOWELS, COUNT(VOWELS), h->vowel, v)) >= 0) {
        h->vowel = (int8_t) both;
    } else if (h->tail >= 0) {
        /* A vowel after a final takes that final as its own initial; of a final made of
         * two, only the second goes. The old syllable is put back if there is no room. */
        const pair_t *two = split(TAILS, COUNT(TAILS), h->tail);
        const int8_t whole = h->tail;
        h->tail = two ? two->first : -1;
        if (!follow(h, two ? two->second : whole, v)) {
            h->tail = whole;
            return false;
        }
        return true;
    } else {
        return follow(h, -1, v);
    }
    show(h);
    return true;
}

/* Reads one character; 0 when the bytes are not well-formed UTF-8. */
static int read_utf8(const char *s, uint32_t *code)
{
    const unsigned char *b = (const unsigned char *) s;
    const int n = b[0] < 0x80 ? 1 : b[0] >> 5 == 6 ? 2 : b[0] >> 4 == 14 ? 3 : b[0] >> 3 == 30 ? 4 : 0;
    static const uint32_t LEAST[5] = {0, 0, 0x80, 0x800, 0x10000};
    if (!n) return 0;
    uint32_t c = n == 1 ? b[0] : b[0] & (0xff >> (n + 1));
    for (int i = 1; i < n; i++) {
        if (b[i] >> 6 != 2) return 0;
        c = c << 6 | (b[i] & 63);
    }
    if (c < LEAST[n] || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return 0;
    *code = c;
    return n;
}

static int write_utf8(uint32_t c, char out[4])
{
    if (c < 0x80) {
        out[0] = (char) c;
        return 1;
    }
    const int n = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (int i = n - 1; i > 0; i--, c >>= 6) out[i] = (char) (0x80 | (c & 63));
    out[0] = (char) ((0xf00 >> n & 0xff) | c);
    return n;
}

bool hangul_feed(hangul_t *h, uint32_t code)
{
    if (code >= CONSONANT_0 && code < VOWEL_0) return feed_consonant(h, (int) (code - CONSONANT_0));
    if (code >= VOWEL_0 && code <= VOWEL_LAST) return feed_vowel(h, (int) (code - VOWEL_0));
    if (!code || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return false;
    char bytes[4];
    const int n = write_utf8(code, bytes), end = (int) strlen(h->text);
    if (end + n >= h->size) return false;
    memcpy(h->text + end, bytes, (size_t) n);
    h->text[end + n] = 0;
    hangul_commit(h);
    return true;
}

int hangul_type(hangul_t *h, const char *utf8)
{
    int taken = 0;
    uint32_t code;
    for (int n; utf8 && *utf8 && (n = read_utf8(utf8, &code)) > 0 && hangul_feed(h, code); utf8 += n) taken++;
    return taken;
}

bool hangul_back(hangul_t *h)
{
    if (hangul_composing(h)) {
        const pair_t *two;
        if (h->tail >= 0) {
            two = split(TAILS, COUNT(TAILS), h->tail);
            h->tail = two ? two->first : -1;
        } else if (h->vowel >= 0 && (two = split(VOWELS, COUNT(VOWELS), h->vowel)) != NULL) {
            h->vowel = two->first;
        } else if (h->vowel >= 0 && h->lead >= 0) {
            h->vowel = -1;
        } else {
            h->lead = h->vowel = -1;
        }
        show(h);
        return true;
    }
    int end = (int) strlen(h->text);
    if (!end) return false;
    /* Back over the bytes that only continue a character, to the one that starts it. */
    do end--; while (end > 0 && ((unsigned char) h->text[end] >> 6) == 2);
    h->text[end] = 0;
    h->base = end;
    return true;
}

void hangul_start(hangul_t *h, char *buffer, int size, const char *initial)
{
    h->text = buffer;
    h->size = size;
    int end = 0;
    uint32_t code;
    for (int n; initial && initial[end] && (n = read_utf8(initial + end, &code)) > 0 && end + n < size; end += n) {}
    /* The line may be started again from itself, so the copy has to bear an overlap. */
    if (end) memmove(buffer, initial, (size_t) end);
    buffer[end] = 0;
    hangul_commit(h);
}

/* A cut may fall inside a letter; what is left of it goes too. */
void foil_whole_letters(char *text)
{
    size_t n = strlen(text), back = 0;
    while (back < n && back < 3 && ((unsigned char) text[n - 1 - back] & 0xc0) == 0x80) back++;
    if (back == n) return;
    const unsigned char first = (unsigned char) text[n - 1 - back];
    const size_t needs = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc0 ? 1 : 0;
    if (back < needs) text[n - 1 - back] = 0;
}
