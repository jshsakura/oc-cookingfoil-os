/*
 * The keyboard: a line of text and four rows of keys, for typing a name in Korean or
 * English. Whoever needs words calls ui_keys_begin and goes to S_KEYS; the butter tab
 * on the right rim hands the words back.
 *
 * The glass is round, so the rows are not equally wide. The ten-key row sits just above
 * the rim tabs where the circle is nearly at its widest, the nine-key row between the
 * tabs, and the rows below narrow with the circle. Every layer has the same number of
 * keys in the same places, so changing layer only changes what is written on them and
 * nothing has to be built again while typing.
 *
 * Korean is there only while the device speaks it: in any other language there are the English letters alone, and
 * the space bar takes the place of the key that changes between them.
 *
 * A tablet has the same keys over the whole width of its glass.
 */
#include <stdio.h>
#include <string.h>

#include "hangul.h"
#include "chime.h"
#include "ui_kit.h"
#include "port.h"

enum { LETTERS = 26, K_SHIFT = 40, K_BACK, K_SPACE, K_DIGITS, K_LANG, K_DONE };
enum { KOREAN, ENGLISH };

/* What each key types, row after row: ten, nine and seven. */
static const char KO[] = "ㅂㅈㄷㄱㅅㅛㅕㅑㅐㅔㅁㄴㅇㄹㅎㅗㅓㅏㅣㅋㅌㅊㅍㅠㅜㅡ";
static const char KO_SHIFT[] = "ㅃㅉㄸㄲㅆㅛㅕㅑㅒㅖㅁㄴㅇㄹㅎㅗㅓㅏㅣㅋㅌㅊㅍㅠㅜㅡ";
static const char EN[] = "qwertyuiopasdfghjklzxcvbnm";
static const char EN_SHIFT[] = "QWERTYUIOPASDFGHJKLZXCVBNM";
static const char DIGITS[] = "1234567890-':&!?.,+()/#*_\"";
static const char SIGNS[] = "1234567890=@;%$|[]~<>{}\\^`"; /* the same key with shift */
/* Its own name, in its own letters: not a phrase to translate. */
#define HAN "\xed\x95\x9c"

/* Where the rows are, in 466ths. The rule they keep: no corner of a key is further than
 * 233 from the middle of the glass, and the two rows level with the rim tabs stop short
 * of them. Move a row and both have to be worked out again. */
static const struct {
    int count, x, y, w, h;
} ROWS[3] = {{10, 20, 143, 40, 48}, {9, 50, 196, 38, 54}, {7, 91, 255, 38, 54}};
enum { GAP = 3, SIDE_W = 44, LOW_Y = 314, LOW_H = 62, MODE_W = 78, SPACE_W = 190, LOW_GAP = 4 };
enum { FIELD_X = 73, FIELD_Y = 80, FIELD_W = 320, FIELD_H = 54, FIELD_PAD = 22, TEXT_SIZE = 38, DOCK_SIZE = 22 };

/* On a tablet, in its own pixels: inside the card of the page. */
static struct {
    bool on; /* the keys stand under a page of somebody else */
    int top, tall, gap;
    lv_obj_t *hint;
} dock;
#define WIDE_GAP (dock.on ? dock.gap : 8)
#define WIDE_H (dock.on ? dock.tall : 96)
enum { WIDE_X = 34, WIDE_FIELD_Y = 78, WIDE_FIELD_H = 72, WIDE_PAD = 30 };
/* On a glass that stands the keys are narrower and lie at the foot, under the thumbs. */
#define WIDE_ALL (ui_tall() ? 532 : 862) /* page_w less WIDE_X on both sides */
#define WIDE_KEY (ui_tall() ? 46 : 79)
#define WIDE_SIDE (ui_tall() ? 73 : 122)
#define WIDE_TOP (dock.on ? dock.top : ui_tall() ? ui.page_h - 4 * (WIDE_H + WIDE_GAP) - 18 : 162)

static FOIL_FAR struct {
    hangul_t line;
    char text[400], title[64];
    void (*done)(const char *text);
    int lang;     /* KOREAN or ENGLISH */
    bool digits;  /* the digits and signs are showing instead */
    bool shift;   /* holds for one key */
    lv_obj_t *field, *words, *caret, *face[LETTERS], *shift_key, *digits_face, *lang_face;
} keys;

