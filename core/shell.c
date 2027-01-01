/*
 * The shell session of shell.h: one thread that connects, asks about the host key, logs
 * in and then carries bytes between two queues and whatever link the port chose.
 */
#include "shell.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ed25519.h"
#include "port.h"
#include "shell_link.h"

#define IN_SIZE 8192
#define OUT_SIZE 1024
#define KNOWN_MAX 16384
#define FINGERPRINT 50 /* "SHA256:" and 43 characters */

typedef struct {
    uint8_t *bytes;
    int size, start, count;
} queue_t;

enum { NOT_ANSWERED, TRUSTED, NOT_TRUSTED };

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
/* Under the lock: the queues, and `running` together with the step to IDLE. */
static queue_t in, out;
static bool running;

static atomic_int state = FOIL_SHELL_IDLE, error = FOIL_SHELL_OK, trust = NOT_ANSWERED;
static atomic_bool stop, key_changed;
static atomic_int new_cols, new_rows;

/* Written by foil_shell_open() before the thread starts and read only by the thread,
   apart from the fingerprint, which is complete before the state says to show it. */
static FOIL_FAR struct {
    const foil_shell_link_t *link;
    char host[128], user[64], password[128];
    int port, cols, rows;
    char fingerprint[FINGERPRINT + 1];
} job;

/* ------------------------------------------------------------------ queues */

static int queue_put(queue_t *q, const uint8_t *bytes, int count)
{
    if (!q->bytes) return 0;
    if (count > q->size - q->count) count = q->size - q->count;
    for (int i = 0; i < count; i++) q->bytes[(q->start + q->count + i) % q->size] = bytes[i];
    q->count += count;
    return count;
}

static int queue_peek(const queue_t *q, uint8_t *bytes, int max)
{
    const int count = max < q->count ? max : q->count;
    for (int i = 0; i < count; i++) bytes[i] = q->bytes[(q->start + i) % q->size];
    return count;
}

static void queue_drop(queue_t *q, int count)
{
    q->start = (q->start + count) % q->size;
    q->count -= count;
}

static bool queue_make(queue_t *q, int size)
{
    if (!q->bytes) q->bytes = malloc((size_t) size);
    q->size = size, q->start = q->count = 0;
    return q->bytes != NULL;
}

static void queue_free(queue_t *q)
{
    free(q->bytes);
    *q = (queue_t) {0};
}

/* ------------------------------------------------------------------ known hosts */

static void known_path(char *out, size_t size, bool folder)
{
    snprintf(out, size, folder ? "%s/shell" : "%s/shell/known", port_home_dir());
}

/* The whole file as text, "" when there is none. The caller frees it. */
static char *known_read(void)
{
    char path[300];
    known_path(path, sizeof path, false);
    char *text = calloc(1, KNOWN_MAX + 1);
    if (!text) return NULL;
    FILE *file = fopen(path, "rb");
    if (file) {
        const size_t n = fread(text, 1, KNOWN_MAX, file);
        text[n] = 0;
        fclose(file);
    }
    return text;
}

/* The line of `name` in `text`, where a line is "host:port fingerprint". */
static const char *known_line(const char *text, const char *name)
{
    const size_t length = strlen(name);
    for (const char *line = text; line && *line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        if (!strncmp(line, name, length) && line[length] == ' ') return line + length + 1;
    }
    return NULL;
}

/* Keeps `fingerprint` as the one key of `name`. */
static bool known_keep(const char *name, const char *fingerprint)
{
    char path[300];
    char *text = known_read();
    if (!text) return false;
    known_path(path, sizeof path, true);
    mkdir(path, 0777);
    known_path(path, sizeof path, false);
    FILE *file = fopen(path, "wb");
    if (!file) {
        free(text);
        return false;
    }
    const size_t length = strlen(name);
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        const size_t size = end ? (size_t) (end - line) + 1 : strlen(line);
        const bool same_host = !strncmp(line, name, length) && line[length] == ' ';
        if (!same_host && size > 1) {
            fwrite(line, 1, size, file);
            if (!end) fputc('\n', file);
        }
        line += size;
    }
    fprintf(file, "%s %s\n", name, fingerprint);
    const bool written = !ferror(file);
    free(text);
    return fclose(file) == 0 && written;
}

/* The hash as OpenSSH prints it: base64 without the padding. */
static void fingerprint_of(const uint8_t hash[32], char out[FINGERPRINT + 1])
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *at = out + sprintf(out, "SHA256:");
    for (int i = 0; i < 32; i += 3) {
        const uint32_t three = (uint32_t) hash[i] << 16 | (i + 1 < 32 ? hash[i + 1] << 8 : 0) | (i + 2 < 32 ? hash[i + 2] : 0);
        *at++ = letters[three >> 18];
        *at++ = letters[three >> 12 & 63];
        if (i + 1 < 32) *at++ = letters[three >> 6 & 63];
        if (i + 2 < 32) *at++ = letters[three & 63];
    }
    *at = 0;
}

