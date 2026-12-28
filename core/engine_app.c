/*
 * Programs made for the whole round glass: one .foil file with the program (WebAssembly)
 * and everything it shows and plays (docs/FOIL.md, tools/foil).
 *
 * The program only decides; the system draws, unpacks and mixes, so a slow interpreter is
 * enough for a picture of 466x466. The file stays open and a thing is read when it is
 * asked for: a pack may be far larger than the memory.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "canvas.h"
#include "engine.h"
#include "sounds.h"
#include "squeeze.h"
#include "wasm_host.h"

#define SIDE 466
#define MODULE "foil"
/* A game of hundreds of creatures has a piece for each of their moves. Only this index stays in memory. */
#define PIECES_MAX 16384
#define PIECE_MAX (2u << 20)
#define PROGRAM_MAX (1u << 20)
#define KEPT_MAX (64 * 1024)
#define WASM_STACK (32 * 1024)
#define PICTURES 32
#define LETTERS 6
/* What is kept goes to the disk this often even when nobody leaves the game. */
#define KEEP_EVERY 1800

typedef struct {
    char name[20];
    uint32_t at, packed, size; /* packed == size: stored as it is */
} piece_t;

static FILE *file;
static piece_t *pieces;
static int piece_count;
static uint8_t *program;
static wasm_module_t module;
static wasm_module_inst_t instance;
static wasm_exec_env_t exec;
static wasm_function_inst_t f_update, f_draw;
static foil_canvas_t canvas;
static foil_picture_t *pictures[PICTURES];
static foil_letters_t *letters[LETTERS];
static foil_input_t input;
static char kept_path[280];
static uint8_t *kept;
static uint32_t kept_size;
static bool kept_dirty;
static uint32_t ticks;
static bool drew;

/* ------------------------------------------------------------------------ pieces */

static const piece_t *find(const char *name)
{
    for (int i = 0; i < piece_count; i++) if (!strncmp(pieces[i].name, name, sizeof pieces[i].name)) return &pieces[i];
    return NULL;
}

/* The whole piece, unpacked, in large memory. */
static uint8_t *take(const piece_t *p)
{
    uint8_t *out = p ? foil_big_alloc(p->size) : NULL, *in = out;
    if (!out) return NULL;
    if (p->packed != p->size) in = foil_big_alloc(p->packed);
    bool good = in && !fseek(file, (long) p->at, SEEK_SET) && fread(in, 1, p->packed, file) == p->packed;
    if (in != out) {
        good = good && foil_inflate(in, p->packed, out, p->size) == p->size;
        foil_big_free(in);
    }
    if (good) return out;
    foil_big_free(out);
    return NULL;
}

static bool open_pack(const char *path)
{
    uint8_t head[12];
    uint16_t count;
    file = fopen(path, "rb");
    if (!file || fseek(file, 0, SEEK_END)) return false;
    const long size = ftell(file);
    if (size < 12 || fseek(file, 0, SEEK_SET) || fread(head, 1, 12, file) != 12 || memcmp(head, "FOILAPP1", 8)) return false;
    memcpy(&count, head + 8, 2);
    if (!count || count > PIECES_MAX || !(pieces = foil_big_alloc(count * sizeof *pieces)) || fread(pieces, sizeof *pieces, count, file) != count) return false;
    for (int i = 0; i < count; i++) {
        const piece_t *p = &pieces[i];
        if (!p->size || p->size > PIECE_MAX * (p->packed == p->size ? 16 : 1) || p->packed > p->size || p->at > (uint32_t) size || p->packed > (uint32_t) size - p->at) return false;
    }
    piece_count = count;
    return true;
}

/* --------------------------------------------------------- what a program may call */

