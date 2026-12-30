/* Plays a .foil with a written-down finger:  player <file.foil> <save> <w> <h> <folder for pictures>  < script
 * "x y": one picture with the finger there. "- n": n pictures without. "shot name": writes the glass. "turn w h".
 * "mark name": tells what the pictures since the last mark cost. The tablet compares the whole glass for every picture that
 * was drawn, and sends each row from its first to its last changed dot; so those two numbers say how it will run. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine.h"
#include "foil_app.h"

const char *port_data_dir(void) { return "/tmp"; }
static uint16_t fb[1024 * 1024], was[1024 * 1024];
static int16_t audio[FOIL_MAX_AUDIO * 2];
int main(int argc, char **argv)
{
    if (argc < 6) return 2;
    foil_app_has_corners(true);
    const foil_engine_t *e = foil_engine_of(argv[1]);
    if (!e || !e->fit) return puts("no app for this glass"), 1;
    e->fit(atoi(argv[3]), atoi(argv[4]));
    if (!e->open(argv[1], argv[2])) return printf("open: %s\n", foil_engine_error()), 1;
    char line[200], name[400];
    int frames = 0, drawn = 0;
    double most = 0, all = 0, sent = 0, sent_most = 0, looked = 0;
    int since = 0, drawn_then = 0;
    while (fgets(line, sizeof line, stdin)) {
        int a = 0, b = 0, n = 1;
        foil_input_t in = {.x = -1, .y = -1};
        if (!strncmp(line, "shot ", 5)) {
            line[strcspn(line, "\n")] = 0;
            snprintf(name, sizeof name, "%s/%s.ppm", argv[5], line + 5);
            FILE *f = fopen(name, "wb");
            if (!f) return 1;
            fprintf(f, "P6 %d %d 255\n", e->width, e->height);
            for (int i = 0; i < e->width * e->height; i++) fputc(fb[i] >> 11 << 3, f), fputc((fb[i] >> 5 & 63) << 2, f), fputc((fb[i] & 31) << 3, f);
            fclose(f);
            continue;
        }
        if (!strncmp(line, "mark ", 5)) {
            line[strcspn(line, "\n")] = 0;
            if (frames > since) printf("  %-10s drawn %3d%%  sent %4.0fK dots a picture, %4.0fK at most, looked at %4.0fK\n", line + 5, (drawn - drawn_then) * 100 / (frames - since), sent / (drawn > drawn_then ? drawn - drawn_then : 1) / 1e3, sent_most / 1e3, looked / (drawn > drawn_then ? drawn - drawn_then : 1) / 1e3);
            looked = 0, since = frames, drawn_then = drawn, sent = sent_most = 0;
            continue;
        }
        if (sscanf(line, "turn %d %d", &a, &b) == 2) { e->fit(a, b); continue; }
        if (sscanf(line, "- %d", &n) != 1 && sscanf(line, "%d %d", &a, &b) == 2) in.x = (int16_t) a, in.y = (int16_t) b;
        while (n--) {
            struct timespec t0, t1;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t0);
            if (e->frame(&in, fb, audio) < 0) return printf("stopped after %d: %s\n", frames, foil_engine_error()), 1;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t1);
            const double took = (double) (t1.tv_sec - t0.tv_sec) * 1e3 + (double) (t1.tv_nsec - t0.tv_nsec) / 1e6;
            frames++, drawn += e->changed(), all += took;
            if (took > most) most = took;
            double dots = 0;
            for (int y = 0; e->changed() && y < e->height; y++) {
                const uint16_t *new = fb + y * e->width;
                uint16_t *old = was + y * e->width;
                int l = 0, r = e->width;
                while (l < r && old[l] == new[l]) l++;
                while (r > l && old[r - 1] == new[r - 1]) r--;
                /* What the engine says of where it drew has to hold: the tablet looks nowhere else. */
                if (r > l && foil_engine_rows && (l < foil_engine_rows->from[y] || r > foil_engine_rows->to[y])) return printf("picture %d row %d: changed %d..%d, told %d..%d\n", frames, y, l, r, foil_engine_rows->from[y], foil_engine_rows->to[y]), 1;
                if (foil_engine_rows && foil_engine_rows->to[y] > foil_engine_rows->from[y]) looked += foil_engine_rows->to[y] - foil_engine_rows->from[y];
                dots += r - l, memcpy(old + l, new + l, (size_t) (r - l) * 2);
            }
            sent += dots;
            if (dots > sent_most) sent_most = dots;
        }
    }
    e->store(true), e->close();
    printf("%d pictures, %d drawn, %.2f ms each here, %.2f at most\n", frames, drawn, all / frames, most);
    return 0;
}