/* ------------------------------------------------------------------ the key of this device */

static struct {
    bool ready;
    uint8_t seed[32], public[32];
} mine;

static bool make_key(void)
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    char path[300];
    pthread_mutex_lock(&one);
    if (!mine.ready) {
        snprintf(path, sizeof path, "%s/shell/key", port_home_dir());
        FILE *file = fopen(path, "rb");
        bool good = file && fread(mine.seed, 1, sizeof mine.seed, file) == sizeof mine.seed;
        if (file) fclose(file);
        if (!good) {
            char folder[300];
            known_path(folder, sizeof folder, true);
            mkdir(folder, 0777);
            port_random(mine.seed, sizeof mine.seed);
            file = fopen(path, "wb");
            good = file && fwrite(mine.seed, 1, sizeof mine.seed, file) == sizeof mine.seed;
            if (file && fclose(file)) good = false;
        }
        if (good) ed25519_public(mine.seed, mine.public);
        mine.ready = good;
    }
    pthread_mutex_unlock(&one);
    return mine.ready;
}
bool foil_shell_key_blob(uint8_t out[FOIL_SHELL_KEY_BLOB])
{
    if (!make_key()) return false;
    memcpy(out, "\0\0\0\013ssh-ed25519\0\0\0\040", 19);
    memcpy(out + 19, mine.public, 32);
    return true;
}
void foil_shell_key_sign(const uint8_t *text, size_t size, uint8_t out[64]) { ed25519_sign(mine.seed, mine.public, text, size, out); }

const char *foil_shell_key_line(void)
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char line[112];
    uint8_t blob[FOIL_SHELL_KEY_BLOB];
    if (line[0] || !foil_shell_key_blob(blob)) return line;
    char *at = line + sprintf(line, "ssh-ed25519 ");
    for (size_t i = 0; i < sizeof blob; i += 3) { /* 51 bytes: nothing is left over */
        const uint32_t three = (uint32_t) blob[i] << 16 | blob[i + 1] << 8 | blob[i + 2];
        for (int k = 18; k >= 0; k -= 6) *at++ = letters[three >> k & 63];
    }
    strcpy(at, " cookingfoil");
    char path[300];
    snprintf(path, sizeof path, "%s/ssh-key.pub", port_data_dir());
    FILE *file = fopen(path, "wb");
    if (file) fprintf(file, "%s\n", line), fclose(file);
    return line;
}

/* ------------------------------------------------------------------ the session thread */

static bool stopped(void) { return atomic_load(&stop); }

/* Goes on only with a key the person trusts: one kept from before, or one just agreed to. */
static foil_shell_error_t check_key(const uint8_t hash[32])
{
    char name[160];
    fingerprint_of(hash, job.fingerprint);
    if (job.link->key == FOIL_SHELL_KEY_NONE) return FOIL_SHELL_OK;
    snprintf(name, sizeof name, "%s:%d", job.host, job.port);
    bool changed = false;
    if (job.link->key == FOIL_SHELL_KEY_KEPT) {
        char *text = known_read();
        /* Without the file there is no telling a first visit from a changed key. */
        if (!text) return FOIL_SHELL_HOST_KEY;
        const char *kept = known_line(text, name);
        const bool same = kept && !strncmp(kept, job.fingerprint, FINGERPRINT)
                          && (kept[FINGERPRINT] == '\n' || kept[FINGERPRINT] == '\r' || !kept[FINGERPRINT]);
        changed = kept && !same;
        free(text);
        if (same) return FOIL_SHELL_OK;
    }
    atomic_store(&key_changed, changed);
    atomic_store(&trust, NOT_ANSWERED);
    atomic_store(&state, FOIL_SHELL_ASK_HOST_KEY);
    while (atomic_load(&trust) == NOT_ANSWERED && !stopped()) usleep(20000);
    if (atomic_load(&trust) != TRUSTED) return FOIL_SHELL_HOST_KEY;
    /* When the key cannot be kept the session goes on and the question comes again next time. */
    if (job.link->key == FOIL_SHELL_KEY_KEPT) known_keep(name, job.fingerprint);
    atomic_store(&state, FOIL_SHELL_CONNECTING);
    return FOIL_SHELL_OK;
}