static bool has_korean(void) { return foil_settings.lang == 0; }

static bool dark(void) { return (ui.T->paper >> 8 & 255) < 128; }

static void begin(const char *title, const char *initial, void (*done)(const char *text), size_t most)
{
    snprintf(keys.title, sizeof keys.title, "%s", title ? title : "");
    hangul_start(&keys.line, keys.text, most, initial);
    keys.done = done;
    keys.lang = has_korean() ? KOREAN : ENGLISH;
    keys.digits = keys.shift = false;
}

void ui_keys_begin(const char *title, const char *initial, void (*done)(const char *text)) { begin(title, initial, done, 72); }

void ui_keys_begin_latin(const char *title, const char *initial, void (*done)(const char *text))
{
    ui_keys_begin(title, initial, done);
    keys.lang = ENGLISH;
}

void ui_keys_begin_long(const char *title, const char *initial, void (*done)(const char *text))
{
    begin(title, initial, done, sizeof keys.text);
}

void ui_keys_english(void) { keys.lang = ENGLISH; }

/* What key `n` types as things stand: one character, as a string. */
static void key_face(int n, char out[4])
{
    const bool wide = !keys.digits && keys.lang == KOREAN;
    const char *all = keys.digits ? (keys.shift ? SIGNS : DIGITS) : wide ? (keys.shift ? KO_SHIFT : KO) : keys.shift ? EN_SHIFT : EN;
    const int bytes = wide ? 3 : 1;
    memcpy(out, all + n * bytes, (size_t) bytes);
    out[bytes] = 0;
}

/* ------------------------------------------------------------------ the line of text */

/* A syllable the typeface has no drawing for is shown as its jamo, never as a box. */
static int spell(uint32_t syllable, char *out)
{
    static const char LEADS[] = "ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ", VOWELS[] = "ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ";
    static const char TAILS[] = "ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ";
    const int s = (int) (syllable - 0xac00), tail = s % 28;
    memcpy(out, LEADS + s / 588 * 3, 3);
    memcpy(out + 3, VOWELS + s / 28 % 21 * 3, 3);
    if (tail) memcpy(out + 6, TAILS + (tail - 1) * 3, 3);
    return tail ? 9 : 6;
}

static bool drawable(const lv_font_t *font, uint32_t code)
{
    lv_font_glyph_dsc_t glyph;
    return lv_font_get_glyph_dsc(font, &glyph, code, 0) && !glyph.is_placeholder;
}

/* The typed text as it can be drawn. */
static void readable(const lv_font_t *font, char *out)
{
    for (const unsigned char *b = (const unsigned char *) keys.text; *b;) {
        const int n = *b < 0x80 ? 1 : *b < 0xe0 ? 2 : *b < 0xf0 ? 3 : 4;
        const uint32_t code = n == 3 ? (uint32_t) (b[0] & 15) << 12 | (b[1] & 63) << 6 | (b[2] & 63) : 0;
        if (code >= 0xac00 && code <= 0xd7a3 && !drawable(font, code)) {
            out += spell(code, out);
        } else {
            memcpy(out, b, (size_t) n);
            out += n;
        }
        b += n;
    }
    *out = 0;
}

/* Writes the text and stands the caret after it. A short line sits in the middle; one
 * too long for the field is pushed left so that its end, where the typing is, stays in view. */
