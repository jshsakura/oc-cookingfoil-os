#include "wasm_host.h"

#include <string.h>

#include "engine.h"

bool foil_wasm_up(void)
{
    static bool up;
    RuntimeInitArgs args = {
        .mem_alloc_type = Alloc_With_Allocator,
        .mem_alloc_option.allocator = {.malloc_func = (void *) foil_wasm_malloc,
                                       .realloc_func = (void *) foil_wasm_realloc,
                                       .free_func = (void *) foil_wasm_free},
    };
    if (!up && !(up = wasm_runtime_full_init(&args))) foil_engine_fail("Out of memory");
    return up;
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