/* Carries bytes both ways until the remote ends the session or the person does. */
static void carry(void)
{
    const foil_shell_link_t *link = job.link;
    uint8_t piece[512];
    while (!stopped()) {
        bool moved = false;
        const int cols = atomic_exchange(&new_cols, 0), rows = atomic_load(&new_rows);
        if (cols && link->resize) link->resize(cols, rows);

        pthread_mutex_lock(&lock);
        int count = queue_peek(&out, piece, sizeof piece);
        pthread_mutex_unlock(&lock);
        if (count) {
            const int sent = link->write(piece, count);
            if (sent < 0) return;
            pthread_mutex_lock(&lock);
            queue_drop(&out, sent);
            pthread_mutex_unlock(&lock);
            moved = sent > 0;
        }

        /* No more is taken from the remote than the interface has room for. */
        pthread_mutex_lock(&lock);
        const int room = in.size - in.count;
        pthread_mutex_unlock(&lock);
        if (room) {
            count = link->read(piece, room < (int) sizeof piece ? room : (int) sizeof piece);
            if (count < 0) return;
            if (count) {
                pthread_mutex_lock(&lock);
                queue_put(&in, piece, count);
                pthread_mutex_unlock(&lock);
                moved = true;
            }
        }
        if (!moved) link->wait(room ? 20 : 5);
    }
}

static void *run(void *arg)
{
    (void) arg;
    uint8_t hash[32] = {0};
    foil_shell_error_t why = job.link->connect(job.host, job.port, hash, stopped);
    if (!why) why = check_key(hash);
    if (!why) why = job.link->login(job.user, job.password, job.cols, job.rows, stopped);
    memset(job.password, 0, sizeof job.password);
    if (!why) {
        atomic_store(&state, FOIL_SHELL_OPEN);
        carry();
    }
    job.link->close();

    pthread_mutex_lock(&lock);
    running = false;
    if (stopped()) {
        queue_free(&in);
        queue_free(&out);
        atomic_store(&state, FOIL_SHELL_IDLE);
    } else {
        atomic_store(&error, why);
        atomic_store(&state, why ? FOIL_SHELL_FAILED : FOIL_SHELL_CLOSED);
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}

/* ------------------------------------------------------------------ the interface's side */

bool foil_shell_open(const char *host, int port, const char *user, const char *password, int cols, int rows)
{
    pthread_mutex_lock(&lock);
    const int now = atomic_load(&state);
    bool started = !running && (now == FOIL_SHELL_IDLE || now == FOIL_SHELL_CLOSED || now == FOIL_SHELL_FAILED);
    if (started) started = queue_make(&in, IN_SIZE) && queue_make(&out, OUT_SIZE);
    if (started) {
        job.link = port_shell_link();
        snprintf(job.host, sizeof job.host, "%s", host);
        snprintf(job.user, sizeof job.user, "%s", user);
        snprintf(job.password, sizeof job.password, "%s", password);
        job.port = port, job.cols = cols, job.rows = rows;
        job.fingerprint[0] = 0;
        atomic_store(&stop, false);
        atomic_store(&new_cols, 0);
        atomic_store(&error, FOIL_SHELL_OK);
        atomic_store(&state, FOIL_SHELL_CONNECTING);
        running = true;
        if (!port_shell_spawn(run)) {
            running = false;
            memset(job.password, 0, sizeof job.password);
            atomic_store(&error, FOIL_SHELL_PROTOCOL);
            atomic_store(&state, FOIL_SHELL_FAILED);
            started = false;
        }
    }
    pthread_mutex_unlock(&lock);
    return started;
}

foil_shell_state_t foil_shell_state(void) { return (foil_shell_state_t) atomic_load(&state); }
foil_shell_error_t foil_shell_error(void) { return (foil_shell_error_t) atomic_load(&error); }
const char *foil_shell_fingerprint(void) { return job.fingerprint; }
bool foil_shell_key_changed(void) { return atomic_load(&key_changed); }

void foil_shell_trust(bool yes)
{
    if (atomic_load(&state) == FOIL_SHELL_ASK_HOST_KEY) atomic_store(&trust, yes ? TRUSTED : NOT_TRUSTED);
}

int foil_shell_read(uint8_t *out_bytes, int max)
{
    pthread_mutex_lock(&lock);
    const int count = in.bytes ? queue_peek(&in, out_bytes, max) : 0;
    if (count) queue_drop(&in, count);
    pthread_mutex_unlock(&lock);
    return count;
}

void foil_shell_write(const uint8_t *bytes, int count)
{
    if (atomic_load(&state) != FOIL_SHELL_OPEN) return;
    pthread_mutex_lock(&lock);
    queue_put(&out, bytes, count);
    pthread_mutex_unlock(&lock);
}

void foil_shell_resize(int cols, int rows)
{
    atomic_store(&new_rows, rows);
    atomic_store(&new_cols, cols);
}

void foil_shell_close(void)
{
    pthread_mutex_lock(&lock);
    atomic_store(&stop, true);
    if (!running) {
        queue_free(&in);
        queue_free(&out);
        atomic_store(&state, FOIL_SHELL_IDLE);
    }
    pthread_mutex_unlock(&lock);
}
