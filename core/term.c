/* The terminal grid of term.h: a byte parser in front of a small set of screen edits. */
#include "term.h"

#include <string.h>

enum { GROUND, ESCAPE, CHARSET, CONTROL, TITLE, TITLE_END, STRING, STRING_END };

#define NUMBERS 16
#define ALL_ROWS(t) ((1u << (t)->rows) - 1)

/* ------------------------------------------------------------------ cells */

static term_cell_t blank(const term_t *t)
{
    /* Erased cells take the background in use, as xterm's do. */
    return (term_cell_t) {.ch = ' ', .fg = TERM_DEFAULT, .bg = t->pen.bg, .attr = 0};
}

static void touch(term_t *t, int row) { t->dirty |= 1u << row; }

static void touch_rows(term_t *t, int from, int to)
{
    for (int row = from; row <= to; row++) touch(t, row);
}

static void wipe(term_t *t, int row, int from, int to)
{
    const term_cell_t empty = blank(t);
    for (int col = from; col < to; col++) t->cells[row][col] = empty;
    touch(t, row);
}

/* A wide character whose other half was overwritten or shifted away becomes a space. */
static void mend(term_t *t, int row)
{
    term_cell_t *line = t->cells[row];
    for (int col = 0; col < t->cols; col++) {
        const bool head = line[col].attr & TERM_WIDE, tail = line[col].attr & TERM_WIDE_TAIL;
        const bool has_tail = col + 1 < t->cols && (line[col + 1].attr & TERM_WIDE_TAIL);
        const bool has_head = col > 0 && (line[col - 1].attr & TERM_WIDE);
        if ((head && !has_tail) || (tail && !has_head)) {
            line[col].ch = ' ';
            line[col].attr &= (uint8_t) ~(TERM_WIDE | TERM_WIDE_TAIL);
        }
    }
}

/* Moves the rows of a region up by `count`, leaving empty rows at its bottom. */
static void scroll_up(term_t *t, int top, int bottom, int count)
{
    const int height = bottom - top + 1;
    if (count <= 0 || height <= 0) return;
    if (count > height) count = height;
    memmove(t->cells[top], t->cells[top + count], sizeof t->cells[0] * (size_t) (height - count));
    for (int row = bottom - count + 1; row <= bottom; row++) wipe(t, row, 0, t->cols);
    touch_rows(t, top, bottom);
}

static void scroll_down(term_t *t, int top, int bottom, int count)
{
    const int height = bottom - top + 1;
    if (count <= 0 || height <= 0) return;
    if (count > height) count = height;
    memmove(t->cells[top + count], t->cells[top], sizeof t->cells[0] * (size_t) (height - count));
    for (int row = top; row < top + count; row++) wipe(t, row, 0, t->cols);
    touch_rows(t, top, bottom);
}

/* ------------------------------------------------------------------ cursor */

static int clamp(int value, int low, int high) { return value < low ? low : value > high ? high : value; }

static void move(term_t *t, int col, int row)
{
    /* With origin mode on, the cursor lives inside the scroll region. */
    const int low = t->pen.origin ? t->top : 0, high = t->pen.origin ? t->bottom : t->rows - 1;
    touch(t, t->pen.row);
    t->pen.col = clamp(col, 0, t->cols - 1);
    t->pen.row = clamp(row, low, high);
    t->wrap_next = false;
    touch(t, t->pen.row);
}

static void line_feed(term_t *t)
{
    if (t->pen.row == t->bottom) scroll_up(t, t->top, t->bottom, 1);
    else if (t->pen.row < t->rows - 1) {
        touch(t, t->pen.row);
        t->pen.row++;
        touch(t, t->pen.row);
    }
    t->wrap_next = false;
}

static void reverse_feed(term_t *t)
{
    if (t->pen.row == t->top) scroll_down(t, t->top, t->bottom, 1);
    else if (t->pen.row > 0) {
        touch(t, t->pen.row);
        t->pen.row--;
        touch(t, t->pen.row);
    }
    t->wrap_next = false;
}

static void save_pen(term_t *t) { t->saved[t->second] = t->pen; }

static void restore_pen(term_t *t)
{
    touch(t, t->pen.row);
    t->pen = t->saved[t->second];
    t->pen.col = clamp(t->pen.col, 0, t->cols - 1);
    t->pen.row = clamp(t->pen.row, 0, t->rows - 1);
    t->wrap_next = false;
    touch(t, t->pen.row);
}

