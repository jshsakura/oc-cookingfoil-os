#include "glass.h"

#include <math.h>
#include <string.h>

#define FINGERS 4
#define SAME_FINGER 70 /* how far one finger may move between two looks */
#define KEY_SLACK 10
#define HINT_US 2600000
#define HINT_LEVEL 120
#define HELD_LEVEL 150
#define FADE 14 /* a drawn picture */
#define MARK 41 /* the most a mark is wide, in game pixels; odd */

/* A finger keeps the part it began with, so a thumb may cross the middle without pressing A. */
typedef enum { NOTHING, STEERS, PRESSES_A, ON_KEYS } part_t;
static struct {
    port_point_t at;
    part_t part;
} fingers[FINGERS];
static int finger_count;
static bool middle_only;
static bool fresh;

static int64_t hint_until;
enum { LEFT, RIGHT, UP, DOWN, MIDDLE, MARKS };
static const uint32_t BIT[MARKS] = {FOIL_PAD_LEFT, FOIL_PAD_RIGHT, FOIL_PAD_UP, FOIL_PAD_DOWN, FOIL_PAD_A};
static int level[MARKS];

typedef struct {
    uint8_t ink, edge; /* white, and the dark rim that keeps it readable on a white picture */
} cover_t;
/* Large, and only there once a game was played this way. */
static struct {
    int high; /* the picture height the shapes were made for */
    cover_t arrow[MARK][MARK], letter[MARK][MARK];
    uint16_t under[MARKS][MARK][MARK];
} *art;

#define BATTERY_W 53 /* the battery, 39, and the bolt beside it */
#define BATTERY_H 18
#define BATTERY_TOP 20
static _Atomic int charge_percent = -1;
static _Atomic bool charge_coming, charge_paused;
static uint16_t *battery_under;
static bool battery_on, battery_dark;
static int battery_x, battery_y;
static struct {
    bool on;
    int x, y;
} stamped[MARKS];

void foil_glass_begin(void)
{
    fresh = true;
    finger_count = 0;
    hint_until = port_us() + HINT_US;
    memset(level, 0, sizeof level);
}

static bool on(const foil_rect_t *r, const port_point_t *p, int slack)
{
    return r->w > 0 && p->x >= r->x - slack && p->x < r->x + r->w + slack && p->y >= r->y - slack && p->y < r->y + r->h + slack;
}

static uint32_t key_under(const foil_play_layout_t *l, const port_point_t *p)
{
    /* The two round keys stand side by side: the nearer one is meant. */
    const bool a = on(&l->a, p, KEY_SLACK), b = on(&l->b, p, KEY_SLACK);
    if (a && b) return p->x * 2 > l->a.x + l->a.w / 2 + l->b.x + l->b.w / 2 ? FOIL_PAD_A : FOIL_PAD_B;
    if (a) return FOIL_PAD_A;
    if (b) return FOIL_PAD_B;
    if (on(&l->start, p, 4)) return FOIL_PAD_START;
    if (on(&l->select, p, 4)) return FOIL_PAD_SELECT;
    return 0;
}

static part_t part_of(const foil_play_layout_t *l, const port_point_t *p, int dx, int dy)
{
    if (key_under(l, p)) return ON_KEYS;
    /* As wide as the glass: the round rim beside the picture steers too. */
    if (p->y < l->picture.y || p->y >= l->picture.y + l->picture.h) return NOTHING;
    const int middle = l->picture.h / 5;
    return dx * dx + dy * dy < middle * middle ? PRESSES_A : STEERS;
}

uint32_t foil_glass_read(const foil_play_layout_t *l, const port_point_t *points, int n)
{
    uint32_t pad = 0, by_key = 0;
    bool middle = false;
    bool taken[FINGERS] = {false};
    part_t parts[FINGERS];
    if (n > FINGERS) n = FINGERS;
    for (int i = 0; i < n; i++) {
        const port_point_t *p = &points[i];
        const int dx = p->x - (l->picture.x + l->picture.w / 2), dy = p->y - (l->picture.y + l->picture.h / 2);
        int best = SAME_FINGER * SAME_FINGER, was = -1;
        for (int k = 0; k < finger_count; k++) {
            const int mx = p->x - fingers[k].at.x, my = p->y - fingers[k].at.y, far = mx * mx + my * my;
            if (!taken[k] && far < best) best = far, was = k;
        }
        if (was >= 0) taken[was] = true;
        parts[i] = was >= 0 ? fingers[was].part : fresh ? NOTHING : part_of(l, p, dx, dy);
        if (parts[i] == PRESSES_A) pad |= FOIL_PAD_A, middle = true;
        if (parts[i] == ON_KEYS) by_key |= key_under(l, p) & FOIL_PAD_A, pad |= key_under(l, p);
        if (parts[i] != STEERS) continue;
        const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, dead = l->picture.h / 12;
        if (ax > dead && ax * 5 > ay * 3) pad |= dx < 0 ? FOIL_PAD_LEFT : FOIL_PAD_RIGHT;
        if (ay > dead && ay * 5 > ax * 3) pad |= dy < 0 ? FOIL_PAD_UP : FOIL_PAD_DOWN;
    }
    for (int i = 0; i < n; i++) fingers[i].at = points[i], fingers[i].part = parts[i];
    finger_count = n;
    fresh = false;
    middle_only = middle && !by_key;
    return pad;
}
uint32_t foil_glass_middle(void) { return middle_only ? FOIL_PAD_A : 0; }

