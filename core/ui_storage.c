/* What fills the device: a ring cut into kinds, what each colour is, and the ways to make room. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clean.h"
#include "hub.h"
#include "ui_kit.h"

enum { KINDS = 6, RING = 220, THICK = 32 };

void ui_storage_now(uint64_t *all, uint64_t *left)
{
    port_storage_usage(all, left);
    if (ui_frozen()) *all = 22u << 20, *left = 15u << 20;
}

/* What is left on the card, "" without one. */
void ui_card_words(char *out, int size)
{
    uint64_t all = 0, left = 0;
    char room[24];
    out[0] = 0;
    if (port_card() != PORT_CARD_IN) return;
    port_card_usage(&all, &left);
    if (ui_frozen()) left = 58ull << 30;
    ui_size_words(left, room, sizeof room);
    snprintf(out, (size_t) size, ui_word("%s 남음"), room);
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

/* ------------------------------------------------------------------ ways to make room */

enum { PICKED = FOIL_CLEAN_KINDS, GAMES, EVERYTHING, WHATS };
static const struct {
    const char *name, *lost;
} WHAT[WHATS] = {
    [FOIL_CLEAN_TEMP] = {"임시 파일", "받다 만 파일과 목록 사본입니다.\n게임과 세이브는 그대로입니다."},
    [FOIL_CLEAN_ART] = {"포스터와 정보", "다시 받을 수 있는 것만 지웁니다.\n내 게임의 표지는 그대로입니다."},
    [FOIL_CLEAN_LOST] = {"남은 세이브", "게임을 삭제하고 남은 세이브입니다.\n지우면 이어할 수 없습니다."},
    [FOIL_CLEAN_VOICE] = {"음성 메모", "녹음한 메모를 모두 지웁니다.\n되돌릴 수 없습니다."},
    [FOIL_CLEAN_SAVES] = {"세이브 전부", "모든 게임을 처음부터 해야 합니다.\n되돌릴 수 없습니다."},
    [PICKED] = {"고른 게임", "세이브는 남겨 둘 수 있습니다"},
    [GAMES] = {"게임 전부", "세이브는 남겨 둘 수 있습니다"},
    [EVERYTHING] = {"전체 삭제", "게임과 세이브를 모두 지웁니다.\n표지, 설정, 메모, 녹음은 남습니다."},
};
static int asked = -1, pick_count;
static bool sure;
static uint64_t freed;
/* By file, not by place: a game that arrives meanwhile moves the others along. */
static FOIL_FAR char picks[FOIL_MAX_GAMES][sizeof foil_games[0].file];
static int picked_at(int index);

static uint64_t sweep_kind(foil_clean_t kind, bool now)
{
    const foil_play_state_t play = foil_play_state();
    return foil_clean(kind, now, play == FOIL_PLAY_PAUSED || play == FOIL_PLAY_RUNNING, foil_store_getting() >= 0);
}

static uint64_t weight(int what)
{
    uint64_t sum = 0;
    if (what < FOIL_CLEAN_KINDS) return sweep_kind((foil_clean_t) what, false);
    for (int i = 0; i < foil_game_count; i++) {
        if (what != PICKED || picked_at(i) >= 0) sum += foil_games[i].size;
    }
    if (what != EVERYTHING) return sum;
    return sum + weight(FOIL_CLEAN_TEMP) + weight(FOIL_CLEAN_ART) + weight(FOIL_CLEAN_SAVES);
}

static void say(lv_obj_t *list, const char *words, uint32_t color)
{
    lv_obj_t *t = ui_text(list, words, &foil_text_20, color);
    lv_obj_set_width(t, P(342));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_bottom(t, P(10), 0);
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
    const port_card_t slot = port_card();
    if (slot == PORT_CARD_IN) {
        /* A press on the one that is on changes nothing. */
        ui_section(l, "게임 저장 위치");
        ui_size_words(left, size, sizeof size);
        ui_row_switch(l, "내장", foil_settings.place != 2, ACT(A_PLACE, 1));
        ui_row_switch(l, "SD카드", foil_settings.place == 2, ACT(A_PLACE, 2));
        char room[40];
        ui_card_words(room, sizeof room);
        snprintf(words, sizeof words, "%s %s", ui_word("SD카드"), room);
        say(l, words, ui.T->quiet);
    } else if (slot != PORT_CARD_NO_SLOT) {
        ui_section(l, "SD카드");
        if (slot == PORT_CARD_UNREADABLE) say(l, "카드를 읽을 수 없습니다.\nexFAT이나 FAT32 카드를\n넣어 주세요.", ALERT);
        snprintf(words, sizeof words, "%s", slot == PORT_CARD_NONE ? ui_word("없음") : "");
        if (slot == PORT_CARD_NONE && port_card_error()) snprintf(words + strlen(words), sizeof words - strlen(words), " %X", port_card_error());
        ui_lead(&foil_icon_again);
        ui_row(l, slot == PORT_CARD_LOOKING ? "찾는 중" : "SD카드 찾기", words, ACT(A_CARD, 0));
    }
    if (freed) {
        /* Said once, by the page one comes back to. */
        ui_size_words(freed, size, sizeof size);
        snprintf(words, sizeof words, ui_word("%s 삭제했습니다"), size);
        say(l, words, ui.T->good);
        if (!ui_frozen()) freed = 0;
    }
    ui_section(l, "정리하기");
    if (foil_game_count) {
        snprintf(words, sizeof words, ui_word("%d개"), foil_game_count);
        ui_lead(&foil_icon_check);
        ui_row(l, "게임 고르기", words, ACT(A_GO, S_PICKS));
    }
    for (int i = 0; i < WHATS; i++) {
        const uint64_t bytes = weight(i);
        if (i == PICKED || !bytes) continue;
        ui_size_words(bytes, words, sizeof words);
        ui_lead(&foil_icon_trash);
        ui_row(l, WHAT[i].name, words, ACT(A_CLEAN, i));
    }
}

void ui_place_screen(void)
{
    char inside[40], card[40], size[24];
    uint64_t all = 0, left = 0;
    ui_storage_now(&all, &left);
    ui_size_words(left, size, sizeof size);
    snprintf(inside, sizeof inside, ui_word("%s 남음"), size);
    ui_card_words(card, sizeof card);
    lv_obj_t *l = ui_list("어디에 저장할까요?");
    ui_lead(&foil_icon_box);
    ui_row(l, "SD카드", card, ACT(A_PLACE, 2));
    ui_lead(&foil_icon_box);
    ui_row(l, "내장", inside, ACT(A_PLACE, 1));
    say(l, "세이브는 항상 내장에\n저장합니다. 저장 위치는 설정의\n저장 공간에서 바꿀 수 있습니다.", ui.T->quiet);
}

/* ------------------------------------------------------------------ games picked by hand */

static int picked_at(int index)
{
    for (int i = 0; i < pick_count; i++) {
        if (!strcmp(picks[i], foil_games[index].file)) return i;
    }
    return -1;
}

void ui_picks_tick(int index)
{
    if (index < 0 || index >= foil_game_count) return;
    const int at = picked_at(index);
    if (at < 0) snprintf(picks[pick_count++], sizeof picks[0], "%s", foil_games[index].file);
    else memmove(picks[at], picks[--pick_count], sizeof picks[0]);
}

void ui_picks_none(void) { pick_count = 0; }

void ui_picks_screen(void)
{
    char words[64], size[24];
    int order[FOIL_MAX_GAMES];
    lv_obj_t *l = ui_list("게임 고르기");
    lv_obj_t *in = ui_band(l, 60);
    if (pick_count) {
        ui_size_words(weight(PICKED), size, sizeof size);
        snprintf(words, sizeof words, ui_word("%d개 삭제 · %s"), pick_count, size);
        ui_quiet_button(in, 0, 342, &foil_icon_trash, words, ALERT, ACT(A_CLEAN, PICKED));
    } else {
        lv_obj_center(ui_text(in, foil_game_count ? "삭제할 게임을 골라 주세요" : "게임이 없습니다", &foil_text_20, ui.T->quiet));
    }
    for (int i = 0; i < foil_game_count; i++) order[i] = i;
    qsort(order, (size_t) foil_game_count, sizeof order[0], by_size);
    for (int i = 0; i < foil_game_count; i++) {
        const foil_game_t *g = &foil_games[order[i]];
        ui_lead_game(g);
        ui_row_switch(l, g->name, picked_at(order[i]) >= 0, ACT(A_TICK, order[i]));
    }
}

/* ------------------------------------------------------------------ what goes, said before it does */

void ui_clean_ask(int what)
{
    asked = what;
    sure = false;
}

void ui_clean_screen(void)
{
    char size[24];
    if (asked < 0 || asked >= WHATS) return ui_go(S_STORAGE);
    lv_obj_t *l = ui_list(WHAT[asked].name);
    ui_size_words(weight(asked), size, sizeof size);
    lv_obj_t *in = ui_band(l, 74);
    lv_obj_center(ui_text(in, size, ui_font(50), ui.T->ink));
    say(l, sure ? "되돌릴 수 없습니다.\n정말 모두 삭제하시겠습니까?" : WHAT[asked].lost, sure ? ALERT : ui.T->ink);
    in = ui_band(l, 60);
    if (asked == PICKED || asked == GAMES) {
        ui_quiet_button(in, 0, 167, NULL, "게임만 삭제", ALERT, ACT(A_SWEEP, 0));
        ui_quiet_button(in, 175, 167, NULL, "모두 삭제", ALERT, ACT(A_SWEEP, 1));
        in = ui_band(l, 60);
        ui_quiet_button(in, 0, 342, NULL, "취소", ui.T->ink, ACT(A_BACK, 0));
        return;
    }
    /* The second time the two change places, so that pressing twice in a row takes nothing. */
    ui_quiet_button(in, sure ? 175 : 0, 167, NULL, "삭제", ALERT, ACT(A_SWEEP, 1));
    ui_quiet_button(in, sure ? 0 : 175, 167, NULL, "취소", ui.T->ink, ACT(A_BACK, 0));
}

/* Inside and on the card together: a game may have been on either. */
static uint64_t room_left(void)
{
    uint64_t all = 0, inside = 0, card = 0;
    port_storage_usage(&all, &inside);
    port_card_usage(&all, &card);
    return inside + card;
}

bool ui_clean_do(bool saves)
{
    uint64_t before, after;
    if (asked < 0 || asked >= WHATS) return true;
    if (asked == EVERYTHING && !sure) {
        sure = true;
        return false;
    }
    before = room_left();
    const bool games = asked == PICKED || asked == GAMES || asked == EVERYTHING;
    /* A paused game holds its files; it is closed as if left, and only then do they go. */
    if ((games || asked == FOIL_CLEAN_SAVES) && foil_play_state() == FOIL_PLAY_PAUSED) {
        foil_play_stop();
        foil_net_rest(false);
    }
    /* While the games are still here, so that their own posters stay for when they come back. */
    if (asked == EVERYTHING) sweep_kind(FOIL_CLEAN_ART, true);
    for (int i = foil_game_count - 1; games && i >= 0; i--) {
        if (asked != PICKED || picked_at(i) >= 0) ui_game_drop(i, saves);
    }
    if (games) pick_count = 0;
    if (asked < FOIL_CLEAN_KINDS) sweep_kind((foil_clean_t) asked, true);
    /* Recordings are not games: they stay unless they are asked for by name. */
    for (int k = 0; asked == EVERYTHING && k < FOIL_CLEAN_KINDS; k++) {
        if (k != FOIL_CLEAN_VOICE && k != FOIL_CLEAN_ART) sweep_kind((foil_clean_t) k, true);
    }
    after = room_left();
    freed = after > before ? after - before : 0;
    asked = -1;
    sure = false;
    return true;
}
