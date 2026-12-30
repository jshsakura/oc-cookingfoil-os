/* Moni and Saba: one app, and in it the games to choose from. Each game is a part (part.h) in a folder of its own.
 *
 * At first the two cats dance on the stage, and above them hang the cards of the games. The house in the corner of a
 * game's first scene leads back here. */
#ifdef PILOT                                                  /* plays by itself: make/play_test.py */
#include "foil.h"
static int pilot_touch(void);
#define foil_touch pilot_touch
#endif
#include "monisaba.h"

#define PART_CALLS(p) void p##_start(void), p##_again(void), p##_resized(void), p##_leave(void), p##_update(void), p##_draw(void);
PART_CALLS(path)
PART_CALLS(mix)
PART_CALLS(shop)
#define PART_IS(p) p##_start, p##_again, p##_resized, p##_leave, p##_update, p##_draw
enum { GAMES = 3 };
static const struct {
    const char *before, *name, *upper, *lower;
    int color;
    void (*start)(void), (*again)(void), (*resized)(void), (*leave)(void), (*update)(void), (*draw)(void);
} GAME[GAMES] = {
    {"p:", "모니의 글자 길", "모니의", "글자 길", RGB(142, 211, 111), PART_IS(path)},
    {"m:", "글자 합체 연구소", "글자 합체", "연구소", RGB(182, 140, 255), PART_IS(mix)},
    {"s:", "사바의 간식 가게", "사바의", "간식 가게", RGB(255, 201, 60), PART_IS(shop)},
};

/* ---- what the parts ask for */
static int now = -1, opening, closing;                        /* the game on the glass; its pictures are being unpacked; it wants to end */
static int gathers;                                           /* pictures asked for now are only written down: they come one after another */
static struct sheet { char name[20]; int is; } sheet[GAMES][40]; /* `is`: its handle; 0 when it is let go for a while; -1: there was no room */
static struct { int away, since, been; } clock_[GAMES];       /* how long a game was not played, and since when it is not */
static struct { int magic; struct { int size; unsigned char data[64]; } of[GAMES]; } kept;
#define MAGIC 0x4d534131

static const char *full(const char *name)
{
    static char s[20];
    strncpy(s, GAME[now].before, sizeof s - 1), strncat(s, name, sizeof s - 1 - strlen(s));
    return s;
}
static void close_stage(void);
static int stage;
static int open_or_make_room(const char *name)                /* the stage behind the game makes way when there is no room */
{
    const int got = foil_picture_open(name);
    if (got || !stage) return got;
    close_stage();
    return foil_picture_open(name);
}
int part_picture_open(const char *name)
{
    struct sheet *const s = sheet[now];
    for (int i = 0; i < LEN(sheet[0]); i++) if (!s[i].name[0]) {
        strcpy(s[i].name, full(name)), s[i].is = 0;
        if (!gathers && !(s[i].is = open_or_make_room(s[i].name))) { s[i].name[0] = 0; return 0; }
        return i + 1;
    }
    return 0;
}
static int is(int picture)
{
    if (picture < 1 || picture > LEN(sheet[0]) || !sheet[now][picture - 1].name[0]) return 0;
    struct sheet *const s = &sheet[now][picture - 1];
    if (!s->is && !(s->is = open_or_make_room(s->name))) s->is = -1;
    return s->is > 0 ? s->is : 0;
}
void part_picture_close(int picture)
{
    if (picture < 1 || picture > LEN(sheet[0])) return;
    struct sheet *const s = &sheet[now][picture - 1];
    if (s->is > 0) foil_picture_close(s->is);
    s->is = 0, s->name[0] = 0;
}
int part_picture_size(int picture) { return foil_picture_size(is(picture)); }
void part_picture(int picture, int frame, int x, int y, int scale, int flip, int tint) { foil_picture(is(picture), frame, x, y, scale, flip, tint); }
/* The system has room for six kinds of letters, so the games share them. */
int part_letters_open(const char *name)
{
    static struct { char name[8]; int is; } font[6];
    for (int i = 0; i < LEN(font); i++) {
        if (!font[i].name[0]) strncpy(font[i].name, name, sizeof font[i].name - 1), font[i].is = foil_letters_open(name);
        if (!strcmp(font[i].name, name)) return font[i].is;
    }
    return 0;
}
int part_sound(int which, const char *name, int volume, int again) { return foil_sound(which, full(name), volume, again); }
int part_ms(void) { return (clock_[now].since ? clock_[now].since : foil_ms()) - clock_[now].away + 1000; }
int part_keep(const void *data, uint32_t size)
{
    if (size > sizeof kept.of[0].data) return 0;
    kept.of[now].size = (int) size, memcpy(kept.of[now].data, data, size);
    return foil_keep(&kept, sizeof kept);
}
int part_kept(void *to, uint32_t max)
{
    const uint32_t n = (uint32_t) kept.of[now].size < max ? (uint32_t) kept.of[now].size : max;
    memcpy(to, kept.of[now].data, n);
    return (int) n;
}
void part_close(void) { closing = 1; }
int part_tired(void) { return foil_ms() - clock_[now].been > 60000; }

