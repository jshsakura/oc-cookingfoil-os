#include "wasm_host.h"

#include <pthread.h>
#include <string.h>

#include "engine.h"

bool foil_wasm_up(void)
{
    static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
    static bool up;
    RuntimeInitArgs args = {
        .mem_alloc_type = Alloc_With_Allocator,
        .mem_alloc_option.allocator = {.malloc_func = (void *) foil_wasm_malloc,
                                       .realloc_func = (void *) foil_wasm_realloc,
                                       .free_func = (void *) foil_wasm_free},
    };
    pthread_mutex_lock(&once);
    if (!up && !(up = wasm_runtime_full_init(&args))) foil_engine_fail("Out of memory");
    const bool is_up = up;
    pthread_mutex_unlock(&once);
    /* Every thread that runs a program says so once; the one that started the runtime has. */
    return is_up && (wasm_runtime_thread_env_inited() || wasm_runtime_init_thread_env());
}

bool foil_wasm_imports_only(wasm_module_t m, const char *module)
{
    const int32_t n = wasm_runtime_get_import_count(m);
    for (int32_t i = 0; i < n; i++) {
        wasm_import_t import;
        wasm_runtime_get_import_type(m, i, &import);
        if (strcmp(import.module_name, module) && strcmp(import.module_name, "wasi_snapshot_preview1")) return false;
    }
    return true;
}

#ifndef __EMSCRIPTEN__
bool foil_wasm_natives(const char *module, NativeSymbol *natives, uint32_t count) { return wasm_runtime_register_natives(module, natives, count); }
#else
/*
 * In a browser a function may only be called as what it is, and the runtime calls all of them as if
 * they returned nothing. So there it is given one function for all, which looks up what is meant.
 * Every argument is 32 bits wide.
 */
typedef wasm_exec_env_t E;
typedef uint32_t U;
#define SHAPES(R) \
    switch (n) { \
    case 0: result = ((R (*)(E)) f)(e); break; \
    case 1: result = ((R (*)(E, U)) f)(e, A(0)); break; \
    case 2: result = ((R (*)(E, U, U)) f)(e, A(0), A(1)); break; \
    case 3: result = ((R (*)(E, U, U, U)) f)(e, A(0), A(1), A(2)); break; \
    case 4: result = ((R (*)(E, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3)); break; \
    case 5: result = ((R (*)(E, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4)); break; \
    case 6: result = ((R (*)(E, U, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4), A(5)); break; \
    default: wasm_runtime_set_exception(wasm_runtime_get_module_inst(e), "too many arguments"); \
    }
#define A(i) (*(U *) &args[i])

static void call(E e, uint64_t *args)
{
    const NativeSymbol *s = wasm_runtime_get_function_attachment(e);
    void *f = s->func_ptr;
    const char *end = strchr(s->signature, ')');
    const int n = (int) (end - s->signature) - 1;
    if (end[1] == 'i') {
        int32_t result = 0;
        SHAPES(int32_t)
        *(int32_t *) args = result;
    } else if (end[1] == 'I') {
        int64_t result = 0;
        SHAPES(int64_t)
        *(int64_t *) args = result;
    } else {
        switch (n) {
        case 0: ((void (*)(E)) f)(e); break;
        case 1: ((void (*)(E, U)) f)(e, A(0)); break;
        case 2: ((void (*)(E, U, U)) f)(e, A(0), A(1)); break;
        case 3: ((void (*)(E, U, U, U)) f)(e, A(0), A(1), A(2)); break;
        case 4: ((void (*)(E, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3)); break;
        case 5: ((void (*)(E, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4)); break;
        case 6: ((void (*)(E, U, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4), A(5)); break;
        case 7: ((void (*)(E, U, U, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4), A(5), A(6)); break;
        case 8: ((void (*)(E, U, U, U, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4), A(5), A(6), A(7)); break;
        case 9: ((void (*)(E, U, U, U, U, U, U, U, U, U)) f)(e, A(0), A(1), A(2), A(3), A(4), A(5), A(6), A(7), A(8)); break;
        default: wasm_runtime_set_exception(wasm_runtime_get_module_inst(e), "too many arguments");
        }
    }
}

bool foil_wasm_natives(const char *module, NativeSymbol *natives, uint32_t count)
{
    NativeSymbol *raw = foil_big_alloc(count * sizeof *raw);
    if (!raw) return false;
    for (uint32_t i = 0; i < count; i++) raw[i] = (NativeSymbol){natives[i].symbol, (void *) call, natives[i].signature, &natives[i]};
    return wasm_runtime_register_natives_raw(module, raw, count);
}
#endif
