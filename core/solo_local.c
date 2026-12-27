/*
 * The music that is on the device itself: MP3 files in the folder `music`, beside the games and, when there is a
 * card, also at the top of the card. They are only ever read. What a file says of itself (ID3) names the song; one
 * that says nothing goes by its file name.
 */
#ifdef FOIL_TABLET

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "engine.h"
#include "port.h"
#include "solo_inner.h"

enum { SONGS_MAX = 2000, PATH = 300, DEPTH = 4, FRAMES_MAX = 64, TEXT_MAX = 512, COVER_MAX = 2 * 1024 * 1024, LOOK = 4096 };

typedef char path_t[PATH];
static struct {
    pthread_mutex_t lock;
    path_t *paths;
    int count;
} files = {.lock = PTHREAD_MUTEX_INITIALIZER};

typedef struct {
    foil_song_t *songs;
    path_t *paths;
    int count;
} found_t;

static void id_of(const char *path, char *id, size_t size)
{
    uint64_t h = 1469598103934665603ull;
    for (const char *c = path; *c; c++) h = (h ^ (uint8_t) *c) * 1099511628211ull;
    snprintf(id, size, "@%016llx", (unsigned long long) h);
}
bool solo_is_local(const char *id) { return id[0] == '@'; }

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
    static uint8_t b[LOOK]; /* only the one thread looks */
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

/* ------------------------------------------------------------------ looking for them */

static void add(found_t *to, const char *path, const char *name, long size)
{
    foil_song_t *s = &to->songs[to->count];
    FILE *f = fopen(path, "rb");
    if (!f) return;
    *s = (foil_song_t) {0};
    id_of(path, s->id, sizeof s->id);
    const tag_t tag = read_tag(f, s);
    s->cover = tag.cover != 0;
    s->seconds = seconds_of(f, tag.sound, size);
    fclose(f);
    if (!s->title[0]) snprintf(s->title, sizeof s->title, "%.*s", (int) (strlen(name) - 4), name);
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
        const size_t n = strlen(e->d_name);
        if (S_ISDIR(st.st_mode)) {
            if (depth < DEPTH) look(to, path, depth + 1);
        } else if (n > 4 && !strcasecmp(e->d_name + n - 4, ".mp3")) add(to, path, e->d_name, (long) st.st_size);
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
foil_song_t *solo_local_scan(int *count)
{
    char folder[PATH];
    found_t found = {.songs = foil_big_alloc((SONGS_MAX + 1) * sizeof(foil_song_t)), .paths = foil_big_alloc(SONGS_MAX * sizeof(path_t))};
    *count = 0;
    if (!found.songs || !found.paths) {
        foil_big_free(found.songs);
        foil_big_free(found.paths);
        return NULL;
    }
    snprintf(folder, sizeof folder, "%s/music", port_data_dir());
    look(&found, folder, 0);
    if (port_on_card()) {
        snprintf(folder, sizeof folder, "%s", port_data_dir());
        char *last = strrchr(folder, '/');
        if (last && last != folder) {
            snprintf(last, sizeof folder - (size_t) (last - folder), "/music");
            look(&found, folder, 0);
        }
    }
    qsort(found.songs, (size_t) found.count, sizeof *found.songs, by_name);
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

FILE *solo_local_open(const char *id)
{
    char own[24], path[PATH] = "";
    pthread_mutex_lock(&files.lock);
    for (int i = 0; i < files.count && !path[0]; i++) {
        id_of(files.paths[i], own, sizeof own);
        if (!strcmp(own, id)) memcpy(path, files.paths[i], PATH);
    }
    pthread_mutex_unlock(&files.lock);
    return path[0] ? fopen(path, "rb") : NULL;
}

/* The JPEG in its tag, for foil_big_free(), or NULL. */
uint8_t *solo_local_cover(const char *id, size_t *size)
{
    FILE *f = solo_local_open(id);
    if (!f) return NULL;
    const tag_t tag = read_tag(f, NULL);
    uint8_t *b = tag.cover && tag.cover_size <= COVER_MAX ? foil_big_alloc(tag.cover_size) : NULL;
    const bool whole = b && !fseek(f, tag.cover, SEEK_SET) && fread(b, 1, tag.cover_size, f) == tag.cover_size;
    fclose(f);
    /* What kind it is and what it shows stand before the picture; how long that is differs. */
    for (size_t i = 0; whole && i + 3 < tag.cover_size && i < TEXT_MAX; i++) {
        if (b[i] == 0xff && b[i + 1] == 0xd8 && b[i + 2] == 0xff) {
            *size = tag.cover_size - i;
            memmove(b, b + i, *size);
            return b;
        }
    }
    foil_big_free(b);
    return NULL;
}
#endif
