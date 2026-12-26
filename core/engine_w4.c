/*
 * Homebrew: WASM-4 cartridges (https://wasm4.org) on WAMR.
 *
 * A cartridge is bytecode, so one file runs on both chip families and on a PC. Drawing
 * and sound are the console's own code (third_party/wasm4); this file replaces its
 * runtime, which ended the whole process whenever a game did something wrong. Here a
 * bad game gets an exception and only that game stops.
 */
#include "engine.h"

#include <stdio.h>
#include <string.h>

#include "apu.h"
#include "framebuffer.h"
#include "util.h"
#include "wasm_export.h"

#define SIZE 160
#define MEMORY_BYTES 65536
#define CART_MAX (256 * 1024)
#define DISK_MAX 1024
#define WASM_STACK (24 * 1024)
#define TRACE_MAX 256

/* Offsets in the cartridge's memory, from the WASM-4 reference. */
enum { AT_PALETTE = 0x04, AT_COLORS = 0x14, AT_PAD = 0x16, AT_MOUSE_X = 0x1a, AT_MOUSE_Y = 0x1c,
       AT_MOUSE_BUTTONS = 0x1e, AT_FLAGS = 0x1f, AT_FRAME = 0xa0 };

static uint8_t *cart;
static wasm_module_t module;
static wasm_module_inst_t instance;
static wasm_exec_env_t exec;
static wasm_function_inst_t update;
static uint8_t *memory;
static bool runtime_up;
static char disk_path[280];
static uint8_t disk[DISK_MAX];
static int disk_size;
static bool disk_dirty;

/* ------------------------------------------------------------ what a game may call */

static bool power_on(wasm_module_inst_t inst);

/* A cartridge's start section already draws while it is still being instantiated, so
   the console has to be ready at the first call and not after the load. */
#define READY(env) (memory != NULL || power_on(wasm_runtime_get_module_inst(env)))

static bool in_memory(wasm_exec_env_t env, uint32_t at, uint64_t size)
{
    if (!READY(env)) return false;
    if (at <= MEMORY_BYTES && size <= MEMORY_BYTES - at) return true;
    wasm_runtime_set_exception(wasm_runtime_get_module_inst(env), "out of bounds memory access");
    return false;
}

static void n_blit_sub(wasm_exec_env_t env, uint32_t sprite, int32_t x, int32_t y, int32_t w, int32_t h,
                       int32_t sx, int32_t sy, int32_t stride, int32_t flags)
{
    if (w <= 0 || h <= 0) return;
    if (w > 4096 || h > 4096 || sx < 0 || sy < 0 || stride < 0 || sx > 65535 || sy > 65535
        || stride > 65535) {
        wasm_runtime_set_exception(wasm_runtime_get_module_inst(env), "bad sprite size");
        return;
    }
    const int bpp = (flags & 1) + 1;
    const uint64_t pixels = ((uint64_t) sy + h - 1) * stride + sx + w;
    if (!in_memory(env, sprite, (pixels * bpp + 7) / 8)) return;
    w4_framebufferBlit(memory + sprite, x, y, w, h, sx, sy, stride, flags & 1, flags & 2, flags & 4,
                       flags & 8);
}

static void n_blit(wasm_exec_env_t env, uint32_t sprite, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t flags)
{
    n_blit_sub(env, sprite, x, y, w, h, 0, 0, w, flags);
}

static void n_line(wasm_exec_env_t env, int32_t a, int32_t b, int32_t c, int32_t d)
{
    if (READY(env)) w4_framebufferLine(a, b, c, d);
}
static void n_hline(wasm_exec_env_t env, int32_t x, int32_t y, int32_t n)
{
    if (READY(env)) w4_framebufferHLine(x, y, n);
}
static void n_vline(wasm_exec_env_t env, int32_t x, int32_t y, int32_t n)
{
    if (READY(env)) w4_framebufferVLine(x, y, n);
}
static void n_oval(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (READY(env)) w4_framebufferOval(x, y, w, h);
}
static void n_rect(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (READY(env)) w4_framebufferRect(x, y, w, h);
}

static bool is_text(wasm_exec_env_t env, uint32_t at)
{
    return in_memory(env, at, 1) && (memchr(memory + at, 0, MEMORY_BYTES - at)
                                     || in_memory(env, MEMORY_BYTES, 1));
}

static void n_text(wasm_exec_env_t env, uint32_t s, int32_t x, int32_t y)
{
    if (is_text(env, s)) w4_framebufferText(memory + s, x, y);
}
static void n_text8(wasm_exec_env_t env, uint32_t s, uint32_t n, int32_t x, int32_t y)
{
    if (in_memory(env, s, n)) w4_framebufferTextUtf8(memory + s, (int) n, x, y);
}
static void n_text16(wasm_exec_env_t env, uint32_t s, uint32_t n, int32_t x, int32_t y)
{
    if (in_memory(env, s, n)) w4_framebufferTextUtf16((const uint16_t *) (memory + s), (int) n, x, y);
}
static void n_tone(wasm_exec_env_t env, int32_t f, int32_t d, int32_t v, int32_t flags)
{
    if (READY(env)) w4_apuTone(f, d, v, flags);
}

