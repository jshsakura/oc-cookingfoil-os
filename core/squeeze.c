#include "squeeze.h"

#include <stdlib.h>

#ifdef ESP_PLATFORM
/* The chip has a decoder in its ROM, so this costs no flash. */
#include "esp_heap_caps.h"
#include "miniz.h"

size_t foil_inflate(const uint8_t *in, size_t size, uint8_t *out, size_t max)
{
    /* Its 11 KB of tables are read all the time; near memory if there is any to spare. */
    tinfl_decompressor *t = heap_caps_malloc_prefer(sizeof *t, 2, MALLOC_CAP_INTERNAL, MALLOC_CAP_SPIRAM);
    size_t used = size, got = max;
    if (!t) return 0;
    tinfl_init(t);
    const tinfl_status s = tinfl_decompress(t, in, &used, out, out, &got,
                                            TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF | TINFL_FLAG_COMPUTE_ADLER32);
    free(t);
    return s == TINFL_STATUS_DONE ? got : 0;
}
#else
#include <zlib.h>

size_t foil_inflate(const uint8_t *in, size_t size, uint8_t *out, size_t max)
{
    uLongf got = max;
    return uncompress(out, &got, in, size) == Z_OK ? got : 0;
}
#endif
