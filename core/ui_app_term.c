/*
 * The terminal: a shell on another machine, over SSH. It asks where to go and as whom,
 * shows the key of a machine it has not met before going on, and then is a small dark
 * panel of letters. A line is typed on the keyboard and sent whole; the keys under the
 * panel are the ones a line cannot carry. Leaving the screen leaves the session open.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "shell.h"
#include "term.h"
#include "ui_kit.h"

LV_FONT_DECLARE(foil_mono_15);
#ifdef FOIL_TABLET
LV_FONT_DECLARE(foil_mono_20);
#endif

enum { COLS = 36, ROWS = 13, CELL_W = 9, CELL_H = 19, PAD = 4, PANEL_X = 67, PANEL_Y = 74 };
/* On a tablet, in its own pixels: the panel is as wide as the page, and under it a row of keys. */
enum { W_CELL_W = 12, W_CELL_H = 24, W_X = 34, W_Y = 78, W_FOOT = 26, W_KEY = 50, W_GAP = 8, W_PAD = 8, W_TALL = 50, W_NARROW = 5 };
enum { K_HOST, K_USER, K_PASS, K_GO, K_TRUST, K_REFUSE, K_CLOSE, K_TYPE, K_TAB, K_STOP, K_UP, K_DOWN, K_ENTER, K_LEFT, K_RIGHT, K_ESC, K_FOLD };
#define PANEL 0x0c0c10
#define PANEL_INK 0xd8d8de

static struct {
    char host[64], user[32], password[64];
    term_t *term;
    lv_obj_t *grid;
    foil_shell_state_t shown;
    bool loaded;
    bool typing;    /* the keys are up under the panel (tablet) */
    int cols, rows; /* those the session began with */
    int room;       /* how high what is seen of the panel is, 0 for all of it */
} t;

static void where(char *out, size_t size) { snprintf(out, size, "%s/shell/last", port_home_dir()); }

/* The machine and the name are kept; the password is not written anywhere and is asked again after a restart. */
static void load(void)
{
    char path[300];
    if (t.loaded) return;
    t.loaded = true;
    where(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(t.host, sizeof t.host, f)) t.host[strcspn(t.host, "\r\n")] = 0;
    if (fgets(t.user, sizeof t.user, f)) t.user[strcspn(t.user, "\r\n")] = 0;
    fclose(f);
}

