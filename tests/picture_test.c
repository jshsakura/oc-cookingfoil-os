/* Pictures cut by the clip, by the edge of the canvas, mirrored and tinted: each dot as a slow reader of the sheet has it. */
#include "../core/canvas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *foil_big_alloc(size_t size) { return malloc(size); }
void foil_big_free(void *p) { free(p); }

enum { W = 61, H = 47, PW = 90, PH = 40, INKS = 9 };
typedef struct { uint16_t color; uint8_t alpha, none; } ink_t;
static uint8_t sheet[40000], at_px[PH][PW]; /* the ink of each dot, 0 for none */
static ink_t inks[INKS];
static int roll(int n) { return rand() % n; }

static size_t make(void)
{
    uint8_t *const head = sheet, *body;
    const uint16_t four[4] = {1, PW, PH, INKS}, foot[2] = {0, 0};
    uint16_t box[4], length[PH];
    memset(at_px, 0, sizeof at_px);
    box[0] = (uint16_t) roll(20), box[1] = (uint16_t) roll(10), box[2] = (uint16_t) (PW - box[0] - roll(20)), box[3] = (uint16_t) (PH - box[1] - roll(10));
    const size_t frames = 20 + sizeof inks;
    memcpy(head, "TPR2", 4), memcpy(head + 4, four, 8), memcpy(head + 12, foot, 4);
    for (int i = 0; i < INKS; i++) inks[i] = (ink_t) {(uint16_t) rand(), (uint8_t) (i % 3 ? 255 : roll(256)), 0};
    memcpy(head + 20, inks, sizeof inks);
    const uint32_t start = (uint32_t) (frames + 12);
    memcpy(head + frames, &start, 4), memcpy(head + frames + 4, box, 8);
    body = head + start + 2 * box[3];
    for (int r = 0; r < box[3]; r++) {
        uint8_t *const row = body;
        for (int col = 0; col < box[2];) {
            const int kind = roll(3), left = box[2] - col, n = 1 + roll(left < 30 ? left : 30);
            uint8_t *px = &at_px[box[1] + r][box[0] + col];
            if (kind == 0) *body++ = (uint8_t) (n - 1);
            else if (kind == 1) { *body++ = (uint8_t) (63 + n), *body = (uint8_t) roll(INKS); memset(px, *body++ + 1, (size_t) n); }
            else { *body++ = (uint8_t) (127 + n); for (int i = 0; i < n; i++) *body = (uint8_t) roll(INKS), px[i] = (uint8_t) (*body++ + 1); }
            col += n;
        }
        length[r] = (uint16_t) (body - row);
    }
    memcpy(head + start, length, 2u * box[3]);
    const uint32_t size = (uint32_t) (body - head);
    memcpy(head + 16, &size, 4);
    return size;
}

int main(void)
{
    static uint16_t got[H][W], want[H][W];
    int drawn = 0;
    for (int turn = 0; turn < 20000; turn++) {
        const size_t size = make();
        uint8_t *data = malloc(size);
        memcpy(data, sheet, size);
        foil_picture_t *p = foil_picture_open(data, size);
        if (!p) return printf("the sheet of turn %d is refused\n", turn), 1;
        for (int r = 0; r < H; r++) for (int i = 0; i < W; i++) got[r][i] = want[r][i] = (uint16_t) rand();
        foil_canvas_t c = {.px = got[0], .w = W, .h = H}, one = {.px = want[0], .w = W, .h = H};
        const int cx = roll(W), cy = roll(H), cw = roll(W), ch = roll(H), x = roll(200) - 120, y = roll(110) - 50, flip = roll(2), tint = roll(4) ? -1 : 0x1234;
        foil_canvas_clip(&c, cx, cy, cw, ch), foil_canvas_clip(&one, cx, cy, cw, ch);
        foil_canvas_picture(&c, p, 0, x, y, 1, flip, tint);
        /* A box of one dot goes a way of its own, and mixes its colour just as a picture does. */
        for (int r = 0; r < PH; r++) for (int col = 0; col < PW; col++) {
            const int k = at_px[r][col], dx = x + (flip ? PW - 1 - col : col), dy = y + r;
            if (!k || dx < one.x0 || dx >= one.x1 || dy < one.y0 || dy >= one.y1) continue;
            const uint16_t over = tint < 0 ? inks[k - 1].color : (uint16_t) tint, under = want[dy][dx];
            const uint32_t m = 0x07e0f81f, u = (under | (uint32_t) under << 16) & m, o = (over | (uint32_t) over << 16) & m;
            const uint32_t mixed = (u + (((o - u) * (uint32_t) ((inks[k - 1].alpha + 4) >> 3)) >> 5)) & m;
            want[dy][dx] = inks[k - 1].alpha > 247 ? over : (uint16_t) (mixed | mixed >> 16);
            drawn++;
        }
        if (memcmp(got, want, sizeof got)) return printf("turn %d: x %d y %d clip %d %d %d %d mirrored %d\n", turn, x, y, cx, cy, cw, ch, flip), 1;
        foil_picture_close(p);
    }
    printf("20000 pictures, %d dots alike\n", drawn);
    return drawn < 100000;
}
