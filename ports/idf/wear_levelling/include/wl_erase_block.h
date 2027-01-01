#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "wear_levelling.h"
#ifdef __cplusplus
extern "C" {
#endif
/* 64 KB in one go, from `sector` (of 4 KB) on, a quarter of the time of sixteen single ones. False, and nothing is erased,
 * when these sectors do not lie in one block of the flash, which the levelling changes now and then. */
bool wl_erase_block(wl_handle_t handle, size_t sector);
#ifdef __cplusplus
}
#endif