static void show_text(void)
{
    if (!keys.words) return;
    const lv_font_t *font = ui_font(dock.on ? DOCK_SIZE : TEXT_SIZE);
    char shown[sizeof keys.text * 3];
    readable(font, shown);
    lv_label_set_text(keys.words, shown);
    lv_point_t size;
    lv_text_get_size(&size, shown, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int room = dock.on ? lv_obj_get_style_width(lv_obj_get_parent(keys.words), 0) : ui_wide() ? WIDE_ALL - WIDE_PAD * 2 : P(FIELD_W - FIELD_PAD * 2), reach = P(3), all = size.x + reach + P(3);
    const int x = all <= room ? (dock.on ? 0 : (room - all) / 2) : room - all;
    lv_obj_align(keys.words, LV_ALIGN_LEFT_MID, x, 0);
    lv_obj_align(keys.caret, LV_ALIGN_LEFT_MID, x + size.x + reach, 0);
    if (dock.on) lv_obj_set_flag(dock.hint, LV_OBJ_FLAG_HIDDEN, shown[0] != 0);
}

static void blink(void *caret, int32_t v) { lv_obj_set_style_bg_opa(caret, v < 50 ? LV_OPA_COVER : LV_OPA_TRANSP, 0); }

/* The pointers above die with the screen; a key that arrives late must find none. */
static void on_gone(lv_event_t *e)
{
    if (lv_event_get_target(e) == keys.field) keys.field = keys.words = keys.caret = NULL;
}

static void place(lv_obj_t *o, int x, int y, int w, int h)
{
    lv_obj_set_pos(o, WIDE_X + x, y);
    lv_obj_set_size(o, w, h);
}

static void blinks(void)
{
    if (ui_frozen()) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, keys.caret);
    lv_anim_set_exec_cb(&a, blink);
    lv_anim_set_values(&a, 0, 100);
    lv_anim_set_duration(&a, 1100);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

static void field(void)
{
    keys.field = ui_box(ui.root, FIELD_X, FIELD_Y, FIELD_W, FIELD_H, ui.T->card, R_PILL);
    lv_obj_add_event_cb(keys.field, on_gone, LV_EVENT_DELETE, NULL);
    /* The text is cut at the padding, not at the round ends of the field. */
    lv_obj_t *view = ui_box(keys.field, FIELD_PAD, 0, FIELD_W - FIELD_PAD * 2, FIELD_H, 0, 0);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    if (ui_wide()) {
        place(keys.field, 0, WIDE_FIELD_Y, WIDE_ALL, WIDE_FIELD_H);
        lv_obj_set_pos(view, WIDE_PAD, 0);
        lv_obj_set_size(view, WIDE_ALL - WIDE_PAD * 2, WIDE_FIELD_H);
    }
    keys.words = ui_text(view, "", ui_font(TEXT_SIZE), ui.T->ink);
    keys.caret = ui_box(view, 0, 0, 3, 34, BUTTER, R_PILL);
    blinks();
}

/* ------------------------------------------------------------------ the keys */

/* The writing on every key, after the layer or the shift changed. */
static void show_faces(void)
{
    if (!keys.field) return;
    char face[12];
    for (int n = 0; n < LETTERS; n++) {
        key_face(n, face);
        lv_label_set_text(keys.face[n], face);
    }
    /* The digits key says where it leads; the language key says what is typed now. */
    lv_label_set_text(keys.digits_face, !keys.digits ? "123" : keys.lang == KOREAN ? "ㄱㄴㄷ" : "abc");
    if (keys.lang_face) lv_label_set_text(keys.lang_face, keys.lang == KOREAN ? HAN : "EN");
    const bool lit = keys.shift;
    const uint32_t ground = lit ? BUTTER : ui.T->line, mark = lit ? INK : ui.T->ink;
    lv_obj_set_style_bg_color(keys.shift_key, C(ground), 0);
    lv_obj_t *arrow = lv_obj_get_child(keys.shift_key, 0);
    lv_obj_set_style_image_recolor(lv_obj_get_child(arrow, 0), C(mark), 0);
    lv_obj_set_style_bg_color(lv_obj_get_child(arrow, 1), C(mark), 0);
}

/* A key that types: on a card. One that changes something: on the quieter ground. */
static lv_obj_t *key(int x, int y, int w, int h, int n, bool typing)
{
    const uint32_t ground = typing ? ui.T->card : ui.T->line;
    const uint32_t down = typing ? ui.T->line : dark() ? ui.T->line + 0x1c1c1c : ui_shade(ui.T->line, 86);
    lv_obj_t *k = ui_box(ui.root, x, y, w, h, ground, R_SMALL);
    ui_press(k, down, ACT(A_KEY, n));
    return k;
}

static lv_obj_t *face(lv_obj_t *k, const char *words)
{
    lv_obj_t *l = ui_text(k, "", ui_wide() ? ui_font(26) : &foil_bold_25, ui.T->ink);
    lv_label_set_text(l, words);
    lv_obj_center(l);
    return l;
}

/* An arrow, from the chevron of the way back and a shaft; turned a quarter, it points
 * up. The picture does not scale with the stage, so the shaft is placed in its pixels. */
static void arrow(lv_obj_t *k, bool up)
{
    enum { SIZE = 36, TIP = 14, LONG = 17, THICK = 3, LEAN = 4 };
    lv_obj_t *a = ui_box(k, 0, 0, 1, 1, 0, 0);
    lv_obj_set_size(a, SIZE, SIZE);
    lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, 0);
    lv_obj_t *head = ui_icon(a, &foil_icon_back, ui.T->ink);
    if (up) lv_image_set_rotation(head, 900);
    lv_obj_t *shaft = ui_box(a, 0, 0, 1, 1, ui.T->ink, R_PILL);
    lv_obj_set_pos(shaft, up ? SIZE / 2 - 1 : TIP, up ? TIP : SIZE / 2 - 1);
    lv_obj_set_size(shaft, up ? THICK : LONG, up ? LONG : THICK);
    /* The arrow is not in the middle of its picture; the lean puts it in the middle of the key. */
    lv_obj_align(a, LV_ALIGN_CENTER, up ? 0 : -LEAN, up ? -LEAN : 0);
}