static int32_t n_diskr(wasm_exec_env_t env, uint32_t to, uint32_t size)
{
    if (size > (uint32_t) disk_size) size = (uint32_t) disk_size;
    if (!in_memory(env, to, size)) return 0;
    memcpy(memory + to, disk, size);
    return (int32_t) size;
}

static int32_t n_diskw(wasm_exec_env_t env, uint32_t from, uint32_t size)
{
    if (size > DISK_MAX) size = DISK_MAX;
    if (!in_memory(env, from, size)) return 0;
    disk_dirty |= disk_size != (int) size || memcmp(disk, memory + from, size) != 0;
    disk_size = (int) size;
    memcpy(disk, memory + from, size);
    return (int32_t) size;
}

static void n_trace(wasm_exec_env_t env, uint32_t s)
{
    if (is_text(env, s)) printf("cart: %.*s\n", TRACE_MAX, (const char *) memory + s);
}
static void n_trace8(wasm_exec_env_t env, uint32_t s, uint32_t n)
{
    if (in_memory(env, s, n)) {
        printf("cart: %.*s\n", (int) (n < TRACE_MAX ? n : TRACE_MAX), (const char *) memory + s);
    }
}
static void n_trace16(wasm_exec_env_t env, uint32_t s, uint32_t n)
{
    (void) env, (void) s, (void) n;
}
/* The format is shown as written: its arguments live on the cartridge's own stack. */
static void n_tracef(wasm_exec_env_t env, uint32_t s, uint32_t stack)
{
    (void) stack;
    n_trace(env, s);
}

#define NATIVE(name, function, signature) {name, (void *) function, signature, NULL}
static NativeSymbol natives[] = {
    NATIVE("blit", n_blit, "(iiiiii)"),
    NATIVE("blitSub", n_blit_sub, "(iiiiiiiii)"),
    NATIVE("line", n_line, "(iiii)"),
    NATIVE("hline", n_hline, "(iii)"),
    NATIVE("vline", n_vline, "(iii)"),
    NATIVE("oval", n_oval, "(iiii)"),
    NATIVE("rect", n_rect, "(iiii)"),
    NATIVE("text", n_text, "(iii)"),
    NATIVE("textUtf8", n_text8, "(iiii)"),
    NATIVE("textUtf16", n_text16, "(iiii)"),
    NATIVE("tone", n_tone, "(iiii)"),
    NATIVE("diskr", n_diskr, "(ii)i"),
    NATIVE("diskw", n_diskw, "(ii)i"),
    NATIVE("trace", n_trace, "(i)"),
    NATIVE("traceUtf8", n_trace8, "(ii)"),
    NATIVE("traceUtf16", n_trace16, "(ii)"),
    NATIVE("tracef", n_tracef, "(ii)"),
};

/* ------------------------------------------------------------------------ engine */

static void w4_close(void)
{
    if (exec) wasm_runtime_destroy_exec_env(exec);
    if (instance) wasm_runtime_deinstantiate(instance);
    if (module) wasm_runtime_unload(module);
    foil_big_free(cart);
    exec = NULL;
    instance = NULL;
    module = NULL;
    cart = NULL;
    memory = NULL;
    update = NULL;
}

/* The console's power-on state. A cartridge may carry its own values for the palette
   and colours, and those win. */
static bool power_on(wasm_module_inst_t inst)
{
    wasm_memory_inst_t mem = wasm_runtime_get_default_memory(inst);
    if (!mem || wasm_memory_get_cur_page_count(mem) * wasm_memory_get_bytes_per_page(mem) < MEMORY_BYTES) {
        return false;
    }
    memory = wasm_memory_get_base_address(mem);
    static const uint32_t palette[4] = {0xe0f8cf, 0x86c06c, 0x306850, 0x071821};
    static const uint8_t blank[16];
    if (memcmp(memory + AT_PALETTE, blank, 16) == 0) {
        for (int i = 0; i < 4; i++) w4_write32LE(memory + AT_PALETTE + i * 4, palette[i]);
    }
    if (memory[AT_COLORS] == 0 && memory[AT_COLORS + 1] == 0) {
        memory[AT_COLORS] = 0x03;
        memory[AT_COLORS + 1] = 0x12;
    }
    w4_write16LE(memory + AT_MOUSE_X, 0x7fff);
    w4_write16LE(memory + AT_MOUSE_Y, 0x7fff);
    w4_apuInit();
    w4_framebufferInit(memory + AT_COLORS, memory + AT_FRAME);
    return true;
}

static bool call(const char *name)
{
    wasm_function_inst_t f = wasm_runtime_lookup_function(instance, name);
    /* Some compilers export these with parameters nobody passes. The web console leaves
       them empty, which a cartridge sees as zeros; results land in the same cells. */
    uint32_t cells[16] = {0};
    if (!f) return true;
    const uint32_t n = wasm_func_get_param_count(f, instance);
    if (n * 2 > sizeof cells / sizeof *cells) return true;
    if (wasm_runtime_call_wasm(exec, f, n, cells)) return true;
    foil_engine_fail("게임이 멈췄습니다: %s", wasm_runtime_get_exception(instance));
    return false;
}

