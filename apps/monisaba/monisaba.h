/* What the apps of Moni and Saba have in common: drawing only what changed, speech, notes, and lines out of a deck.
 *
 * touch(x, y, w, h) asks for a part of the glass; paint_parts() then paints the scene through each such hole. */
#pragma once
#include "foil.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef PILOT                                                  /* two runs of make/play_test.py with one SEED go the same way */
static int pilot_random(void)
{
    static unsigned s = PILOT * 2654435761u | 1;
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return (int) (s >> 1);
}
#define foil_random pilot_random
#endif

#define LEN(a) ((int) (sizeof(a) / sizeof *(a)))
enum { INK = RGB(28, 26, 28), PAPER = RGB(255, 249, 232), WHITE = RGB(255, 255, 255), YELLOW = RGB(255, 201, 60), GRASS = RGB(110, 182, 84),
       ROAD = RGB(233, 216, 180), ROAD_RIM = RGB(205, 180, 134), WALKED = RGB(255, 170, 70), DIM = RGB(226, 218, 198), PINK = RGB(255, 143, 180), BLUE = RGB(124, 196, 240) };

/* "w0" and so on, for pictures; with a tail for recordings. */
static char *named(char a, int n, const char *tail)
{
    static char s[8][8];
    static int turn;
    char *const at = s[turn = (turn + 1) % 8], *p = at;
    *p++ = a;
    if (n > 99) *p++ = (char) ('0' + n / 100);
    if (n > 9) *p++ = (char) ('0' + n / 10 % 10);
    *p++ = (char) ('0' + n % 10);
    while (*tail) *p++ = *tail++;
    *p = 0;
    return at;
}

static foil_slot_t glass;
static int W, H, lies, ms;
static int fx, fy, down, tapped, asleep_at;

/* The parts of the glass that are to be drawn again. */
static struct { int x, y, w, h; } parts[12];
static int part_count;
static void touch(int x, int y, int w, int h)
{
    /* What lies over another part becomes one with it; with no room left it joins the last. */
    for (int i = 0; i < part_count; i++) {
        const int over = x < parts[i].x + parts[i].w && x + w > parts[i].x && y < parts[i].y + parts[i].h && y + h > parts[i].y;
        if (!over && !(part_count == LEN(parts) && i == part_count - 1)) continue;
        const int x1 = x + w > parts[i].x + parts[i].w ? x + w : parts[i].x + parts[i].w, y1 = y + h > parts[i].y + parts[i].h ? y + h : parts[i].y + parts[i].h;
        x = x < parts[i].x ? x : parts[i].x, y = y < parts[i].y ? y : parts[i].y, w = x1 - x, h = y1 - y;
        parts[i--] = parts[--part_count];
    }
    parts[part_count].x = x, parts[part_count].y = y, parts[part_count].w = w, parts[part_count++].h = h;
}
static void touch_all(void) { part_count = 0, touch(0, 0, W, H); }
static int hole_x, hole_y, hole_w, hole_h;
static int seen(int x, int y, int w, int h) { return x < hole_x + hole_w && x + w > hole_x && y < hole_y + hole_h && y + h > hole_y; }

/* ---- speech and notes */
static struct { const char *list[6]; int count, at, wait; } speech;
static void say(const char *a, const char *b)
{
    foil_sound_stop(SOUND_VOICE);
    /* Not in the same moment as a new scene: that picture is a large one, and the voice would stumble. */
    speech.count = speech.at = 0, speech.wait = ms + 200;
    if (a) speech.list[speech.count++] = a;
    if (b) speech.list[speech.count++] = b;
    asleep_at = ms;
}
/* One more line after those of say(). */
__attribute__((unused)) static void also(const char *c) { if (c && speech.count < LEN(speech.list)) speech.list[speech.count++] = c; }
static int talking(void) { return speech.at < speech.count || foil_sound_on(SOUND_VOICE); }
static void talk(void)
{
    if (foil_sound_on(SOUND_VOICE)) { speech.wait = ms + 180; return; }
    if (speech.at < speech.count && ms >= speech.wait) foil_sound(SOUND_VOICE, speech.list[speech.at++], 100, 0), speech.wait = ms + 200;
}
/* What to do now is told again when nobody plays: after a while, after twice as long, and then once a minute. A finger
 * begins it anew. */
static int reminded;
static void remind(const char *what)
{
    if (down || tapped) reminded = 0, asleep_at = ms;
    else if (!talking() && ms - asleep_at > 15000 << reminded) say(what, 0), reminded += reminded < 2;
}
static struct { const short *notes; int count, step, next; } tune;
#define PLAY(n, ms_each) (tune.notes = (n), tune.count = LEN(n), tune.step = (ms_each), tune.next = ms)
static const short POP[] = {784, 1047}, STROKE[] = {659, 784, 988}, WON[] = {523, 659, 784, 1047, 784, 1047, 1319}, SLIP[] = {392, 330};
static const short SCALE[] = {523, 587, 659, 784, 880, 1047, 1175, 1319};

