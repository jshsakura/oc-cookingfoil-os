#include "art.h"
#include "assets.h"
#include "feed.h"
#include "hub_art.h"
#include "world.h"
#include "ui_kit.h"
#include "src/draw/sw/lv_draw_sw.h"
#include "src/draw/lv_draw_image_private.h"
#include "src/core/lv_refr_private.h"
#include "src/display/lv_display_private.h"
#include "src/draw/lv_draw_private.h"
#include "src/misc/lv_area_private.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

ui_t ui;
uint32_t ui_accent = GOLD, ui_accent_down = 0xe0a21f;

static const uint32_t TILES[4] = {0xe5d8d1, 0xd5dfd7, 0xe3dccd, 0xd8dce6};
static lv_style_transition_dsc_t sink, spring;
static lv_style_t held, sunk;

/* How many letters of a size stay drawn. Drawing one anew takes a hundred times as long as finding it, and a page of
   the tablet has more of them than the round one. */
#if defined FOIL_TABLET && FOIL_TABLET == 2
enum { LETTERS_LISTS = 512, LETTERS_KEPT = 320 };
#else
enum { LETTERS_LISTS = 256, LETTERS_KEPT = 48 };
#endif
#define SINK_MS 90
#define SPRING_MS 260

/*
 * The syllables the typeface lacks. They are seldom needed, mostly while a word is being typed,
 * and are half a megabyte once unpacked, so the file is opened by the first of them. Until then
 * the fonts that name these as their fallback get one that only waits for such a syllable.
 */
lv_font_t foil_more_20, foil_more_25, foil_bold_25;

static bool more_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *out, uint32_t letter, uint32_t next)
{
    if (letter < 0xac00 || letter > 0xd7a3) return false;
    size_t n = 0;
    const uint8_t *data = foil_asset("foil_more.ttf", &n);
    lv_font_t *made = data ? lv_tiny_ttf_create_data_ex(data, n, (int32_t) (intptr_t) font->user_data, LV_FONT_KERNING_NONE, 24) : NULL;
    if (!made) return false;
    /* It takes the place of the one that waited, whoever points at it. */
    lv_font_t *const place = (lv_font_t *) (uintptr_t) font;
    const lv_font_t *const after = font->fallback;
    *place = *made;
    place->fallback = after;
    return place->get_glyph_dsc(place, out, letter, next);
}

static void more_wait(lv_font_t *font, int size)
{
    *font = (lv_font_t) {.get_glyph_dsc = more_glyph, .line_height = size, .user_data = (void *) (intptr_t) size};
}

/* How long the last picture took to get onto the glass. */
static uint32_t laying_since, laying;
static void on_laying(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) laying_since = lv_tick_get();
    else laying = lv_tick_elaps(laying_since);
}
uint32_t ui_frame_ms(uint32_t least, uint32_t painted)
{
    const uint32_t needed = (laying + painted) * 3 / 2;
    return needed < least ? least : needed > 250 ? 250 : needed;
}

