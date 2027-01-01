#include "engine.h"
#include "core_engine.h"
#include "core_file.h"

#include <ctype.h>
#include <stdarg.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

static const foil_engine_t *const engines[] = {
    &foil_engine_gb, &foil_engine_w4, &foil_engine_nes, &foil_engine_app,
#ifdef FOIL_CORES
    &foil_engine_gba, &foil_engine_pce, &foil_engine_lynx,
#ifdef FOIL_SNES
    &foil_engine_snes,
#endif
#ifdef FOIL_SMS
    &foil_engine_sms, &foil_engine_gg,
#endif
#endif
};
const foil_rows_t *foil_engine_rows;
static char error_text[160];

const char *foil_engine_error(void) { return error_text; }

void foil_engine_fail(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(error_text, sizeof error_text, format, args);
    va_end(args);
}

static bool has_word(const char *list, const char *word)
{
    const size_t n = strlen(word);
    for (const char *p = list; (p = strstr(p, word)) != NULL; p += n) {
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0)) return true;
    }
    return false;
}

bool foil_engine_reads(const foil_engine_t *engine, const char *path)
{
    const char *dot = path ? strrchr(path, '.') : NULL;
    char ext[8] = {0};
    if (!dot || !dot[1] || strlen(dot + 1) >= sizeof ext) return false;
    for (int i = 0; dot[1 + i]; i++) ext[i] = (char) tolower((unsigned char) dot[1 + i]);
    return has_word(engine->extensions, ext);
}

const foil_engine_t *foil_engine_for(const char *path)
{
    const foil_engine_t *plugged = foil_core_engine_for(path);
    if (plugged || (plugged = foil_core_file_for(path)) != NULL) return plugged;
    for (size_t i = 0; i < sizeof engines / sizeof *engines; i++) {
        if (foil_engine_reads(engines[i], path)) return engines[i];
    }
    return NULL;
}

void *foil_big_alloc(size_t size)
{
#ifdef ESP_PLATFORM
#if CONFIG_IDF_TARGET_ESP32P4
    /* On whole lines of the cache the card is read straight into it. */
    if (size >= 4096) return heap_caps_aligned_calloc(128, 1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
    return heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return calloc(1, size);
#endif
}

void *foil_big_realloc(void *p, size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return realloc(p, size);
#endif
}

void foil_big_free(void *p) { free(p); }

size_t foil_big_left(void)
{
#ifdef ESP_PLATFORM
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
#else
    return 1u << 30;
#endif
}

/* The interpreter runs no faster from the chip's own memory (measured on the round
 * board: 32.0 ms against 32.1 ms a frame), and that memory is what Wi-Fi needs. */
void *foil_wasm_malloc(unsigned size)
{
#ifdef ESP_PLATFORM
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(size);
#endif
}

void *foil_wasm_realloc(void *p, unsigned size)
{
#ifdef ESP_PLATFORM
    return heap_caps_realloc_prefer(p, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
#else
    return realloc(p, size);
#endif
}

void foil_wasm_free(void *p) { free(p); }

uint8_t *foil_read_file(const char *path, size_t max, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *data = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n > 0 && (size_t) n <= max && fseek(f, 0, SEEK_SET) == 0) {
        data = foil_big_alloc((size_t) n);
        if (data && fread(data, 1, (size_t) n, f) != (size_t) n) {
            foil_big_free(data);
            data = NULL;
        }
    }
    fclose(f);
    if (data && size) *size = (size_t) n;
    return data;
}

bool foil_replace_file(const char *temp, const char *path)
{
    if (rename(temp, path) == 0) return true;
    /* FAT refuses to rename over an existing file. */
    remove(path);
    return rename(temp, path) == 0;
}

_Atomic bool foil_spot_give_up;
bool foil_spot_write(const void *data, size_t size, FILE *file)
{
    const uint8_t *from = data;
    while (size) {
        const size_t n = size < 4096 ? size : 4096;
        if (foil_spot_give_up || fwrite(from, 1, n, file) != n) return false;
        from += n, size -= n;
    }
    return true;
}

bool foil_write_file(const char *path, const void *data, size_t size)
{
    char temp[300];
    if (snprintf(temp, sizeof temp, "%s.new", path) >= (int) sizeof temp) return false;
    FILE *f = fopen(temp, "wb");
    if (!f) return false;
    const bool wrote = fwrite(data, 1, size, f) == size;
    if (fclose(f) != 0 || !wrote) {
        remove(temp);
        return false;
    }
    return foil_replace_file(temp, path);
}

typedef struct {
    size_t size;
    char path[280];
    uint8_t data[];
} apart_t;

static void *write_apart(void *ctx)
{
    apart_t *a = ctx;
    foil_write_file(a->path, a->data, a->size);
    foil_big_free(a);
    return NULL;
}

void foil_write_apart(const char *path, const void *data, size_t size)
{
    static pthread_t thread;
    static bool up;
    if (up) pthread_join(thread, NULL);
    up = false;
    apart_t *a = foil_big_alloc(sizeof *a + size);
    if (!a) return (void) foil_write_file(path, data, size);
    a->size = size;
    snprintf(a->path, sizeof a->path, "%s", path);
    memcpy(a->data, data, size);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, 6 * 1024);
#endif
    up = pthread_create(&thread, &attr, write_apart, a) == 0;
    pthread_attr_destroy(&attr);
    if (!up) write_apart(a);
}
