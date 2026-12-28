/*
 * Opus in its usual wrapping, Ogg, to the samples the speaker takes. Like rust/sound it is given the stream piece by
 * piece and keeps no file, no thread and no memory of its own. Always 48 kHz and both sides.
 */
#include "music.h"
#ifdef FOIL_MUSIC

#include <string.h>

#include "opus.h"
#include "music_inner.h"

enum { PACKET = 8 * 1024, HEAD = 27, RATE = 48000 };

typedef struct {
    int packets;          /* of the headers, the ones that are behind: two and the sound begins */
    int late;             /* samples at the beginning that are not to be heard */
    uint8_t lace[255];    /* the page: how its packets are cut */
    int laces, at;
    size_t size;          /* of the packet that is being put together */
    bool lost;            /* its beginning is missing, or it is too large: it is passed over */
    uint8_t packet[PACKET];
    int64_t decoder[];    /* aligned for anything */
} state_t;

size_t foil_opus_size(void) { return sizeof(state_t) + (size_t) opus_decoder_get_size(2); }

void foil_opus_start(void *at)
{
    state_t *s = at;
    memset(s, 0, sizeof *s);
    opus_decoder_init((OpusDecoder *) s->decoder, RATE, 2);
}

void foil_opus_jump(void *at)
{
    state_t *s = at;
    opus_decoder_ctl((OpusDecoder *) s->decoder, OPUS_RESET_STATE);
    s->packets = 2; /* the headers are behind */
    s->laces = s->at = s->late = 0;
    s->size = 0;
    s->lost = true;
}

/* A page begins, or whatever stands before one is passed over. 0: more has to arrive. */
static size_t turn_page(state_t *s, const uint8_t *data, size_t size)
{
    size_t from = 0;
    while (from + 4 <= size && memcmp(data + from, "OggS", 4)) from++;
    if (from) return from;
    if (size < HEAD || size < HEAD + (size_t) data[26]) return 0;
    /* A packet goes on only where both pages say so. */
    if (!(data[5] & 1)) s->size = 0, s->lost = false;
    else if (!s->size) s->lost = true;
    s->laces = data[26];
    s->at = 0;
    memcpy(s->lace, data + HEAD, (size_t) s->laces);
    return HEAD + (size_t) s->laces;
}

/* A whole packet: a header or some sound. */
static size_t open_packet(state_t *s, int16_t *out)
{
    if (s->packets < 2) {
        if (!s->packets && (s->size < 19 || memcmp(s->packet, "OpusHead", 8))) return 0;
        if (!s->packets) s->late = s->packet[10] | s->packet[11] << 8;
        s->packets++;
        return 0;
    }
    const int made = opus_decode((OpusDecoder *) s->decoder, s->packet, (opus_int32) s->size, out, MUSIC_MOST / 2, 0);
    if (made <= 0) return 0;
    const int off = s->late < made ? s->late : made;
    s->late -= off;
    if (off) memmove(out, out + off * 2, (size_t) (made - off) * 2 * sizeof *out);
    return (size_t) (made - off);
}

tune_t foil_opus_next(void *at, const uint8_t *data, size_t size, bool ended, int16_t *out)
{
    state_t *s = at;
    tune_t t = {.rate = RATE};
    while (!t.frames) {
        if (s->at >= s->laces) {
            const size_t n = turn_page(s, data + t.used, size - t.used);
            if (!n) break;
            t.used += n;
            continue;
        }
        const size_t n = s->lace[s->at];
        if (size - t.used < n) break;
        s->lost |= s->size + n > PACKET;
        if (!s->lost) memcpy(s->packet + s->size, data + t.used, n), s->size += n;
        t.used += n;
        s->at++;
        if (n == 255) continue;
        if (!s->lost) t.frames = open_packet(s, out);
        else if (s->packets < 2) s->packets++; /* words with a large picture in them */
        s->size = 0;
        s->lost = false;
    }
    if (ended && !t.used && !t.frames) t.used = size;
    return t;
}
#endif