static uint8_t covered(float inside) { return (uint8_t) (inside <= 0 ? 0 : inside >= 1 ? 255 : inside * 255); }

/* Distance from a point to the line between two others. */
static float off_line(float x, float y, float ax, float ay, float bx, float by)
{
    const float vx = bx - ax, vy = by - ay;
    float t = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return hypotf(x - ax - t * vx, y - ay - t * vy);
}

/* An arrow head that points left, and an A in a ring. */
static void make_art(int high)
{
    const float reach = high * 0.042f, half = high * 0.011f, rim = high * 0.008f, radius = high * 0.066f;
    const float tall = high * 0.03f, thin = high * 0.0065f;
    art->high = high;
    for (int y = 0; y < MARK; y++) {
        for (int x = 0; x < MARK; x++) {
            const float fx = (float) (x - MARK / 2), fy = (float) (y - MARK / 2), tip = -reach / 2, tail = reach / 2;
            const float a = off_line(fx, fy, tip, 0, tail, -reach), b = off_line(fx, fy, tip, 0, tail, reach);
            const float arrow = a < b ? a : b, ring = fabsf(hypotf(fx, fy) - radius) - thin;
            const float left = off_line(fx, fy, 0, -tall, -tall * .8f, tall), right = off_line(fx, fy, 0, -tall, tall * .8f, tall);
            const float bar = off_line(fx, fy, -tall * .5f, tall * .4f, tall * .5f, tall * .4f);
            const float legs = (left < right ? left : right) - thin, letter = fminf(ring, fminf(legs, bar - thin));
            art->arrow[y][x] = (cover_t){covered(half + .5f - arrow), covered(half + rim + .5f - arrow)};
            art->letter[y][x] = (cover_t){covered(.5f - letter), covered(rim + .5f - letter)};
        }
    }
}

static uint16_t blend(uint16_t c, cover_t m, int strength)
{
    const int keep = 255 - m.edge * strength / 255 / 2, ink = m.ink * strength / 255;
    int r = c >> 11, g = c >> 5 & 63, b = c & 31;
    r = r * keep / 255, g = g * keep / 255, b = b * keep / 255;
    r += (31 - r) * ink / 255, g += (63 - g) * ink / 255, b += (31 - b) * ink / 255;
    return (uint16_t) (r << 11 | g << 5 | b);
}

void foil_glass_stamp(uint16_t *fb, int w, int h, uint32_t pad, uint32_t hidden)
{
    const bool hint = port_us() < hint_until;
    memset(stamped, 0, sizeof stamped);
    if (w < MARK || h < MARK) return;
    if (!art && !(art = foil_big_alloc(sizeof *art))) return;
    if (art->high != h) make_art(h);
    const int in = h * 8 / 100 > MARK / 2 ? h * 8 / 100 : MARK / 2;
    const int at[MARKS][2] = {{in, h / 2}, {w - 1 - in, h / 2}, {w / 2, in}, {w / 2, h - 1 - in}, {w / 2, h / 2}};
    for (int i = 0; i < MARKS; i++) {
        if (hidden & BIT[i]) {
            level[i] = 0;
            continue;
        }
        const int want = pad & BIT[i] ? HELD_LEVEL : hint ? HINT_LEVEL : 0;
        /* It lights at once under a finger and goes quietly. */
        if (level[i] < want) level[i] = pad & BIT[i] || want - level[i] < FADE ? want : level[i] + FADE;
        else level[i] = level[i] - want < FADE ? want : level[i] - FADE;
        if (!level[i]) continue;
        stamped[i].on = true;
        const int x0 = stamped[i].x = at[i][0] - MARK / 2, y0 = stamped[i].y = at[i][1] - MARK / 2;
        for (int y = 0; y < MARK; y++) {
            uint16_t *row = fb + (y0 + y) * w + x0;
            memcpy(art->under[i][y], row, sizeof art->under[i][y]);
            for (int x = 0; x < MARK; x++) {
                const cover_t m = i == MIDDLE ? art->letter[y][x] : i == LEFT ? art->arrow[y][x] : i == RIGHT ? art->arrow[y][MARK - 1 - x]
                                : i == UP ? art->arrow[x][y] : art->arrow[x][MARK - 1 - y];
                if (m.edge) row[x] = blend(row[x], m, level[i]);
            }
        }
    }
}

