#pragma once

#include <stddef.h>
#include <stdint.h>

/* The whole face, and the pieces that are laid over it when he moves. */
enum { MONI_FACE, MONI_EYES_OPEN, MONI_EYES_HALF, MONI_EYES_SHUT, MONI_MOUTH_SHUT, MONI_MOUTH_HALF, MONI_MOUTH_OPEN, MONI_PARTS };
typedef struct {
    const uint8_t *webp;
    size_t size;
    int16_t x, y, w, h; /* where it lies on the 466 dots */
} foil_part_t;
extern const foil_part_t foil_moni[MONI_PARTS];
