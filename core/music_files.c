/*
 * The music that is on the device itself: files in the folder `music`, beside the games and, when there is a card, also
 * at the top of the card. They are only ever read. What a file says of itself (ID3, or the comments of FLAC and Opus)
 * names the song; one that says nothing goes by its file name.
 */
#include "music.h"
#ifdef FOIL_MUSIC

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "engine.h"
#include "port.h"
#include "music_inner.h"

#if CONFIG_IDF_TARGET_ESP32S3
enum { SONGS_MAX = 400 };
#else
enum { SONGS_MAX = 2000 };
#endif
enum { PATH = 300, DEPTH = 4, FRAMES_MAX = 64, TEXT_MAX = 512, COVER_MAX = 2 * 1024 * 1024, LOOK = 4096 };

typedef char path_t[PATH];
static struct {
    pthread_mutex_t lock;
    path_t *paths;
    int count;
} files = {.lock = PTHREAD_MUTEX_INITIALIZER};

typedef struct {
    foil_song_t *songs;
    path_t *paths;
    int count, room; /* room for so many, and one song more */
} found_t;

static void id_of(const char *path, char *id, size_t size)
{
    uint64_t h = 1469598103934665603ull;
    for (const char *c = path; *c; c++) h = (h ^ (uint8_t) *c) * 1099511628211ull;
    snprintf(id, size, "%016llx", (unsigned long long) h);
}

/* ------------------------------------------------------------------ what a file says of itself */

static uint32_t big(const uint8_t *b) { return (uint32_t) b[0] << 24 | (uint32_t) b[1] << 16 | (uint32_t) b[2] << 8 | b[3]; }
static uint32_t seven(const uint8_t *b) { return (uint32_t) (b[0] & 127) << 21 | (uint32_t) (b[1] & 127) << 14 | (uint32_t) (b[2] & 127) << 7 | (b[3] & 127); }