/* ---- the stage, where a game is chosen */
static int moni_dance, saba_dance, card[GAMES], text_mid, text_word, dance, dance_step, played;
static int CARD_W, CARD_H;
static int card_x(int i) { return lies ? 84 + i * 292 : 48; }
static int card_y(int i) { return lies ? 28 : 88 + i * 228; }          /* below the key of the system in the corner */
static void arrange(void)
{
    foil_slot_info(&glass, sizeof glass);
    W = glass.width, H = glass.height, lies = W > H;
    CARD_W = lies ? 272 : 504, CARD_H = lies ? 318 : 208;
}
static void shut(int *picture) { if (*picture) foil_picture_close(*picture), *picture = 0; }
static void new_dances(void)
{
    char m[] = "md0", s[] = "sd0";
    m[2] = (char) ('0' + dance % 4), s[2] = (char) ('0' + (dance + 1 + dance / 4) % 4), dance++;
    shut(&moni_dance), shut(&saba_dance);
    moni_dance = foil_picture_open(m), saba_dance = foil_picture_open(s);
}
/* The stage stays open behind a game, so that the way back is short: what is there already is not opened again. */
static int stage_lies = -1;
static void close_stage(void)
{
    shut(&stage), shut(&moni_dance), shut(&saba_dance);
    for (int i = 0; i < GAMES; i++) shut(&card[i]);
}
static void open_stage(void)
{
    if (stage_lies != lies) close_stage(), stage_lies = lies;
    if (!stage) stage = foil_picture_open(lies ? "stagew" : "staget");
    if (!moni_dance || !saba_dance) new_dances();
    for (int i = 0; i < GAMES; i++) if (!card[i]) card[i] = foil_picture_open(named('g', i, lies ? "" : "s"));
    touch_all();
}
static int dancer_x(int cat, int *w, int *h)
{
    const int size = foil_picture_size(cat ? saba_dance : moni_dance);
    *w = size & 0xffff, *h = size >> 16;
    return W / 2 + (cat ? 1 : -1) * (lies ? 170 : 130) - *w / 2;
}
#define FLOOR (lies ? 592 : 1010)
static void paint_stage(void)
{
    foil_picture(stage, 0, 0, 0, 1, 0, -1);
    for (int cat = 0; cat < 2; cat++) {
        int w, h, i = (dance_step + cat * 7) % 28;
        const int x = dancer_x(cat, &w, &h);
        show(cat ? saba_dance : moni_dance, i < 15 ? i : 28 - i, x, FLOOR - h, 0);
    }
    for (int i = 0; i < GAMES; i++) {
        const int x = card_x(i), y = card_y(i);
        plate(x, y, CARD_W, CARD_H, 32, WHITE);
        show(card[i], 0, x + 8, y + 8, 0);
        if (lies) words(text_mid, GAME[i].name, x + CARD_W / 2, y + 290 - foil_letters_height(text_mid) / 2, INK);
        else words(text_word, GAME[i].upper, x + 350, y + 66 - foil_letters_height(text_word) / 2, INK), words(text_word, GAME[i].lower, x + 350, y + 136 - foil_letters_height(text_word) / 2, INK);
    }
}