void ui_kit_start(void)
{
    lv_display_add_event_cb(lv_display_get_default(), on_laying, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(lv_display_get_default(), on_laying, LV_EVENT_RENDER_READY, NULL);
    foil_icons_start();
    static lv_font_t world_20, world_25;
    foil_world_font(&world_20, 20);
    foil_world_font(&world_25, 25);
    more_wait(&foil_more_20, 20);
    more_wait(&foil_more_25, 25);
    foil_more_20.fallback = &world_20;
    foil_more_25.fallback = &world_25;
    size_t n = 0;
    const uint8_t *data = foil_asset("foil_bold.otf", &n);
    /* The font of every list: a few screens' worth of letters stays drawn. */
    const lv_font_t *bold = data ? lv_tiny_ttf_create_data_ex(data, n, 25, LV_FONT_KERNING_NONE, LETTERS_LISTS) : NULL;
    foil_bold_25 = bold ? *bold : foil_text_20;
    if (bold) foil_bold_25.fallback = &foil_more_25;
    foil_bold_25.line_height = 32, foil_bold_25.base_line = 7; /* what the screens were laid out with */
    static const lv_style_prop_t moved[] = {LV_STYLE_TRANSFORM_WIDTH, LV_STYLE_TRANSFORM_HEIGHT, LV_STYLE_TRANSLATE_Y,
                                            LV_STYLE_BG_COLOR, 0};
    lv_style_transition_dsc_init(&sink, moved, lv_anim_path_ease_out, SINK_MS, 0, NULL);
    lv_style_transition_dsc_init(&spring, moved, lv_anim_path_overshoot, SPRING_MS, 0, NULL);
    lv_style_init(&held);
#ifdef FOIL_TABLET
    if (!ui_wide()) { /* there a key keeps its shape and only changes its colour: smaller, a square one looked round */
    lv_style_set_transform_width(&held, -P(7));
    lv_style_set_transform_height(&held, -P(5));
    lv_style_set_translate_y(&held, P(4));
    }
#else
    lv_style_set_transform_width(&held, -P(5));
    lv_style_set_transform_height(&held, -P(3));
    lv_style_set_translate_y(&held, P(2));
#endif
    lv_style_set_transition(&held, &sink);
    lv_style_init(&sunk);
    lv_style_set_translate_y(&sunk, P(CAP_LIFT - 1));
    lv_style_set_transition(&sunk, &sink);
}

lv_font_t *ui_font(int size)
{
#ifdef FOIL_TABLET
    enum { MADE = 48 }; /* its screens stand on stages of three sizes */
    static FOIL_FAR struct {
#else
    enum { MADE = 24 };
    static FOIL_FAR struct {
#endif
        int size;
        lv_font_t *font, more, world;
    } made[MADE];
    size = P(size);
    for (int i = 0; i < MADE; i++) {
        if (made[i].font && made[i].size == size) return made[i].font;
        if (!made[i].font) {
            size_t n = 0;
            const uint8_t *data = foil_asset("foil_bold.otf", &n);
            made[i].font = data ? lv_tiny_ttf_create_data_ex(data, n, size, LV_FONT_KERNING_NONE, LETTERS_KEPT) : NULL;
            if (!made[i].font) break;
            more_wait(&made[i].more, size);
            foil_world_font(&made[i].world, size);
            made[i].more.fallback = &made[i].world;
            made[i].font->fallback = &made[i].more;
            made[i].size = size;
            return made[i].font;
        }
    }
    return &foil_bold_25;
}

lv_obj_t *ui_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, parent == ui.root ? ui.x + P(x) : P(x), parent == ui.root ? ui.y + P(y) : P(y));
    lv_obj_set_size(o, P(w), P(h));
    lv_obj_set_style_bg_color(o, C(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius >= R_PILL ? LV_RADIUS_CIRCLE : P(radius), 0);
    return o;
}

lv_obj_t *ui_group(lv_obj_t *parent, int gap)
{
    lv_obj_t *g = lv_obj_create(parent);
    lv_obj_remove_style_all(g);
    lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(g, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(g, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(g, P(gap), 0);
    return g;
}

static int as_is;

void ui_as_is(int step) { as_is += step; }

static const char *shown(const char *words) { return as_is ? words : ui_word(words); }

lv_obj_t *ui_text(lv_obj_t *parent, const char *words, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, shown(words));
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, C(color), 0);
    return l;
}

/* Keeps a label on one line inside `width`; a longer one slides past, round and round. */
static void one_line(lv_obj_t *l, int width, const lv_font_t *font)
{
    lv_obj_set_style_max_width(l, width, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_anim_duration(l, 6000, 0);
    lv_obj_set_height(l, lv_font_get_line_height(font));
}

lv_obj_t *ui_line(int y, int width, const char *words, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = ui_text(ui.root, words, font, color);
    if (!ui_wide()) {
        /* On the round glass a long line runs from rim to rim, not inside a box in the
           middle: as wide as the circle is at the line's narrower edge. */
        const int tall = lv_font_get_line_height(font) * BASE / ui.stage, r = BASE / 2;
        const int top = y - r, bottom = y + tall - r, far = (top < 0 ? -top : top) > (bottom < 0 ? -bottom : bottom) ? top : bottom;
        int half = 0;
        while ((half + 1) * (half + 1) + far * far <= r * r) half++;
        width = half * 2 - 8;
    }
    one_line(l, P(width), font);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, ui.y + P(y));
    return l;
}

lv_obj_t *ui_words(int y, int width, const char *words, uint32_t color)
{
    lv_obj_t *l = ui_text(ui.root, words, &foil_text_20, color);
    lv_obj_set_width(l, P(width));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(l, P(4), 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, ui.y + P(y));
    return l;
}

lv_obj_t *ui_icon(lv_obj_t *parent, const lv_image_dsc_t *image, uint32_t color)
{
    lv_obj_t *i = lv_image_create(parent);
    lv_image_set_src(i, image);
    lv_obj_set_style_image_recolor(i, C(color), 0);
    lv_obj_set_style_image_recolor_opa(i, LV_OPA_COVER, 0);
    return i;
}

/* A picture made smaller about its middle, in the room it had: LVGL would work it out again for every redraw, and there
 * are ten of them on every page of the tablet. Each size of each is worked out once. */
void ui_shrink(lv_obj_t *image, uint32_t scale)
{
    enum { MOST = 128, SIDE = 64 };
    static FOIL_FAR struct { const void *of; uint32_t scale; lv_image_dsc_t made; } kept[MOST];
    static int count;
    const lv_image_dsc_t *from = lv_image_get_src(image);
    const int w = from ? from->header.w : 0, h = from ? from->header.h : 0;
    const bool flat = from && from->header.cf == LV_COLOR_FORMAT_A8;
    if (!from || scale >= LV_SCALE_NONE || w > SIDE || h > SIDE || (!flat && from->header.cf != LV_COLOR_FORMAT_RGB565A8)) {
        lv_image_set_scale(image, scale);
        return;
    }
    int at = 0;
    while (at < count && (kept[at].of != from->data || kept[at].scale != scale)) at++;
    if (at == count) {
        const size_t size = (size_t) (w * h * (flat ? 1 : 3));
        uint8_t *to = count < MOST ? foil_big_alloc(size) : NULL, *part = to ? lv_malloc(size) : NULL;
        if (!part) {
            foil_big_free(to);
            lv_image_set_scale(image, scale);
            return;
        }
        lv_draw_image_dsc_t how;
        lv_draw_image_dsc_init(&how);
        how.scale_x = how.scale_y = (int32_t) scale;
        how.pivot = (lv_point_t) {.x = w / 2, .y = h / 2};
        how.antialias = 1;
        /* It has to be asked for the place the small one takes and no more: past that it stretches. */
        lv_area_t place;
        lv_image_buf_get_transformed_area(&place, w, h, 0, scale, scale, &how.pivot);
        const lv_area_t room = {0, 0, w - 1, h - 1};
        lv_area_intersect(&place, &place, &room);
        lv_draw_sw_transform(&place, from->data, w, h, (int32_t) from->header.stride, &how, NULL, from->header.cf, part);
        const int wide = (int) lv_area_get_width(&place), tall = (int) lv_area_get_height(&place), dot = flat ? 1 : 2;
        memset(to, 0, size);
        for (int y = 0; y < tall; y++) {
            memcpy(to + ((place.y1 + y) * w + place.x1) * dot, part + y * wide * dot, (size_t) (wide * dot));
            if (!flat) memcpy(to + w * h * 2 + (place.y1 + y) * w + place.x1, part + wide * tall * 2 + y * wide, (size_t) wide);
        }
        lv_free(part);
        kept[at].of = from->data;
        kept[at].scale = scale;
        kept[at].made = *from;
        kept[at].made.header.stride = (uint16_t) (flat ? w : w * 2);
        kept[at].made.data = to;
        kept[at].made.data_size = (uint32_t) size;
        count++;
    }
    lv_image_set_src(image, &kept[at].made);
}

/* The five of the hub change clothes with the theme. */
static const lv_image_dsc_t *worn(const lv_image_dsc_t *image)
{
    static const lv_image_dsc_t *const PLAIN[5] = {&foil_icon_chat, &foil_icon_grid, &foil_icon_games, &foil_icon_slide, &foil_icon_apps};
    static const lv_image_dsc_t *const CLOTHES[2][5] = {
        {&foil_icon_radar_chat, &foil_icon_radar_grid, &foil_icon_radar_games, &foil_icon_radar_slide, &foil_icon_radar_apps},
        {&foil_icon_cat_chat, &foil_icon_cat_grid, &foil_icon_cat_games, &foil_icon_cat_slide, &foil_icon_cat_apps}};
    const int wear = foil_settings.theme == THEME_RADAR ? 0 : foil_settings.theme == THEME_CAT ? 1 : -1;
    for (int i = 0; i < 5 && wear >= 0; i++) {
        if (PLAIN[i] == image) return CLOTHES[wear][i];
    }
    return image;
}

lv_obj_t *ui_icon_duo(lv_obj_t *parent, const lv_image_dsc_t *image)
{
#define DUO(n) {&foil_icon_##n, &foil_spot_##n}
    static const lv_image_dsc_t *const SPOTS[][2] = {
        DUO(music), DUO(home), DUO(chat), DUO(grid), DUO(games), DUO(media), DUO(slide), DUO(apps), DUO(timer), DUO(tomato), DUO(count), DUO(watch), DUO(light), DUO(term), DUO(calc),
        DUO(note), DUO(wave), DUO(todo), DUO(cal), DUO(alarm), DUO(world), DUO(dice), DUO(house), DUO(disk),
        DUO(paint), DUO(sun), DUO(globe), DUO(clock), DUO(pad), DUO(sound), DUO(net), DUO(link), DUO(blue), DUO(box), DUO(aim), DUO(spin), DUO(info),
        DUO(sky), DUO(cat_chat), DUO(cat_grid), DUO(cat_games), DUO(cat_slide), DUO(cat_apps),
        DUO(radar_chat), DUO(radar_grid), DUO(radar_games), DUO(radar_slide), DUO(radar_apps),
    };
#undef DUO
    image = worn(image);
    lv_obj_t *i = ui_icon(parent, image, ui.T->ink);
    for (unsigned n = 0; n < sizeof SPOTS / sizeof *SPOTS; n++) {
        if (SPOTS[n][0] == image) lv_obj_center(ui_icon(i, SPOTS[n][1], BUTTER));
    }
    return i;
}

lv_obj_t *ui_picture(lv_obj_t *parent, const lv_image_dsc_t *image)
{
    lv_obj_t *i = lv_image_create(parent);
    lv_image_set_src(i, image);
    lv_obj_add_flag(i, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_remove_flag(i, LV_OBJ_FLAG_CLICKABLE);
    return i;
}

void ui_key_look(lv_obj_t *o, uint32_t pressed_color)
{
    lv_obj_add_style(o, &held, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(o, C(pressed_color), LV_STATE_PRESSED);
    lv_obj_set_style_transition(o, &spring, 0);
}

void ui_press(lv_obj_t *o, uint32_t pressed_color, void *action)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(o, P(4));
    ui_key_look(o, pressed_color);
    lv_obj_add_event_cb(o, ui_on_action, LV_EVENT_CLICKED, action);
}

static const lv_image_dsc_t *lead;
static const foil_game_t *lead_game;

void ui_lead(const lv_image_dsc_t *image) { lead = image; }
void ui_lead_game(const foil_game_t *game) { lead_game = game; }

/* Words with the waiting picture in front of them, as one centred piece. */
static void lead_words(lv_obj_t *parent, const char *words, const lv_font_t *font, uint32_t color)
{
    if (!lead) {
        lv_obj_center(ui_text(parent, words, font, color));
        return;
    }
    lv_obj_t *g = ui_group(parent, 8);
    ui_icon(g, lead, color);
    ui_text(g, words, font, color);
    lv_obj_center(g);
    lead = NULL;
}

uint32_t ui_shade(uint32_t color, int keep)
{
    return ((color >> 16 & 255) * keep / 100) << 16 | ((color >> 8 & 255) * keep / 100) << 8 | ((color & 255) * keep / 100);
}

void ui_cap_look(lv_obj_t *o, uint32_t pressed_color)
{
    lv_obj_add_style(o, &sunk, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(o, C(pressed_color), LV_STATE_PRESSED);
    lv_obj_set_style_transition(o, &spring, 0);
}

/* The one main action of a screen. Everything yellow that can be pressed is this cap. */
lv_obj_t *ui_button_in(lv_obj_t *parent, int x, int y, int w, int h, const char *words, void *action)
{
    /* On the wide screen it lies flat, as all keys there do. */
    if (!ui_wide()) ui_box(parent, x, y + CAP_LIFT, w, h, ui_shade(BUTTER, 72), KEY_ROUND);
    lv_obj_t *b = ui_box(parent, x, y, w, h, BUTTER, KEY_ROUND);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(b, P(12));
    if (ui_wide()) ui_key_look(b, BUTTER_DOWN);
    else ui_cap_look(b, BUTTER_DOWN);
    lv_obj_add_event_cb(b, ui_on_action, LV_EVENT_CLICKED, action);
    lead_words(b, words, &foil_bold_25, INK);
    return b;
}

lv_obj_t *ui_button(int x, int y, int w, int h, const char *words, void *action)
{
    return ui_button_in(ui.root, x, y, w, h, words, action);
}

lv_obj_t *ui_link(int y, const char *words, void *action)
{
    /* The lesser thing to do on a screen: a label on a card, so it reads as something to press. */
    lv_obj_t *b = ui_box(ui.root, 0, 0, 10, 42, ui.T->card, KEY_ROUND);
    lv_obj_set_width(b, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(b, P(18), 0);
    ui_press(b, ui.T->line, action);
    lv_obj_set_ext_click_area(b, P(12));
    lead_words(b, words, &foil_text_20, ui.T->ink);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, ui.y + P(y));
    return b;
}

lv_obj_t *ui_chip(lv_obj_t *parent, const char *words, uint32_t ground, uint32_t color)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(p, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(p, C(ground), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(p, P(13), 0);
    lv_obj_set_style_pad_ver(p, P(4), 0);
    ui_text(p, words, &foil_text_20, color);
    return p;
}

/* The colour of the band behind a game: its cover colour on light paper, and on dark
   paper the same hue sunk most of the way into the paper so it does not glare. */
uint32_t ui_band_color(const char *name)
{
    const uint32_t tint = ui_tile_color(name), paper = ui.T->paper;
    if ((paper >> 8 & 255) > 128) return tint;
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        out |= (((tint >> shift & 255) * 22 + (paper >> shift & 255) * 78) / 100) << shift;
    }
    return out;
}

/* A quiet weave over a box filled with a cover colour. */
void ui_weave(lv_obj_t *box, uint32_t tint)
{
    lv_obj_t *weave = lv_image_create(box);
    lv_image_set_src(weave, &foil_icon_weave);
    lv_obj_set_size(weave, lv_pct(100), lv_pct(100));
    lv_image_set_inner_align(weave, LV_IMAGE_ALIGN_TILE);
    const bool dark = (tint >> 8 & 255) < 128;
    lv_obj_set_style_image_recolor(weave, C(dark ? ui_shade(tint, 130) : ui_shade(tint, 90)), 0);
    lv_obj_set_style_image_recolor_opa(weave, LV_OPA_COVER, 0);
}

uint32_t ui_tile_color(const char *name)
{
    uint32_t h = 0;
    for (const char *p = name; *p; p++) h = h * 31 + (uint8_t) *p;
#ifdef FOIL_TABLET
    /* A colour, not a shade of paper. */
    static const uint32_t SLEEVES[7] = {0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2, 0xd6e9a8, 0xf6c9a0};
    if (ui_wide()) return (ui.T->paper >> 8 & 255) < 128 ? ui_shade(SLEEVES[h % 7], 72) : SLEEVES[h % 7];
#endif
    return TILES[h % 4];
}

/* The cover of a game without art: its first letter on a pastel tile. */
lv_obj_t *ui_tile(lv_obj_t *parent, const foil_game_t *game, int x, int y, int size, int letter)
{
    char first[5] = {0};
    const uint8_t lead = (uint8_t) game->name[0];
    const int bytes = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
    memcpy(first, game->name, (size_t) bytes);
    lv_obj_t *t = ui_box(parent, x, y, size, size, ui_tile_color(game->name), size / 6);
    UI_AS_IS(lv_obj_center(ui_text(t, first, letter <= 25 ? &foil_bold_25 : ui_font(letter), ui_wide() ? INK : 0x55555e)));
    return t;
}

/*
 * A clock face of choices: one on each hour with nine o'clock left to the way back, so
 * there is room for eleven, and a lens in the middle on the one that is picked.
 */
lv_obj_t *ui_ring_disc(int i, bool on, const lv_image_dsc_t *image, void *action)
{
    static const int16_t ACROSS[12] = {0, 500, 866, 1000, 866, 500, 0, -500, -866, -1000, -866, -500};
    static const int16_t DOWN[12] = {-1000, -866, -500, 0, 500, 866, 1000, 866, 500, 0, -500, -866};
    const int hour = i < 9 ? i : i + 1, size = 68, reach = 186; /* nine o'clock is the way back; the rest keep 14 off the rim */
    lv_obj_t *disc = ui_box(ui.root, BASE / 2 + reach * ACROSS[hour] / 1000 - size / 2, BASE / 2 + reach * DOWN[hour] / 1000 - size / 2,
                            size, size, on ? BUTTER : ui.T->card, R_PILL);
    ui_press(disc, on ? BUTTER_DOWN : ui.T->line, action);
    lv_obj_set_ext_click_area(disc, P(6));
    lv_obj_t *icon = on ? ui_icon(disc, image, INK) : ui_icon_duo(disc, image);
    lv_obj_center(icon);
    /* Some are kept large for other pages: on the ring all are alike. */
    for (lv_obj_t *i = icon; i && image->header.w > 30; i = lv_obj_get_child(i, 0)) {
        lv_image_set_antialias(i, true);
        lv_image_set_scale(i, (uint32_t) (256 * 30 / image->header.w));
    }
    return disc;
}

/* A place in the rows of the square glass: its picture, and its name below. */
lv_obj_t *ui_row_tile(const ui_tiles_t *rows, int i, bool on, const lv_image_dsc_t *image, const char *name, void *action)
{
    enum { EDGE = 20 };
    const int w = (BASE - 2 * EDGE - (rows->across - 1) * rows->gap) / rows->across;
    lv_obj_t *t = ui_box(ui.root, EDGE + i % rows->across * (w + rows->gap), rows->top + i / rows->across * (rows->high + rows->gap), w, rows->high, on ? BUTTER : ui.T->card, R_LARGE);
    ui_press(t, on ? BUTTER_DOWN : ui.T->line, action);
    if (!image) return t;
    lv_obj_t *icon = on ? ui_icon(t, image, INK) : ui_icon_duo(t, image);
    lv_obj_align(icon, LV_ALIGN_CENTER, 0, -P(15));
    for (lv_obj_t *i = icon; i && image->header.w > 30; i = lv_obj_get_child(i, 0)) {
        lv_image_set_antialias(i, true);
        lv_image_set_scale(i, (uint32_t) (256 * 30 / image->header.w));
    }
    lv_obj_t *words = ui_text(t, name, &foil_text_20, on ? INK : ui.T->ink);
    lv_obj_set_style_max_width(words, P(w - 10), 0);
    lv_obj_set_height(words, lv_font_get_line_height(&foil_text_20));
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(words, LV_ALIGN_CENTER, 0, P(24));
    return t;
}

/* The part of a circle between two heights. */
static void slice(lv_layer_t *layer, const lv_area_t *round, int32_t top, int32_t bottom, uint32_t color)
{
    const lv_area_t whole = layer->_clip_area;
    const lv_area_t seen = {LV_MAX(round->x1, whole.x1), LV_MAX(top, whole.y1), LV_MIN(round->x2, whole.x2), LV_MIN(bottom, whole.y2)};
    if (seen.x1 > seen.x2 || seen.y1 > seen.y2) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = C(color);
    layer->_clip_area = seen;
    lv_draw_rect(layer, &d, round);
    layer->_clip_area = whole;
}

/* The foot of the lens: the same circle again in butter, seen only below the cut. The cut is a
   gap the page shows through, so the two read as a circle in two pieces, not as one painted over. */
static void lens_foot(lv_event_t *e)
{
    lv_obj_t *lens = lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t round;
    lv_obj_get_coords(lens, &round);
    /* While held the lens is drawn a little smaller, and its foot with it. */
    lv_area_increase(&round, lv_obj_get_style_transform_width(lens, 0), lv_obj_get_style_transform_height(lens, 0));
    const int32_t cut = round.y2 - P(LENS_FOOT);
    slice(layer, &round, cut, round.y2, lv_obj_has_state(lens, LV_STATE_PRESSED) ? BUTTER_DOWN : BUTTER);
    /* A hair wider than the lens, to take its soft edge along. */
    lv_area_increase(&round, 1, 1);
    slice(layer, &round, cut - P(LENS_GAP), cut - 1, ui.T->paper);
}

/* The one thing in the middle. What a press does is written on its foot, cut from the circle itself. */
lv_obj_t *ui_lens(const char *hint, void *action)
{
    lv_obj_t *lens = ui_box(ui.root, 113, 113, 240, 240, ui.T->card, R_PILL);
    if (!action) return lens;
    ui_press(lens, ui.T->line, action);
    lv_obj_add_event_cb(lens, lens_foot, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_align(ui_text(lens, hint, &foil_bold_25, INK), LV_ALIGN_BOTTOM_MID, 0, -P(12));
    return lens;
}

static void go_round(lv_obj_t *arc);
static lv_obj_t *ring_arc(int x, int y, int size, int width);

static lv_obj_t *busy_lens(const char *hint)
{
    lv_obj_t *lens = ui_box(ui.root, 113, 113, 240, 240, ui.T->card, R_PILL);
    lv_obj_add_event_cb(lens, lens_foot, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_t *foot = ui_group(lens, 8);
    lv_obj_t *a = ring_arc(0, 0, P(22), P(4));
    lv_obj_set_parent(a, foot);
    lv_obj_set_style_arc_opa(a, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C(INK), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C(INK), LV_PART_INDICATOR);
    go_round(a);
    ui_text(foot, hint, &foil_text_20, INK);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, -P(16));
    return lens;
}

void ui_ring_lens(const ui_ring_item_t *it, bool own)
{
    if (it->most) {
        /* A level is an arc round the lens, the way the battery is an arc round the clock. */
        lv_obj_t *arc = lv_arc_create(ui.root);
        lv_obj_remove_style_all(arc);
        lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(arc, P(282), P(282));
        lv_obj_set_pos(arc, ui.x + P(92), ui.y + P(92));
        lv_arc_set_bg_angles(arc, 135, 45);
        lv_arc_set_range(arc, 0, it->most);
        lv_arc_set_value(arc, it->level);
        lv_obj_set_style_arc_width(arc, P(10), LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc, P(10), LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(arc, C(ui.T->line), LV_PART_MAIN);
        lv_obj_set_style_arc_color(arc, C(BUTTER), LV_PART_INDICATOR);
    }
    /* What a level does is on its two keys; the rest is pressed, and says so on its foot. */
    lv_obj_t *lens = it->busy && it->hint ? busy_lens(it->hint) : ui_lens(it->hint, it->hint ? it->action : NULL);
    if (it->action && !it->hint) ui_press(lens, ui.T->line, it->action);
    if (it->less) {
        /* Less on the left of the lens and more on the right, drawn from bars. */
        for (int side = 0; side < 2; side++) {
            lv_obj_t *key = ui_box(lens, side ? 176 : 12, 94, 52, 52, ui.T->paper, R_PILL);
            ui_press(key, ui.T->line, side ? it->more : it->less);
            lv_obj_set_ext_click_area(key, P(10));
            lv_obj_center(ui_box(key, 0, 0, 20, 4, ui.T->ink, 2));
            if (side) lv_obj_center(ui_box(key, 0, 0, 4, 20, ui.T->ink, 2));
        }
    }
    /* The picture and the name, how it stands now, and what it is for. */
    char percent[8];
    const char *value = it->value;
    if (it->most && !value[0]) {
        snprintf(percent, sizeof percent, "%d%%", it->level * 100 / it->most);
        value = percent;
    }
    lv_obj_t *title = lv_obj_create(lens);
    lv_obj_remove_style_all(title);
    lv_obj_remove_flag(title, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(title, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(title, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(title, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(title, P(8), 0);
    ui_icon_duo(title, it->image);
    ui_text(title, it->name, &foil_bold_25, ui.T->ink);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, P(it->full ? -76 : it->most ? -64 : value[0] ? -62 : -54));
    if (it->full) {
        /* What is taken, seen before it is read. Nearly full is red. */
        enum { LONG = 168, HIGH = 16 };
        lv_obj_t *track = ui_box(lens, (240 - LONG) / 2, 106, LONG, HIGH, ui.T->line, R_PILL);
        ui_box(track, 0, 0, LV_MAX(HIGH, LONG * it->full / 100), HIGH, it->full >= 90 ? ALERT : BUTTER, R_PILL);
    }
    const bool large = it->most || it->full;
    if (value[0]) {
        lv_obj_t *v;
        ui_as_is(own);
        v = ui_text(lens, value, large ? &foil_bold_25 : &foil_text_20, large ? ui.T->ink : ui.T->good);
        ui_as_is(-own);
        lv_obj_set_style_max_width(v, P(it->most ? 104 : 176), 0); /* a level stands between its two keys */
        lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
        lv_obj_set_height(v, lv_font_get_line_height(large ? &foil_bold_25 : &foil_text_20));
        lv_obj_align(v, LV_ALIGN_CENTER, 0, P(it->most ? 0 : it->full ? -40 : -28));
    }
    lv_obj_t *about = ui_text(lens, it->about, &foil_text_20, ui.T->quiet);
    lv_obj_set_style_text_align(about, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(about, P(4), 0);
    lv_obj_align(about, LV_ALIGN_CENTER, 0, P(it->most ? 66 : it->full ? 36 : it->hint ? value[0] ? 26 : 18 : 30));
}

/*
 * Tiles whose picture is not here yet. One that is on the device is unpacked beside the page, one after the other; one
 * that is not comes from the hub or a feed, and the page puts it on when it has come. Meanwhile a ring goes round where
 * the letter would be, so that a letter always means: there is no picture.
 */
enum { LATE = 48, WAIT_LOOK_MS = 120, WAIT_MOST_MS = 20000 };
static FOIL_FAR struct {
    lv_obj_t *tile, *ring;
    lv_color_t color; /* the tile's own, for when the letter is back */
    uint32_t since;
    bool here;        /* on the device */
    char key[128];
} late[LATE];
static bool all_now; /* a page is being taken as a picture, which it is only once */
void ui_art_now(bool now) { all_now = now; }
/* The same, but the picture waits for the covers that are on the device; for the others it does not. */
static bool only_here;
void ui_art_here(bool only) { only_here = only; }
bool ui_art_comes(const lv_obj_t *in)
{
    for (int i = 0; i < LATE; i++) {
        if (!late[i].tile || !late[i].here) continue;
        for (const lv_obj_t *o = late[i].tile; o; o = lv_obj_get_parent(o)) if (o == in) return true;
    }
    return false;
}

static void ring_on(int i, bool on)
{
    lv_obj_t *tile = late[i].tile, *letter = lv_obj_get_child(tile, 0);
    if (on == (late[i].ring != NULL) || !ui_wide()) return; /* the small tiles of the round glass show their letter until then */
    if (on) {
        const int side = lv_obj_get_style_width(tile, 0), size = side / 4 < 18 ? 18 : side / 4 > 44 ? 44 : side / 4;
        lv_obj_t *a = ring_arc(0, 0, size, size < 28 ? 3 : 4);
        lv_obj_set_parent(a, tile);
        lv_obj_center(a);
        lv_obj_set_style_arc_color(a, C(ui.T->quiet), LV_PART_MAIN);
        go_round(a);
        late[i].ring = a;
        late[i].color = lv_obj_get_style_bg_color(tile, 0);
        lv_obj_set_style_bg_color(tile, C(ui.T->line), 0);
        if (letter) lv_obj_add_flag(letter, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_delete(late[i].ring);
        late[i].ring = NULL;
        lv_obj_set_style_bg_color(tile, late[i].color, 0);
        if (letter) lv_obj_remove_flag(letter, LV_OBJ_FLAG_HIDDEN);
    }
}

static void late_gone(lv_event_t *e)
{
    for (int i = 0; i < LATE; i++) {
        if (late[i].tile == lv_event_get_target(e)) late[i].tile = late[i].ring = NULL;
    }
}

/* The picture is there, or never will be. */
static void late_end(lv_obj_t *tile)
{
    for (int i = 0; i < LATE; i++) {
        if (late[i].tile != tile) continue;
        ring_on(i, false);
        late[i].tile = NULL;
        lv_obj_remove_event_cb(tile, late_gone);
    }
}

static bool art_later(lv_obj_t *tile, const char *key, bool here)
{
    if (all_now || (only_here && !here) || ui_frozen() || strlen(key) >= sizeof late[0].key) return false;
    int at = -1;
    for (int i = LATE - 1; i >= 0; i--) {
        if (late[i].tile == tile) {
            late[i].here = here;
            return true;
        }
        if (!late[i].tile) at = i;
    }
    if (at < 0) return false;
    late[at].tile = tile, late[at].ring = NULL, late[at].here = here, late[at].since = lv_tick_get();
    snprintf(late[at].key, sizeof late[at].key, "%s", key);
    lv_obj_add_event_cb(tile, late_gone, LV_EVENT_DELETE, NULL);
    if (here) ring_on(at, true);
    return true;
}

void ui_art_tick(void)
{
    static uint32_t looked;
    if (lv_tick_elaps(looked) >= WAIT_LOOK_MS) {
        looked = lv_tick_get();
        for (int i = 0; i < LATE; i++) {
            if (!late[i].tile || late[i].here) continue;
            /* The hub may be away: then it does not go round for ever. */
            const bool soon = lv_tick_elaps(late[i].since) < WAIT_MOST_MS && foil_wifi_state() == FOIL_WIFI_UP;
            bool comes = foil_art_waiting(late[i].key);
#ifdef FOIL_TABLET
            comes = comes || foil_story_art_waiting(late[i].key);
#endif
            ring_on(i, soon && comes);
        }
    }
    for (int i = 0; i < LATE; i++) {
        lv_obj_t *tile = late[i].tile;
        if (!tile || !late[i].here) continue;
        const int side = lv_obj_get_style_width(tile, 0);
        if (!foil_art_ready(late[i].key, side)) {
            const foil_ahead_t state = foil_art_ahead(late[i].key);
            if (state == FOIL_AHEAD_WAIT) return;
            if (state == FOIL_AHEAD_FAILED) {
                late_end(tile);
                continue;
            }
        }
        char key[sizeof late[i].key];
        memcpy(key, late[i].key, sizeof key);
        ui_tile_art(tile, key);
        return; /* the next one with the next picture */
    }
}

bool ui_tile_art(lv_obj_t *tile, const char *key)
{
    if (!key || !key[0]) return false;
    const int side = lv_obj_get_style_width(tile, 0);
    if (ui_wide() && !foil_art_ready(key, side)) {
        const bool here = foil_art_has(key), later = art_later(tile, key, here);
        if (!here) return false;
        if (later) return true;
    }
    late_end(tile);
    const lv_image_dsc_t *cut = foil_art_cut(key, side, lv_obj_get_style_radius(tile, 0)), *art = cut ? cut : foil_art(key);
    if (!art) return false;
    lv_obj_t *picture = lv_image_create(tile);
    lv_image_set_src(picture, art);
    if (cut) {
        /* All of the tile and nothing left to work out: the colour under it need not be drawn. */
        lv_obj_set_style_bg_opa(tile, LV_OPA_TRANSP, 0);
        lv_obj_add_flag(lv_obj_get_child(tile, 0), LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(picture, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_move_to_index(picture, 1);
        return true;
    }
    /* No memory for one of its own size: stretched as it is drawn. */
    if (side != (int) art->header.w) {
        lv_obj_set_size(picture, lv_pct(100), lv_pct(100));
        lv_image_set_inner_align(picture, LV_IMAGE_ALIGN_STRETCH);
        lv_obj_set_style_clip_corner(tile, true, 0);
    }
    lv_obj_set_style_radius(picture, lv_obj_get_style_radius(tile, 0), 0);
    lv_obj_remove_flag(picture, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(picture, 1);
    return true;
}

static port_charge_t battery_shown; /* what the last one drawn said of the charger */
static int battery_number;
static lv_obj_t *battery_up; /* the one on the screen now; a screen without one has nothing to go stale */
static void battery_gone(lv_event_t *e)
{
    if (lv_event_get_target(e) == battery_up) battery_up = NULL;
}
bool ui_battery_stale(void)
{
    bool charging = false;
    if (!battery_up) return false;
    return ui_charge() != battery_shown || ui_battery_now(&charging) != battery_number;
}

static void breathe(void *fill, int32_t opa) { lv_obj_set_style_bg_opa(fill, (lv_opa_t) opa, 0); }

lv_obj_t *ui_battery(lv_obj_t *parent, int percent, bool charging, uint32_t color)
{
    lv_obj_t *g = ui_group(parent, 2);
    lv_obj_t *body = ui_box(g, 0, 0, 34, 18, 0, 6);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 2, 0);
    lv_obj_set_style_border_color(body, C(color), 0);
    const int room = P(34) - 8, wide = percent <= 0 ? 0 : room * (percent > 100 ? 100 : percent) / 100;
    battery_number = percent;
    battery_shown = ui_charge();
    battery_up = g;
    lv_obj_add_event_cb(g, battery_gone, LV_EVENT_DELETE, NULL);
    const port_charge_t is = charging ? battery_shown : PORT_CHARGE_NONE;
    const bool paused = is == PORT_CHARGE_PAUSED;
    lv_obj_t *fill = ui_box(body, 0, 0, 1, 1, charging && !paused ? COMING : percent <= 15 ? ALERT : percent <= 30 ? LOW : color, 3);
    lv_obj_set_pos(fill, 2, 2);
    lv_obj_set_size(fill, wide < 4 ? 4 : wide, P(18) - 8);
    ui_box(g, 0, 0, 3, 8, color, 2);
    /* The bolt stands beside the battery, where it can be read at any level, and on the tablet the level breathes. */
    if (charging && !paused) ui_icon(g, &foil_icon_bolt, COMING);
    if (paused) {
        /* Two bars where the bolt would be: the cable is in and nothing comes. */
        lv_obj_t *bars = ui_box(g, 0, 0, 14, 14, 0, 0);
        lv_obj_set_style_bg_opa(bars, LV_OPA_TRANSP, 0);
        for (int i = 0; i < 2; i++) ui_box(bars, 2 + i * 6, 1, 4, 12, LOW, 2);
    }
    if (is == PORT_CHARGE_GOING && percent < 100 && ui_wide() && !ui_frozen() && ui_now() != S_PLAY) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, fill);
        lv_anim_set_exec_cb(&a, breathe);
        lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_40);
        lv_anim_set_duration(&a, 1100);
        lv_anim_set_reverse_duration(&a, 1100);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }
    return g;
}

void ui_battery_told(lv_obj_t *row, int percent, bool charging, uint32_t color)
{
    char words[8];
    snprintf(words, sizeof words, "%d%%", percent);
    ui_battery(row, percent, charging, color);
    if (ui_wide() || foil_settings.charge == FOIL_CHARGE_HIDDEN || (foil_settings.charge == FOIL_CHARGE_AUTO && percent > 20)) return;
    ui_text(row, words, &foil_text_20, color);
}

static void turn(void *arc, int32_t angle) { lv_arc_set_rotation(arc, angle); }

static lv_obj_t *ring_arc(int x, int y, int size, int width)
{
    lv_obj_t *a = lv_arc_create(ui.root);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, size, size);
    /* Only the ring: a theme gives it a ground, and round the rim that would cover the whole page. */
    lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(a, 0, 0);
    lv_obj_set_style_pad_all(a, 0, 0);
    lv_obj_set_pos(a, x, y);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_range(a, 0, 100);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, C(ui.T->line), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C(BUTTER), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    return a;
}

/* How far along something is, drawn round the rim of the glass. */
#define RIM_THICK 12
static lv_obj_t *rim_now;

/* Flush with the glass: nothing shows outside it, and the tabs begin where it ends. */
lv_obj_t *ui_rim(int percent)
{
    lv_obj_t *a = ring_arc(ui.x, ui.y, ui.stage, P(RIM_THICK));
    lv_arc_set_value(a, percent < 0 ? 0 : percent);
    rim_now = a;
    return a;
}

/* A heading, a tab or a card made after the ring must not hide part of it. */
void ui_rim_front(bool begin)
{
    if (begin) rim_now = NULL;
    else if (rim_now) lv_obj_move_foreground(rim_now);
}

/* Something is being waited for: a short arc going round a small ring, well inside the
 * glass, where no tab or heading can cut across it. Coordinates as everywhere, of 466. */
lv_obj_t *ui_spinner(int x, int y, int size)
{
    lv_obj_t *a = ring_arc(ui.x + P(x), ui.y + P(y), P(size), P(5));
    go_round(a);
    return a;
}

static void go_round(lv_obj_t *a)
{
    lv_arc_set_value(a, 24);
    if (ui_frozen()) return;
    lv_anim_t spin;
    lv_anim_init(&spin);
    lv_anim_set_var(&spin, a);
    lv_anim_set_exec_cb(&spin, turn);
    lv_anim_set_values(&spin, 270, 630);
    lv_anim_set_duration(&spin, 1100);
    lv_anim_set_repeat_count(&spin, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&spin);
}

void ui_rim_set(lv_obj_t *rim, int percent)
{
    if (rim && lv_arc_get_value(rim) != percent) lv_arc_set_value(rim, percent);
}

/* As low as a title can be and still fit across the glass. */
enum { HEAD = 54 };
/* On the wide screen a page is a card with its heading and keys in its own head: where the card begins, where that
   head ends, and how far in the keys stand (TOP, BODY and KEYS_IN in rust/tablet). */
enum { WIDE_EDGE = 14, WIDE_BODY = 78, WIDE_LINE = 2, WIDE_IN = 10, WIDE_KEY = 44, WIDE_CARD = 18 /* CARD in rust/tablet/src/lv.rs */ };

enum { LIST_INSET = 14 };
int ui_list_width(void) { return ui.page_w - 40 - 2 * LIST_INSET; }

static theme_t on_card;
static const theme_t *page_theme;
const theme_t *ui_page_theme(void) { return ui.T == &on_card ? page_theme : ui.T; }

lv_obj_t *ui_slab(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = ui_box(parent, 0, 0, 1, 1, color, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

void ui_page_card(void)
{
    if (!ui_wide() || ui.T == &on_card) return;
    lv_obj_t *card = ui_box(ui.root, 0, 0, 1, 1, ui.T->card, 0);
    lv_obj_set_style_radius(card, WIDE_CARD, 0);
    lv_obj_set_pos(card, 20, WIDE_EDGE);
    lv_obj_set_size(card, ui.page_w - 40, ui.page_h - 2 * WIDE_EDGE);
    ui_on_card();
}

void ui_on_card(void)
{
    if (ui.T == &on_card) return;
    page_theme = ui.T;
    on_card = *ui.T;
    on_card.paper = ui.T->card;
    on_card.card = ui.T->line;
    on_card.line = ui.T->paper;
    ui.T = &on_card;
}

bool ui_at_place(void) { return ui_wide() && ui.top && !(ui_building() == S_APP && ui_app_talking() && ui_chat_inside()); }

/* A square of its own, so that it is told from the name of the page. */
void ui_wide_back(void)
{
    lv_obj_t *k = ui_box(ui.root, 0, 0, 1, 1, ui.T->line, 0);
    lv_obj_set_style_radius(k, WIDE_KEY_ROUND, 0);
    lv_obj_set_size(k, WIDE_KEY, WIDE_KEY);
    lv_obj_set_pos(k, 20 + WIDE_IN, WIDE_EDGE + WIDE_IN);
    lv_obj_center(ui_icon(k, &foil_icon_back, ui.T->ink));
    ui_press(k, ui.T->quiet, ACT(A_BACK, 0));
    lv_obj_set_ext_click_area(k, 14);
}

static lv_obj_t *head_key, *head_words;
lv_obj_t *ui_wide_key(void) { return head_key; }
void ui_wide_head_till(const lv_obj_t *key)
{
    lv_area_t words, next;
    if (!key) head_key = head_words = NULL;
    if (!head_words) return;
    lv_obj_update_layout(head_words);
    lv_obj_get_coords(head_words, &words);
    lv_obj_get_coords(key, &next);
    if (words.x2 > next.x1 - WIDE_IN) lv_obj_set_width(head_words, LV_MAX(next.x1 - WIDE_IN - words.x1, 1));
}

static void wide_head(const char *heading)
{
    head_key = NULL;
    ui_page_card();
    const lv_font_t *font = ui_font(26 * BASE / ui.stage); /* as large as parts.rs draws them */
    const int tall = lv_font_get_line_height(font);
    lv_obj_t *t = ui_text(ui.root, heading, font, ui.T->ink);
    head_words = t;
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    const int in = ui_head_back() ? UI_HEAD_BACK : 0;
    lv_obj_set_size(t, ui.page_w - 2 * 42 - WIDE_KEY - in, tall);
    lv_obj_set_pos(t, 42 + in, (WIDE_EDGE + WIDE_BODY - tall) / 2);
    ui_slab(ui.root, 20, WIDE_BODY, ui.page_w - 40, WIDE_LINE, ui.T->card, 0);
}

lv_obj_t *ui_list(const char *heading)
{
    if (ui_wide()) wide_head(heading);
    lv_obj_t *l = lv_obj_create(ui.root);
    lv_obj_remove_style_all(l);
    lv_obj_set_pos(l, ui.x + P(62), ui.y);
    lv_obj_set_size(l, P(342), ui.stage);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_top(l, P(HEAD + 14), 0);
    lv_obj_set_style_pad_bottom(l, P(120), 0);
    lv_obj_set_style_pad_row(l, P(8), 0);
    if (ui_wide()) {
        lv_obj_set_pos(l, 20 + LIST_INSET, WIDE_BODY + WIDE_LINE);
        lv_obj_set_size(l, ui_list_width(), ui.page_h - WIDE_BODY - WIDE_LINE - WIDE_EDGE);
        lv_obj_set_style_pad_top(l, LIST_INSET, 0);
        lv_obj_set_style_pad_bottom(l, LIST_INSET, 0);
        lv_obj_set_flex_flow(l, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_style_pad_row(l, 12, 0);
        lv_obj_set_style_pad_column(l, 12, 0);
    }
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_OFF);
    if (!ui_wide()) ui_head(heading), ui_push_list(l, P(HEAD));
    return l;
}

/* The two tones of what frames a screen, its heading and the tabs on its rim. */
static bool dark_paper(void) { return (ui.T->paper >> 8 & 255) < 128; }
/* Never the tone of a card, so a card next to a heading does not run into it. */
uint32_t ui_frame_tone(void) { return dark_paper() ? ui.T->line : ui.T->pill; }
uint32_t ui_frame_mark(void) { return dark_paper() ? ui.T->ink : ui.T->pill_text; }

/* The title of a screen: the same size in the same place everywhere, on a ground of its own
   that ends where the page begins. Whatever scrolls passes under it. */
void ui_head(const char *heading)
{
    if (ui_wide()) {
        wide_head(heading);
        return;
    }
    lv_obj_t *head = ui_box(ui.root, 0, 0, BASE, HEAD, ui_frame_tone(), 0);
    lv_obj_t *h = ui_text(head, heading, &foil_bold_25, ui_frame_mark());
    lv_obj_set_height(h, lv_font_get_line_height(&foil_bold_25));
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -P(5));
    lv_point_t size;
    lv_text_get_size(&size, shown(heading), &foil_bold_25, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x <= P(176)) return;
    /* A longer one slides through the whole band and leaves where the glass ends, not at the sides of a box.
       The spaces let it set off where the round glass already shows its first letter. */
    if (ui_wide()) {
        lv_obj_set_width(h, P(176));
    } else {
        const int space = lv_font_get_glyph_width(&foil_bold_25, ' ', ' ');
        lv_label_set_text_fmt(h, "%*s%s", space > 0 ? P(BASE / 2 - 88) / space : 0, "", shown(heading));
        lv_obj_set_width(h, P(BASE));
    }
    lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
}

/* The ground under what is pressed at the bottom of a page, from `top` down: the heading's twin. */
void ui_foot(int top)
{
    if (!ui_wide()) {
        if (ui_square()) ui_box(ui.root, 92, top, BASE - 2 * 92, 74, ui_frame_tone(), R_PILL); /* between the keys in the corners */
        else ui_box(ui.root, 0, top, BASE, BASE - top, ui_frame_tone(), 0);
        return;
    }
    /* No rim for it to run into: a plate around what stands on it. */
    lv_obj_t *plate = ui_box(ui.root, 83, top, BASE - 166, 74, ui.T->card, 0);
    lv_obj_set_style_radius(plate, WIDE_CARD, 0);
}

void ui_section(lv_obj_t *list, const char *words)
{
    lv_obj_t *s = ui_text(list, words, &foil_text_20, ui.T->quiet);
    lv_obj_set_style_pad_left(s, P(14), 0);
    lv_obj_set_style_pad_top(s, P(10), 0);
    if (ui_wide()) lv_obj_set_width(s, lv_pct(100));
}

/* On the wide screen a row is a card among others: a large picture at its head, the title and what it is now
   at its foot. Its parts lie as in a row, the picture's ground and the title first and second in `front`. */
enum { CARD_GAP = 12, CARD_TALL = 140, CARD_PAD = 16, CARD_SIGN = 44 };
static int card_width(void)
{
    const int across = ui_tall() ? 2 : 3;
    return (ui_list_width() - (across - 1) * CARD_GAP) / across;
}

static void clear_box(lv_obj_t *o, int w, int h)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, w, h);
}

static lv_obj_t *wide_card(lv_obj_t *list, const char *title, void *action, bool valued)
{
    lv_obj_t *r = lv_obj_create(list);
    const int inner = card_width() - 2 * CARD_PAD;
    clear_box(r, card_width(), CARD_TALL);
    lv_obj_set_style_bg_color(r, C(ui.T->card), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r, WIDE_CARD, 0);
    lv_obj_set_style_pad_all(r, CARD_PAD, 0);
    if (action) ui_press(r, ui.T->line, action);
    else lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *front = lv_obj_create(r);
    clear_box(front, inner, CARD_TALL - 2 * CARD_PAD);
    lv_obj_remove_flag(front, LV_OBJ_FLAG_CLICKABLE);
    const bool pictured = lead || lead_game;
    if (lead_game) {
        lv_obj_t *tile = ui_tile(front, lead_game, 0, 0, CARD_SIGN * BASE / ui.stage, 25);
        lv_obj_remove_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        ui_tile_art(tile, lead_game->file);
    } else if (lead) {
        lv_obj_t *badge = ui_box(front, 0, 0, 1, 1, ui.T->line, 0);
        lv_obj_set_size(badge, CARD_SIGN, CARD_SIGN);
        lv_obj_set_style_radius(badge, WIDE_KEY_ROUND, 0);
        lv_obj_center(ui_icon_duo(badge, lead));
    }
    lead = NULL;
    lead_game = NULL;
    lv_obj_t *t = ui_text(front, title, &foil_bold_25, ui.T->ink);
    const int line = lv_font_get_line_height(&foil_bold_25);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    /* A long one takes a second line, and what it is now goes up beside the picture. */
    const bool is_long = pictured && ui_text_width(title, &foil_bold_25) > inner;
    lv_obj_set_size(t, inner, pictured && !is_long ? line : 2 * line);
    if (is_long) lv_obj_align(t, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    else if (pictured && valued) lv_obj_align(t, LV_ALIGN_BOTTOM_LEFT, 0, 4 - lv_font_get_line_height(&foil_text_20));
    else if (pictured) lv_obj_align(t, LV_ALIGN_BOTTOM_LEFT, 0, 2);
    return r;
}

/* The card of a row and its title; whatever follows is added on the right. */
static lv_obj_t *row_card(lv_obj_t *list, const char *title, void *action, int room)
{
    lv_obj_t *r = lv_obj_create(list);
    lv_obj_remove_style_all(r);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(r, lv_pct(100), P(64));
    lv_obj_set_style_bg_color(r, C(ui.T->card), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r, P(R_LARGE), 0);
    lv_obj_set_style_pad_hor(r, P(18), 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, P(10), 0);
    if (action) ui_press(r, ui.T->line, action);
    else lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *front = r;
    int taken = 0;
    if (lead || lead_game) {
        front = ui_group(r, 12);
        lv_obj_add_flag(front, LV_OBJ_FLAG_EVENT_BUBBLE);
        if (lead_game) {
            /* Unpacking one takes the chip as long as drawing the page: they come one after the other, beside it. */
            lv_obj_t *tile = ui_tile(front, lead_game, 0, 0, 40, 25);
            if (foil_art_ready(lead_game->file, lv_obj_get_style_width(tile, 0)) || (foil_art_has(lead_game->file) && !art_later(tile, lead_game->file, true))) ui_tile_art(tile, lead_game->file);
        } else {
            lv_obj_t *badge = ui_box(front, 0, 0, 40, 40, ui.T->paper, R_PILL);
            lv_obj_center(ui_icon(badge, lead, ui.T->ink));
        }
        lv_obj_set_style_pad_left(r, P(12), 0);
        taken = 40 + 12 - 6;
        lead = NULL;
        lead_game = NULL;
    }
    lv_obj_t *t = ui_text(front, title, &foil_bold_25, ui.T->ink);
    one_line(t, P(342 - 36 - 10 - room - taken), &foil_bold_25);
    return r;
}

lv_obj_t *ui_row(lv_obj_t *list, const char *title, const char *value, void *action)
{
    value = shown(value);
    const bool has = value && value[0];
    int room = 0;
    if (ui_wide()) {
        lv_obj_t *r = wide_card(list, title, action, has);
        if (!has) return r;
        lv_obj_t *v = ui_text(r, value, &foil_text_20, ui.T->quiet);
        lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_DOTS);
        const int inner = card_width() - 2 * CARD_PAD, tall = lv_font_get_line_height(&foil_text_20);
        lv_obj_t *front = lv_obj_get_child(r, 0);
        const bool beside = lv_obj_get_child_count(front) > 1 && ui_text_width(title, &foil_bold_25) > inner;
        lv_obj_set_size(v, beside ? inner - CARD_SIGN - 12 - 48 : inner, tall);
        if (beside) lv_obj_align(v, LV_ALIGN_TOP_LEFT, CARD_SIGN + 12, (CARD_SIGN - tall) / 2);
        else lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 4);
        return r;
    }
    if (has) {
        lv_point_t size;
        lv_text_get_size(&size, value, &foil_text_20, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        room = size.x * BASE / ui.stage;
        if (room > 150) room = 150;
    }
    lv_obj_t *r = row_card(list, title, action, room);
    if (has) {
        lv_obj_t *v = ui_text(r, value, &foil_text_20, ui.T->quiet);
        one_line(v, P(room) + 2, &foil_text_20);
    }
    return r;
}

lv_obj_t *ui_row_mark(lv_obj_t *list, const char *title, const lv_image_dsc_t *image, uint32_t color)
{
    lv_obj_t *r = ui_wide() ? wide_card(list, title, NULL, false) : row_card(list, title, NULL, 34);
    lv_obj_t *mark = ui_box(r, 0, 0, 34, 34, ui.T->line, R_PILL);
    lv_obj_center(ui_icon(mark, image, color));
    if (ui_wide()) lv_obj_align(mark, LV_ALIGN_TOP_RIGHT, 0, 0);
    return r;
}

lv_obj_t *ui_row_switch(lv_obj_t *list, const char *title, bool on, void *action)
{
    lv_obj_t *r = ui_wide() ? wide_card(list, title, action, false) : row_card(list, title, action, 52);
    lv_obj_t *track = ui_box(r, 0, 0, 52, 30, on ? BUTTER : ui.T->line, R_PILL);
    lv_obj_t *knob = ui_box(track, on ? 25 : 3, 3, 24, 24, on ? INK : ui.T->card, R_PILL);
    (void) knob;
    if (ui_wide()) {
        lv_obj_align(track, LV_ALIGN_TOP_RIGHT, 0, 4);
        /* The words end before it, where they are beside it and not under a picture. */
        lv_obj_t *front = lv_obj_get_child(r, 0);
        if (lv_obj_get_child_count(front) == 1) lv_obj_set_width(lv_obj_get_child(front, 0), card_width() - 2 * CARD_PAD - P(60));
    }
    return r;
}

lv_obj_t *ui_row_level(lv_obj_t *list, const char *title, int level, int steps, void *action)
{
    lv_obj_t *r = ui_wide() ? wide_card(list, title, action, false) : row_card(list, title, action, steps * 20);
    lv_obj_t *g = ui_group(r, 6);
    for (int i = 0; i < steps; i++) ui_box(g, 0, 0, 10, 14 + i * 5, i < level ? BUTTER : ui.T->line, 4);
    lv_obj_set_flex_align(g, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    if (ui_wide()) lv_obj_align(g, LV_ALIGN_TOP_RIGHT, 0, 4);
    return r;
}

void ui_size_words(uint64_t bytes, char *out, int size)
{
    if (bytes >= 1024u * 1024 * 1024) snprintf(out, (size_t) size, "%.1fGB", (double) bytes / 1073741824.0);
    else if (bytes >= 1024 * 1024) snprintf(out, (size_t) size, "%.1fMB", (double) bytes / 1048576.0);
    else snprintf(out, (size_t) size, "%uKB", (unsigned) ((bytes + 1023) / 1024));
}

bool ui_plays(const char *file) { return foil_engine_for(file) != NULL; }

bool ui_is_like(const foil_game_t *game, const char *file)
{
    const foil_engine_t *engine = foil_engine_for(file);
    const char *dot = strrchr(game->file, '.'), *other = strrchr(file, '.');
    if (!dot || !other || foil_engine_for(game->file) != engine || !strcmp(game->system, "music")) return false;
    /* One engine has several systems: Game Boy and its Color, Master System and Game Gear. */
    const bool is_brew = !strcasecmp(other, ".wasm");
    return is_brew || !strcasecmp(dot, other);
}

const char *ui_system_words(const foil_game_t *game)
{
    const foil_engine_t *engine = foil_engine_for(game->file);
    const char *dot = strrchr(game->file, '.');
    if (!strcmp(game->system, "music")) return "Music";
    if (game->tool) return foil_shelf_name(game->shelf);
    if (dot && !strcasecmp(dot, ".bin")) return "Firmware";
    if (strcmp(game->system, "gb") != 0) return engine ? engine->label : "Homebrew";
    return dot && (dot[3] == 'c' || dot[3] == 'C') ? "Game Boy Color" : "Game Boy";
}

/* A tab on the rim: the way back, the way to the menu, in a game or out of one. One shape for all.
   Butter only while held; a rim of the page's own colour cuts it out of what it lies on. */
lv_obj_t *ui_rim_tab(bool left, const lv_image_dsc_t *icon, void *action)
{
    if (ui_wide()) {
        /* No rim to hang on: a key at the right of the head of the page's card. There is none for the way back: the lit
           place of the dock is it. */
        if (left) return NULL;
        lv_obj_t *k = ui_box(ui.root, 0, 0, 1, 1, ui.T->card, 0);
        lv_obj_set_style_radius(k, WIDE_KEY_ROUND, 0);
        lv_obj_set_size(k, WIDE_KEY, WIDE_KEY);
        lv_obj_set_pos(k, ui.page_w - 20 - WIDE_IN - WIDE_KEY, WIDE_EDGE + WIDE_IN);
        ui_press(k, BUTTER, action);
        lv_obj_center(ui_icon(k, icon, ui.T->ink));
        return head_key = k;
    }
    const uint32_t ground = ui_frame_tone(), mark = ui_frame_mark();
    /* The corners of the square glass are round: a key lies in each as in a cup, and nothing else needs the place. */
    const bool corner = ui_square() && ui_now() != S_PLAY;
    lv_obj_t *tab = corner ? ui_box(ui.root, left ? 12 : BASE - 12 - 64, BASE - 12 - 64, 64, 64, ground, R_PILL)
                           : ui_box(ui.root, left ? -34 : BASE - 46, 195, 80, 76, ground, R_PILL);
    ui_press(tab, BUTTER, action);
    if (ui_now() != S_PLAY) {
        lv_obj_set_style_outline_width(tab, P(6), 0);
        lv_obj_set_style_outline_color(tab, C(ui.T->paper), 0);
    }
    lv_obj_set_ext_click_area(tab, P(14));
    lv_obj_t *sign = ui_icon(tab, icon, mark);
    /* Of the tab only 46 are on the glass; whatever the size of the mark, its middle stands in the same place. */
    lv_obj_align(sign, LV_ALIGN_CENTER, corner ? 0 : P(left ? 14 : -14), 0);
    return tab;
}

#ifdef FOIL_TABLET
void ui_sinks(lv_obj_t *key)
{
    lv_obj_set_style_bg_opa(key, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(key, 9);
    lv_obj_add_flag(key, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
}

static void slide_to(void *o, int32_t y) { lv_obj_set_y(o, y); }
static void slide_to_x(void *o, int32_t x) { lv_obj_set_x(o, x); }

static void slide(lv_obj_t *o, lv_anim_exec_xcb_t how, int from, int to, int ms)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, how);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}
void ui_slide(lv_obj_t *o, int from, int to, int ms) { slide(o, slide_to, from, to, ms); }
void ui_slide_x(lv_obj_t *o, int from, int to, int ms) { slide(o, slide_to_x, from, to, ms); }

void ui_letter(uint16_t *pixels, int side, const char *name, uint32_t color, uint32_t ink)
{
    char first[5] = {0};
    const uint8_t lead = (uint8_t) name[0];
    const int bytes = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
    for (int i = 0; i < bytes && name[i]; i++) first[i] = name[i];
    if (first[0] >= 'a' && first[0] <= 'z') first[0] -= 32;
    lv_obj_t *canvas = lv_canvas_create(lv_layer_top());
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_buffer(canvas, pixels, side, side, LV_COLOR_FORMAT_RGB565);
    lv_canvas_fill_bg(canvas, C(color), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.color = C(ink);
    d.font = ui_font(side * 46 / 100);
    d.align = LV_TEXT_ALIGN_CENTER;
    d.text = first;
    d.text_local = 1;
    const int tall = lv_font_get_line_height(d.font);
    const lv_area_t at = {0, (side - tall) / 2, side - 1, (side + tall) / 2};
    lv_draw_label(&layer, &d, &at);
    lv_canvas_finish_layer(canvas, &layer);
    lv_obj_delete(canvas);
}

#ifndef FOIL_DOT_SHAPE
#define FOIL_DOT_SHAPE 1000
#endif
int ui_dot_shape(void) { return FOIL_DOT_SHAPE; }

int ui_text_width(const char *text, const lv_font_t *font)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

#endif
static void free_head(lv_event_t *e)
{
    lv_image_cache_drop(lv_event_get_user_data(e));
    lv_free(lv_event_get_user_data(e));
}

static lv_obj_t *show_pixels(lv_obj_t *parent, const uint16_t *pixels, int w, int h, lv_color_format_t format)
{
    lv_image_dsc_t *image = lv_malloc(sizeof *image);
    *image = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = format, .w = (uint32_t) w, .h = (uint32_t) h,
        .stride = (uint32_t) w * 2}, .data_size = (uint32_t) (w * h * (format == LV_COLOR_FORMAT_RGB565 ? 2 : 3)), .data = (const uint8_t *) pixels};
    lv_image_cache_drop(image);
    lv_obj_t *o = lv_image_create(parent);
    lv_image_set_src(o, image);
    lv_obj_add_event_cb(o, free_head, LV_EVENT_DELETE, image);
    return o;
}

static void draw_tail(lv_event_t *e)
{
    lv_area_t box;
    lv_obj_t *o = lv_event_get_target(e);
    lv_obj_get_coords(o, &box);
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = lv_obj_get_style_text_color(o, LV_PART_MAIN);
    d.opa = LV_OPA_COVER;
    d.p[0].x = box.x1, d.p[0].y = box.y2 + 1;
    d.p[1].x = (box.x1 + box.x2 + 1) / 2, d.p[1].y = box.y1;
    d.p[2].x = box.x2 + 1, d.p[2].y = box.y2 + 1;
    lv_draw_triangle(lv_event_get_layer(e), &d);
}
lv_obj_t *ui_tail(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_text_color(o, C(color), 0);
    lv_obj_add_event_cb(o, draw_tail, LV_EVENT_DRAW_MAIN, NULL);
    return o;
}
lv_obj_t *ui_canvas(lv_obj_t *parent, const uint16_t *pixels, int w, int h) { return show_pixels(parent, pixels, w, h, LV_COLOR_FORMAT_RGB565); }

static void free_sheet(lv_event_t *e) { foil_big_free(lv_event_get_user_data(e)); }

lv_obj_t *ui_sheet(lv_obj_t *parent, int w, int h, uint16_t **pixels)
{
    *pixels = foil_big_alloc((size_t) w * (size_t) h * 2);
    if (!*pixels) return NULL;
    lv_obj_t *o = ui_canvas(parent, *pixels, w, h);
    lv_obj_add_event_cb(o, free_sheet, LV_EVENT_DELETE, *pixels);
    return o;
}
#ifdef FOIL_TABLET

lv_font_t *ui_face_font(int which, int size)
{
    enum { MADE = 26, STAY = 10 }; /* the first few are the small ones to choose from, on the glass all at once */
    static FOIL_FAR struct {
        int which, size;
        lv_font_t *font;
    } made[MADE];
    static int next = STAY;
    size_t n = 0;
    const uint8_t *data = which > 0 ? foil_asset("faces.bin", &n) : foil_asset("foil_bold.otf", &n);
    if (which > 0 && data) {
        uint32_t head[2];
        memcpy(head, data, 4);
        if (which > (int) head[0]) return ui_font(size);
        memcpy(head, data + 4 + (which - 1) * 8, sizeof head);
        if (head[0] > n || head[1] > n - head[0]) return ui_font(size);
        data += head[0], n = head[1];
    }
    if (!data) return ui_font(size);
    int at = -1;
    for (int i = 0; i < MADE; i++) {
        if (made[i].font && made[i].which == which && made[i].size == size) return made[i].font;
        if (at < 0 && !made[i].font && (size < 50 || i >= STAY)) at = i;
    }
    if (at < 0) {
        /* A large one is only looked at while it is drawn beside the glass: the oldest goes. */
        at = next, next = next + 1 < MADE ? next + 1 : STAY;
        lv_tiny_ttf_destroy(made[at].font);
    }
    made[at].which = which, made[at].size = size;
    made[at].font = lv_tiny_ttf_create_data_ex(data, n, size, LV_FONT_KERNING_NONE, 14);
    return made[at].font ? made[at].font : ui_font(size);
}

void ui_digit_box(const lv_font_t *font, int *top, int *tall)
{
    lv_font_glyph_dsc_t g = {0};
    lv_font_get_glyph_dsc(font, &g, '0', 0);
    *tall = g.box_h;
    *top = font->line_height - font->base_line - g.ofs_y - g.box_h;
}

typedef struct {
    ui_rows_t *draw;
    const void *ctx;
} own_rows_t;

static void free_rows(lv_event_t *e) { lv_free(lv_event_get_user_data(e)); }
static void draw_rows(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    const own_rows_t *own = lv_event_get_user_data(e);
    lv_area_t box, seen;
    lv_obj_get_coords(lv_event_get_target(e), &box);
    if (layer->color_format != LV_COLOR_FORMAT_RGB565 || !lv_area_intersect(&seen, &box, &layer->_clip_area)) return;
    /* What lies under it has to be there first. */
    while (layer->draw_task_head) {
        lv_draw_dispatch_wait_for_request();
        lv_draw_dispatch_layer(lv_refr_get_disp_refreshing(), layer);
    }
    uint16_t *to = lv_draw_buf_goto_xy(layer->draw_buf, (uint32_t) (seen.x1 - layer->buf_area.x1), (uint32_t) (seen.y1 - layer->buf_area.y1));
    const lv_area_t part = {seen.x1 - box.x1, seen.y1 - box.y1, seen.x2 - box.x1, seen.y2 - box.y1};
    own->draw(own->ctx, to, (int) (layer->draw_buf->header.stride / 2), &part, lv_area_get_width(&box), lv_area_get_height(&box));
}

static void covers(lv_event_t *e)
{
    lv_area_t box;
    lv_obj_get_coords(lv_event_get_target(e), &box);
    lv_event_set_cover_res(e, lv_area_is_in(lv_event_get_cover_area(e), &box, 0) ? LV_COVER_RES_COVER : LV_COVER_RES_NOT_COVER);
}
void ui_rows_cover(lv_obj_t *rows) { lv_obj_add_event_cb(rows, covers, LV_EVENT_COVER_CHECK, NULL); }

lv_obj_t *ui_rows(lv_obj_t *parent, int w, int h, ui_rows_t *draw, const void *ctx)
{
    own_rows_t *own = lv_malloc(sizeof *own);
    *own = (own_rows_t) {draw, ctx};
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, w, h);
    lv_obj_add_event_cb(o, draw_rows, LV_EVENT_DRAW_MAIN, own);
    lv_obj_add_event_cb(o, free_rows, LV_EVENT_DELETE, own);
    return o;
}

void ui_look_rows(lv_obj_t *o, uint32_t *pixels, int w, int h, int from, int rows)
{
    const uint32_t stride = (uint32_t) w * 4;
    lv_draw_buf_t to;
    if (lv_draw_buf_init(&to, (uint32_t) w, (uint32_t) h, LV_COLOR_FORMAT_ARGB8888, stride, pixels, stride * (uint32_t) h) != LV_RESULT_OK) return;
    if (!from) lv_obj_update_layout(o);
    memset(pixels + from * w, 0, stride * (uint32_t) rows);
    lv_layer_t layer;
    lv_layer_init(&layer);
    layer.draw_buf = &to;
    layer.color_format = LV_COLOR_FORMAT_ARGB8888;
    lv_obj_get_coords(o, &layer.buf_area);
    layer.buf_area.x2 = layer.buf_area.x1 + w - 1, layer.buf_area.y2 = layer.buf_area.y1 + h - 1;
    layer._clip_area = layer.buf_area;
    layer._clip_area.y1 += from, layer._clip_area.y2 = layer._clip_area.y1 + rows - 1;
    layer.phy_clip_area = layer._clip_area;
    /* As lv_snapshot_take_to_draw_buf() does it. */
    lv_display_t *was = lv_refr_get_disp_refreshing(), *display = lv_obj_get_display(o);
    lv_layer_t *head = display->layer_head;
    lv_draw_unit_send_event(NULL, LV_EVENT_CHILD_CREATED, &layer);
    display->layer_head = &layer;
    lv_refr_set_disp_refreshing(display);
    lv_obj_redraw(&layer, o);
    layer.all_tasks_added = true;
    while (layer.draw_task_head) {
        lv_draw_dispatch_wait_for_request();
        lv_draw_dispatch();
    }
    display->layer_head = head;
    lv_refr_set_disp_refreshing(was);
    lv_draw_unit_send_event(NULL, LV_EVENT_SCREEN_LOAD_START, &layer);
    lv_draw_unit_send_event(NULL, LV_EVENT_CHILD_DELETED, &layer);
}

uint32_t *ui_look(lv_obj_t *o, int w, int h)
{
    uint32_t *pixels = foil_big_alloc((size_t) w * (size_t) h * 4);
    if (pixels) ui_look_rows(o, pixels, w, h, 0, h);
    return pixels;
}

static void turn_image(void *o, int32_t by) { lv_image_set_rotation(o, by); }

void ui_spin(lv_obj_t *image)
{
    if (ui_frozen()) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, image);
    lv_anim_set_exec_cb(&a, turn_image);
    lv_anim_set_values(&a, 0, 3600);
    lv_anim_set_duration(&a, 900);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

void ui_steady(lv_obj_t *key)
{
    lv_obj_set_style_transform_width(key, 0, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(key, 0, LV_STATE_PRESSED);
}

const uint16_t *ui_image_pixels(const lv_image_dsc_t *image) { return image ? (const uint16_t *) image->data : NULL; }

lv_obj_t *ui_code(lv_obj_t *parent, const char *data, int size)
{
    lv_obj_t *card = ui_box(parent, 0, 0, size, size, 0xffffff, R_MID);
    lv_obj_t *code = lv_qrcode_create(card);
    lv_qrcode_set_size(code, size - 20);
    lv_qrcode_set_dark_color(code, C(INK));
    lv_qrcode_set_light_color(code, C(0xffffff));
    lv_qrcode_update(code, data, (uint32_t) strlen(data));
    lv_obj_center(code);
    return card;
}

void ui_since(int64_t when, char *out, size_t size)
{
    struct tm now = ui_time();
    out[0] = 0;
    if (!when) return;
    const int64_t minutes = now.tm_year > 124 ? (mktime(&now) - when) / 60 : -1;
    if (minutes >= 0 && minutes < 60) snprintf(out, size, ui_word("%d min ago"), minutes ? (int) minutes : 1);
    else if (minutes >= 0 && minutes < 24 * 60) snprintf(out, size, ui_word("%d h ago"), (int) (minutes / 60));
    else {
        const time_t t = (time_t) when;
        localtime_r(&t, &now);
        snprintf(out, size, "%d.%02d.%02d", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday);
    }
}
#endif

static struct {
    lv_obj_t *arc;
    bool on, spinning;
    int pct;
} rim_load;

static void spin_rim(void *o, int32_t deg) { lv_arc_set_rotation((lv_obj_t *) o, (int32_t) (deg % 360)); }

void ui_rim_busy(bool on, int percent)
{
    if (ui_wide()) return; /* there is no rim, and the pages say it themselves */
    if (!on) {
        if (rim_load.arc && rim_load.on) {
            lv_anim_delete(rim_load.arc, spin_rim);
            lv_obj_add_flag(rim_load.arc, LV_OBJ_FLAG_HIDDEN);
        }
        rim_load.on = false;
        rim_load.spinning = false;
        return;
    }
    if (!rim_load.arc) {
        lv_obj_t *a = lv_arc_create(lv_layer_top());
        lv_obj_remove_style_all(a);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(a, P(BASE - 4), P(BASE - 4));
        lv_obj_set_pos(a, ui.x + P(2), ui.y + P(2));
        lv_arc_set_bg_angles(a, 0, 360);
        lv_arc_set_range(a, 0, 100);
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(a, P(6), LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(a, C(BUTTER), LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
        rim_load.arc = a;
        rim_load.pct = -1;
    }
    if (!rim_load.on) {
        lv_obj_remove_flag(rim_load.arc, LV_OBJ_FLAG_HIDDEN);
        rim_load.on = true;
    }
    const bool spin = percent < 0;
    if (spin) {
        if (!rim_load.spinning) {
            lv_arc_set_value(rim_load.arc, 22);
            lv_anim_t an;
            lv_anim_init(&an);
            lv_anim_set_var(&an, rim_load.arc);
            lv_anim_set_exec_cb(&an, spin_rim);
            lv_anim_set_values(&an, 0, 360);
            lv_anim_set_duration(&an, 1050);
            lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE);
            lv_anim_start(&an);
            rim_load.spinning = true;
            rim_load.pct = -1;
        }
    } else {
        if (rim_load.spinning) {
            lv_anim_delete(rim_load.arc, spin_rim);
            lv_arc_set_rotation(rim_load.arc, 270);
            rim_load.spinning = false;
        }
        const int clamped = percent < 2 ? 2 : percent > 100 ? 100 : percent;
        if (clamped != rim_load.pct) {
            lv_arc_set_rotation(rim_load.arc, 270);
            lv_arc_set_value(rim_load.arc, clamped);
            rim_load.pct = clamped;
        }
    }
}
