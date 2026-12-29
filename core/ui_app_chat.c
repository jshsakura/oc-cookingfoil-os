/*
 * Talk: questions to the assistant the hub has, as a short thread of speech bubbles. Yours
 * are butter with a tail to the right; the hub answers from the left, on cards, its words
 * running in as they come. The
 * conversations are kept on the device (chats.h): first comes the list of them, where nothing
 * can be asked, and a press opens one with its last turns.
 * On the tablet the list is a panel of its own tone beside the conversation, or a page before it when the glass stands, and
 * both writing and speaking happen in the line under it: what was said stays in sight.
 * A question that was spoken has its answer read out loud, and so has any answer that is pressed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chats.h"
#include "chime.h"
#include "hub.h"
#include "hub_chat.h"
#include "hub_speak.h"
#include "hub_voice.h"
#include "ui_kit.h"

enum { TURNS = 20, K_TYPE = 1000, K_CLEAR, K_SPEAK, K_SEND, K_DROP, K_NEW, K_HUSH, K_READY, K_HEAR = K_READY + 10, K_FOLD = K_HEAR + TURNS, K_ERASE = 1200 /* and which */ }; /* below 1000, a conversation */

/* Questions to start from. A press only writes one into the keyboard: nothing goes out by a stray touch. */
static const char *const READY[] = {"What should I play today?", "What did I play last?", "Any new games?", "Find games in Korean"};
enum { READY_COUNT = sizeof READY / sizeof *READY };

static FOIL_FAR struct {
    struct {
        bool mine, failed;
        char text[2048];
    } *turn; /* TURNS of them, made when first needed */
    int count;
    /* The conversation in `turn`, 0 before its first question; whether the list of them is on the
     * glass instead; and the one the hub is answering, which may be neither. */
    int id;
    bool listed, known;
    int asked;
    foil_chat_state_t shown;
    /* The bubble whose words are still running in: how much of `live` it shows, in bytes. */
    lv_obj_t *list, *words;
    char live[2048];
    int said;
    bool running;
    uint32_t stepped;
    bool aloud;  /* the question was spoken, and so will be its answer */
    foil_speak_state_t reads;
    int32_t keep; /* where the thread is scrolled to, when only what is read has changed; or -1 */
    /* While a question is spoken instead of typed. */
    foil_voice_state_t heard;
    lv_obj_t *bars[5], *rim;
    bool typing; /* the keys are up under the conversation (tablet) */
    int dropping; /* the conversation whose bin was pressed once */
} talk = {.keep = -1};

static void add(bool mine, bool failed, const char *text)
{
    if (!talk.turn) talk.turn = calloc(TURNS, sizeof *talk.turn);
    if (!talk.turn) return;
    if (talk.count == TURNS) memmove(talk.turn, talk.turn + 1, sizeof *talk.turn * (size_t) --talk.count);
    talk.turn[talk.count].mine = mine;
    talk.turn[talk.count].failed = failed;
    snprintf(talk.turn[talk.count++].text, sizeof talk.turn[0].text, "%s", text);
}

static void load_turn(bool mine, const char *text) { add(mine, false, text); }

static void open_one(int id)
{
    talk.id = id;
    talk.count = 0;
    talk.listed = false;
    if (id && !foil_chats_read(id, load_turn)) foil_chats_forget(), talk.listed = true;
}

/* Whether the answer that is coming belongs to what is on the glass. */
static bool answers_here(void) { return !talk.listed && talk.asked == talk.id; }

static void ask(const char *text)
{
    foil_said_t before[TURNS];
    int said = 0;
    if (!text[0] || foil_chat_state() == FOIL_CHAT_ASKING) return;
    for (int i = 0; i < talk.count; i++) {
        if (!talk.turn[i].failed) before[said++] = (foil_said_t) {talk.turn[i].mine, talk.turn[i].text};
    }
    if (!foil_chat_ask(text, foil_settings.lang == 0, before, said)) return;
    const int kept = foil_chats_ask(talk.id, text);
    if (kept) talk.id = kept;
    else ui_fail("Could not save. Please check the storage");
    talk.asked = talk.id;
    talk.aloud = false;
    add(true, false, text);
    foil_chime(CHIME_SEND);
    talk.live[0] = 0;
    talk.said = 0;
    talk.running = false;
}