/* ---- from one to the other */
static int curtain, dots, danced;                                   /* the curtain is on the glass, so that a picture may take its time */
static void paint_curtain(void)
{
    foil_box(0, 0, W, H, 0, GAME[now].color, 255);
    show(card[now], 0, W / 2 - (lies ? 128 : 96), H / 2 - (lies ? 170 : 140), 0);
    for (int i = 0; i < 5; i++) dot((float) (W / 2 + (i - 2) * 44), (float) (H / 2 + 140), 15, INK), dot((float) (W / 2 + (i - 2) * 44), (float) (H / 2 + 140), 11, i < dots ? WHITE : GAME[now].color);
    curtain = 1;
}
static void begin_game(int which)
{
    foil_sound_stop(SOUND_VOICE), speech.count = speech.at = 0;
    now = which, opening = 1, closing = curtain = dots = danced = 0, gathers = 1;
    if (!clock_[now].since) clock_[now].since = foil_ms() + 1; /* it stands still until all is there */
    if (played >> now & 1) GAME[now].resized(), GAME[now].again(); else GAME[now].start();
    gathers = 0, played |= 1 << now;
    touch_all();
}
static void open_next(void)
{
    if (!curtain) return;
    int left = 0, all = 0, one = -1;
    for (int i = 0; i < LEN(sheet[0]); i++) if (sheet[now][i].name[0]) { all++; if (!sheet[now][i].is) left++, one = one < 0 ? i : one; }
    /* Three at a time: a single one is often ready long before the next picture of the glass is due. */
    for (int i = one, n = 0; i >= 0 && i < LEN(sheet[0]) && n < 3; i++) if (sheet[now][i].name[0] && !sheet[now][i].is) is(i + 1), left--, n++;
    const int full_ = all ? 5 * (all - left) / all : 5;
    if (full_ != dots) dots = full_, touch(W / 2 - 110, H / 2 + 120, 220, 40);
    if (left) return;
    if (!danced++ && stage) { new_dances(); return; }                /* others than last time, for the way back */
    opening = 0, part_count = 0;
    clock_[now].away += foil_ms() - clock_[now].since, clock_[now].since = 0, clock_[now].been = foil_ms();
}
static void end_game(void)
{
    GAME[now].leave();
    foil_sound_stop(SOUND_VOICE);
    for (int i = 0; i < LEN(sheet[0]); i++) if (sheet[now][i].is) { if (sheet[now][i].is > 0) foil_picture_close(sheet[now][i].is); sheet[now][i].is = 0; }
    clock_[now].since = foil_ms(), now = -1, closing = 0;
    ms = foil_ms(), down = 1, reminded = 0;                   /* the finger is still there */
    open_stage(), PLAY(POP, 70), say("choose", 0);
}

/* ---- what the system calls */
FOIL_OUT(start)
{
    foil_kept(&kept, sizeof kept);
    if (kept.magic != MAGIC) memset(&kept, 0, sizeof kept), kept.magic = MAGIC;
    text_mid = part_letters_open("mid"), text_word = part_letters_open("word");
    ms = foil_ms(), dance = foil_random() % 16;
    arrange(), open_stage();
    say("hello", "choose");
}
FOIL_OUT(resized)
{
    arrange();
    if (now < 0 || opening) open_stage();
    if (now < 0) return;
    gathers = opening;
    GAME[now].resized();
    gathers = 0, touch_all();
}
FOIL_OUT(leave) { if (now >= 0) GAME[now].leave(); else foil_keep(&kept, sizeof kept); }
FOIL_OUT(update)
{
    if (now >= 0 && !opening) {
        GAME[now].update();
        if (closing) end_game();
        return;
    }
    if (opening) { open_next(); return; }
    begin_update();
    if (tapped) for (int i = 0; i < GAMES; i++) if (in(card_x(i) - 6, card_y(i) - 6, CARD_W + 12, CARD_H + 18)) { foil_tone(1047, 120, 40, TONE_SOFT), tune.count = 0, begin_game(i); return; }
    if (ms / 100 != dance_step) {
        dance_step = ms / 100;
        for (int cat = 0; cat < 2; cat++) {
            int w, h;
            const int x = dancer_x(cat, &w, &h);
            touch(x, FLOOR - h, w, h);
        }
    }
    remind("choose");
}
FOIL_OUT(draw) { if (now >= 0 && !opening) GAME[now].draw(); else paint_parts(opening ? paint_curtain : paint_stage); }
#ifdef PILOT
#include "make/pilot.h"
#endif
