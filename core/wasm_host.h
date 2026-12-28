/* One WebAssembly runtime for every engine that runs bytecode. */
#pragma once

#include <stdbool.h>

#include "wasm_export.h"

/* Starts the runtime once. False, with the reason set, when there is no memory for it. */
bool foil_wasm_up(void);
/* Every import must come from `module` (or WASI, which is never answered), so that a file made
   for one engine cannot call into another. */
bool foil_wasm_imports_only(wasm_module_t m, const char *module);
/* What a program may call from `module`. The table stays where it is. */
bool foil_wasm_natives(const char *module, NativeSymbol *natives, uint32_t count);