static void n_clip(wasm_exec_env_t e, int x, int y, int w, int h) { (void) e; foil_canvas_clip(&canvas, x, y, w, h); }
static void n_box(wasm_exec_env_t e, int x, int y, int w, int h, int r, int color, int alpha)
{
    (void) e;
    drew = true;
    foil_canvas_box(&canvas, x, y, w, h, r, (uint16_t) color, alpha);
}
static void n_frame(wasm_exec_env_t e, int x, int y, int w, int h, int r, int t, int color)
{
    (void) e;
    drew = true;
    foil_canvas_frame(&canvas, x, y, w, h, r, t, (uint16_t) color);
}
static void n_triangle(wasm_exec_env_t e, int a, int b, int c, int d, int g, int h, int color)
{
    (void) e;
    drew = true;
    foil_canvas_triangle(&canvas, a, b, c, d, g, h, (uint16_t) color);
}
static void n_line(wasm_exec_env_t e, int a, int b, int c, int d, int t, int color)
{
    (void) e;
    drew = true;
    foil_canvas_line(&canvas, a, b, c, d, t, (uint16_t) color);
}

static foil_picture_t *picture(int h) { return h >= 1 && h <= PICTURES ? pictures[h - 1] : NULL; }
static foil_letters_t *font(int h) { return h >= 1 && h <= LETTERS ? letters[h - 1] : NULL; }

/* A handle, or 0 when there is no such picture or no room for it. */
static int n_picture_open(wasm_exec_env_t e, const char *name)
{
    (void) e;
    const piece_t *p = find(name);
    for (int i = 0; p && i < PICTURES; i++) {
        if (pictures[i]) continue;
        uint8_t *data = take(p);
        pictures[i] = data ? foil_picture_open(data, p->size) : NULL;
        return pictures[i] ? i + 1 : 0;
    }
    return 0;
}
static void n_picture_close(wasm_exec_env_t e, int h)
{
    (void) e;
    foil_picture_close(picture(h));
    if (picture(h)) pictures[h - 1] = NULL;
}
static int n_picture_frames(wasm_exec_env_t e, int h) { (void) e; return picture(h) ? foil_picture_frames(picture(h)) : 0; }
static int n_picture_size(wasm_exec_env_t e, int h)
{
    (void) e;
    int w = 0, high = 0;
    if (picture(h)) foil_picture_size(picture(h), &w, &high);
    return high << 16 | w;
}
static void n_picture(wasm_exec_env_t e, int h, int frame, int x, int y, int scale, int flip, int tint)
{
    (void) e;
    drew = true;
    foil_canvas_picture(&canvas, picture(h), frame, x, y, scale, flip != 0, tint);
}

static int n_letters_open(wasm_exec_env_t e, const char *name)
{
    (void) e;
    const piece_t *p = find(name);
    for (int i = 0; p && i < LETTERS; i++) {
        if (letters[i]) continue;
        uint8_t *data = take(p);
        letters[i] = data ? foil_letters_open(data, p->size) : NULL;
        return letters[i] ? i + 1 : 0;
    }
    return 0;
}
static int n_letters_height(wasm_exec_env_t e, int h) { (void) e; return font(h) ? foil_letters_height(font(h)) : 0; }
static int n_letters_width(wasm_exec_env_t e, int h, const char *text, int scale) { (void) e; return font(h) ? foil_letters_width(font(h), text, scale) : 0; }
static void n_text(wasm_exec_env_t e, int h, const char *text, int x, int y, int scale, int color)
{
    (void) e;
    drew = true;
    foil_canvas_text(&canvas, font(h), text, x, y, scale, (uint16_t) color);
}

static int n_data_size(wasm_exec_env_t e, const char *name)
{
    (void) e;
    const piece_t *p = find(name);
    return p ? (int) p->size : 0;
}
/* The number of bytes copied: all of the piece, or none when it does not fit. */
static int n_data(wasm_exec_env_t e, const char *name, uint8_t *out, uint32_t max)
{
    (void) e;
    const piece_t *p = find(name);
    if (!p || p->size > max) return 0;
    uint8_t *data = take(p);
    if (data) memcpy(out, data, p->size);
    foil_big_free(data);
    return data ? (int) p->size : 0;
}

static void n_tone(wasm_exec_env_t e, int hertz, int ms, int volume, int shape) { (void) e; foil_sounds_tone(hertz, ms, volume, shape); }
static int n_sound(wasm_exec_env_t e, int which, const char *name, int volume, int again)
{
    (void) e;
    const piece_t *p = find(name);
    return p && p->packed == p->size && foil_sounds_play(which, file, p->at, p->size, volume, again != 0);
}
static void n_sound_stop(wasm_exec_env_t e, int which) { (void) e; foil_sounds_stop(which); }
static int n_sound_on(wasm_exec_env_t e, int which) { (void) e; return foil_sounds_playing(which); }

