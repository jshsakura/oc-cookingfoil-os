/* A core of light with the time in it: the outer ring is the seconds. Hold it to charge it up. */
#include "../kit.h"
static float turn, charge;
static int hummed;
static void init(void) {}
static void tick(void)
{
    charge += down ? .012f : -.008f;
    if (charge < 0) charge = 0;
    if (charge > 1) charge = 1;
    turn += .5f + charge * 7;
    if (down && ms - hummed > 110) { hummed = ms; foil_tone(110 + (int) (charge * 660), 130, 30, TONE_SOFT); }
}
static void paint(void)
{
    static int ready, was_second = -1;
    const float beat = .5f + .5f * sinf((float) ms / (520 - charge * 360));
    const int blue = RGB(70, 190, 255), white = RGB(225, 248, 255), back = RGB(4, 10, 18);
    if (!ready || fresh || second < was_second) {
        /* The ground stays, so only what shines is drawn again. */
        ready = 1;
        fill(back);
        for (int i = 0; i < 5; i++) disc(MID, MID, 204 - i * 12, blend(back, blue, 8 + i * 10), 255);
        ring(MID, MID, 226, 3, blend(back, blue, 110));
        for (int i = 0; i < 10; i++) spoke((float) i * 36, 142, 196, 6, RGB(120, 96, 60)), arc((float) i * 36 + 4, (float) i * 36 + 32, 146, 190, blend(back, blue, 90));
        ring(MID, MID, 136, 6, RGB(150, 170, 184));
        arc(0, (float) second * 6, 212, 221, blue);
    }
    was_second = second;
    arc((float) clamp(second - 1, 0, 60) * 6, (float) second * 6 + 6, 212, 221, blue);
    for (int i = 0; i < 10; i++) {
        const float at = fmodf(turn / 14 - (float) i + 1000, 10);
        arc((float) i * 36 + 8, (float) i * 36 + 28, 155, 181, blend(blue, white, clamp(50 + (int) (charge * 120) + (at < 3 ? (int) (170 - at * 55) : 0), 0, 256)));
    }
    disc(MID, MID, 124, blend(back, blue, 80 + (int) (charge * 100)), 255);
    disc(MID, MID, 112, blend(blue, white, 120 + (int) (beat * 60 + charge * 70)), 255);
    if (charge > .02f) arc(0, charge * 360, 114, 123, white);
    clock_at(big, MID, 206, RGB(6, 50, 90));
}
/* The day, and how full it is. */
static int look(int i) { return i ? (int) (charge * 100) : hour * 3600 + minute * 60 + second; }
static void card(int i)
{
    static const char *const WEEK[] = {"일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"};
    const int blue = RGB(70, 190, 255), white = RGB(225, 248, 255), back = RGB(4, 10, 18);
    char s[24];
    sheet(blend(back, blue, 28));
    foil_frame(0, 0, CARD, CARD, 28, 2, blend(back, blue, 90));
    if (!i) {
        int month, day, week;
        today(&month, &day, &week);
        snprintf(s, sizeof s, "%d월 %d일", month, day), middle(big, s, CARD / 2, 44, white);
        middle(small, WEEK[week], CARD / 2, 104, blue);
        snprintf(s, sizeof s, "%d:%02d:%02d", hour, minute, second), middle(big, s, CARD / 2, 176, blue);
        return;
    }
    const int part = (int) (charge * 100);
    middle(small, "출력", CARD / 2, 30, blue);
    snprintf(s, sizeof s, "%d%%", part), middle(big, s, CARD / 2, 66, white);
    for (int k = 0; k < 10; k++) foil_box(26 + k * 24, 214 - k * 8, 16, 34 + k * 8, 4, k * 10 < part ? blend(blue, white, k * 20) : blend(back, blue, 60), 255);
}