static void keep(void)
{
    char path[300];
    snprintf(path, sizeof path, "%s/shell", port_home_dir());
    mkdir(path, 0777);
    where(path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%s\n%s\n", t.host, t.user);
    fclose(f);
}

static void got_host(const char *text) { snprintf(t.host, sizeof t.host, "%s", text); keep(); ui_back(); }
static void got_user(const char *text) { snprintf(t.user, sizeof t.user, "%s", text); keep(); ui_back(); }
static void got_pass(const char *text) { snprintf(t.password, sizeof t.password, "%s", text); ui_back(); }

static void send(const char *bytes) { foil_shell_write((const uint8_t *) bytes, (int) strlen(bytes)); }

/* A typed line goes out with its Enter. */
static void got_line(const char *text)
{
    send(text);
    send("\r");
    if (!ui_wide()) return ui_back();
    /* The next one may follow at once. */
    ui_keys_begin_latin("Command", "", got_line);
    ui_again();
}

/* "name:port" or a bare name, which means port 22. */
static void connect(void)
{
    char host[64];
    int port = 22;
    snprintf(host, sizeof host, "%s", t.host);
    char *colon = strrchr(host, ':');
    if (colon && atoi(colon + 1) > 0) {
        port = atoi(colon + 1);
        *colon = 0;
    }
    if (!t.term) t.term = malloc(sizeof *t.term);
    if (!t.term) return ui_fail("Out of memory");
    t.cols = COLS, t.rows = ROWS, t.typing = false;
    if (ui_wide()) {
        t.cols = (ui.page_w - 2 * W_X - 2 * W_PAD) / W_CELL_W;
        t.rows = (ui.page_h - W_Y - W_FOOT - W_KEY - W_GAP - 2 * W_PAD) / W_CELL_H;
        if (t.cols > TERM_COLS_MAX) t.cols = TERM_COLS_MAX;
        if (t.rows > TERM_ROWS_MAX) t.rows = TERM_ROWS_MAX;
    }
    term_start(t.term, t.cols, t.rows);
    foil_shell_open(host, port, t.user, t.password, t.cols, t.rows);
}

static void term_key(int key)
{
    const bool arrows = t.term && term_app_cursor(t.term);
    switch (key) {
    case K_HOST: ui_keys_begin_latin("Address", t.host, got_host); return ui_go(S_KEYS);
    case K_USER: ui_keys_begin_latin("User", t.user, got_user); return ui_go(S_KEYS);
    case K_PASS: ui_keys_begin_latin("Password", "", got_pass); return ui_go(S_KEYS);
    case K_TYPE:
        ui_keys_begin_latin("Command", "", got_line);
        if (!ui_wide()) return ui_go(S_KEYS);
        t.typing = true;
        break;
    case K_FOLD: t.typing = false; break;
    case K_ESC: return send("\033");
    case K_LEFT: return send(arrows ? "\033OD" : "\033[D");
    case K_RIGHT: return send(arrows ? "\033OC" : "\033[C");
    case K_GO: connect(); break;
    case K_TRUST: foil_shell_trust(true); break;
    case K_REFUSE: foil_shell_trust(false); break;
    case K_CLOSE: foil_shell_close(); break;
    case K_TAB: return send("\t");
    case K_STOP: return send("\003");
    case K_UP: return send(arrows ? "\033OA" : "\033[A");
    case K_DOWN: return send(arrows ? "\033OB" : "\033[B");
    case K_ENTER: return send("\r");
    default: break;
    }
    ui_again();
}

/* ------------------------------------------------------------------ the panel of letters */

static const uint32_t INKS[16] = {0x1c1c22, 0xe0555a, 0x6cc56c, 0xe6c04a, 0x5a9cf0, 0xc678dd, 0x4fc4cf, 0xc8c8d0,
                                  0x6a6a76, 0xff7b80, 0x93e493, 0xffd76a, 0x82b6ff, 0xdf9cf2, 0x7fe2ec, 0xffffff};

static int utf8(uint32_t c, char *out)
{
    if (c < 0x80) return out[0] = (char) c, 1;
    if (c < 0x800) return out[0] = (char) (0xc0 | c >> 6), out[1] = (char) (0x80 | (c & 63)), 2;
    if (c < 0x10000) return out[0] = (char) (0xe0 | c >> 12), out[1] = (char) (0x80 | (c >> 6 & 63)), out[2] = (char) (0x80 | (c & 63)), 3;
    out[0] = (char) (0xf0 | c >> 18), out[1] = (char) (0x80 | (c >> 12 & 63)), out[2] = (char) (0x80 | (c >> 6 & 63)), out[3] = (char) (0x80 | (c & 63));
    return 4;
}

static void colours(const term_cell_t *c, uint32_t *ink, uint32_t *ground, bool *filled)
{
    const int fg = c->fg < 8 && (c->attr & TERM_BOLD) ? c->fg + 8 : c->fg;
    uint32_t i = c->fg == TERM_DEFAULT ? PANEL_INK : INKS[fg], g = c->bg == TERM_DEFAULT ? PANEL : INKS[c->bg];
    if (c->attr & TERM_REVERSE) {
        const uint32_t swap = i;
        i = g, g = swap;
    }
    *ink = i, *ground = g, *filled = g != PANEL;
}

/* Drawn straight from the cells: a run of letters that look alike is one piece of text. */
static void grid_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t box;
    lv_obj_get_coords(lv_event_get_target(e), &box);
    if (!t.term) return;
    const bool wide_page = ui_wide();
    const int cw = wide_page ? W_CELL_W : P(CELL_W), ch = wide_page ? W_CELL_H : P(CELL_H), pad = wide_page ? W_PAD : P(PAD), left = box.x1 + pad, top = box.y1 + pad;
    const lv_font_t *mono = &foil_mono_15;
#ifdef FOIL_TABLET
    if (wide_page) mono = &foil_mono_20;
#endif
    lv_draw_label_dsc_t words;
    lv_draw_label_dsc_init(&words);
    words.text_local = 1;
    lv_draw_rect_dsc_t fill;
    lv_draw_rect_dsc_init(&fill);
    int cursor_col = 0, cursor_row = 0;
    const bool cursor = term_cursor(t.term, &cursor_col, &cursor_row);
    for (int row = 0; row < t.rows; row++) {
        const int y = top + row * ch;
        if (y > layer->_clip_area.y2 || y + ch < layer->_clip_area.y1) continue;
        const term_cell_t *cells = term_row(t.term, row);
        for (int col = 0; col < t.cols;) {
            uint32_t ink, ground;
            bool filled;
            colours(&cells[col], &ink, &ground, &filled);
            char text[TERM_COLS_MAX * 4 + 1];
            int size = 0, end = col;
            /* A run ends where the look changes, and a wide letter stands alone so that it cannot push its neighbours. */
            while (end < t.cols) {
                uint32_t i2, g2;
                bool f2;
                colours(&cells[end], &i2, &g2, &f2);
                const bool wide = cells[end].attr & TERM_WIDE;
                if (i2 != ink || g2 != ground || (wide && end > col)) break;
                size += utf8(cells[end].ch ? cells[end].ch : ' ', text + size);
                end += wide ? 2 : 1;
                if (wide) break;
            }
            text[size] = 0;
            lv_area_t at = {left + col * cw, y, left + end * cw - 1, y + ch - 1};
            if (filled) {
                fill.bg_color = C(ground);
                lv_draw_rect(layer, &fill, &at);
            }
            /* The terminal's own letters are Latin; anything wide, such as Hangul, borrows the system's. */
            words.font = cells[col].attr & TERM_WIDE ? &foil_text_20 : mono;
            words.color = C(ink);
            words.text = text;
            lv_draw_label(layer, &words, &at);
            col = end;
        }
        if (cursor && row == cursor_row) {
            lv_area_t at = {left + cursor_col * cw, y + ch - P(3), left + (cursor_col + 1) * cw - 1, y + ch - 1};
            fill.bg_color = C(BUTTER);
            lv_draw_rect(layer, &fill, &at);
        }
    }
}