/* y << 16 | x, or -1 with no finger on the glass. */
static int n_touch(wasm_exec_env_t e) { (void) e; return input.x < 0 || input.y < 0 ? -1 : input.y << 16 | input.x; }
static int n_pad(wasm_exec_env_t e) { (void) e; return (int) input.pad; }

/* The clock on the wall, in seconds: midnight is a whole number of days. */
static int64_t n_now(wasm_exec_env_t e)
{
    (void) e;
    const time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    /* Days since 1970 of a local date, after Howard Hinnant. */
    const int y = tm.tm_year + 1900 - (tm.tm_mon < 2), m = tm.tm_mon + 1;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + tm.tm_mday - 1;
    const int64_t days = (int64_t) era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return days * 86400 + tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
}
/* Time as the program lives it: it stands still while the game is paused. */
static int n_ms(wasm_exec_env_t e) { (void) e; return (int) ((uint64_t) ticks * 100 / 3); }
static int n_random(wasm_exec_env_t e)
{
    static uint32_t s;
    (void) e;
    if (!s) s = (uint32_t) time(NULL) * 2654435761u | 1;
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return (int) (s >> 1);
}

static int n_keep(wasm_exec_env_t e, const uint8_t *data, uint32_t size)
{
    (void) e;
    if (size > KEPT_MAX || (!kept && !(kept = foil_big_alloc(KEPT_MAX)))) return 0;
    if (size == kept_size && !memcmp(kept, data, size)) return 1;
    memcpy(kept, data, size);
    kept_size = size;
    return kept_dirty = true;
}
static int n_kept(wasm_exec_env_t e, uint8_t *out, uint32_t max)
{
    (void) e;
    if (!kept || kept_size > max) return 0;
    memcpy(out, kept, kept_size);
    return (int) kept_size;
}
static void n_note(wasm_exec_env_t e, const char *text) { (void) e; printf("app: %.200s\n", text); }

#define NATIVE(name, function, signature) {name, (void *) function, signature, NULL}
static NativeSymbol natives[] = {
    NATIVE("clip", n_clip, "(iiii)"),
    NATIVE("box", n_box, "(iiiiiii)"),
    NATIVE("frame", n_frame, "(iiiiiii)"),
    NATIVE("triangle", n_triangle, "(iiiiiii)"),
    NATIVE("line", n_line, "(iiiiii)"),
    NATIVE("picture_open", n_picture_open, "($)i"),
    NATIVE("picture_close", n_picture_close, "(i)"),
    NATIVE("picture_frames", n_picture_frames, "(i)i"),
    NATIVE("picture_size", n_picture_size, "(i)i"),
    NATIVE("picture", n_picture, "(iiiiiii)"),
    NATIVE("letters_open", n_letters_open, "($)i"),
    NATIVE("letters_height", n_letters_height, "(i)i"),
    NATIVE("letters_width", n_letters_width, "(i$i)i"),
    NATIVE("text", n_text, "(i$iiii)"),
    NATIVE("data_size", n_data_size, "($)i"),
    NATIVE("data", n_data, "($*~)i"),
    NATIVE("tone", n_tone, "(iiii)"),
    NATIVE("sound", n_sound, "(i$ii)i"),
    NATIVE("sound_stop", n_sound_stop, "(i)"),
    NATIVE("sound_on", n_sound_on, "(i)i"),
    NATIVE("touch", n_touch, "()i"),
    NATIVE("pad", n_pad, "()i"),
    NATIVE("now", n_now, "()I"),
    NATIVE("ms", n_ms, "()i"),
    NATIVE("random", n_random, "()i"),
    NATIVE("keep", n_keep, "(*~)i"),
    NATIVE("kept", n_kept, "(*~)i"),
    NATIVE("note", n_note, "($)"),
};

/* ------------------------------------------------------------------------ engine */

