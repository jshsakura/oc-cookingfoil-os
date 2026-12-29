/*
 * A terminal as a grid of cells: bytes from a remote shell go in, and what a screen has
 * to draw comes out. It draws nothing and talks to nobody, so it runs the same in a test.
 *
 * It understands what a login shell and the usual tools send to TERM=xterm: UTF-8,
 * cursor moves, erasing, colours, a scroll region, inserting and deleting, the second
 * screen that editors use, and line drawing. There is no scrollback.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef FOIL_TABLET
#define TERM_COLS_MAX 80
#define TERM_ROWS_MAX 32 /* what a dirty mask holds */
#else
#define TERM_COLS_MAX 64
#define TERM_ROWS_MAX 24
#endif

/* What a remote should be told this terminal is. */
#define TERM_NAME "xterm"

/* Colours 0 to 7 are the dark ones and 8 to 15 the bright ones, in the usual order:
   black, red, green, yellow, blue, magenta, cyan, white. */
#define TERM_DEFAULT 16

enum {
    TERM_BOLD = 1,
    TERM_REVERSE = 2,
    TERM_UNDERLINE = 4,
    /* The left half of a character two cells wide, such as a Hangul syllable. */
    TERM_WIDE = 8,
    /* The right half: `ch` is 0 and nothing is drawn for it. */
    TERM_WIDE_TAIL = 16,
};

typedef struct {
    uint32_t ch; /* a Unicode code point; a space where nothing was written */
    uint8_t fg, bg; /* 0 to 15, or TERM_DEFAULT */
    uint8_t attr;
} term_cell_t;

typedef struct {
    int col, row;
    uint8_t fg, bg, attr;
    bool origin;
    uint8_t charset[2];
    uint8_t shift;
} term_pen_t;

/* About 25 KB. Read it through the functions below; the fields are here so that it can
   be placed without an allocator. */
typedef struct {
    int cols, rows;
    term_pen_t pen;
    term_pen_t saved[2];
    int top, bottom;
    bool wrap_next, autowrap, insert, cursor_on, app_cursor, second;
    uint8_t state, mark, between;
    uint8_t count;
    uint16_t colon;
    int number[16];
    uint8_t utf_left;
    uint32_t utf_code;
    uint32_t last;
    uint32_t dirty;
    bool bell;
    uint8_t answer[48];
    int answer_size;
    term_cell_t cells[TERM_ROWS_MAX][TERM_COLS_MAX];
    term_cell_t other[TERM_ROWS_MAX][TERM_COLS_MAX];
} term_t;

/* An empty screen of `cols` by `rows`, cut down to the largest size where they ask for more. */
void term_start(term_t *t, int cols, int rows);
void term_feed(term_t *t, const uint8_t *bytes, int count);

int term_cols(const term_t *t);
int term_rows(const term_t *t);
/* The `cols` cells of one row, left to right. */
const term_cell_t *term_row(const term_t *t, int row);
/* Where the cursor is; false while the remote has hidden it. */
bool term_cursor(const term_t *t, int *col, int *row);

/* One bit for every row that changed since the last call, row 0 in bit 0. A cursor that
   moved marks the row it left and the row it reached. */
uint32_t term_take_dirty(term_t *t);
/* True once for every bell that rang since the last call. */
bool term_take_bell(term_t *t);
/* What the terminal owes the remote, such as its cursor position when asked. Send these
   bytes on; returns how many were taken. */
int term_take_answer(term_t *t, uint8_t *out, int max);
/* True while the remote wants arrow keys as ESC O A instead of ESC [ A. */
bool term_app_cursor(const term_t *t);