static bool w4_open(const char *path, const char *save)
{
    char why[128] = "";
    if (!runtime_up) {
        RuntimeInitArgs args = {
            .mem_alloc_type = Alloc_With_Allocator,
            .mem_alloc_option.allocator = {.malloc_func = (void *) foil_wasm_malloc,
                                           .realloc_func = (void *) foil_wasm_realloc,
                                           .free_func = (void *) foil_wasm_free},
            .native_module_name = "env",
            .native_symbols = natives,
            .n_native_symbols = sizeof natives / sizeof *natives,
        };
        if (!wasm_runtime_full_init(&args)) {
            foil_engine_fail("메모리가 부족합니다");
            return false;
        }
        runtime_up = true;
    }

    size_t size = 0;
    cart = foil_read_file(path, CART_MAX, &size);
    if (!cart) {
        foil_engine_fail("게임 파일을 읽지 못했습니다");
        return false;
    }
    snprintf(disk_path, sizeof disk_path, "%s.disk", save);
    disk_dirty = false;
    disk_size = 0;
    uint8_t *saved = foil_read_file(disk_path, DISK_MAX, &size);
    if (saved) {
        memcpy(disk, saved, size);
        disk_size = (int) size;
        foil_big_free(saved);
    }

    module = wasm_runtime_load(cart, (uint32_t) size, why, sizeof why);
    if (module) instance = wasm_runtime_instantiate(module, WASM_STACK, 0, why, sizeof why);
    if (instance) exec = wasm_runtime_create_exec_env(instance, WASM_STACK);
    if (!exec || !(memory || power_on(instance))) {
        foil_engine_fail("실행할 수 없는 게임입니다%s%s", why[0] ? ": " : "", why);
        w4_close();
        return false;
    }

    update = wasm_runtime_lookup_function(instance, "update");
    if (!call("_start") || !call("_initialize") || !call("start")) {
        w4_close();
        return false;
    }
    return true;
}

static uint8_t w4_pad(uint32_t pad)
{
    uint8_t out = 0;
    if (pad & FOIL_PAD_A) out |= 1;
    if (pad & FOIL_PAD_B) out |= 2;
    if (pad & FOIL_PAD_LEFT) out |= 16;
    if (pad & FOIL_PAD_RIGHT) out |= 32;
    if (pad & FOIL_PAD_UP) out |= 64;
    if (pad & FOIL_PAD_DOWN) out |= 128;
    return out;
}

static void draw(uint16_t *fb)
{
    uint16_t color[4];
    for (int i = 0; i < 4; i++) {
        const uint32_t c = w4_read32LE(memory + AT_PALETTE + i * 4);
        color[i] = (uint16_t) (((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 0x001f));
    }
    const uint8_t *src = memory + AT_FRAME;
    for (int i = 0; i < SIZE * SIZE / 4; i++) {
        const uint8_t four = *src++;
        *fb++ = color[four & 3];
        *fb++ = color[(four >> 2) & 3];
        *fb++ = color[(four >> 4) & 3];
        *fb++ = color[four >> 6];
    }
}

static int w4_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    if (!instance) return -1;
    const bool touch = in->x >= 0 && in->y >= 0;
    memory[AT_PAD] = w4_pad(in->pad);
    if (touch) {
        w4_write16LE(memory + AT_MOUSE_X, (uint16_t) in->x);
        w4_write16LE(memory + AT_MOUSE_Y, (uint16_t) in->y);
    }
    memory[AT_MOUSE_BUTTONS] = touch ? 1 : 0;

    if (!(memory[AT_FLAGS] & 1)) w4_framebufferClear();
    if (update && !wasm_runtime_call_wasm(exec, update, 0, NULL)) {
        foil_engine_fail("게임이 멈췄습니다: %s", wasm_runtime_get_exception(instance));
        return -1;
    }
    w4_apuTick();
    if (fb) draw(fb);

    /* 32000 / 60 is not whole: 533, 533, 534. */
    static int step;
    step = (step + 1) % 3;
    const int frames = step ? 533 : 534;
    w4_apuWriteSamples(audio, (unsigned long) frames);
    return frames;
}

static bool w4_store(bool spot)
{
    (void) spot; /* these games keep their own progress on the cartridge disk */
    if (!instance || !disk_dirty) return instance != NULL;
    if (!foil_write_file(disk_path, disk, (size_t) disk_size)) return false;
    disk_dirty = false;
    return true;
}

static bool w4_resume(void) { return false; }

const foil_engine_t foil_engine_w4 = {
    .id = "w4",
    .label = "홈브류",
    .extensions = "wasm",
    .width = SIZE,
    .height = SIZE,
    .frame_us = 16667,
    .uses_touch = true,
    .open = w4_open,
    .frame = w4_frame,
    .store = w4_store,
    .resume = w4_resume,
    .close = w4_close,
};