static void asked(const char *text)
{
    ask(text);
    if (!ui_wide()) return ui_back();
    talk.typing = false;
    ui_again();
}

static void write(const char *start)
{
    ui_keys_begin_long("Ask", start, asked);
    if (!ui_wide()) return ui_go(S_KEYS);
    talk.typing = true;
    ui_again();
}

/* Reads one answer out, or stops when it is being read. */
static void hear_out(int turn)
{
    if (foil_speak_state() == FOIL_SPEAK_WAITING || foil_speak_state() == FOIL_SPEAK_TALKING) foil_speak_stop();
    else if (!foil_settings.volume) ui_fail("The sound is all the way down");
    else foil_speak(talk.turn[turn].text, foil_settings.lang == 0);
}

static void chat_key(int key)
{
    if (key == K_TYPE) {
        if (foil_chat_state() == FOIL_CHAT_ASKING || talk.running) return;
        return write("");
    }
    if (key == K_CLEAR) {
        if (!ui_app_sure()) return;
        foil_chats_drop(talk.id);
        if (talk.asked == talk.id) talk.asked = -1;
        talk.listed = true;
    }
    if (key >= K_ERASE && key - K_ERASE < foil_chats_count()) {
        const int id = foil_chats_id(key - K_ERASE);
        const bool again = talk.dropping == id;
        talk.dropping = id;
        if (!again && ui_app_armed()) return ui_again();
        if (!ui_app_sure()) return;
        talk.dropping = 0;
        foil_chats_drop(id);
        if (talk.asked == id) talk.asked = -1;
        if (talk.id == id) open_one(0), talk.listed = ui_tall();
        return ui_again();
    }
    if (key == K_NEW || key < K_TYPE || key == K_SPEAK || key == K_FOLD) talk.typing = false;
    if (key == K_NEW) open_one(0);
    if (key >= 0 && key < K_TYPE && key < foil_chats_count()) open_one(foil_chats_id(key));
    if (key == K_HUSH) foil_speak_stop();
    if (key >= K_HEAR && key < K_HEAR + talk.count) return hear_out(key - K_HEAR);
    if (key == K_SPEAK) foil_speak_stop();
    if (key == K_SPEAK && foil_chat_state() != FOIL_CHAT_ASKING && !talk.running) foil_voice_begin(foil_settings.lang == 0);
    if (key == K_SEND) return foil_voice_end();
    if (key == K_DROP) return foil_voice_cancel();
    if (key >= K_READY && key < K_READY + READY_COUNT) return write(ui_word(READY[key - K_READY]));
    ui_again();
}

/* The hub's bubble while it thinks: three dots that swell one after the other. */
static void dot_swell(void *dot, int32_t v) { lv_obj_set_style_bg_opa(dot, (lv_opa_t) v, 0); }

static void thinking(lv_obj_t *b)
{
    lv_obj_t *dots = ui_group(b, 7);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *dot = ui_box(dots, 0, 0, 10, 10, ui.T->ink, R_PILL);
        lv_obj_set_style_bg_opa(dot, 70, 0);
        if (ui_frozen()) continue;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, dot);
        lv_anim_set_exec_cb(&a, dot_swell);
        lv_anim_set_values(&a, 70, 255);
        lv_anim_set_duration(&a, 360);
        lv_anim_set_playback_duration(&a, 360);
        lv_anim_set_delay(&a, (uint32_t) i * 180);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_repeat_delay(&a, 180);
        lv_anim_start(&a);
    }
}

static lv_obj_t *plain(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    return o;
}

#define BADGE 42 /* the hub's mark */
#define TAIL 12 /* how far a tail reaches out of its bubble */

/* Where the conversation is on a tablet, in its pixels: beside the list, or all of a glass that stands. */
enum { IN = 34, EDGE_X = 20, EDGE_Y = 14, ROUND = 18, SIDE = 286, BAR = 54, PAGE_TOP = 78, PAGE_FOOT = 26, KEY_GAP = 6 };
static bool has_side(void) { return !ui_tall() && foil_chats_count() > 0; }
static int thread_x(void) { return !has_side() ? IN : EDGE_X + SIDE + 16; }
static int thread_w(void) { return ui.page_w - IN - thread_x(); }
static int bubble_most(void)
{
    const int room = thread_w() - P(BADGE + 4 + TAIL) - 2 * P(16) - 24;
    return room < 470 ? room : 470;
}