/* ------------------------------------------------------------------ writing */

/* 0 for marks that join the character before them, 2 for East Asian wide ones. */
static int width_of(uint32_t ch)
{
    if ((ch >= 0x300 && ch <= 0x36f) || (ch >= 0x200b && ch <= 0x200f) || (ch >= 0xfe00 && ch <= 0xfe0f)
        || ch == 0xfeff)
        return 0;
    if ((ch >= 0x1100 && ch <= 0x115f) || (ch >= 0x2e80 && ch <= 0xa4cf) || (ch >= 0xac00 && ch <= 0xd7a3)
        || (ch >= 0xf900 && ch <= 0xfaff) || (ch >= 0xfe30 && ch <= 0xfe4f) || (ch >= 0xff00 && ch <= 0xff60)
        || (ch >= 0xffe0 && ch <= 0xffe6) || (ch >= 0x1f300 && ch <= 0x1f64f) || (ch >= 0x1f900 && ch <= 0x1f9ff)
        || (ch >= 0x20000 && ch <= 0x3fffd))
        return 2;
    return 1;
}

/* The line drawing set that ESC ( 0 selects, from '`' to '~'. */
static uint32_t drawn(uint32_t ch)
{
    static const uint16_t set[] = {
        0x25c6, 0x2592, 0x2409, 0x240c, 0x240d, 0x240a, 0x00b0, 0x00b1, 0x2424, 0x240b, 0x2518,
        0x2510, 0x250c, 0x2514, 0x253c, 0x23ba, 0x23bb, 0x2500, 0x23bc, 0x23bd, 0x251c, 0x2524,
        0x2534, 0x252c, 0x2502, 0x2264, 0x2265, 0x03c0, 0x2260, 0x00a3, 0x00b7,
    };
    return ch >= '`' && ch <= '~' ? set[ch - '`'] : ch;
}

static void put(term_t *t, uint32_t ch)
{
    if (ch < 0x80 && t->pen.charset[t->pen.shift] == '0') ch = drawn(ch);
    const int width = width_of(ch);
    if (!width) return;
    if (t->wrap_next && t->autowrap) {
        t->pen.col = 0;
        line_feed(t);
    }
    t->wrap_next = false;
    if (width == 2 && t->pen.col == t->cols - 1) {
        /* A wide character does not fit in the last cell: it starts the next line. */
        if (t->autowrap) {
            wipe(t, t->pen.row, t->pen.col, t->cols);
            t->pen.col = 0;
            line_feed(t);
        } else {
            t->pen.col = t->cols - 2;
        }
    }
    term_cell_t *line = t->cells[t->pen.row];
    const int col = t->pen.col;
    if (t->insert) memmove(line + col + width, line + col, sizeof *line * (size_t) (t->cols - col - width));
    line[col] = (term_cell_t) {ch, t->pen.fg, t->pen.bg, (uint8_t) (t->pen.attr | (width == 2 ? TERM_WIDE : 0))};
    if (width == 2) line[col + 1] = (term_cell_t) {0, t->pen.fg, t->pen.bg, (uint8_t) (t->pen.attr | TERM_WIDE_TAIL)};
    mend(t, t->pen.row);
    touch(t, t->pen.row);
    t->last = ch;
    if (col + width >= t->cols) {
        /* The cursor waits on the last cell; the next character is what wraps. */
        t->pen.col = t->cols - 1;
        t->wrap_next = true;
    } else {
        t->pen.col = col + width;
    }
}

static void answer(term_t *t, const char *text)
{
    const int size = (int) strlen(text);
    if (t->answer_size + size > (int) sizeof t->answer) return;
    memcpy(t->answer + t->answer_size, text, (size_t) size);
    t->answer_size += size;
}

/* A number as text, written backwards into `out`; returns its start. */
static char *digits(char *end, int value)
{
    *--end = 0;
    do *--end = (char) ('0' + value % 10);
    while (value /= 10);
    return end;
}

static void control_char(term_t *t, uint8_t c)
{
    switch (c) {
    case 7: t->bell = true; break;
    case 8:
        if (t->pen.col > 0) move(t, t->pen.col - 1, t->pen.row);
        else t->wrap_next = false;
        break;
    case 9: {
        const int col = clamp((t->pen.col / 8 + 1) * 8, 0, t->cols - 1);
        touch(t, t->pen.row);
        t->pen.col = col;
        break;
    }
    case 10:
    case 11:
    case 12: line_feed(t); break;
    case 13:
        touch(t, t->pen.row);
        t->pen.col = 0;
        t->wrap_next = false;
        break;
    case 14: t->pen.shift = 1; break;
    case 15: t->pen.shift = 0; break;
    default: break;
    }
}

