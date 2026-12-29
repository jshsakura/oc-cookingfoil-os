/* Signatures with a key of 32 random bytes, as SSH and others take them (RFC 8032). */
#pragma once

#include <stddef.h>
#include <stdint.h>

void ed25519_public(const uint8_t seed[32], uint8_t out[32]);
void ed25519_sign(const uint8_t seed[32], const uint8_t public[32], const uint8_t *text, size_t size, uint8_t out[64]);