/* Where only a part of the panel is seen, the cursor is in it. */
static void keep_cursor(void)
{
    if (!t.room) return;
    int col = 0, row = 0;
    term_cursor(t.term, &col, &row);
    const int all = t.rows * W_CELL_H + 2 * W_PAD, most = all > t.room ? all - t.room : 0;
    int up = (row + 1) * W_CELL_H + 2 * W_PAD - t.room;
    if (up < 0) up = 0;
    lv_obj_set_y(t.grid, -(up > most ? most : up));
    lv_obj_update_layout(t.grid);
}

/* What came from the other side goes into the cells, and only the rows that changed are drawn again. */
static void pump(bool showing)
{
    uint8_t bytes[512];
    if (!t.term) return;
    for (int n; (n = foil_shell_read(bytes, sizeof bytes)) > 0;) term_feed(t.term, bytes, n);
    for (int n; (n = term_take_answer(t.term, bytes, sizeof bytes)) > 0;) foil_shell_write(bytes, n);
    const uint32_t dirty = term_take_dirty(t.term);
    if (!showing || !t.grid || !dirty) return;
    keep_cursor();
    lv_area_t box;
    lv_obj_get_coords(t.grid, &box);
    const int ch = ui_wide() ? W_CELL_H : P(CELL_H), pad = ui_wide() ? W_PAD : P(PAD);
    for (int row = 0; row < t.rows; row++) {
        if (!(dirty >> row & 1)) continue;
        const lv_area_t at = {box.x1, box.y1 + pad + row * ch, box.x2, box.y1 + pad + (row + 1) * ch};
        lv_obj_invalidate_area(t.grid, &at);
    }
}