/* ------------------------------------------------------------------ screens and modes */

static void clear_all(term_t *t)
{
    for (int row = 0; row < t->rows; row++) wipe(t, row, 0, t->cols);
}

static void swap_screen(term_t *t, bool second)
{
    if (t->second == second) return;
    if (second) {
        memcpy(t->other, t->cells, sizeof t->cells);
        t->second = true;
        clear_all(t);
    } else {
        memcpy(t->cells, t->other, sizeof t->cells);
        t->second = false;
    }
    t->dirty = ALL_ROWS(t);
}

static void reset(term_t *t)
{
    const int cols = t->cols, rows = t->rows;
    memset(t, 0, sizeof *t);
    t->cols = cols, t->rows = rows;
    t->pen.fg = t->pen.bg = TERM_DEFAULT;
    t->pen.charset[0] = t->pen.charset[1] = 'B';
    t->saved[0] = t->saved[1] = t->pen;
    t->bottom = rows - 1;
    t->autowrap = t->cursor_on = true;
    clear_all(t);
    memcpy(t->other, t->cells, sizeof t->cells);
    t->dirty = ALL_ROWS(t);
}

static void set_mode(term_t *t, int mode, bool on)
{
    if (t->mark == '?') {
        switch (mode) {
        case 1: t->app_cursor = on; break;
        case 6:
            t->pen.origin = on;
            move(t, 0, t->top);
            break;
        case 7: t->autowrap = on; break;
        case 25:
            t->cursor_on = on;
            touch(t, t->pen.row);
            break;
        case 47:
        case 1047: swap_screen(t, on); break;
        case 1048:
            if (on) save_pen(t);
            else restore_pen(t);
            break;
        case 1049:
            if (on) {
                save_pen(t);
                swap_screen(t, true);
            } else {
                swap_screen(t, false);
                restore_pen(t);
            }
            break;
        default: break; /* mouse reports, pasting brackets, blinking: nothing to do */
        }
    } else if (!t->mark && mode == 4) {
        t->insert = on;
    }
}

/* ------------------------------------------------------------------ colours */

static const uint8_t palette[16][3] = {
    {0, 0, 0},       {205, 0, 0},   {0, 205, 0},   {205, 205, 0}, {0, 0, 238},    {205, 0, 205},
    {0, 205, 205},   {229, 229, 229}, {127, 127, 127}, {255, 0, 0},   {0, 255, 0},    {255, 255, 0},
    {92, 92, 255},   {255, 0, 255}, {0, 255, 255}, {255, 255, 255},
};

static uint8_t nearest(int r, int g, int b)
{
    int best = 0;
    long best_distance = -1;
    for (int i = 0; i < 16; i++) {
        const long dr = r - palette[i][0], dg = g - palette[i][1], db = b - palette[i][2];
        const long distance = dr * dr + dg * dg + db * db;
        if (best_distance < 0 || distance < best_distance) best = i, best_distance = distance;
    }
    return (uint8_t) best;
}

/* One of the 256 colours as one of the 16. */
static uint8_t indexed(int n)
{
    if (n < 0 || n > 255) return TERM_DEFAULT;
    if (n < 16) return (uint8_t) n;
    if (n >= 232) {
        const int level = 8 + (n - 232) * 10;
        return nearest(level, level, level);
    }
    static const uint8_t step[6] = {0, 95, 135, 175, 215, 255};
    n -= 16;
    return nearest(step[n / 36], step[n / 6 % 6], step[n % 6]);
}

/* Reads the colour that follows 38 or 48 at `*i` and leaves `*i` on its last number. */
static uint8_t long_colour(const term_t *t, int *i)
{
    const int kind = *i + 1 < t->count ? t->number[*i + 1] : -1;
    if (kind == 5) {
        const int n = *i + 2 < t->count ? t->number[*i + 2] : -1;
        *i += 2;
        return indexed(n);
    }
    if (kind == 2) {
        /* Written with colons there is one more field, for a colour space, before the three. */
        int at = *i + 2;
        if (*i + 5 < t->count && (t->colon >> (*i + 5) & 1)) at++;
        if (at + 2 >= t->count) {
            *i = t->count;
            return TERM_DEFAULT;
        }
        *i = at + 2;
        return nearest(t->number[at] & 255, t->number[at + 1] & 255, t->number[at + 2] & 255);
    }
    *i = t->count;
    return TERM_DEFAULT;
}