void foil_glass_lift(uint16_t *fb, int w)
{
    for (int i = 0; i < MARKS; i++) {
        if (!stamped[i].on) continue;
        for (int y = 0; y < MARK; y++) memcpy(fb + (stamped[i].y + y) * w + stamped[i].x, art->under[i][y], sizeof art->under[i][y]);
        stamped[i].on = false;
    }
}

void foil_glass_charge(int percent, bool charging, bool paused)
{
    charge_percent = percent;
    charge_coming = charging;
    charge_paused = paused;
}

/* How far a point lies outside a box with round corners; negative inside. */
static float off_box(float x, float y, float half_w, float half_h, float round)
{
    const float dx = fabsf(x) - half_w + round, dy = fabsf(y) - half_h + round;
    return hypotf(dx > 0 ? dx : 0, dy > 0 ? dy : 0) + fminf(fmaxf(dx, dy), 0) - round;
}

static uint16_t mix(uint16_t c, uint32_t to, int part)
{
    const int r = c >> 11, g = c >> 5 & 63, b = c & 31;
    const int tr = (int) (to >> 19 & 31), tg = (int) (to >> 10 & 63), tb = (int) (to >> 3 & 31);
    return (uint16_t) ((r + (tr - r) * part / 255) << 11 | (g + (tg - g) * part / 255) << 5 | (b + (tb - b) * part / 255));
}

/* How much of each dot of the battery its level, its line and the sign beside it cover. The round board takes
 * milliseconds over that, and it is on every picture of an app: it is reckoned when it changes. */
static FOIL_FAR struct {
    int percent;
    bool is_there, coming, paused;
    uint8_t cover[BATTERY_H][BATTERY_W][3];
} shape;

static void shape_battery(int percent, bool coming, bool paused)
{
    if (shape.is_there && shape.percent == percent && shape.coming == coming && shape.paused == paused) return;
    shape.is_there = true, shape.percent = percent, shape.coming = coming, shape.paused = paused;
    const int wide = 26 * (percent > 100 ? 100 : percent) / 100, full = wide < 4 ? 4 : wide;
    for (int y = 0; y < BATTERY_H; y++) {
        for (int x = 0; x < BATTERY_W; x++) {
            const float fx = x + .5f, fy = y + .5f - 9, body = off_box(fx - 17, fy, 17, 9, 6);
            const float rim = fmaxf(body, -body - 2), nub = off_box(fx - 37.5f, fy, 1.5f, 4, 1.5f);
            const float in = off_box(fx - 4 - full / 2.f, fy, full / 2.f, 5, full < 6 ? full / 2.f : 3);
            uint8_t *cover = shape.cover[y][x];
            cover[0] = (uint8_t) (covered(.5f - in) * 220 / 255);
            cover[1] = (uint8_t) (covered(.5f - fminf(rim, nub)) * 200 / 255);
            cover[2] = 0;
            if (coming && paused) {
                cover[2] = covered(.5f - off_box(fabsf(fx - 46) - 3, fy, 2, 6, 2));
            } else if (coming) {
                const float bx = fx - 46, by = fy;
                const float a = off_line(bx, by, 2, -5, -3, 1), b = off_line(bx, by, -3, 1, 3, -1), c = off_line(bx, by, 3, -1, -2, 5);
                cover[2] = covered(1.4f - fminf(a, fminf(b, c)));
            }
        }
    }
}