static bool is_utf8(const uint8_t *text, size_t size)
{
    for (size_t i = 0; i < size;) {
        const uint8_t c = text[i++];
        int more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : -1;
        if (more < 0) return false;
        for (; more; more--) if (i >= size || (text[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}

static size_t put_letter(uint32_t c, char *out, size_t room)
{
    if (c < 0x80 && room > 1) return out[0] = (char) c, 1;
    if (c < 0x800 && room > 2) return out[0] = (char) (0xc0 | c >> 6), out[1] = (char) (0x80 | (c & 63)), 2;
    if (c < 0x10000 && room > 3) return out[0] = (char) (0xe0 | c >> 12), out[1] = (char) (0x80 | (c >> 6 & 63)), out[2] = (char) (0x80 | (c & 63)), 3;
    if (c >= 0x10000 && room > 4) {
        out[0] = (char) (0xf0 | c >> 18), out[1] = (char) (0x80 | (c >> 12 & 63)), out[2] = (char) (0x80 | (c >> 6 & 63)), out[3] = (char) (0x80 | (c & 63));
        return 4;
    }
    return 0;
}

/* A text frame as UTF-8. Left as it was when it is in an old encoding nobody named: the file name is better then. */
static void text_of(const uint8_t *b, size_t size, char *out, size_t room)
{
    if (size < 2) return;
    const uint8_t kind = *b++;
    size--;
    size_t n = 0;
    if (kind == 1 || kind == 2) {
        bool is_big = kind == 2;
        if (size >= 2 && ((b[0] == 0xff && b[1] == 0xfe) || (b[0] == 0xfe && b[1] == 0xff))) is_big = b[0] == 0xfe, b += 2, size -= 2;
        for (size_t i = 0; i + 1 < size; i += 2) {
            uint32_t c = is_big ? (uint32_t) b[i] << 8 | b[i + 1] : (uint32_t) b[i + 1] << 8 | b[i];
            if (!c) break;
            if (c >= 0xd800 && c < 0xdc00 && i + 3 < size) {
                const uint32_t low = is_big ? (uint32_t) b[i + 2] << 8 | b[i + 3] : (uint32_t) b[i + 3] << 8 | b[i + 2];
                c = 0x10000 + ((c - 0xd800) << 10) + ((low - 0xdc00) & 0x3ff);
                i += 2;
            } else if (c >= 0xd800 && c < 0xe000) continue;
            const size_t wrote = put_letter(c, out + n, room - n);
            if (!wrote) break;
            n += wrote;
        }
    } else {
        const uint8_t *end = memchr(b, 0, size);
        if (end) size = (size_t) (end - b);
        if (!size || !is_utf8(b, size)) return;
        n = size < room ? size : room - 1;
        while (n && n < size && (b[n] & 0xc0) == 0x80) n--; /* never half a letter */
        memcpy(out, b, n);
    }
    if (n) out[n] = 0;
}

typedef struct {
    long cover;      /* where the picture's frame begins, 0 for none */
    uint32_t cover_size;
    long sound;      /* where the tag ends */
} tag_t;

/* Goes from frame to frame without reading what it does not need. `song` may be NULL. */
static tag_t read_tag(FILE *f, foil_song_t *song)
{
    static const struct { const char *name; int what; } WHAT[] = {{"TIT2", 1}, {"TT2", 1}, {"TPE1", 2}, {"TP1", 2}, {"APIC", 3}, {"PIC", 3}};
    tag_t t = {0};
    uint8_t head[10], text[TEXT_MAX];
    if (fseek(f, 0, SEEK_SET) || fread(head, 1, 10, f) != 10 || memcmp(head, "ID3", 3)) return t;
    const int version = head[3];
    const long end = 10 + (long) seven(head + 6);
    t.sound = end;
    /* Bytes put in between (0x80) and what comes before the frames (0x40) are rare: such a tag is passed over. */
    if (version < 2 || version > 4 || (head[5] & 0xc0)) return t;
    const int wide = version == 2 ? 6 : 10;
    long at = 10;
    for (int i = 0; i < FRAMES_MAX && at + wide < end; i++) {
        if (fseek(f, at, SEEK_SET) || fread(head, 1, (size_t) wide, f) != (size_t) wide || !head[0]) break;
        const uint32_t size = version == 2 ? (uint32_t) head[3] << 16 | (uint32_t) head[4] << 8 | head[5] : version == 4 ? seven(head + 4) : big(head + 4);
        if (!size || size > (uint32_t) (end - at - wide)) break;
        int what = 0;
        for (size_t k = 0; k < sizeof WHAT / sizeof *WHAT; k++) {
            if (strlen(WHAT[k].name) == (version == 2 ? 3u : 4u) && !memcmp(head, WHAT[k].name, strlen(WHAT[k].name))) what = WHAT[k].what;
        }
        /* Packed or locked frames cannot be read here. */
        const bool plain = version == 2 || !(head[9] & (version == 4 ? 0x0f : 0xc0));
        if (plain && what == 3 && !t.cover) t.cover = at + wide, t.cover_size = size;
        if (plain && song && (what == 1 || what == 2)) {
            const size_t n = fread(text, 1, size < TEXT_MAX ? size : TEXT_MAX, f);
            if (what == 1) text_of(text, n, song->title, sizeof song->title);
            else text_of(text, n, song->artist, sizeof song->artist);
        }
        at += wide + (long) size;
    }
    return t;
}

/* How long it is: from its count of frames, else from how many bits a second its first frame has. */
static int seconds_of(FILE *f, long from, long size)
{
    static const uint16_t RATES[2][15] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
                                          {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};
    static const int HERTZ[3] = {44100, 48000, 32000};
    static FOIL_FAR uint8_t b[LOOK]; /* only the one thread looks */
    if (fseek(f, from, SEEK_SET)) return 0;
    const size_t n = fread(b, 1, sizeof b, f);
    for (size_t i = 0; i + 200 < n; i++) {
        /* Layer three, of any of the three versions. */
        if (b[i] != 0xff || (b[i + 1] & 0xe6) != 0xe2) continue;
        const int version = b[i + 1] >> 3 & 3, rate = b[i + 2] >> 4, hertz = b[i + 2] >> 2 & 3;
        if (version == 1 || rate == 0 || rate == 15 || hertz == 3) continue;
        const bool is_first = version == 3, is_mono = b[i + 3] >> 6 == 3;
        const int a_second = HERTZ[hertz] >> (is_first ? 0 : version == 2 ? 1 : 2), in_frame = is_first ? 1152 : 576;
        const uint8_t *x = b + i + 4 + (is_first ? (is_mono ? 17 : 32) : (is_mono ? 9 : 17));
        if ((!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4)) && (x[7] & 1)) return (int) ((int64_t) big(x + 8) * in_frame / a_second);
        return (int) ((int64_t) (size - from) * 8 / (RATES[is_first ? 0 : 1][rate] * 1000));
    }
    return 0;
}

/* ---- what FLAC and Opus say: the same list of comments, and the same shape of a picture */

static uint32_t small(const uint8_t *b) { return (uint32_t) b[3] << 24 | (uint32_t) b[2] << 16 | (uint32_t) b[1] << 8 | b[0]; }

static bool is_named(const uint8_t *c, uint32_t size, const char *name)
{
    const size_t n = strlen(name);
    return size > n && !strncasecmp((const char *) c, name, n);
}

static void words(const uint8_t *from, uint32_t size, char *out, size_t room)
{
    if (!size || !is_utf8(from, size)) return;
    size_t n = size < room ? size : room - 1;
    while (n && n < size && (from[n] & 0xc0) == 0x80) n--;
    memcpy(out, from, n);
    out[n] = 0;
}

/* Goes over the comments. Says where the packed picture is, NULL for none. */
static const uint8_t *read_comments(const uint8_t *b, size_t size, foil_song_t *song, uint32_t *picture)
{
    const uint8_t *found = NULL;
    if (size < 8 || small(b) > size - 8) return NULL;
    size_t at = 4 + small(b);
    uint32_t count = small(b + at);
    for (at += 4; count-- && at + 4 <= size;) {
        const uint32_t n = small(b + at);
        at += 4;
        if (n > size - at) break;
        if (song && is_named(b + at, n, "TITLE=")) words(b + at + 6, n - 6, song->title, sizeof song->title);
        if (song && is_named(b + at, n, "ARTIST=")) words(b + at + 7, n - 7, song->artist, sizeof song->artist);
        if (!found && is_named(b + at, n, "METADATA_BLOCK_PICTURE=")) found = b + at + 23, *picture = n - 23;
        at += n;
    }
    return found;
}

static int sixty_four(uint8_t c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
}

/* In its place: what comes out is never longer. */
static size_t from_64(const uint8_t *from, size_t size, uint8_t *to)
{
    uint32_t held = 0;
    int bits = 0;
    size_t n = 0;
    for (size_t i = 0; i < size; i++) {
        const int v = sixty_four(from[i]);
        if (v < 0) break;
        held = held << 6 | (uint32_t) v;
        if ((bits += 6) >= 8) to[n++] = (uint8_t) (held >> (bits -= 8));
    }
    return n;
}

/* The second packet of an Opus file, its comments, for foil_big_free(). NULL when it is none, or not Opus. */
static uint8_t *opus_tags(FILE *f, size_t *size, long *sound)
{
    uint8_t head[27 + 255];
    uint8_t *out = NULL;
    /* Once to see how long it is, once to take it. */
    for (int pass = 0; pass < 2; pass++) {
        long at = 0;
        size_t n = 0;
        bool whole = false;
        for (int page = 0; !whole; page++) {
            if (fseek(f, at, SEEK_SET) || fread(head, 1, 27, f) != 27 || memcmp(head, "OggS", 4) || fread(head + 27, 1, head[26], f) != head[26]) return foil_big_free(out), NULL;
            size_t body = 0, mine = 0;
            for (int i = 0; i < head[26]; i++) {
                body += head[27 + i];
                if (whole) continue;
                mine += head[27 + i];
                whole = page && head[27 + i] < 255;
            }
            if (!page) {
                uint8_t is[8];
                if (body < 19 || fread(is, 1, 8, f) != 8 || memcmp(is, "OpusHead", 8)) return NULL;
            } else {
                if (pass && fread(out + n, 1, mine, f) != mine) return foil_big_free(out), NULL;
                n += mine;
            }
            at += 27 + head[26] + (long) body;
            if (n > COVER_MAX) return NULL;
        }
        *size = n;
        *sound = at;
        if (!pass && (n < 16 || !(out = foil_big_alloc(n)))) return NULL;
    }
    if (memcmp(out, "OpusTags", 8)) return foil_big_free(out), NULL;
    return out;
}

/* The last page says how many samples there were. */
static int opus_seconds(FILE *f, long size)
{
    static FOIL_FAR uint8_t b[LOOK];
    for (long end = size; end > 0 && end > size - 80 * 1024; end -= LOOK - 27) {
        const long from = end > LOOK ? end - LOOK : 0;
        if (fseek(f, from, SEEK_SET)) return 0;
        const size_t n = fread(b, 1, (size_t) (end - from), f);
        for (long i = (long) n - 27; i >= 0; i--) {
            if (!memcmp(b + i, "OggS", 4)) return (int) ((small(b + i + 6) | (uint64_t) small(b + i + 10) << 32) / 48000);
        }
    }
    return 0;
}

/* Goes over the blocks before the sound of a FLAC file. The picture is given back for foil_big_free() when `cover` asks. */
static bool read_flac(FILE *f, foil_song_t *song, uint8_t **cover, size_t *cover_size)
{
    uint8_t h[34];
    long at = 4;
    if (fseek(f, 0, SEEK_SET) || fread(h, 1, 4, f) != 4 || memcmp(h, "fLaC", 4)) return false;
    for (bool last = false; !last;) {
        if (fseek(f, at, SEEK_SET) || fread(h, 1, 4, f) != 4) return false;
        last = h[0] & 128;
        const int kind = h[0] & 127;
        const uint32_t size = (uint32_t) h[1] << 16 | (uint32_t) h[2] << 8 | h[3];
        at += 4 + (long) size;
        if (song && kind == 0 && size >= 18 && fread(h, 1, 18, f) == 18) {
            const uint32_t rate = (uint32_t) h[10] << 12 | (uint32_t) h[11] << 4 | h[12] >> 4;
            const uint64_t all = (uint64_t) (h[13] & 15) << 32 | big(h + 14);
            if (rate) song->seconds = (int) (all / rate);
        }
        if (kind == 6 && song) song->cover = true;
        if ((kind == 4 && song) || (kind == 6 && cover && !*cover)) {
            uint8_t *b = size <= COVER_MAX ? foil_big_alloc(size) : NULL;
            uint32_t none;
            const bool whole = b && fread(b, 1, size, f) == size;
            if (whole && kind == 6) {
                *cover = b, *cover_size = size;
                continue;
            }
            if (whole) read_comments(b, size, song, &none);
            foil_big_free(b);
        }
    }
    if (song) song->head = (uint32_t) at;
    return true;
}

/* Where the samples of a WAV file lie, and how many go by in a second. */
static bool read_wav(FILE *f, foil_song_t *song, long size)
{
    uint8_t h[16];
    if (fseek(f, 0, SEEK_SET) || fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    for (long at = 12; at + 8 <= size;) {
        if (fseek(f, at, SEEK_SET) || fread(h, 1, 8, f) != 8) return false;
        const uint32_t n = small(h + 4);
        if (!memcmp(h, "data", 4)) {
            if (!song->a_second) return false;
            song->head = (uint32_t) at + 8;
            song->seconds = (int) ((n < (uint32_t) (size - at - 8) ? n : (uint32_t) (size - at - 8)) / song->a_second);
            return true;
        }
        if (!memcmp(h, "fmt ", 4) && fread(h, 1, 16, f) == 16) {
            song->grain = h[12]; /* no more than eight sides of 32 bits */
            song->a_second = small(h + 4) * song->grain;
        }
        at += 8 + (long) n + (n & 1);
        if (n > (uint32_t) size) return false;
    }
    return false;
}

/* What to do with a file of this name, or -1. */
static int kind_of(const char *name)
{
    static const struct { const char *end; int kind; } ENDS[] = {{".mp3", FOIL_TUNE_MP3}, {".wav", FOIL_TUNE_WAV}, {".flac", FOIL_TUNE_FLAC}, {".opus", FOIL_TUNE_OPUS}, {".ogg", FOIL_TUNE_OPUS}};
    const char *dot = strrchr(name, '.');
    for (size_t i = 0; dot && dot != name && i < sizeof ENDS / sizeof *ENDS; i++) if (!strcasecmp(dot, ENDS[i].end)) return ENDS[i].kind;
    return -1;
}

/* False when it only has the name of a song. */
static bool read_song(FILE *f, foil_song_t *s, long size)
{
    if (s->kind == FOIL_TUNE_WAV) return read_wav(f, s, size);
    if (s->kind == FOIL_TUNE_FLAC) return read_flac(f, s, NULL, NULL);
    if (s->kind == FOIL_TUNE_OPUS) {
        size_t n = 0;
        long sound = 0;
        uint32_t picture = 0;
        uint8_t *tags = opus_tags(f, &n, &sound);
        if (!tags) return false;
        s->cover = read_comments(tags + 8, n - 8, s, &picture) != NULL;
        foil_big_free(tags);
        s->head = (uint32_t) sound;
        s->seconds = opus_seconds(f, size);
        return true;
    }
    const tag_t tag = read_tag(f, s);
    s->cover = tag.cover != 0;
    s->head = (uint32_t) tag.sound;
    s->seconds = seconds_of(f, tag.sound, size);
    return true;
}

/* ------------------------------------------------------------------ looking for them */

/* Takes as much as there are songs, and not as much as there may be: that stayed for good. */
static bool resize(found_t *f, int room)
{
    foil_song_t *songs = foil_big_alloc((size_t) (room + 1) * sizeof *songs);
    path_t *paths = foil_big_alloc((size_t) (room + 1) * sizeof *paths);
    if (!songs || !paths) return foil_big_free(songs), foil_big_free(paths), false;
    if (f->count) {
        memcpy(songs, f->songs, (size_t) f->count * sizeof *songs);
        memcpy(paths, f->paths, (size_t) f->count * sizeof *paths);
    }
    foil_big_free(f->songs);
    foil_big_free(f->paths);
    f->songs = songs, f->paths = paths, f->room = room;
    return true;
}

static void add(found_t *to, const char *path, const char *name, long size)
{
    if (to->count == to->room && !resize(to, to->room * 2 < SONGS_MAX ? to->room * 2 : SONGS_MAX)) return;
    foil_song_t *s = &to->songs[to->count];
    FILE *f = fopen(path, "rb");
    if (!f) return;
    *s = (foil_song_t) {0};
    id_of(path, s->id, sizeof s->id);
    s->kind = (uint8_t) kind_of(name);
    const bool good = read_song(f, s, size);
    fclose(f);
    if (!good) return;
    if (!s->title[0]) snprintf(s->title, sizeof s->title, "%.*s", (int) (strrchr(name, '.') - name), name);
    snprintf(to->paths[to->count++], PATH, "%s", path);
}

static void look(found_t *to, const char *folder, int depth)
{
    DIR *dir = opendir(folder);
    if (!dir) return;
    char *path = malloc(PATH);
    for (const struct dirent *e; path && to->count < SONGS_MAX && (e = readdir(dir));) {
        struct stat st;
        if (e->d_name[0] == '.' || snprintf(path, PATH, "%s/%s", folder, e->d_name) >= PATH || stat(path, &st)) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < DEPTH) look(to, path, depth + 1);
        } else if (kind_of(e->d_name) >= 0) add(to, path, e->d_name, (long) st.st_size);
    }
    free(path);
    closedir(dir);
}

static int by_name(const void *a, const void *b)
{
    const foil_song_t *x = a, *y = b;
    const int artist = strcasecmp(x->artist, y->artist);
    return artist ? artist : strcasecmp(x->title, y->title);
}

/* The songs there are, for foil_big_free(); NULL when there is no memory. */
foil_song_t *music_scan(int *count)
{
    char folder[PATH];
    found_t found = {0};
    *count = 0;
    if (!resize(&found, 32)) return NULL;
    snprintf(folder, sizeof folder, "%s/music", port_data_dir());
    look(&found, folder, 0);
    if (port_card_dir()) {
        snprintf(folder, sizeof folder, "%s/music", port_card_dir());
        look(&found, folder, 0);
        snprintf(folder, sizeof folder, "%s", port_card_dir());
        char *last = strrchr(folder, '/');
        if (last && last != folder) {
            snprintf(last, sizeof folder - (size_t) (last - folder), "/music");
            look(&found, folder, 0);
        }
    }
    qsort(found.songs, (size_t) found.count, sizeof *found.songs, by_name);
    if (found.room > found.count + 8) resize(&found, found.count); /* when there is no memory it stays as it is */
    pthread_mutex_lock(&files.lock);
    path_t *before = files.paths;
    files.paths = found.paths;
    files.count = found.count;
    pthread_mutex_unlock(&files.lock);
    foil_big_free(before);
    *count = found.count;
    return found.songs;
}

/* ------------------------------------------------------------------ one of them */

static bool path_of(const char *id, char path[PATH])
{
    char own[24];
    path[0] = 0;
    pthread_mutex_lock(&files.lock);
    for (int i = 0; i < files.count && !path[0]; i++) {
        id_of(files.paths[i], own, sizeof own);
        if (!strcmp(own, id)) memcpy(path, files.paths[i], PATH);
    }
    pthread_mutex_unlock(&files.lock);
    return path[0] != 0;
}

bool music_named(const char *file, char id[24])
{
    id[0] = 0;
    pthread_mutex_lock(&files.lock);
    for (int i = 0; i < files.count && !id[0]; i++) {
        const char *name = strrchr(files.paths[i], '/');
        if (name && !strcasecmp(name + 1, file)) id_of(files.paths[i], id, 24);
    }
    pthread_mutex_unlock(&files.lock);
    return id[0] != 0;
}

FILE *music_file(const char *id)
{
    char path[PATH];
    return path_of(id, path) ? fopen(path, "rb") : NULL;
}

/* The JPEG in its tag, for foil_big_free(), or NULL. */
uint8_t *music_cover(const char *id, size_t *size)
{
    char path[PATH];
    FILE *f = path_of(id, path) ? fopen(path, "rb") : NULL;
    if (!f) return NULL;
    const int kind = kind_of(path);
    uint8_t *b = NULL;
    size_t n = 0;
    bool whole = false;
    if (kind == FOIL_TUNE_MP3) {
        const tag_t tag = read_tag(f, NULL);
        n = tag.cover_size;
        b = tag.cover && n <= COVER_MAX ? foil_big_alloc(n) : NULL;
        whole = b && !fseek(f, tag.cover, SEEK_SET) && fread(b, 1, n, f) == n;
    } else if (kind == FOIL_TUNE_FLAC) {
        whole = read_flac(f, NULL, &b, &n) && b;
    } else if (kind == FOIL_TUNE_OPUS) {
        long sound;
        uint32_t packed = 0;
        b = opus_tags(f, &n, &sound);
        const uint8_t *picture = b ? read_comments(b + 8, n - 8, NULL, &packed) : NULL;
        n = picture ? from_64(picture, packed, b) : 0;
        whole = n > 0;
    }
    fclose(f);
    /* What kind it is and what it shows stand before the picture; how long that is differs. */
    for (size_t i = 0; whole && i + 3 < n && i < TEXT_MAX; i++) {
        if (b[i] == 0xff && b[i + 1] == 0xd8 && b[i + 2] == 0xff) {
            *size = n - i;
            memmove(b, b + i, *size);
            return b;
        }
    }
    foil_big_free(b);
    return NULL;
}
#endif