/* `text` NULL is the hub thinking. The label with the words, or NULL. */
static lv_obj_t *bubble(lv_obj_t *list, bool mine, bool failed, const char *text)
{
    const uint32_t ground = mine ? BUTTER : ui.T->card;
    lv_obj_t *row = plain(list);
    lv_obj_set_width(row, lv_pct(100));
    if (!mine) {
        lv_obj_t *badge = ui_box(row, 0, 0, BADGE, BADGE, ui.T->card, R_PILL);
        lv_obj_t *mark = lv_image_create(badge);
        lv_image_set_src(mark, &foil_mark);
        lv_image_set_scale(mark, 200);
        lv_obj_center(mark);
    }
    lv_obj_t *tail = ui_icon(row, mine ? &foil_tail_right : &foil_tail_left, ground);
    lv_obj_align(tail, mine ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, mine ? 0 : P(BADGE + 4), P(9));
    lv_obj_t *b = plain(row);
    lv_obj_set_style_bg_color(b, C(ground), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, P(20), 0);
    lv_obj_set_style_pad_hor(b, P(16), 0);
    lv_obj_set_style_pad_ver(b, P(10), 0);
    lv_obj_align(b, mine ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, mine ? -P(TAIL) : P(BADGE + 4 + TAIL), 0);
    if (!text) {
        lv_obj_set_style_pad_ver(b, P(17), 0);
        thinking(b);
        return NULL;
    }
    lv_obj_t *words;
    UI_AS_IS(words = ui_text(b, failed ? ui_word(text) : text, &foil_text_20, mine ? INK : failed ? ALERT : ui.T->ink));
    lv_obj_set_style_max_width(words, ui_wide() ? bubble_most() : P(mine ? 236 : 226), 0);
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_WRAP);
    return words;
}

/* The first `bytes` of what is running in, cut between letters. */
static const char *said(void)
{
    static FOIL_FAR char out[sizeof talk.live];
    snprintf(out, sizeof out, "%.*s", talk.said, talk.live);
    return out;
}