/* The shape and the colours of ui_battery(), light or dark as the picture under it asks. */
void foil_glass_battery(uint16_t *fb, int w, int h, bool corner)
{
    const int percent = charge_percent;
    /* With the key in the corner it stands beside that: under it, or after it on a glass that stands. */
    const int x0 = !corner ? (w - (charge_coming ? BATTERY_W : 39)) / 2 : w > h ? FOIL_KEY_AT + 4 : FOIL_KEY_ROOM + 4;
    const int y0 = !corner ? BATTERY_TOP : w > h ? FOIL_KEY_AT + FOIL_KEY_SIDE + 10 : FOIL_KEY_AT + 17;
    const bool coming = charge_coming, paused = charge_paused;
    battery_on = false;
    if (percent < 0 || w < 200 || h < 200) return;
    if (!battery_under && !(battery_under = foil_big_alloc(BATTERY_W * BATTERY_H * 2))) return;
    int light = 0;
    for (int y = 0; y < BATTERY_H; y++) {
        const uint16_t *row = fb + (y0 + y) * w + x0;
        memcpy(battery_under + y * BATTERY_W, row, BATTERY_W * 2);
        for (int x = 0; x < BATTERY_W; x++) light += (row[x] >> 11) * 2 + (row[x] >> 5 & 63) * 2 + (row[x] & 31); /* of 219 */
    }
    light /= BATTERY_W * BATTERY_H;
    if (light > 125) battery_dark = true;
    else if (light < 95) battery_dark = false;
    const uint32_t ink = battery_dark ? 0x4a4650 : 0xf2f0ec;
    const uint32_t fill = coming && !paused ? 0x43c46f : percent <= 15 ? 0xd9534f : percent <= 30 ? 0xff7a1a : ink;
    shape_battery(percent, coming, paused);
    const uint8_t *cover = shape.cover[0][0];
    for (int y = 0; y < BATTERY_H; y++) {
        uint16_t *row = fb + (y0 + y) * w + x0;
        for (int x = 0; x < BATTERY_W; x++, cover += 3) {
            if (cover[0]) row[x] = mix(row[x], fill, cover[0]);
            if (cover[1]) row[x] = mix(row[x], ink, cover[1]);
            if (cover[2]) row[x] = mix(row[x], paused ? 0xff7a1a : fill, cover[2]);
        }
    }
    battery_x = x0;
    battery_y = y0;
    battery_on = true;
}

void foil_glass_battery_lift(uint16_t *fb, int w)
{
    if (!battery_on) return;
    for (int y = 0; y < BATTERY_H; y++) memcpy(fb + (battery_y + y) * w + battery_x, battery_under + y * BATTERY_W, BATTERY_W * 2);
    battery_on = false;
}

/* ---- the key of the system in the corner */

static struct {
    uint16_t face[FOIL_KEY_SIDE * FOIL_KEY_SIDE], under[FOIL_KEY_SIDE * FOIL_KEY_SIDE];
    uint8_t cover[FOIL_KEY_SIDE * FOIL_KEY_SIDE];
} *way_out;

void foil_glass_key_look(uint32_t card, uint32_t line, uint32_t ink)
{
    if (!way_out && !(way_out = foil_big_alloc(sizeof *way_out))) return;
    for (int i = 0; i < FOIL_KEY_SIDE * FOIL_KEY_SIDE; i++) {
        const float x = (float) (i % FOIL_KEY_SIDE) + .5f - FOIL_KEY_SIDE / 2.f, y = (float) (i / FOIL_KEY_SIDE) + .5f - FOIL_KEY_SIDE / 2.f;
        const float out = off_box(x, y, FOIL_KEY_SIDE / 2.f, FOIL_KEY_SIDE / 2.f, FOIL_KEY_ROUND);
        const float bar = fminf(off_box(x, y, 9, 1.25f, 1.25f), fminf(off_box(x, y - 6, 9, 1.25f, 1.25f), off_box(x, y + 6, 9, 1.25f, 1.25f)));
        way_out->face[i] = mix(mix(mix(0, card, 255), line, covered(out + 2.5f)), ink, covered(.5f - bar));
        way_out->cover[i] = covered(.5f - out);
    }
}

void foil_glass_key(uint16_t *fb, int w)
{
    if (!way_out) return;
    for (int y = 0; y < FOIL_KEY_SIDE; y++) {
        uint16_t *row = fb + (FOIL_KEY_AT + y) * w + FOIL_KEY_AT;
        const uint16_t *face = way_out->face + y * FOIL_KEY_SIDE;
        const uint8_t *cover = way_out->cover + y * FOIL_KEY_SIDE;
        memcpy(way_out->under + y * FOIL_KEY_SIDE, row, FOIL_KEY_SIDE * 2);
        for (int x = 0; x < FOIL_KEY_SIDE; x++) {
            const uint16_t c = face[x];
            if (cover[x]) row[x] = cover[x] == 255 ? c : mix(row[x], (uint32_t) (c >> 11) << 19 | (uint32_t) (c >> 5 & 63) << 10 | (uint32_t) (c & 31) << 3, cover[x]);
        }
    }
}

void foil_glass_key_lift(uint16_t *fb, int w)
{
    if (!way_out) return;
    for (int y = 0; y < FOIL_KEY_SIDE; y++) memcpy(fb + (FOIL_KEY_AT + y) * w + FOIL_KEY_AT, way_out->under + y * FOIL_KEY_SIDE, FOIL_KEY_SIDE * 2);
}