static void words(int font, const char *s, int x, int y, int color)
{
    if (seen(x - 220, y, 440, foil_letters_height(font))) foil_text(font, s, x - foil_letters_width(font, s, 1) / 2, y, 1, color);
}
__attribute__((unused)) static int digits(int font, int n, int x, int y, int color)   /* in the middle of x */
{
    char s[8];
    int i = 7;
    s[i] = 0;
    n = n > 999 ? 999 : n;
    do s[--i] = (char) ('0' + n % 10), n /= 10; while (n);
    words(font, s + i, x, y, color);
    return foil_letters_height(font);
}
static void show(int sheet, int frame, int x, int y, int flip)
{
    const int size = foil_picture_size(sheet);
    if (seen(x, y, size & 0xffff, size >> 16)) foil_picture(sheet, frame, x, y, 1, flip, -1);
}
static void plate(int x, int y, int w, int h, int r, int color)
{
    if (!seen(x - 5, y - 5, w + 10, h + 16)) return;
    foil_box(x - 5, y - 5, w + 10, h + 15, r + 5, INK, 255), foil_box(x, y, w, h, r, color, 255);
}
static void dot(float x, float y, int r, int color)
{
    const int cx = (int) lroundf(x), cy = (int) lroundf(y);
    if (seen(cx - r, cy - r, r * 2, r * 2)) foil_box(cx - r, cy - r, r * 2, r * 2, r, color, 255);
}
static void star(int x, int y, int r, int color)
{
    if (!seen(x - r, y - r, r * 2, r * 2)) return;
    for (int i = 0; i < 5; i++) {
        const float a = (float) i * 1.25664f, R = (float) r, q = R * .5f;
        const float ox = (float) x + sinf(a) * R, oy = (float) y - cosf(a) * R;
        foil_triangle((int) ox, (int) oy, (int) ((float) x + sinf(a + .75f) * q), (int) ((float) y - cosf(a + .75f) * q), (int) ((float) x + sinf(a - .75f) * q), (int) ((float) y - cosf(a - .75f) * q), color);
    }
    foil_box(x - r / 2, y - r / 2, r / 2 * 2, r / 2 * 2, r / 2, color, 255);
}
static int in(int x, int y, int w, int h) { return fx >= x && fx < x + w && fy >= y && fy < y + h; }
/* The house in the first scene of a game leads to the other games, when it is a part of the app (part.h). */
#ifdef PART
#define DOOR_TAPPED(at) (tapped && in((at).x, (at).y, 96, 100) ? part_close(), 1 : 0)
#define PAINT_DOOR(at) show(buttons, 0, (at).x, (at).y, 0)
#else
#define DOOR_TAPPED(at) 0
#define PAINT_DOOR(at) (void) 0
#endif

__attribute__((unused)) static void shuffle(unsigned char *a, int n)
{
    for (int i = 0; i < n; i++) a[i] = (unsigned char) i;
    for (int i = n - 1; i > 0; i--) { const int j = foil_random() % (i + 1), c = a[i]; a[i] = a[j], a[j] = (unsigned char) c; }
}
/* What they throw in lies in a deck: every line is heard once before any comes again. */
struct deck { unsigned char card[64]; int count, at; };
__attribute__((unused)) static int draw_card(struct deck *d)
{
    if (!d->at) {
        const int last = d->card[d->count - 1];
        for (int i = 0; i < d->count; i++) d->card[i] = (unsigned char) i;
        for (int i = d->count - 1; i > 0; i--) {
            const int j = foil_random() % (i + 1), c = d->card[i];
            d->card[i] = d->card[j], d->card[j] = (unsigned char) c;
        }
        if (d->card[0] == last) d->card[0] = d->card[d->count - 1], d->card[d->count - 1] = (unsigned char) last;
    }
    const int c = d->card[d->at];
    d->at = (d->at + 1) % d->count;
    return c;
}
static int burst_at, burst_x, burst_y;                        /* stars that fly out from there */
__attribute__((unused)) static void burst(int x, int y) { if (burst_at) touch(burst_x - 180, burst_y - 180, 360, 360); burst_at = ms, burst_x = x, burst_y = y, touch(x - 80, y - 80, 160, 160); }
static float burst_way(float t) { return 40 + 116 * sinf(t * 1.5f); }
__attribute__((unused)) static void burst_tick(void)
{
    static int step;
    if (!burst_at || (ms - burst_at) / 66 == step) return;
    step = (ms - burst_at) / 66;
    /* Only as far as they have flown. */
    const float t = (float) (step * 66) / 700;
    const int far = ms - burst_at > 700 ? 180 : (int) (burst_way(t) + 22 * (1.12f - t)) + 10;
    touch(burst_x - far, burst_y - far, far * 2, far * 2);
    if (ms - burst_at > 700) burst_at = 0;
}
__attribute__((unused)) static void paint_burst(void)
{
    static const int COLORS[] = {PINK, YELLOW, BLUE, RGB(142, 211, 111), RGB(196, 155, 255), WALKED};
    if (!burst_at) return;
    /* By the steps of burst_tick(), so that a part painted between two of them fits the rest. */
    const float t = (float) ((ms - burst_at) / 66 * 66) / 700, way = burst_way(t);
    const int r = (int) (22 * (1.12f - t));
    /* Eight stars with an outline, and small dots between them, a little behind. */
    if (r > 2) for (int i = 0; i < 8; i++) {
        const float a = (float) i * .7854f + t * .5f, b = a + .3927f;
        dot((float) burst_x + sinf(b) * way * .7f, (float) burst_y - cosf(b) * way * .7f, r / 2, COLORS[(i + 3) % 6]);
        const int x = burst_x + (int) (sinf(a) * way), y = burst_y - (int) (cosf(a) * way);
        star(x, y, r + 4, INK), star(x, y, r, COLORS[i % 6]);
    }
}