static void set_colours(term_t *t)
{
    if (!t->count) t->number[0] = 0, t->count = 1;
    for (int i = 0; i < t->count; i++) {
        const int n = t->number[i];
        if (n == 0) t->pen.fg = t->pen.bg = TERM_DEFAULT, t->pen.attr = 0;
        else if (n == 1) t->pen.attr |= TERM_BOLD;
        else if (n == 4) t->pen.attr |= TERM_UNDERLINE;
        else if (n == 7) t->pen.attr |= TERM_REVERSE;
        else if (n == 22) t->pen.attr &= (uint8_t) ~TERM_BOLD;
        else if (n == 24) t->pen.attr &= (uint8_t) ~TERM_UNDERLINE;
        else if (n == 27) t->pen.attr &= (uint8_t) ~TERM_REVERSE;
        else if (n >= 30 && n <= 37) t->pen.fg = (uint8_t) (n - 30);
        else if (n == 38) t->pen.fg = long_colour(t, &i);
        else if (n == 39) t->pen.fg = TERM_DEFAULT;
        else if (n >= 40 && n <= 47) t->pen.bg = (uint8_t) (n - 40);
        else if (n == 48) t->pen.bg = long_colour(t, &i);
        else if (n == 49) t->pen.bg = TERM_DEFAULT;
        else if (n >= 90 && n <= 97) t->pen.fg = (uint8_t) (n - 90 + 8);
        else if (n >= 100 && n <= 107) t->pen.bg = (uint8_t) (n - 100 + 8);
    }
}

/* ------------------------------------------------------------------ control sequences */

static void shift_cells(term_t *t, int count, bool insert)
{
    term_cell_t *line = t->cells[t->pen.row];
    const int col = t->pen.col, room = t->cols - col;
    count = clamp(count, 1, room);
    if (insert) {
        memmove(line + col + count, line + col, sizeof *line * (size_t) (room - count));
        wipe(t, t->pen.row, col, col + count);
    } else {
        memmove(line + col, line + col + count, sizeof *line * (size_t) (room - count));
        wipe(t, t->pen.row, t->cols - count, t->cols);
    }
    mend(t, t->pen.row);
    t->wrap_next = false;
}

static void erase_display(term_t *t, int how)
{
    if (how == 0) {
        wipe(t, t->pen.row, t->pen.col, t->cols);
        for (int row = t->pen.row + 1; row < t->rows; row++) wipe(t, row, 0, t->cols);
    } else if (how == 1) {
        for (int row = 0; row < t->pen.row; row++) wipe(t, row, 0, t->cols);
        wipe(t, t->pen.row, 0, t->pen.col + 1);
    } else if (how == 2 || how == 3) {
        clear_all(t);
    }
    mend(t, t->pen.row);
    t->wrap_next = false;
}

static void erase_line(term_t *t, int how)
{
    if (how == 0) wipe(t, t->pen.row, t->pen.col, t->cols);
    else if (how == 1) wipe(t, t->pen.row, 0, t->pen.col + 1);
    else if (how == 2) wipe(t, t->pen.row, 0, t->cols);
    mend(t, t->pen.row);
    t->wrap_next = false;
}

static void report(term_t *t, int what)
{
    if (what == 5) {
        answer(t, "\033[0n");
    } else if (what == 6) {
        char row[12], col[12], text[32] = "\033[";
        strcat(text, digits(row + sizeof row, t->pen.row - (t->pen.origin ? t->top : 0) + 1));
        strcat(text, ";");
        strcat(text, digits(col + sizeof col, t->pen.col + 1));
        strcat(text, "R");
        answer(t, text);
    }
}

