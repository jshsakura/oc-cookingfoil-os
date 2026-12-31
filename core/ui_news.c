/*
 * What is new, in a small window over the page: the versions with the newest on top, and the key that fetches it when
 * there is one to fetch. A press beside it, its cross and the home key all put it away.
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "changes.h"
#include "chime.h"
#include "engine.h"
#include "hangul.h"
#include "hub.h"
#include "ui_kit.h"

static lv_obj_t *veil;

static void gone(lv_event_t *e)
{
    if (lv_event_get_target(e) == veil) veil = NULL;
}
static void shut(lv_event_t *e)
{
    if (lv_event_get_user_data(e)) foil_chime(CHIME_BACK);
    ui_news_shut();
}

bool ui_news_shut(void)
{
    if (!veil) return false;
    lv_obj_t *was = veil;
    veil = NULL;
    lv_obj_delete_async(was);
    lv_obj_add_flag(was, LV_OBJ_FLAG_HIDDEN);
    return true;
}

bool ui_news_is_open(void) { return veil != NULL; }

bool ui_news_any(void)
{
    foil_change_t list[FOIL_CHANGES];
    int count;
    foil_big_free(foil_changes_read(list, &count));
    return count > 0;
}

bool ui_news_has(const char *version)
{
    foil_change_t list[FOIL_CHANGES];
    int count;
    char *all = foil_changes_read(list, &count);
    bool has = false;
    for (int i = 0; i < count; i++) has |= !strcmp(list[i].version, version);
    foil_big_free(all);
    return has;
}

void ui_news_open(void)
{
    foil_change_t list[FOIL_CHANGES];
    int count;
    char *all = foil_changes_read(list, &count);
    ui_news_shut();
    if (!all) return;
    foil_update_t u;
    foil_update_state(&u);
    const bool newer = u.available && u.progress < 0, wide = ui_wide();
    const int w = wide ? 440 : 336, h = wide ? 400 : 330, key = newer ? 62 : 0, pad = 24;

    veil = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(veil);
    lv_obj_set_size(veil, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(veil, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(veil, LV_OPA_60, 0);
    lv_obj_add_flag(veil, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(veil, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(veil, shut, LV_EVENT_CLICKED, veil); /* with anything at all it is heard */
    lv_obj_add_event_cb(veil, gone, LV_EVENT_DELETE, NULL);

    lv_obj_t *card = ui_box(veil, 0, 0, w, h, ui.T->card, wide ? R_CARD : 56);
    lv_obj_center(card);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE); /* a press on it is not one beside it */
    lv_obj_t *head = ui_text(card, "What's new", &foil_bold_25, ui.T->ink);
    lv_obj_align(head, LV_ALIGN_TOP_LEFT, P(pad + 4), P(20));
    lv_obj_t *cross = ui_box(card, 0, 0, 40, 40, ui.T->paper, R_PILL);
    ui_press(cross, ui.T->line, NULL);
    lv_obj_add_event_cb(cross, shut, LV_EVENT_CLICKED, cross);
    lv_obj_set_ext_click_area(cross, P(10));
    lv_obj_align(cross, LV_ALIGN_TOP_RIGHT, P(-pad + 4), P(15));
    lv_obj_t *x = ui_icon(cross, &foil_icon_plus, ui.T->ink);
    lv_image_set_rotation(x, 450);
    lv_obj_center(x);

    lv_obj_t *l = lv_obj_create(card);
    lv_obj_remove_style_all(l);
    lv_obj_set_pos(l, P(pad), P(66));
    lv_obj_set_size(l, P(w - 2 * pad), P(h - 66 - (newer ? key + 8 : 18)));
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(l, P(6), 0);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_GESTURE_BUBBLE);
    for (int i = 0; i < count; i++) {
        const bool here = !strcmp(list[i].version, FOIL_VERSION), first = !i && newer;
        lv_obj_t *row = ui_group(l, 10);
        if (i) lv_obj_set_style_margin_top(row, P(10), 0);
        lv_obj_t *t;
        UI_AS_IS(t = ui_text(row, list[i].version, &foil_bold_25, ui.T->ink));
        if (here || first) {
            lv_obj_t *tag = ui_box(row, 0, 0, 10, 28, first ? BUTTER : ui.T->paper, R_PILL);
            lv_obj_set_width(tag, LV_SIZE_CONTENT);
            lv_obj_set_style_pad_hor(tag, P(12), 0);
            lv_obj_align(ui_text(tag, first ? "New version" : "Installed now", &foil_text_20, first ? INK : ui.T->quiet), LV_ALIGN_LEFT_MID, 0, 0);
        }
        /* A thing to a line, each behind its own dot. */
        for (const char *p = list[i].text; *p;) {
            const size_t n = strcspn(p, "\n");
            char line[240];
            snprintf(line, sizeof line, "%.*s", (int) LV_MIN(n, sizeof line - 1), p);
            foil_whole_letters(line);
            p += n + (p[n] == '\n');
            if (!line[0]) continue;
            lv_obj_t *thing = lv_obj_create(l);
            lv_obj_remove_style_all(thing);
            lv_obj_remove_flag(thing, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(thing, lv_pct(100), LV_SIZE_CONTENT);
            ui_box(thing, 2, 11, 6, 6, BUTTER, R_PILL);
            UI_AS_IS(t = ui_text(thing, line, &foil_text_20, ui.T->ink));
            lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_width(t, P(w - 2 * pad - 18));
            lv_obj_set_x(t, P(18));
        }
    }
    foil_big_free(all);
    if (newer) {
        lv_obj_t *go = ui_button_in(card, wide ? pad : 68, h - key, wide ? w - 2 * pad : w - 136, 46, "Update", ACT(A_OTA_GO, 0));
        lv_obj_add_event_cb(go, shut, LV_EVENT_CLICKED, NULL);
    }
}

lv_obj_t *ui_news_key(lv_obj_t *on)
{
    if (!ui_news_any()) return NULL;
    lv_obj_t *b = ui_box(on, 0, 0, 44, 44, ui.T->paper, R_PILL);
    ui_press(b, ui.T->line, ACT(A_NEWS, 0));
    lv_obj_set_ext_click_area(b, P(8));
    lv_obj_center(ui_icon(b, &foil_icon_info, ui.T->ink));
    return b;
}