static void paint_parts(void (*paint)(void))
{
#ifdef WHOLE                                                  /* to compare: what the parts leave must be what a whole picture is */
    touch_all();
#endif
    for (int i = 0; i < part_count; i++) {
        hole_x = parts[i].x < 0 ? 0 : parts[i].x, hole_y = parts[i].y < 0 ? 0 : parts[i].y;
        hole_w = (parts[i].x + parts[i].w > W ? W : parts[i].x + parts[i].w) - hole_x, hole_h = (parts[i].y + parts[i].h > H ? H : parts[i].y + parts[i].h) - hole_y;
        if (hole_w <= 0 || hole_h <= 0) continue;
        foil_clip(hole_x, hole_y, hole_w, hole_h);
        paint();
    }
    part_count = 0;
}
/* Pictures are unpacked ahead, one in every calm moment: it takes a while, and a new scene would wait for it. */
static struct { int *into; char name[12]; } waiting[12];
static int waits, opened_at;
/* `into` lets go of its picture and gets that one later; with no name, none. */
static void later(int *into, const char *name)
{
    if (*into) foil_picture_close(*into), *into = 0;
    int i = 0;
    while (i < waits && waiting[i].into != into) i++;
    if (i < waits) waits--, memmove(waiting + i, waiting + i + 1, (size_t) (waits - i) * sizeof *waiting);
    if (!name) return;
    waiting[waits].into = into, strncpy(waiting[waits].name, name, sizeof waiting->name - 1), waiting[waits++].name[sizeof waiting->name - 1] = 0;
}
static int have(int *into)                                    /* it is needed now */
{
    for (int i = 0; i < waits; i++) if (waiting[i].into == into) {
        char name[12];
        memcpy(name, waiting[i].name, sizeof name), later(into, 0);
        opened_at = ms;
        return *into = foil_picture_open(name);
    }
    return *into;
}
__attribute__((unused)) static void soon(int *into)           /* before all others that wait */
{
    for (int i = 0; i < waits; i++) if (waiting[i].into == into) {
        char name[12];
        memcpy(name, waiting[i].name, sizeof name), later(into, name);
        return;
    }
}
/* The place of a scene, standing and lying. All that belong to this way of holding the glass stay open, if there is room. */
static int grounds[6];
__attribute__((unused)) static int ground_of(const char *const (*place)[2], int count, int at)
{
    static int way = -1;
    int *const open = grounds;
    if (way != lies) {
        way = lies;
        for (int i = 0; i < count; i++) later(open + i, place[i][lies]);
    }
    if (have(open + at)) return open[at];
    for (int i = 0; i < count; i++) later(open + i, 0);
    return open[at] = foil_picture_open(place[at][lies]);
}
/* At the head of update(): the clock, the finger, the notes and the speech. */
static void begin_update(void)
{
    const int at = foil_touch();
    ms = foil_ms();
    tapped = at >= 0 && !down, down = at >= 0;
    if (at >= 0) fx = at & 0xffff, fy = at >> 16;
    if (tune.count && ms >= tune.next) foil_tone(*tune.notes++, tune.step + 50, 40, TONE_SOFT), tune.count--, tune.next += tune.step;
    talk();
    /* Not while a voice sounds, nor right before one. */
    const int quiet = !foil_sound_on(SOUND_VOICE) && (speech.at == speech.count || speech.wait - ms > 150);
    if (waits && !down && quiet && !tune.count && !burst_at && ms - opened_at > 120) have(waiting[waits - 1].into); /* what was asked for last is needed first */
}
