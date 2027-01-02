/*
 * The first record of a secure line (the TLS ClientHello), cut in two inside the name of the server. A handshake
 * message may lie across records (RFC 8446, 5.1), so the server reads the same greeting; what sits on the way and
 * breaks a line by the name it reads in one piece does not.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define HELLO_MORE 5 /* the second record has a header of its own */

/* `in` is one whole record of `size` bytes. `out` has room for size + HELLO_MORE. Gives the size of the first of the two
 * records in `out`, or 0 when this is no such greeting or it names nobody, and then `out` is not touched. */
size_t hello_cut(const uint8_t *in, size_t size, uint8_t *out);
