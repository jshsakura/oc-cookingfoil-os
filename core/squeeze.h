/* Unpacking zlib data in one go, into memory the caller has. */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* The number of bytes that came out, or 0 when the data is broken or does not fit. */
size_t foil_inflate(const uint8_t *in, size_t size, uint8_t *out, size_t max);