/* ------------------------------------------------------------------ the screens */

static void field(int y, const lv_image_dsc_t *image, const char *name, const char *value, int key)
{
    lv_obj_t *row = ui_box(ui.root, 72, y, 322, 58, ui.T->card, KEY_ROUND);
    ui_press(row, ui.T->line, ACT(A_TOOL, key));
    lv_obj_align(ui_icon(row, image, ui.T->quiet), LV_ALIGN_LEFT_MID, P(18), 0);
    lv_obj_t *words;
    UI_AS_IS(words = ui_text(row, value[0] ? value : ui_word(name), &foil_text_20, value[0] ? ui.T->ink : ui.T->quiet));
    lv_obj_set_style_max_width(words, P(240), 0);
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(words, lv_font_get_line_height(&foil_text_20));
    lv_obj_align(words, LV_ALIGN_LEFT_MID, P(58), 0);
}

static const char *why(void)
{
    switch (foil_shell_error()) {
    case FOIL_SHELL_NO_NETWORK: return "That address was not found";
    case FOIL_SHELL_REFUSED: return "The server refuses the connection";
    case FOIL_SHELL_TIMEOUT: return "The server does not answer";
    case FOIL_SHELL_KEYS_ONLY: 
        foil_shell_key_line(); /* its file is there from now on */
        return ui_wide() ? "This server takes keys only.\nGive it the key of this device" : "This server takes keys only. Yours is\nssh-key.pub on the file server";
    case FOIL_SHELL_AUTH: return "Wrong user or password";
    case FOIL_SHELL_HOST_KEY: return "Not connected: the server's key was not trusted";
    case FOIL_SHELL_PROTOCOL: return "This server cannot be spoken to over SSH";
    default: return "";
    }
}