static void control(term_t *t, uint8_t final)
{
    /* A missing number reads as 0; most commands take that to mean 1. */
    const int first = t->count > 0 ? t->number[0] : 0, second = t->count > 1 ? t->number[1] : 0;
    const int n = first > 0 ? first : 1;
    const int base = t->pen.origin ? t->top : 0;
    if (t->between) {
        /* ESC [ ! p puts the terminal back as it started; the rest set things it has not got. */
        if (t->between == '!' && final == 'p') reset(t);
        return;
    }
    if (t->mark && final != 'h' && final != 'l' && final != 'c') return;
    switch (final) {
    case 'A': {
        /* Inside the scroll region the cursor stops at its edge. */
        const int roof = t->pen.row >= t->top ? t->top : 0;
        move(t, t->pen.col, t->pen.row - n < roof ? roof : t->pen.row - n);
        break;
    }
    case 'B':
    case 'e': {
        const int floor = t->pen.row <= t->bottom ? t->bottom : t->rows - 1;
        move(t, t->pen.col, t->pen.row + n > floor ? floor : t->pen.row + n);
        break;
    }
    case 'C':
    case 'a': move(t, t->pen.col + n, t->pen.row); break;
    case 'D': move(t, t->pen.col - n, t->pen.row); break;
    case 'E': move(t, 0, t->pen.row + n); break;
    case 'F': move(t, 0, t->pen.row - n); break;
    case 'G':
    case '`': move(t, n - 1, t->pen.row); break;
    case 'd': move(t, t->pen.col, base + n - 1); break;
    case 'H':
    case 'f': move(t, (second > 0 ? second : 1) - 1, base + n - 1); break;
    case 'J': erase_display(t, first); break;
    case 'K': erase_line(t, first); break;
    case 'L':
        if (t->pen.row >= t->top && t->pen.row <= t->bottom) scroll_down(t, t->pen.row, t->bottom, n);
        break;
    case 'M':
        if (t->pen.row >= t->top && t->pen.row <= t->bottom) scroll_up(t, t->pen.row, t->bottom, n);
        break;
    case '@': shift_cells(t, n, true); break;
    case 'P': shift_cells(t, n, false); break;
    case 'X':
        wipe(t, t->pen.row, t->pen.col, clamp(t->pen.col + n, 0, t->cols));
        mend(t, t->pen.row);
        t->wrap_next = false;
        break;
    case 'S': scroll_up(t, t->top, t->bottom, n); break;
    case 'T': scroll_down(t, t->top, t->bottom, n); break;
    case 'b':
        /* Repeats the last character; curses uses it for runs. */
        if (t->last) {
            const uint32_t again = t->last;
            for (int i = 0; i < n && i < t->cols * t->rows; i++) put(t, again);
        }
        break;
    case 'm': set_colours(t); break;
    case 'r': {
        const int top = n - 1, bottom = (second > 0 ? second : t->rows) - 1;
        if (top < bottom && bottom < t->rows) {
            t->top = top, t->bottom = bottom;
            move(t, 0, t->pen.origin ? top : 0);
        }
        break;
    }
    case 's': save_pen(t); break;
    case 'u': restore_pen(t); break;
    case 'h':
    case 'l':
        for (int i = 0; i < t->count; i++) set_mode(t, t->number[i], final == 'h');
        break;
    case 'n': report(t, first); break;
    case 'c':
        /* Who are you: a VT100 with the advanced video option, as xterm says by default. */
        if (!t->mark && first == 0) answer(t, "\033[?1;2c");
        else if (t->mark == '>' && first == 0) answer(t, "\033[>0;0;0c");
        break;
    default: break;
    }
}

static void escape(term_t *t, uint8_t c)
{
    t->state = GROUND;
    switch (c) {
    case '[':
        t->state = CONTROL;
        t->count = 0, t->mark = 0, t->between = 0, t->colon = 0;
        memset(t->number, 0, sizeof t->number);
        break;
    case ']': t->state = TITLE; break;
    case 'P':
    case 'X':
    case '^':
    case '_': t->state = STRING; break;
    case '(':
    case ')':
        t->between = c;
        t->state = CHARSET;
        break;
    case '*':
    case '+':
    case '#':
    case '%':
    case ' ':
        /* One more byte belongs to these; it is read and dropped. */
        t->between = 0;
        t->state = CHARSET;
        break;
    case '7': save_pen(t); break;
    case '8': restore_pen(t); break;
    case 'D': line_feed(t); break;
    case 'E':
        touch(t, t->pen.row);
        t->pen.col = 0;
        line_feed(t);
        break;
    case 'M': reverse_feed(t); break;
    case 'c': reset(t); break;
    default: break; /* keypad modes and tab stops */
    }
}

