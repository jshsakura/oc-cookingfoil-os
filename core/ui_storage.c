/* What fills the device: a ring cut into kinds, what each colour is, and the games to make room with. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_kit.h"

enum { KINDS = 6, RING = 220, THICK = 32 };

void ui_storage_now(uint64_t *all, uint64_t *left)
{
    port_storage_usage(all, left);
    if (ui_frozen()) *all = 22u << 20, *left = 15u << 20;
}

static void piece(lv_obj_t *parent, int from, int to, uint32_t color)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, P(RING), P(RING));
    lv_obj_align(a, LV_ALIGN_TOP_MID, 0, P(4));
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, (lv_value_precise_t) from, (lv_value_precise_t) to);
    lv_obj_set_style_arc_width(a, P(THICK), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C(color), LV_PART_MAIN);
}

static int by_size(const void *a, const void *b)
{
    const uint32_t x = foil_games[*(const int *) a].size, y = foil_games[*(const int *) b].size;
    return x < y ? 1 : x > y ? -1 : 0;
}

void ui_storage_screen(void)
{
    char words[64];
    uint64_t all = 0, left = 0;
    foil_usage_t u;
    lv_obj_t *l = ui_list("저장 공간");
    ui_storage_now(&all, &left);
    foil_library_usage(&u);
    const uint64_t used = all - left, known = u.gb + u.nes + u.brew + u.saves + u.art;
    const struct {
        const char *name;
        uint64_t size;
        uint32_t color;
    } kinds[KINDS] = {{"게임보이", u.gb, BUTTER}, {"패미컴", u.nes, 0xf0705c}, {"홈브류", u.brew, 0x5ab0ff}, {"세이브", u.saves, 0x4cc38a},
                      {"포스터와 정보", u.art, 0xb18cff}, {"시스템", used > known ? used - known : 0, 0x8d95a5}};

    lv_obj_t *top = ui_box(l, 0, 0, 342, RING + 12, ui.T->paper, 0);
    piece(top, 0, 360, ui.T->line);
    int from = 0;
    for (int i = 0; i < KINDS && all; i++) {
        /* Something small still has to be seen: three degrees at the least, and a hair of ring between two. */
        int wide = (int) (kinds[i].size * 360 / all);
        if (!kinds[i].size) continue;
        if (wide < 4) wide = 4;
        if (from + wide > 358) wide = 358 - from;
        if (wide < 2) break;
        piece(top, from, from + wide - 1, kinds[i].color);
        from += wide;
    }
    snprintf(words, sizeof words, "%d%%", all ? (int) (used * 100 / all) : 0);
    lv_obj_align(ui_text(top, words, ui_font(50), left < (1u << 20) ? ALERT : ui.T->ink), LV_ALIGN_CENTER, 0, -P(20));
    char size[24];
    ui_size_words(left, size, sizeof size);
    snprintf(words, sizeof words, ui_word("%s 남음"), size);
    lv_obj_align(ui_text(top, words, &foil_text_20, ui.T->quiet), LV_ALIGN_CENTER, 0, P(22));

    lv_obj_t *card = ui_box(l, 0, 0, 342, 24 + KINDS * 34, ui.T->card, R_LARGE);
    for (int i = 0; i < KINDS; i++) {
        const int y = 14 + i * 34;
        ui_box(card, 18, y + 5, 14, 14, kinds[i].color, R_PILL);
        lv_obj_set_pos(ui_text(card, kinds[i].name, &foil_text_20, ui.T->ink), P(44), P(y));
        ui_size_words(kinds[i].size, words, sizeof words);
        lv_obj_align(ui_text(card, words, &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_RIGHT, -P(18), P(y));
    }
    if (!foil_game_count) return;
    int order[FOIL_MAX_GAMES];
    ui_section(l, "용량이 큰 게임부터");
    for (int i = 0; i < foil_game_count; i++) order[i] = i;
    qsort(order, (size_t) foil_game_count, sizeof order[0], by_size);
    for (int i = 0; i < foil_game_count; i++) {
        ui_size_words(foil_games[order[i]].size, words, sizeof words);
        ui_lead_game(&foil_games[order[i]]);
        ui_row(l, foil_games[order[i]].name, words, ACT(A_DETAIL, order[i]));
    }
}
