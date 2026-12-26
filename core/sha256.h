/* SHA-256, a piece at a time: what the hub says a file is, checked as it arrives. */
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[64];
} foil_sha256_t;

void foil_sha256_begin(foil_sha256_t *s);
void foil_sha256_add(foil_sha256_t *s, const uint8_t *data, size_t size);
void foil_sha256_end(foil_sha256_t *s, uint8_t out[32]);