static int wide_row(int row) { return WIDE_TOP + row * (WIDE_H + WIDE_GAP); }

static void letter_rows(void)
{
    int n = 0;
    for (int row = 0; row < 3; row++) {
        for (int i = 0; i < ROWS[row].count; i++, n++) {
            lv_obj_t *k = key(ROWS[row].x + i * (ROWS[row].w + GAP), ROWS[row].y, ROWS[row].w, ROWS[row].h, n, true);
            const int all = ROWS[row].count * (WIDE_KEY + WIDE_GAP) - WIDE_GAP;
            if (ui_wide()) place(k, (WIDE_ALL - all) / 2 + i * (WIDE_KEY + WIDE_GAP), wide_row(row), WIDE_KEY, WIDE_H);
            keys.face[n] = face(k, "");
        }
    }
}

/* Shift and backspace stand at the ends of the third row, where a phone has them. */
static void side_keys(void)
{
    const int y = ROWS[2].y, h = ROWS[2].h, left = ROWS[2].x - GAP - SIDE_W, right = ROWS[2].x + 7 * (ROWS[2].w + GAP);
    keys.shift_key = key(left, y, SIDE_W, h, K_SHIFT, false);
    lv_obj_t *rub = key(right, y, SIDE_W, h, K_BACK, false);
    if (ui_wide()) {
        place(keys.shift_key, 0, wide_row(2), WIDE_SIDE, WIDE_H);
        place(rub, WIDE_ALL - WIDE_SIDE, wide_row(2), WIDE_SIDE, WIDE_H);
    }
    arrow(keys.shift_key, true);
    arrow(rub, false);
}

static void low_row(void)
{
    const int x = (BASE - MODE_W * 2 - LOW_GAP * 2 - SPACE_W) / 2;
    lv_obj_t *digits = key(x, LOW_Y, MODE_W, LOW_H, K_DIGITS, false);
    const bool both = has_korean();
    if (!both) keys.lang = ENGLISH; /* the language of the device may have changed under a half written line */
    lv_obj_t *space = key(x + MODE_W + LOW_GAP, LOW_Y, both ? SPACE_W : SPACE_W + LOW_GAP + MODE_W, LOW_H, K_SPACE, true);
    lv_obj_t *lang = both ? key(x + MODE_W + SPACE_W + LOW_GAP * 2, LOW_Y, MODE_W, LOW_H, K_LANG, false) : NULL;
    if (ui_wide()) {
        place(digits, 0, wide_row(3), WIDE_SIDE, WIDE_H);
        place(space, WIDE_SIDE + WIDE_GAP, wide_row(3), WIDE_ALL - (WIDE_SIDE + WIDE_GAP) * (both ? 2 : 1), WIDE_H);
        if (lang) place(lang, WIDE_ALL - WIDE_SIDE, wide_row(3), WIDE_SIDE, WIDE_H);
    }
    lv_obj_center(ui_box(space, 0, 0, 46, 4, ui.T->quiet, R_PILL));
    keys.digits_face = face(digits, "");
    keys.lang_face = lang ? face(lang, "") : NULL;
}

