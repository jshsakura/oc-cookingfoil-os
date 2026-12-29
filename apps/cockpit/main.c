/* The instruments of a small plane. Drag to fly it: sideways leans and turns, up and down climbs and sinks. */
#include "../kit.h"
static float roll, pitch, heading = 40, height = 1200;
static int page, warned;
static void init(void) { room = RGB(34, 37, 43); }
static void tick(void)
{
    if (down && !tapped) roll += (float) dx * .25f, pitch -= (float) dy * .12f;
    if (!down) roll *= .97f, pitch *= .97f;
    roll = roll < -60 ? -60 : roll > 60 ? 60 : roll, pitch = pitch < -25 ? -25 : pitch > 25 ? 25 : pitch;
    heading = fmodf(heading + roll * .02f + 360, 360);
    height += pitch * .5f;
    if (height < 0) height = 0;
    if (height > 9990) height = 9990;
    if (height < 200 && ms - warned > 700) warned = ms, foil_tone(988, 160, 40, TONE_SQUARE);
    if (card_hit == 0) page = !page, foil_tone(520, 40, 40, TONE_SOFT);
    if (lifted && (fx - from_x) * (fx - from_x) + (fy - from_y) * (fy - from_y) < 100) page = !page, foil_tone(520, 40, 40, TONE_SOFT);
}
static void horizon(void)
{
    const float s = sinf(rad(-roll)), c = cosf(rad(-roll)), off = pitch * 5;
    const int sky = RGB(50, 140, 220), earth = RGB(130, 84, 44), pale = RGB(250, 250, 250);
#define P(u, v) (int) (MID + c * (u) - s * ((v) + off)), (int) (MID + s * (u) + c * ((v) + off))
#define F(u, v) MID + c * (u) - s * ((v) + off), MID + s * (u) + c * ((v) + off)
    fill(sky);
    foil_triangle(P(-420, 0), P(420, 0), P(420, 560), earth);
    foil_triangle(P(-420, 0), P(420, 560), P(-420, 560), earth);
    bar(F(-300, 0), F(300, 0), 4, pale);
    for (int i = -4; i <= 4; i++) if (i) bar(F((i & 1 ? -24 : -46), (float) i * 25), F((i & 1 ? 24 : 46), (float) i * 25), 3, pale);
#undef P
#undef F
}
static void rose(void)
{
    const int brass = RGB(196, 150, 70), face = RGB(28, 24, 20), pale = RGB(250, 240, 214);
    static const char *const N[] = {"N", "E", "S", "W"};
    fill(face);
    disc(MID, MID, 150, RGB(40, 34, 28), 255);
    for (int i = 0; i < 72; i++) spoke((float) (i * 5) - heading, i % 6 ? 176 : 164, 190, i % 6 ? 2 : 4, i % 18 ? brass : pale);
    for (int i = 0; i < 4; i++) { const float a = (float) (i * 90) - heading; middle(big, N[i], px(a, 132), py(a, 132) - 26, i ? pale : RGB(255, 90, 70)); }
    /* The card turns under the plane, and the needle stays with its north. */
    const float n = -heading;
    foil_triangle(px(n, 92), py(n, 92), px(n - 90, 15), py(n - 90, 15), px(n + 90, 15), py(n + 90, 15), RGB(230, 60, 50));
    foil_triangle(px(n + 180, 92), py(n + 180, 92), px(n - 90, 15), py(n - 90, 15), px(n + 90, 15), py(n + 90, 15), pale);
    foil_triangle(MID, 62, MID - 10, 40, MID + 10, 40, RGB(255, 204, 40));
    disc(MID, MID, 14, brass, 255);
}
static void paint(void)
{
    const int dark = RGB(20, 22, 26), brass = RGB(196, 150, 70), yellow = RGB(255, 204, 40);
    char s[16];
    if (page) rose(); else {
        horizon();
        foil_box(120, MID - 4, 66, 8, 4, yellow, 255), foil_box(280, MID - 4, 66, 8, 4, yellow, 255), disc(MID, MID, 7, yellow, 255);
        for (int i = -60; i <= 60; i += 15) spoke((float) i, 176, i % 30 ? 186 : 192, 3, RGB(255, 255, 255));
        foil_triangle(px(roll, 174), py(roll, 174), px(roll - 5, 158), py(roll - 5, 158), px(roll + 5, 158), py(roll + 5, 158), yellow);
        foil_box(338, 208, 92, 48, 10, dark, 230);
        number(small, (int) height / 10 * 10, 384, 217, RGB(255, 255, 255));
        foil_box(193, 372, 80, 42, 10, dark, 230);
        snprintf(s, sizeof s, "%03d", (int) heading);
        middle(small, s, MID, 378, RGB(140, 255, 170));
    }
    ring(MID, MID, 234, 40, dark);
    ring(MID, MID, 196, 3, brass);
    for (int i = 0; i < 8; i++) disc(px((float) (i * 45) + 22.5f, 215), py((float) (i * 45) + 22.5f, 215), 5, RGB(80, 84, 92), 255);
    clock_at(small, MID, 6, brass);
}
/* The other instrument, and the numbers. */
static int look(int i) { return i ? (int) height / 10 * 100000 + (int) heading * 100 + (int) roll / 3 : page * 1000000 + (int) (heading * 2) * 1000 + (int) (roll + 60) * 4 + (int) (pitch + 25) * 7; }
static void card(int i)
{
    const int dark = RGB(20, 22, 26), brass = RGB(196, 150, 70), pale = RGB(250, 240, 214);
    char s[24];
    if (!i) {
        to_little();
        if (page) {
            horizon();
            foil_box(120, MID - 5, 66, 10, 4, RGB(255, 204, 40), 255), foil_box(280, MID - 5, 66, 10, 4, RGB(255, 204, 40), 255), disc(MID, MID, 9, RGB(255, 204, 40), 255);
        } else rose();
        ring(MID, MID, 334, 116, margin);
        ring(MID, MID, 220, 14, dark), ring(MID, MID, 208, 4, brass);
        return;
    }
    sheet(dark);
    const int speed = clamp(240 - (int) (pitch * 4), 100, 400);
    const struct { const char *name; int now, most; } ROW[] = {{"고도", (int) height / 10 * 10, 9990}, {"속도", speed, 400}, {"방향", (int) heading, 360}};
    for (int k = 0; k < 3; k++) {
        const int y = 20 + k * 86;
        foil_text(small, ROW[k].name, 24, y + 6, 1, brass);
        snprintf(s, sizeof s, "%d", ROW[k].now);
        foil_text(big, s, 260 - foil_letters_width(big, s, 1), y - 8, 1, pale);
        foil_box(24, y + 50, 236, 10, 5, RGB(50, 54, 62), 255);
        foil_box(24, y + 50, 10 + 226 * ROW[k].now / ROW[k].most, 10, 5, k ? brass : RGB(120, 220, 140), 255);
    }
}