/* Speaking: the lens listens, its foot sends, the rim is the time there is. */
static void voice_screen(void)
{
    static const char *const SAYS[] = {[FOIL_VOICE_STARTING] = "Getting ready", [FOIL_VOICE_LISTENING] = "Listening",
                                       [FOIL_VOICE_WRITING] = "Writing it down"};
    const bool hears = talk.heard == FOIL_VOICE_LISTENING;
    lv_obj_t *lens = ui_lens("Send", hears ? ACT(A_TOOL, K_SEND) : NULL);
    if (hears) {
        lv_obj_align(ui_icon(lens, &foil_icon_talk, ui.T->ink), LV_ALIGN_TOP_MID, 0, P(28));
        for (int i = 0; i < 5; i++) {
            talk.bars[i] = ui_box(lens, 0, 0, 12, 12, BUTTER, R_PILL);
            lv_obj_align(talk.bars[i], LV_ALIGN_CENTER, P((i - 2) * 22), P(4));
        }
    } else {
        lv_obj_t *dots = lv_obj_create(lens);
        lv_obj_remove_style_all(dots);
        lv_obj_remove_flag(dots, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(dots, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        thinking(dots);
        lv_obj_center(dots);
    }
    ui_line(370, 300, SAYS[talk.heard], &foil_bold_25, ui.T->ink);
    ui_rim_tab(false, &foil_icon_stop, ACT(A_TOOL, K_DROP));
    if (hears) talk.rim = ui_rim(foil_voice_used());
}

/* The bars follow the voice, the middle one furthest. */
static void voice_moves(void)
{
    static const int REACH[5] = {46, 78, 100, 78, 46};
    const int level = foil_voice_level();
    for (int i = 0; i < 5; i++) {
        const int32_t tall = ui_wide() ? 8 + level * REACH[i] * 30 / 10000 : P(12 + level * REACH[i] * 62 / 10000);
        if (talk.bars[i] && lv_obj_get_style_height(talk.bars[i], 0) != tall) lv_obj_set_height(talk.bars[i], tall);
    }
    ui_rim_set(talk.rim, foil_voice_used());
}

/* True while the voice has the screen. */
static bool voice_tick(bool showing)
{
    const foil_voice_state_t state = foil_voice_state();
    if (state == FOIL_VOICE_IDLE && talk.heard == state) return false;
    if (state != FOIL_VOICE_IDLE && !showing) return foil_voice_cancel(), true;
    if (state == FOIL_VOICE_DONE) ask(foil_voice_words()), talk.aloud = foil_chat_state() == FOIL_CHAT_ASKING;
    if (state == FOIL_VOICE_FAILED) add(false, true, foil_voice_words());
    if (state == FOIL_VOICE_DONE || state == FOIL_VOICE_FAILED) return foil_voice_taken(), ui_again(), true;
    lv_display_trigger_activity(NULL);
    if (state != talk.heard) return showing ? ui_again() : (void) (talk.heard = state), true;
    voice_moves();
    return true;
}

enum { CHAT_FOOT = 400 };

/* One bar, as under any conversation: a press writes, the disc at its end speaks. */
static void ask_bar(bool busy)
{
    ui_foot(CHAT_FOOT);
    /* As low as a bar this wide goes before the glass cuts its corners. */
    lv_obj_t *bar = ui_box(ui.root, 133, CHAT_FOOT + 8, 200, 38, ui.T->paper, R_PILL);
    lv_obj_align(ui_icon(bar, &foil_icon_keys, ui.T->quiet), LV_ALIGN_LEFT_MID, P(12), 0);
    lv_obj_align(ui_text(bar, "Message", &foil_text_20, ui.T->quiet), LV_ALIGN_LEFT_MID, P(48), 0);
    lv_obj_t *mic = ui_box(bar, 164, 2, 34, 34, busy ? ui.T->card : BUTTER, R_PILL);
    lv_obj_center(ui_icon(mic, &foil_icon_mic, busy ? ui.T->quiet : INK));
    if (busy) return;
    ui_press(bar, ui.T->card, ACT(A_TOOL, K_TYPE));
    ui_press(mic, BUTTER_DOWN, ACT(A_TOOL, K_SPEAK));
    lv_obj_set_ext_click_area(bar, P(14));
    lv_obj_set_ext_click_area(mic, P(16));
}

static void list_screen(void)
{
    lv_obj_t *l = ui_list("Talk");
    for (int i = 0; i < foil_chats_count(); i++) {
        if (ui_wide()) ui_lead(&foil_icon_chat);
        UI_AS_IS(ui_row(l, foil_chats_title(i), "", ACT(A_TOOL, i)));
    }
    if (!foil_chats_count()) ui_app_empty(&foil_icon_chat, "Press plus on the right\nto start a talk");
    ui_rim_tab(false, &foil_icon_plus, ACT(A_TOOL, K_NEW));
}

/* ------------------------------------------------------------------ on a tablet */

static lv_obj_t *slab(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = ui_box(parent, 0, 0, 1, 1, color, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static lv_obj_t *slab_key(lv_obj_t *parent, int x, int y, int side, const lv_image_dsc_t *icon, bool lit, void *action)
{
    lv_obj_t *k = slab(parent, x, y, side, side, lit ? BUTTER : ui.T->card, 14);
    lv_obj_center(ui_icon(k, icon, lit ? INK : action ? ui.T->ink : ui.T->quiet));
    if (action) ui_press(k, lit ? BUTTER_DOWN : ui.T->quiet, action);
    return k;
}

static lv_obj_t *column(int x, int y, int w, int h, int gap)
{
    lv_obj_t *l = lv_obj_create(ui.root);
    lv_obj_remove_style_all(l);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_size(l, w, h);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(l, gap, 0);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_OFF);
    return l;
}

/* The conversations one under the other; the open one is lit, and each has its bin. Beside a conversation (`lights`) they
 * lie on the panel's own tone, which only the lit one breaks. */
static void wide_list(int x, int w, int h, bool lights)
{
    enum { TALL = 58 };
    lv_obj_t *l = column(x, PAGE_TOP, w, h, lights ? 2 : 6);
    for (int i = 0; i < foil_chats_count(); i++) {
        const int id = foil_chats_id(i);
        const bool open = lights && id == talk.id, sure = ui_app_armed() && talk.dropping == id;
        const uint32_t ink = open ? INK : ui.T->ink;
        lv_obj_t *row = slab(l, 0, 0, w, TALL, open ? BUTTER : ui.T->card, 14);
        ui_press(row, open ? BUTTER_DOWN : ui.T->quiet, ACT(A_TOOL, i));
        lv_obj_align(ui_icon(row, &foil_icon_chat, ink), LV_ALIGN_LEFT_MID, 10, 0);
        lv_obj_t *t;
        if (sure) t = ui_text(row, "Delete this?", &foil_text_20, open ? INK : ALERT);
        else UI_AS_IS(t = ui_text(row, foil_chats_title(i), &foil_text_20, ink));
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(t, w - 54 - (open || !lights ? 50 : 10), lv_font_get_line_height(&foil_text_20));
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 54, 0);
        if (!open && lights) continue;
        lv_obj_t *bin = slab(row, w - 48, 8, 42, 42, sure ? ALERT : open ? BUTTER : ui.T->card, 12);
        lv_obj_center(ui_icon(bin, &foil_icon_trash, sure ? 0xffffff : open ? INK : ui.T->quiet));
        ui_press(bin, open ? BUTTER_DOWN : ui.T->quiet, ACT(A_TOOL, K_ERASE + i));
    }
}

/* The line under the conversation: to write in, being written in, or listening. Where it begins. */
static int wide_foot(bool ready, bool busy)
{
    const int x = thread_x(), w = thread_w(), bottom = ui.page_h - PAGE_FOOT;
    const int tall = ui_tall() ? 74 : 60, keys = 4 * tall + 3 * KEY_GAP;
    if (talk.heard != FOIL_VOICE_IDLE) {
        static const char *const SAYS[] = {[FOIL_VOICE_STARTING] = "Getting ready", [FOIL_VOICE_LISTENING] = "Listening",
                                           [FOIL_VOICE_WRITING] = "Writing it down"};
        const bool hears = talk.heard == FOIL_VOICE_LISTENING;
        const int y = bottom - BAR;
        lv_obj_t *bar = slab(ui.root, x, y, w - 2 * (BAR + 8), BAR, ui.T->card, 16);
        for (int i = 0; hears && i < 5; i++) {
            talk.bars[i] = slab(bar, 0, 0, 7, 8, BUTTER, 4);
            lv_obj_align(talk.bars[i], LV_ALIGN_LEFT_MID, 20 + i * 13, 0);
        }
        if (!hears) {
            lv_obj_t *dots = plain(bar);
            thinking(dots);
            lv_obj_align(dots, LV_ALIGN_LEFT_MID, 20, 0);
        }
        lv_obj_align(ui_text(bar, SAYS[talk.heard], &foil_text_20, ui.T->ink), LV_ALIGN_LEFT_MID, 98, 0);
        slab_key(ui.root, x + w - 2 * BAR - 8, y, BAR, &foil_icon_stop, false, ACT(A_TOOL, K_DROP));
        slab_key(ui.root, x + w - BAR, y, BAR, &foil_icon_up, hears, hears ? ACT(A_TOOL, K_SEND) : NULL);
        return y;
    }
    if (talk.typing) {
        const int y = bottom - keys - 10 - BAR;
        lv_obj_t *fold = slab_key(ui.root, IN, y, BAR, &foil_icon_up, false, ACT(A_TOOL, K_FOLD));
        lv_image_set_rotation(lv_obj_get_child(fold, 0), 1800);
        lv_obj_t *bar = slab(ui.root, IN + BAR + 8, y, ui.page_w - 2 * IN - 2 * (BAR + 8), BAR, ui.T->card, 16);
        lv_obj_set_style_border_width(bar, 2, 0);
        lv_obj_set_style_border_color(bar, C(BUTTER), 0);
        slab_key(ui.root, ui.page_w - IN - BAR, y, BAR, &foil_icon_up, true, ui_keys_done());
        ui_keys_dock(bar, "Ask anything", y + BAR + 10, tall, KEY_GAP);
        return y;
    }
    const int y = bottom - BAR;
    if (!ready) { /* the line is there all the same, and leads to where the hub is set up */
        lv_obj_t *bar = slab(ui.root, x, y, w, BAR, ui.T->card, 16);
        lv_obj_align(ui_text(bar, "Talk needs the hub", &foil_text_20, ui.T->ink), LV_ALIGN_LEFT_MID, 20, 0);
        lv_obj_align(ui_icon(bar, &foil_icon_next, BUTTER), LV_ALIGN_RIGHT_MID, -10, 0);
        ui_press(bar, ui.T->quiet, ACT(A_GO, S_HUB));
        return y;
    }
    lv_obj_t *bar = slab(ui.root, x, y, w - BAR - 8, BAR, ui.T->card, 16);
    lv_obj_align(ui_text(bar, "Ask anything", &foil_text_20, ui.T->quiet), LV_ALIGN_LEFT_MID, 20, 0);
    if (!busy) ui_press(bar, ui.T->quiet, ACT(A_TOOL, K_TYPE));
    slab_key(ui.root, x + w - BAR, y, BAR, &foil_icon_mic, !busy, busy ? NULL : ACT(A_TOOL, K_SPEAK));
    return y;
}

static void heading(const char *words, int x, int w)
{
    lv_obj_t *t = ui_text(ui.root, words, &foil_bold_25, ui.T->ink);
    const int tall = lv_font_get_line_height(&foil_bold_25);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(t, w, tall);
    lv_obj_set_pos(t, x, (EDGE_Y + PAGE_TOP - tall) / 2);
}

/* The left part of the page, in the other tone from edge to edge: its name, the key for a new talk, and the talks. */
static void side_panel(int foot)
{
    ui_page_card();
    const int tall = foot - EDGE_Y;
    slab(ui.root, EDGE_X, EDGE_Y, SIDE, tall, ui.T->card, ROUND);
    /* Round only where the page is. */
    slab(ui.root, EDGE_X + SIDE - ROUND, EDGE_Y, ROUND, tall, ui.T->card, 0);
    if (talk.typing) slab(ui.root, EDGE_X, foot - ROUND, SIDE, ROUND, ui.T->card, 0);
    heading("Talk", 42, SIDE - 90);
    lv_obj_t *k = slab(ui.root, EDGE_X + SIDE - 54, 24, 44, 44, ui.T->paper, 14);
    lv_obj_center(ui_icon(k, &foil_icon_plus, ui.T->ink));
    ui_press(k, ui.T->quiet, ACT(A_TOOL, K_NEW));
    wide_list(EDGE_X + 8, SIDE - 16, foot - PAGE_TOP - (talk.typing ? 4 : 10), true);
}

/* All but the conversation itself, whose place is returned. */
static lv_obj_t *wide_page(bool ready, bool busy)
{
    const bool tall = ui_tall();
    if (!ready || busy) talk.typing = false;
    int at = -1;
    for (int i = 0; i < foil_chats_count(); i++) {
        if (foil_chats_id(i) == talk.id) at = i;
    }
    const int until = talk.typing ? ui.page_h - PAGE_FOOT - 4 * 60 - 3 * KEY_GAP - 20 - BAR : ui.page_h - EDGE_Y;
    if (has_side()) {
        side_panel(until);
        const int x = thread_x() + 6, w = ui.page_w - x - 90;
        if (at >= 0) UI_AS_IS(heading(foil_chats_title(at), x, w));
        else heading("New talk", x, w);
    } else if (tall && at >= 0) UI_AS_IS(ui_head(foil_chats_title(at)));
    else ui_head(tall ? "New talk" : "Talk");
    if (!has_side() && (talk.id || talk.count)) slab_key(ui.root, ui.page_w - 74, 24, 44, &foil_icon_plus, false, ACT(A_TOOL, K_NEW));
    const int foot = wide_foot(ready, busy) - 10;
    return column(thread_x(), PAGE_TOP, thread_w(), foot - PAGE_TOP, 12);
}

static void wide_list_page(void)
{
    ui_head("Talk");
    slab_key(ui.root, ui.page_w - 74, 24, 44, &foil_icon_plus, false, ACT(A_TOOL, K_NEW));
    wide_list(IN, ui.page_w - 2 * IN, ui.page_h - PAGE_FOOT - PAGE_TOP, false);
    if (!foil_chats_count()) ui_app_empty(&foil_icon_chat, "Press plus on the right\nto start a talk");
}

static void chat_screen(void)
{
    if (ui_wide() && (!talk.known || (talk.listed && !ui_tall()))) {
        /* It opens on the conversation last talked in. */
        open_one(foil_chats_count() ? foil_chats_id(0) : 0);
        talk.known = true;
        talk.listed = false;
    }
    if (!talk.known) talk.known = talk.listed = true;
    memset(talk.bars, 0, sizeof talk.bars);
    talk.rim = NULL;
    talk.heard = foil_voice_state();
    if (talk.heard == FOIL_VOICE_DONE || talk.heard == FOIL_VOICE_FAILED) talk.heard = FOIL_VOICE_WRITING;
    if (talk.heard != FOIL_VOICE_IDLE && !ui_wide()) {
        talk.words = NULL;
        return voice_screen();
    }
    talk.shown = foil_chat_state();
    talk.words = NULL;
    foil_net_use();
    const foil_wifi_state_t wifi = foil_wifi_state();
    /* A question asked while the network comes up waits for it. */
    const bool ready = wifi == FOIL_WIFI_JOINING || (wifi == FOIL_WIFI_UP && foil_hub_state() == FOIL_HUB_READY);
    if (talk.listed) return ui_wide() ? wide_list_page() : list_screen();
    const bool asking = talk.shown == FOIL_CHAT_ASKING && answers_here();
    /* The thread starts at its newest end and has the whole glass above the bar to run through;
     * the room before its first bubble is where the glass gets wide enough for one. */
    const bool busy = asking || talk.running, full = busy || talk.shown == FOIL_CHAT_ASKING;
    lv_obj_t *list = talk.list = ui_wide() ? wide_page(ready, full) : column(ui.x + P(62), ui.y, P(342), P(CHAT_FOOT), P(12));
    lv_obj_set_style_pad_top(list, ui_wide() ? 8 : P(72), 0);
    lv_obj_set_style_pad_bottom(list, P(10), 0);
    /* The hub speaks first, so the room is never empty. */
    if (!talk.count) {
        bubble(list, false, false, ui_word("Ask anything"));
        for (int i = 0; ready && !talk.typing && i < READY_COUNT; i++) {
            lv_obj_t *q = ui_box(list, 0, 0, 342, 46, ui.T->card, R_PILL);
            if (ui_wide()) lv_obj_set_width(q, bubble_most()), lv_obj_set_style_margin_left(q, P(BADGE + 4 + TAIL), 0);
            ui_press(q, BUTTER, ACT(A_TOOL, K_READY + i));
            lv_obj_center(ui_text(q, READY[i], &foil_text_20, ui.T->ink));
        }
    }
    for (int i = 0; i < talk.count; i++) {
        const bool last = talk.running && !asking && i == talk.count - 1;
        lv_obj_t *words = bubble(list, talk.turn[i].mine, talk.turn[i].failed, last ? said() : talk.turn[i].text);
        if (last) talk.words = words;
        if (!talk.turn[i].mine && !talk.turn[i].failed && ready) ui_press(lv_obj_get_parent(words), ui.T->paper, ACT(A_TOOL, K_HEAR + i));
    }
    if (asking) talk.words = bubble(list, false, false, talk.said ? said() : NULL);
    lv_obj_update_layout(list);
    if (talk.count) lv_obj_scroll_to_y(list, talk.keep >= 0 ? talk.keep : LV_COORD_MAX, LV_ANIM_OFF);
    talk.keep = -1;
    if (ready && !ui_wide()) ask_bar(full);
    talk.reads = foil_speak_state();
    if (talk.reads != FOIL_SPEAK_IDLE && ui_wide()) slab_key(ui.root, ui.page_w - 74, 24, 44, &foil_icon_stop, false, ACT(A_TOOL, K_HUSH));
    else if (talk.reads != FOIL_SPEAK_IDLE) ui_rim_tab(false, &foil_icon_stop, ACT(A_TOOL, K_HUSH));
    else if (talk.count && !busy && !ui_wide()) ui_app_trash(K_CLEAR);
}

#define STEP_MS 40

/* Lets a few more letters in. The further behind it is, the more at once, so it never lags the hub by long. */
static void run_in(void)
{
    if (lv_tick_elaps(talk.stepped) < STEP_MS) return;
    talk.stepped = lv_tick_get();
    const int whole = (int) strlen(talk.live), from = talk.said;
    if (talk.said > whole) talk.said = whole;
    for (int letters = 1 + (whole - talk.said) / 60; letters > 0 && talk.said < whole; letters--) {
        do talk.said++;
        while ((talk.live[talk.said] & 0xc0) == 0x80);
    }
    if (talk.said == from) return;
    if (!talk.words) return ui_again(); /* the first words take the place of the dots */
    const int32_t tall = lv_obj_get_height(talk.words);
    lv_label_set_text(talk.words, said());
    lv_obj_update_layout(talk.list);
    if (lv_obj_get_height(talk.words) != tall) lv_obj_scroll_to_y(talk.list, LV_COORD_MAX, LV_ANIM_OFF);
}

/* True when the page is out of date. What is read out stops when nobody is here any more. */
static bool speak_tick(bool showing)
{
    const foil_speak_state_t reads = foil_speak_state();
    if (reads == FOIL_SPEAK_IDLE && talk.reads == reads) return false;
    if (reads == FOIL_SPEAK_IDLE) foil_speak_stop(); /* it came to its end: the memory goes back */
    if (!showing || talk.listed) return foil_speak_stop(), talk.reads = FOIL_SPEAK_IDLE, false;
    if (reads == FOIL_SPEAK_FAILED) {
        ui_fail(foil_speak_why());
        return foil_speak_stop(), talk.reads = FOIL_SPEAK_IDLE, false;
    }
    lv_display_trigger_activity(NULL);
    if (reads == talk.reads) return false;
    if (talk.list && !talk.running) talk.keep = lv_obj_get_scroll_y(talk.list);
    return true;
}

static void chat_tick(bool showing)
{
    /* The network is there by the time the question is asked. */
    if (showing) foil_net_use();
    if (voice_tick(showing)) return;
    if (speak_tick(showing)) return ui_again();
    const foil_chat_state_t state = foil_chat_state();
    if (state == FOIL_CHAT_DONE || state == FOIL_CHAT_FAILED) {
        const bool failed = state == FOIL_CHAT_FAILED;
        const bool here = answers_here();
        if (!failed) foil_chats_answer(talk.asked, foil_chat_reply());
        if (talk.asked == talk.id) add(false, failed, foil_chat_reply());
        foil_chat_taken();
        if (showing) foil_chime(failed ? CHIME_FAIL : CHIME_REPLY);
        if (showing && here && !failed && talk.aloud && talk.count && foil_settings.volume) foil_speak(talk.turn[talk.count - 1].text, foil_settings.lang == 0);
        talk.aloud = false;
        snprintf(talk.live, sizeof talk.live, "%s", failed || !here || !talk.count ? "" : talk.turn[talk.count - 1].text);
        talk.running = showing && here && !failed;
        /* What was shown is a beginning of the answer, but not surely cut at the same letter. */
        const int whole = (int) strlen(talk.live);
        if (talk.said > whole) talk.said = whole;
        while (talk.said > 0 && (talk.live[talk.said] & 0xc0) == 0x80) talk.said--;
        if (showing) ui_again();
        return;
    }
    if (!showing) {
        talk.running = talk.typing = false;
        return;
    }
    if (state != talk.shown) return ui_again();
    if (state == FOIL_CHAT_ASKING) {
        foil_chat_partial(talk.live, sizeof talk.live);
        /* It went to look something up and will start over. */
        if (!talk.live[0] && talk.said) {
            talk.said = 0;
            return ui_again();
        }
        if (answers_here()) run_in();
    } else if (talk.running) {
        run_in();
        if (talk.said >= (int) strlen(talk.live)) {
            talk.running = false;
            ui_again();
        }
    }
}

void ui_chat_begin(void)
{
    if (!talk.known || talk.listed) open_one(talk.known && foil_chat_state() == FOIL_CHAT_ASKING ? talk.asked : 0);
    talk.known = true;
}

bool ui_chat_open(void) { return talk.known && !talk.listed; }

/* From a conversation to the list, and from the listening lens to where it was started. */
bool ui_chat_inside(void) { return ui_wide() ? ui_tall() && !talk.listed : !talk.listed || foil_voice_state() != FOIL_VOICE_IDLE; }

static bool chat_back(void)
{
    if (foil_voice_state() != FOIL_VOICE_IDLE) return foil_voice_cancel(), ui_again(), true;
    if (talk.typing) return talk.typing = false, ui_again(), true;
    if (talk.listed || (ui_wide() && !ui_tall())) return false;
    talk.listed = true;
    talk.running = false;
    ui_again();
    return true;
}

const ui_app_t ui_app_chat = {&foil_icon_chat, "Talk", chat_screen, chat_key, chat_tick, NULL, chat_back, NULL};

void ui_chat_speak(void)
{
    ui_chat_begin();
    chat_key(K_SPEAK);
    ui_app_show(&ui_app_chat);
}