/* The words are handed back from the right rim, across from the way back. */
static void done_tab(void)
{
    lv_obj_t *tab = ui_rim_tab(false, &foil_icon_check, ACT(A_KEY, K_DONE));
    lv_obj_set_style_bg_color(tab, C(BUTTER), 0);
    lv_obj_set_style_bg_color(tab, C(BUTTER_DOWN), LV_STATE_PRESSED);
    lv_obj_set_style_image_recolor(lv_obj_get_child(tab, 0), C(INK), 0);
}

/* A rim tab answers a finger some way outside its shape. Whatever is put on the screen
 * after the keys (the way back) goes under them, so that reach never takes a key's edge. */
static void on_later(lv_event_t *e)
{
    lv_obj_t *child = lv_event_get_param(e);
    if (child && lv_obj_get_parent(child) == lv_event_get_current_target(e)) lv_obj_move_to_index(child, 0);
}

void ui_keys_screen(void)
{
    if (!keys.line.text) ui_keys_begin("", NULL, NULL);
    dock.on = false;
    ui_head(keys.title);
    done_tab();
    field();
    letter_rows();
    side_keys();
    low_row();
    show_faces();
    show_text();
    if (!ui_wide()) lv_obj_add_event_cb(ui.root, on_later, LV_EVENT_CHILD_CREATED, NULL);
}

void *ui_keys_done(void) { return ACT(A_KEY, K_DONE); }

void ui_keys_dock(lv_obj_t *field, const char *hint, int top, int tall, int gap)
{
    enum { IN = 18 };
    if (!keys.line.text) ui_keys_begin("", NULL, NULL);
    dock.on = true;
    dock.top = top, dock.tall = tall, dock.gap = gap;
    keys.field = field;
    lv_obj_add_event_cb(field, on_gone, LV_EVENT_DELETE, NULL);
    lv_obj_t *view = ui_box(field, 0, 0, 1, 1, 0, 0);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    lv_obj_set_size(view, lv_obj_get_style_width(field, 0) - 2 * IN, tall < 50 ? tall : 50);
    lv_obj_align(view, LV_ALIGN_LEFT_MID, IN, 0);
    dock.hint = ui_text(view, hint, ui_font(DOCK_SIZE), ui.T->quiet);
    lv_obj_align(dock.hint, LV_ALIGN_LEFT_MID, 10, 0);
    keys.words = ui_text(view, "", ui_font(DOCK_SIZE), ui.T->ink);
    keys.caret = ui_box(view, 0, 0, 2, 22, BUTTER, R_PILL);
    blinks();
    letter_rows();
    side_keys();
    low_row();
    show_faces();
    show_text();
}

void ui_keys_sound(int n)
{
    if (n == K_BACK) foil_chime(CHIME_ERASE);
    else if (n == K_DONE) foil_chime(CHIME_ON);
    else foil_chime_step(CHIME_KEY, n);
}

void ui_keys_key(int n)
{
    if (!keys.field) return;
    char typed[4] = " ";
    const bool had_shift = keys.shift;
    switch (n) {
    case K_SHIFT: keys.shift = !keys.shift; break;
    case K_DIGITS: keys.digits = !keys.digits; break;
    case K_LANG:
        if (!has_korean()) return;
        keys.lang = keys.lang == KOREAN ? ENGLISH : KOREAN;
        keys.digits = false;
        break;
    case K_BACK: hangul_back(&keys.line); break;
    case K_DONE:
        hangul_commit(&keys.line);
        if (keys.done) keys.done(keys.text);
        return;
    default:
        if (n < 0 || (n >= LETTERS && n != K_SPACE)) return;
        if (n != K_SPACE) key_face(n, typed);
        hangul_type(&keys.line, typed);
        keys.shift = false;
        break;
    }
    if (n == K_DIGITS || n == K_LANG) {
        /* A syllable does not go on in another alphabet. */
        hangul_commit(&keys.line);
        keys.shift = false;
    }
    if (n == K_SHIFT || n == K_DIGITS || n == K_LANG || had_shift) show_faces();
    show_text();
}