#ifdef FOIL_TABLET
static lv_obj_t *slab(lv_obj_t *on, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = ui_box(on, 0, 0, 1, 1, color, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}
static void wide_field(int x, int y, int w, const lv_image_dsc_t *image, const char *name, const char *value, int key)
{
    lv_obj_t *row = slab(ui.root, x, y, w, 58, ui.T->card, 14), *words;
    ui_press(row, ui.T->line, ACT(A_TOOL, key));
    lv_obj_align(ui_icon(row, image, ui.T->quiet), LV_ALIGN_LEFT_MID, 14, 0);
    UI_AS_IS(words = ui_text(row, value[0] ? value : ui_word(name), &foil_text_20, value[0] ? ui.T->ink : ui.T->quiet));
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(words, w - 80, lv_font_get_line_height(&foil_text_20));
    lv_obj_align(words, LV_ALIGN_LEFT_MID, 62, 0);
}
/* Where to go on the one side, and on the other the key for servers that take no passwords. */
static void wide_form(bool failed, const char *stars)
{
    const bool tall = ui_tall();
    const int all = ui.page_w - 2 * W_X, w = tall ? all : (all - 16) / 2;
    wide_field(W_X, W_Y, w, &foil_icon_globe, "Address", t.host, K_HOST);
    wide_field(W_X, W_Y + 66, w, &foil_icon_info, "User", t.user, K_USER);
    wide_field(W_X, W_Y + 132, w, &foil_icon_link, "Password", stars, K_PASS);
    const bool ready = t.host[0] && t.user[0];
    lv_obj_t *go = slab(ui.root, W_X, W_Y + 206, w, 58, ready ? BUTTER : ui.T->card, 14);
    lv_obj_center(ui_text(go, "Connect", &foil_bold_25, ready ? INK : ui.T->quiet));
    if (ready) ui_press(go, BUTTER_DOWN, ACT(A_TOOL, K_GO));
    lv_obj_t *said = ui_text(ui.root, failed ? why() : "The password may stay empty\nwhere the key is known", &foil_text_20, failed ? ALERT : ui.T->quiet);
    lv_obj_set_width(said, w);
    lv_obj_set_style_text_align(said, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(said, W_X, W_Y + 280);

    const int x = tall ? W_X : W_X + w + 16, y = tall ? W_Y + 370 : W_Y, h = ui.page_h - W_FOOT - y;
    lv_obj_t *card = slab(ui.root, x, y, w, h, ui.T->card, 14);
    lv_obj_t *name = ui_text(card, "The key of this device", &foil_bold_25, ui.T->ink);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 18);
    enum { CODE = 190 };
    lv_obj_t *white = slab(card, 0, 0, CODE + 20, CODE + 20, 0xffffff, 12);
    lv_obj_align(white, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_center(ui_code(white, foil_shell_key_line(), CODE));
    lv_obj_t *how = ui_text(card, "Read it with a phone and add the line to\n~/.ssh/authorized_keys on the server.\nIt is also ssh-key.pub on the file server", &foil_text_20, ui.T->quiet);
    lv_obj_set_width(how, w - 24);
    lv_obj_set_style_text_align(how, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(how, LV_ALIGN_TOP_MID, 0, 62 + CODE + 34);
}

static void wide_session(bool open)
{
    char head[112];
    snprintf(head, sizeof head, "%s@%s", t.user, t.host);
    UI_AS_IS(ui_head(head));
    if (open) {
        lv_obj_t *off = slab(ui.root, ui.page_w - 74, 24, 44, 44, ui.T->card, 14);
        lv_obj_center(ui_icon(off, &foil_icon_stop, ui.T->ink));
        ui_press(off, ui.T->quiet, ACT(A_TOOL, K_CLOSE));
    }
    const int w = ui.page_w - 2 * W_X, all = t.rows * W_CELL_H + 2 * W_PAD, foot = ui.page_h - W_FOOT;
    const bool types = open && t.typing;
    const int keys = foot - 4 * W_TALL - 3 * W_NARROW, line = types ? keys - W_GAP - W_KEY : foot - W_KEY;
    const int seen = line - W_GAP - W_Y;
    lv_obj_t *frame = slab(ui.root, W_X, W_Y, w, seen < all || types ? seen : all, PANEL, 12);
    t.grid = slab(frame, 0, 0, w, all, PANEL, 12);
    lv_obj_add_event_cb(t.grid, grid_draw, LV_EVENT_DRAW_MAIN_END, NULL);
    t.room = seen < all ? seen : 0;
    keep_cursor();
    if (!open) {
        lv_obj_t *go = slab(ui.root, W_X, line, w, W_KEY, BUTTER, 14);
        lv_obj_center(ui_text(go, "Connect again", &foil_text_20, INK));
        ui_press(go, BUTTER_DOWN, ACT(A_TOOL, K_GO));
        return;
    }
    static const struct {
        const char *mark;
        const lv_image_dsc_t *image;
        int key, turned;
    } KEYS[] = {{"Esc", NULL, K_ESC, 0}, {"Tab", NULL, K_TAB, 0}, {"^C", NULL, K_STOP, 0}, {NULL, &foil_icon_up, K_LEFT, 2700}, {NULL, &foil_icon_up, K_UP, 0}, {NULL, &foil_icon_up, K_DOWN, 1800}, {NULL, &foil_icon_up, K_RIGHT, 900}, {"Enter", NULL, K_ENTER, 0}};
    enum { MANY = sizeof KEYS / sizeof *KEYS };
    if (types) {
        lv_obj_t *fold = slab(ui.root, W_X, line, W_KEY, W_KEY, ui.T->card, 14);
        lv_obj_t *down = ui_icon(fold, &foil_icon_up, ui.T->ink);
        lv_image_set_rotation(down, 1800);
        lv_obj_center(down);
        ui_press(fold, ui.T->quiet, ACT(A_TOOL, K_FOLD));
        lv_obj_t *field = slab(ui.root, W_X + W_KEY + W_GAP, line, w - 2 * (W_KEY + W_GAP), W_KEY, ui.T->card, 14);
        lv_obj_set_style_border_width(field, 2, 0);
        lv_obj_set_style_border_color(field, C(BUTTER), 0);
        lv_obj_t *send_key = slab(ui.root, W_X + w - W_KEY, line, W_KEY, W_KEY, BUTTER, 14);
        lv_obj_center(ui_icon(send_key, &foil_icon_up, INK));
        ui_press(send_key, BUTTER_DOWN, ui_keys_done());
        ui_keys_dock(field, "Command", keys, W_TALL, W_NARROW);
        return;
    }
    /* On a glass that stands the arrows go first: the line at the end has to stay wide enough to be met. */
    const int kw = ui_tall() ? 52 : 62, count = ui_tall() ? MANY - 1 : MANY;
    int x = W_X;
    for (int i = 0; i < count; i++) {
        lv_obj_t *k = slab(ui.root, x, line, KEYS[i].key == K_ENTER ? kw + 14 : kw, W_KEY, ui.T->card, 14), *face;
        ui_press(k, ui.T->quiet, ACT(A_TOOL, KEYS[i].key));
        if (KEYS[i].image) face = ui_icon(k, KEYS[i].image, ui.T->ink), lv_image_set_rotation(face, KEYS[i].turned);
        else UI_AS_IS(face = ui_text(k, KEYS[i].mark, &foil_text_20, ui.T->ink));
        lv_obj_center(face);
        x += (KEYS[i].key == K_ENTER ? kw + 14 : kw) + 6;
    }
    lv_obj_t *type = slab(ui.root, x, line, W_X + w - x, W_KEY, BUTTER, 14);
    lv_obj_t *row = ui_group(type, 8);
    ui_icon(row, &foil_icon_keys, INK);
    ui_text(row, "Command", &foil_text_20, INK);
    lv_obj_center(row);
    ui_press(type, BUTTER_DOWN, ACT(A_TOOL, K_TYPE));
}
#endif

static void form(bool failed)
{
    char stars[24] = "";
    ui_head("Terminal");
    load();
    for (size_t i = 0; i < strlen(t.password) && i < 12; i++) strcat(stars, "*");
#ifdef FOIL_TABLET
    if (ui_wide()) return wide_form(failed, stars);
#endif
    field(82, &foil_icon_globe, "Address", t.host, K_HOST);
    field(146, &foil_icon_info, "User", t.user, K_USER);
    field(210, &foil_icon_link, "Password", stars, K_PASS);
    if (failed) ui_words(274, 300, why(), ALERT);
    if (t.host[0] && t.user[0]) {
        ui_lead(&foil_icon_next);
        ui_button(128, failed ? 340 : 300, 210, 60, "Connect", ACT(A_TOOL, K_GO));
    }
}

static void ask(void)
{
    const bool changed = foil_shell_key_changed();
    ui_head("Terminal");
    ui_line(84, 320, changed ? "The server's key has changed" : "A server not seen before", &foil_bold_25, changed ? ALERT : ui.T->ink);
    /* The key as the server's own `ssh-keygen -lf` prints it, so the two can be held side by side. */
    lv_obj_t *key = ui_text(ui.root, foil_shell_fingerprint(), &foil_mono_15, ui.T->ink);
    lv_obj_set_width(key, ui_wide() ? ui.page_w - 60 : P(280));
    lv_obj_set_style_text_align(key, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(key, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(key, LV_ALIGN_TOP_MID, 0, ui.y + P(128));
    ui_words(196, 300, changed ? "Someone may be in between.\nStop unless the server was set up anew" : "Trust it if the server shows the same key", ui.T->quiet);
    ui_lead(&foil_icon_check);
    ui_button(128, 280, 210, 60, "Trust and connect", ACT(A_TOOL, K_TRUST));
    ui_lead(&foil_icon_stop);
    ui_link(360, "Cancel", ACT(A_TOOL, K_REFUSE));
}

static void session(bool open)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return wide_session(open);
#endif
    static const struct {
        const char *mark;
        const lv_image_dsc_t *image;
        int key, w;
    } KEYS[5] = {{"Tab", NULL, K_TAB, 62}, {"^C", NULL, K_STOP, 56}, {NULL, &foil_icon_up, K_UP, 52}, {NULL, &foil_icon_low, K_DOWN, 52}, {"Enter", NULL, K_ENTER, 78}};
    char head[112];
    snprintf(head, sizeof head, "%s@%s", t.user, t.host);
    UI_AS_IS(ui_head(head));
    t.grid = ui_box(ui.root, PANEL_X, PANEL_Y, COLS * CELL_W + PAD * 2, ROWS * CELL_H + PAD * 2, PANEL, R_SMALL);
    lv_obj_add_event_cb(t.grid, grid_draw, LV_EVENT_DRAW_MAIN_END, NULL);
    if (!open) {
        ui_lead(&foil_icon_again);
        ui_button(128, 336, 210, 56, "Connect again", ACT(A_TOOL, K_GO));
        return;
    }
    int x = PANEL_X + 4;
    for (int i = 0; i < 5; i++) {
        lv_obj_t *k = ui_box(ui.root, x, 334, KEYS[i].w, 46, ui.T->card, KEY_ROUND);
        ui_press(k, ui.T->line, ACT(A_TOOL, KEYS[i].key));
        if (KEYS[i].image) lv_obj_center(ui_icon(k, KEYS[i].image, ui.T->ink));
        else lv_obj_center(ui_text(k, KEYS[i].mark, &foil_text_20, ui.T->ink));
        x += KEYS[i].w + 6;
    }
    ui_lead(ui_wide() ? &foil_icon_stop : &foil_icon_leave);
    ui_link(390, "Disconnect", ACT(A_TOOL, K_CLOSE));
    /* The right rim opens the keyboard for a line. */
    lv_obj_t *type = ui_rim_tab(false, &foil_icon_bars, ACT(A_TOOL, K_TYPE));
    lv_obj_set_style_bg_color(type, C(BUTTER), 0);
    lv_obj_set_style_image_recolor(lv_obj_get_child(type, 0), C(INK), 0);
}

static void term_screen(void)
{
    t.grid = NULL;
    t.room = 0;
    t.shown = foil_shell_state();
    switch (t.shown) {
    case FOIL_SHELL_CONNECTING:
        ui_head("Terminal");
        ui_spinner(193, 150, 80);
        ui_line(260, 320, "Connecting...", &foil_text_20, ui.T->quiet);
        ui_lead(&foil_icon_stop);
        ui_link(330, "Cancel", ACT(A_TOOL, K_CLOSE));
        break;
    case FOIL_SHELL_ASK_HOST_KEY: ask(); break;
    case FOIL_SHELL_OPEN: session(true); break;
    case FOIL_SHELL_CLOSED: session(false); break;
    case FOIL_SHELL_FAILED: form(true); break;
    default: form(false); break;
    }
}

static void term_tick(bool showing)
{
    const foil_shell_state_t at = foil_shell_state();
    /* Joined while the address is still being typed, and held for as long as a session is open. */
    if (showing || at == FOIL_SHELL_CONNECTING || at == FOIL_SHELL_ASK_HOST_KEY || at == FOIL_SHELL_OPEN) foil_net_use();
    pump(showing);
    if (showing && foil_shell_state() != t.shown) ui_again();
}

const ui_app_t ui_app_term = {&foil_icon_term, "Terminal", term_screen, term_key, term_tick, NULL, NULL, NULL};