static void control_byte(term_t *t, uint8_t c)
{
    if (c >= '0' && c <= '9') {
        if (!t->count) t->count = 1;
        int *number = &t->number[t->count - 1];
        if (t->count <= NUMBERS && *number < 100000) *number = *number * 10 + (c - '0');
    } else if (c == ';' || c == ':') {
        if (!t->count) t->count = 1;
        if (t->count < NUMBERS) {
            if (c == ':') t->colon |= (uint16_t) (1u << t->count);
            t->count++;
        } else {
            /* More numbers than fit: the rest fold into the last and the command is dropped. */
            t->between = 0xff;
        }
    } else if (c >= '<' && c <= '?') {
        t->mark = c;
    } else if (c >= ' ' && c <= '/') {
        if (t->between != 0xff) t->between = c;
    } else if (c >= '@' && c <= '~') {
        t->state = GROUND;
        if (t->between != 0xff) control(t, c);
    }
}

static void ground(term_t *t, uint8_t c)
{
    if (t->utf_left) {
        if ((c & 0xc0) == 0x80) {
            t->utf_code = t->utf_code << 6 | (c & 0x3f);
            if (!--t->utf_left) put(t, t->utf_code >= 0x80 && t->utf_code <= 0x10ffff ? t->utf_code : 0xfffd);
            return;
        }
        /* A character broken off half way shows as the replacement mark. */
        t->utf_left = 0;
        put(t, 0xfffd);
    }
    if (c < 0x80) {
        if (c != 0x7f) put(t, c);
    } else if ((c & 0xe0) == 0xc0) {
        t->utf_code = c & 0x1f, t->utf_left = 1;
    } else if ((c & 0xf0) == 0xe0) {
        t->utf_code = c & 0x0f, t->utf_left = 2;
    } else if ((c & 0xf8) == 0xf0) {
        t->utf_code = c & 0x07, t->utf_left = 3;
    } else {
        put(t, 0xfffd);
    }
}

static void feed_byte(term_t *t, uint8_t c)
{
    /* A title or other string ends at BEL or at ESC \ and is not shown. */
    if (t->state == TITLE || t->state == STRING) {
        if (c == 7 && t->state == TITLE) t->state = GROUND;
        else if (c == 27) t->state = t->state == TITLE ? TITLE_END : STRING_END;
        else if (c == 0x18 || c == 0x1a) t->state = GROUND;
        return;
    }
    if (t->state == TITLE_END || t->state == STRING_END) {
        if (c == '\\') {
            t->state = GROUND;
            return;
        }
        /* Not the end of the string after all: the ESC starts something new. */
        t->state = ESCAPE;
    }
    if (c == 27) {
        t->state = ESCAPE;
        t->utf_left = 0;
        return;
    }
    if (c == 0x18 || c == 0x1a) {
        t->state = GROUND;
        return;
    }
    /* Control characters act at once, also in the middle of a sequence. */
    if (c < 32) {
        t->utf_left = 0;
        control_char(t, c);
        return;
    }
    switch (t->state) {
    case ESCAPE: escape(t, c); break;
    case CHARSET:
        if (t->between == '(') t->pen.charset[0] = c;
        else if (t->between == ')') t->pen.charset[1] = c;
        t->state = GROUND;
        break;
    case CONTROL: control_byte(t, c); break;
    default: ground(t, c); break;
    }
}

/* ------------------------------------------------------------------ outside */

void term_start(term_t *t, int cols, int rows)
{
    t->cols = clamp(cols, 2, TERM_COLS_MAX);
    t->rows = clamp(rows, 2, TERM_ROWS_MAX);
    reset(t);
}

void term_feed(term_t *t, const uint8_t *bytes, int count)
{
    for (int i = 0; i < count; i++) feed_byte(t, bytes[i]);
}

int term_cols(const term_t *t) { return t->cols; }
int term_rows(const term_t *t) { return t->rows; }
const term_cell_t *term_row(const term_t *t, int row) { return t->cells[clamp(row, 0, t->rows - 1)]; }

bool term_cursor(const term_t *t, int *col, int *row)
{
    *col = t->pen.col, *row = t->pen.row;
    return t->cursor_on;
}

uint32_t term_take_dirty(term_t *t)
{
    const uint32_t dirty = t->dirty;
    t->dirty = 0;
    return dirty;
}

bool term_take_bell(term_t *t)
{
    const bool rang = t->bell;
    t->bell = false;
    return rang;
}

int term_take_answer(term_t *t, uint8_t *out, int max)
{
    const int n = t->answer_size < max ? t->answer_size : max;
    memcpy(out, t->answer, (size_t) n);
    memmove(t->answer, t->answer + n, (size_t) (t->answer_size - n));
    t->answer_size -= n;
    return n;
}

bool term_app_cursor(const term_t *t) { return t->app_cursor; }