static void app_close(void)
{
    if (exec) wasm_runtime_destroy_exec_env(exec);
    if (instance) wasm_runtime_deinstantiate(instance);
    if (module) wasm_runtime_unload(module);
    exec = NULL, instance = NULL, module = NULL, f_update = f_draw = NULL;
    foil_sounds_reset();
    for (int i = 0; i < PICTURES; i++) foil_picture_close(pictures[i]), pictures[i] = NULL;
    for (int i = 0; i < LETTERS; i++) foil_letters_close(letters[i]), letters[i] = NULL;
    foil_big_free(program);
    foil_big_free(pieces);
    foil_big_free(kept);
    program = NULL, pieces = NULL, kept = NULL;
    piece_count = 0, kept_size = 0, kept_dirty = false;
    if (file) fclose(file);
    file = NULL;
    canvas.px = NULL;
}

static bool run(wasm_function_inst_t f)
{
    if (!f) return true;
    if (wasm_runtime_call_wasm(exec, f, 0, NULL)) return true;
    foil_engine_fail("The game stopped: %s", wasm_runtime_get_exception(instance));
    return false;
}

static wasm_function_inst_t export(const char *name)
{
    wasm_function_inst_t f = wasm_runtime_lookup_function(instance, name);
    return f && !wasm_func_get_param_count(f, instance) && !wasm_func_get_result_count(f, instance) ? f : NULL;
}

static bool app_open(const char *path, const char *save)
{
    static bool known;
    char why[128] = "";
    if (!foil_wasm_up()) return false;
    if (!known) known = wasm_runtime_register_natives(MODULE, natives, sizeof natives / sizeof *natives);
    foil_sounds_reset();
    ticks = 0;
    if (!known || !open_pack(path)) {
        foil_engine_fail("The game file could not be read");
        app_close();
        return false;
    }
    snprintf(kept_path, sizeof kept_path, "%s.disk", save);
    size_t size = 0;
    uint8_t *saved = foil_read_file(kept_path, KEPT_MAX, &size);
    if (saved && (kept = foil_big_alloc(KEPT_MAX)) != NULL) {
        memcpy(kept, saved, size);
        kept_size = (uint32_t) size;
    }
    foil_big_free(saved);

    const piece_t *p = find("app.wasm");
    if (p && p->size <= PROGRAM_MAX) program = take(p);
    if (program) module = wasm_runtime_load(program, p->size, why, sizeof why);
    if (module && foil_wasm_imports_only(module, MODULE)) instance = wasm_runtime_instantiate(module, WASM_STACK, 0, why, sizeof why);
    if (instance) exec = wasm_runtime_create_exec_env(instance, WASM_STACK);
    if (!exec || !(f_update = export("update")) || !(f_draw = export("draw"))) {
        foil_engine_fail("This game cannot run%s%s", why[0] ? ": " : "", why);
        app_close();
        return false;
    }
    if (!run(export("_initialize")) || !run(export("start"))) {
        app_close();
        return false;
    }
    return true;
}

static bool app_store(bool spot);

static int app_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    if (!instance) return -1;
    input = *in;
    ticks++;
    if (!run(f_update)) return -1;
    drew = false;
    if (fb) {
        canvas = (foil_canvas_t){fb, SIDE, SIDE, 0, 0, SIDE, SIDE};
        const bool good = run(f_draw);
        canvas.px = NULL;
        if (!good) return -1;
    }
    if (kept_dirty && ticks % KEEP_EVERY == 0) app_store(false);
    /* 32000 / 30 is not whole. */
    const int frames = ticks % 3 ? 1067 : 1066;
    foil_sounds_mix(audio, frames);
    return frames;
}

/* The program is asked to keep() what it wants before it is left. */
static bool app_store(bool spot)
{
    if (!instance) return false;
    if (spot && !run(export("leave"))) return false;
    if (!kept_dirty) return true;
    if (!foil_write_file(kept_path, kept, kept_size)) return false;
    kept_dirty = false;
    return true;
}

static bool app_changed(void) { return drew; }
static bool app_resume(void) { return false; }

const foil_engine_t foil_engine_app = {
    .id = "app",
    .label = "Homebrew",
    .extensions = "foil",
    .width = SIDE,
    .height = SIDE,
    .frame_us = 33333,
    .uses_touch = true,
    .open = app_open,
    .frame = app_frame,
    .changed = app_changed,
    .store = app_store,
    .resume = app_resume,
    .close = app_close,
};
