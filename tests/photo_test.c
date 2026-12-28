/* Photos brought to the size of their frame, upright, and files that are none. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "photo.h"
#include "port.h"

const char *port_data_dir(void) { return "."; }
int64_t port_us(void) { return 0; }

static int failures;
#define CHECK(good, words) ((good) ? (void) 0 : (void) (failures++, printf("WRONG %s\n", words)))

/* The same picture with what Exif says of how it was held put in behind its first two bytes. */
static uint8_t *turned(const uint8_t *data, size_t size, int way, size_t *out)
{
    const uint8_t head[36] = {0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 1, 3, 0, 1, 0, 0, 0, (uint8_t) way, 0, 0, 0, 0, 0, 0, 0};
    uint8_t *to = malloc(size + sizeof head);
    memcpy(to, data, 2), memcpy(to + 2, head, sizeof head), memcpy(to + 2 + sizeof head, data + 2, size - 2);
    *out = size + sizeof head;
    return to;
}
static int off(uint16_t a, uint16_t b) { return abs((a >> 11) - (b >> 11)) + abs((a >> 6 & 31) - (b >> 6 & 31)) + abs((a & 31) - (b & 31)); }

int main(void)
{
    enum { W = 60, H = 40 };
    static uint16_t up[W * H], other[W * H], big[1024 * 600];
    size_t size = 0, n;
    uint8_t *data = foil_read_file(FOIL_TESTS "/cover.jpg", 1 << 20, &size);
    if (!data) return 2;
    CHECK(foil_photo_unpack(data, size, W, H, up), "it is read");
    CHECK(foil_photo_unpack(data, size, 1024, 600, big), "larger than it is");
    static const uint8_t WAYS[] = {3, 6, 8};
    for (int k = 0; k < 3; k++) {
        const int way = WAYS[k], w = way == 3 ? W : H, h = way == 3 ? H : W;
        uint8_t *t = turned(data, size, way, &n);
        CHECK(foil_photo_unpack(t, n, w, h, other), "a turned one is read");
        long sum = 0;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const int sx = way == 6 ? y : way == 8 ? h - 1 - y : w - 1 - x, sy = way == 6 ? w - 1 - x : way == 8 ? x : h - 1 - y;
                sum += off(other[y * w + x], up[sy * W + sx]);
            }
        }
        CHECK(sum < (long) w * h, "it stands upright");
        free(t);
    }
    uint8_t *red = foil_read_file(FOIL_TESTS "/red.jpg", 4096, &n);
    CHECK(red && foil_photo_unpack(red, n, 8, 8, other) && off(other[20], (uint16_t) (28 << 11 | 10 << 5 | 2)) < 4, "red stays red");
    for (size_t cut = 0; cut < size; cut += 1 + size / 97) foil_photo_unpack(data, cut, W, H, other);
    for (int i = 0; i < 400; i++) {
        uint8_t *bad = turned(data, size, 6, &n);
        for (int k = 0; k < 6; k++) bad[(size_t) rand() % (k < 3 ? 400 : n)] = (uint8_t) rand();
        foil_photo_unpack(bad, n, W, H, other);
        free(bad);
    }
    CHECK(!foil_photo_unpack((const uint8_t *) "no picture", 10, W, H, other), "what is none is none");
    printf("photo: %d wrong\n", failures);
    return failures != 0;
}
