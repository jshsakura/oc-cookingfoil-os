/*
 * Programs that draw all of their place: one .foil file with the program (WebAssembly)
 * and everything it shows and plays (docs/FOIL.md, tools/foil).
 *
 * The program only decides; the system draws, unpacks and mixes, so a slow interpreter is
 * enough for a picture of 466x466. The file stays open and a thing is read when it is
 * asked for: a pack may be far larger than the memory.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

#include "app.h"
#include "canvas.h"
#include "engine.h"
#include "port.h"
#include "foil_app.h"
#include "guard.h"
#include "hub_json.h"
#include "sha256.h"
#include "music_thread.h"
#include "sketch.h"
#include "sounds.h"
#include "squeeze.h"
#include "wasm_host.h"
#include "widget_conf.h"
#include "pad_profiles.h"
#include "photo.h"
#include "gallery_lan.h"
#include "gallery_scale.h"

#define SIDE 466
#define SAFE_RADIUS 210
/* The key of the system in the corner of a glass that has corners. */
#define KEY_SIDE 80 /* FOIL_KEY_ROOM in glass.h */
#define CARD_US 10000000
#define CARD_FRAME_US 33333
#define CARD_DRAWS 8 /* a card that waits for something is drawn again after so many steps */
/* One call of a program ends after so many instructions, where the runtime counts them: some seconds. */
#define INSTRUCTIONS_MAX 150000000
#define ABOUT_AMONG 8 /* app.json is one of the first pieces: a large game is not read through for it */
#define MODULE "foil"
/* A game of hundreds of creatures has a piece for each of their moves. Only this index stays in memory. */
#define PIECES_MAX 16384
#define PIECE_MAX (2u << 20)
#define PROGRAM_MAX (1u << 20)
#define KEPT_MAX (64 * 1024)
#define WASM_STACK (32 * 1024)
#define PICTURES 32
#define LETTERS 6
/* What is kept goes to the disk this often even when nobody leaves the game. */
#define KEEP_EVERY 1800
#define FETCHES 2
#define URL_MAX 1024
/* A session cookie and the same value on its own line. Percent-encoding triples one of them. The bytes are copied on the heap, not the game thread. */
#define LINES_MAX (36 * 1024)
#define BODY_MAX (16 * 1024)
/* Addresses of streams that were read in the owner's own lists. */
#define HEARD_MOST 2048

typedef struct {
    char name[20];
    uint32_t at, packed, size; /* packed == size: stored as it is */
} piece_t;

typedef struct {
    foil_source_t file;
    piece_t *pieces;
    int piece_count;
    uint8_t *program;
    wasm_module_t module;
    wasm_module_inst_t instance;
    wasm_exec_env_t exec;
    wasm_function_inst_t f_update, f_draw, f_resized;
    foil_canvas_t canvas;
    foil_picture_t *pictures[PICTURES];
    foil_letters_t *letters[LETTERS];
    foil_input_t input;
    foil_slot_t slot;
    char kept_path[280];
    uint8_t *kept;
    uint32_t kept_size;
    bool kept_dirty;
    uint32_t ticks;
    bool drew, marked; /* something is new; the rows of this clip are told already */
    bool moved;        /* its place is another size than when it last heard */
    bool is_card;      /* a card on the home: no sounds, nothing written to the disk */
    bool pad_editor;
    bool viewer;
    struct dav_session { int slot,active; char password[129], auth[400], base[512]; } *dav;
    bool done;         /* it said so */
    int after_sec;     /* it asked for that */
    int64_t until;     /* a card has no time after this, or 0 */
    const _Atomic bool *give_up;
    char name[128];    /* of its file */
    foil_conf_t *conf; /* once it asked for something of it */
    foil_fetch_t *fetches[FETCHES];
    bool owned[FETCHES];    /* it went to an address the owner named */
    int32_t looked[FETCHES]; /* so much of the answer was looked through for addresses */
    uint64_t *heard;        /* of each address its sum: there may be a token in it */
    int heards, heard_room;
    char why[160];
} app_t;

/* The one on the glass. */
static app_t front;

static int64_t now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* Whose program is calling. A card that is out of time ends at its next call. */
static app_t *of(wasm_exec_env_t e)
{
    app_t *a = wasm_runtime_get_user_data(e);
    if (a->until && (now_us() > a->until || (a->give_up && *a->give_up))) wasm_runtime_set_exception(a->instance, "out of time");
    return a;
}

/* ------------------------------------------------------------------------ a->pieces */

static const piece_t *find(const app_t *a, const char *name)
{
    for (int i = 0; i < a->piece_count; i++) if (!strncmp(a->pieces[i].name, name, sizeof a->pieces[i].name)) return &a->pieces[i];
    return NULL;
}

/* The whole piece, unpacked, in large memory. */
static uint8_t *take_once(foil_source_t *from, const piece_t *p)
{
    uint8_t *out = p ? foil_big_alloc(p->size) : NULL, *in = out;
    if (!out) return NULL;
    if (p->packed != p->size) in = foil_big_alloc(p->packed);
    bool good = in && foil_source_read(from, p->at, in, p->packed);
    if (in != out) {
        good = good && foil_inflate(in, p->packed, out, p->size) == p->size;
        foil_big_free(in);
    }
    if (good) return out;
    foil_big_free(out);
    return NULL;
}

/* What was brought in to read faster makes way when there is no room. */
static uint8_t *take(app_t *a, const piece_t *p)
{
    uint8_t *out = take_once(&a->file, p);
    return out || !p || !foil_source_drop(&a->file) ? out : take_once(&a->file, p);
}

static bool open_pack(app_t *a, const char *path)
{
    uint8_t head[12];
    uint16_t count;
    if (!foil_source_open(&a->file, path)) return false;
    const uint32_t size = a->file.size;
    if (!foil_source_read(&a->file, 0, head, 12) || memcmp(head, "FOILAPP1", 8)) return false;
    memcpy(&count, head + 8, 2);
    if (!count || count > PIECES_MAX || !(a->pieces = foil_big_alloc(count * sizeof *a->pieces)) || !foil_source_read(&a->file, 12, a->pieces, count * sizeof *a->pieces)) return false;
    for (int i = 0; i < count; i++) {
        const piece_t *p = &a->pieces[i];
        if (!p->size || p->size > PIECE_MAX * (p->packed == p->size ? 16 : 1) || p->packed > p->size || p->at > size || p->packed > size - p->at) return false;
    }
    a->piece_count = count;
    return true;
}

/* --------------------------------------------------------- what a program may call */

/* The rows of the picture on the glass that were drawn on, as far as the clip goes. */
static FOIL_FAR foil_rows_t rows;
static void drawing(app_t *a)
{
    a->drew = true;
    if (a->marked || a->is_card) return;
    a->marked = true;
    const foil_canvas_t *c = &a->canvas;
    if (c->x0 >= c->x1) return;
    for (int y = c->y0; y < c->y1 && y < FOIL_ROWS_MAX; y++) {
        if (c->x0 < rows.from[y]) rows.from[y] = (uint16_t) c->x0;
        if (c->x1 > rows.to[y]) rows.to[y] = (uint16_t) c->x1;
    }
}
static void n_clip(wasm_exec_env_t e, int x, int y, int w, int h) { app_t *a = of(e); a->marked = false; foil_canvas_clip(&a->canvas, x, y, w, h); if (!a->is_card) foil_sketch_clip(x, y, w, h); }
static void n_box(wasm_exec_env_t e, int x, int y, int w, int h, int r, int color, int alpha)
{
    app_t *a = of(e);
    drawing(a);
    if (a->is_card) foil_canvas_box(&a->canvas, x, y, w, h, r, (uint16_t) color, alpha);
    else foil_sketch_box(x, y, w, h, r, (uint16_t) color, alpha);
}
static void n_frame(wasm_exec_env_t e, int x, int y, int w, int h, int r, int t, int color)
{
    app_t *a = of(e);
    drawing(a);
    if (a->is_card) foil_canvas_frame(&a->canvas, x, y, w, h, r, t, (uint16_t) color);
    else foil_sketch_frame(x, y, w, h, r, t, (uint16_t) color);
}
static void n_triangle(wasm_exec_env_t e, int x0, int y0, int x1, int y1, int x2, int y2, int color)
{
    app_t *a = of(e);
    drawing(a);
    if (a->is_card) foil_canvas_triangle(&a->canvas, x0, y0, x1, y1, x2, y2, (uint16_t) color);
    else foil_sketch_triangle(x0, y0, x1, y1, x2, y2, (uint16_t) color);
}
static void n_arc(wasm_exec_env_t e, int x, int y, int r0, int r1, int from, int to, int color)
{
    app_t *a = of(e);
    foil_arc_t arc;
    drawing(a);
    if (!foil_arc(&arc, x, y, r0, r1, from, to)) return;
    if (a->is_card) foil_canvas_arc(&a->canvas, &arc, (uint16_t) color);
    else foil_sketch_arc(&arc, (uint16_t) color);
}
static void n_line(wasm_exec_env_t e, int x0, int y0, int x1, int y1, int t, int color)
{
    app_t *a = of(e);
    drawing(a);
    if (a->is_card) foil_canvas_line(&a->canvas, x0, y0, x1, y1, t, (uint16_t) color);
    else foil_sketch_line(x0, y0, x1, y1, t, (uint16_t) color);
}

static foil_picture_t *picture(const app_t *a, int h) { return h >= 1 && h <= PICTURES ? a->pictures[h - 1] : NULL; }
static foil_letters_t *font(const app_t *a, int h) { return h >= 1 && h <= LETTERS ? a->letters[h - 1] : NULL; }

/* One sheet that is unpacked behind the scenes, for the one on the glass. */
#ifndef __EMSCRIPTEN__
static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up, wanted, over;
    char path[280];
    piece_t piece;
    foil_picture_t *picture;
} early = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER};

static void *unpack_early(void *unused)
{
    (void) unused;
    pthread_mutex_lock(&early.lock);
    for (;;) {
        if (!early.wanted || early.over) {
            pthread_cond_wait(&early.moved, &early.lock);
            continue;
        }
        pthread_mutex_unlock(&early.lock);
        /* Its own file: the other one is in use. */
        foil_source_t from = {.file = fopen(early.path, "rb"), .size = UINT32_MAX};
        uint8_t *data = from.file ? take_once(&from, &early.piece) : NULL;
        if (from.file) fclose(from.file);
        foil_picture_t *p = data ? foil_picture_open(data, early.piece.size) : NULL;
        pthread_mutex_lock(&early.lock);
        early.picture = p;
        early.over = true;
        pthread_cond_broadcast(&early.moved);
    }
    return NULL;
}

/* With the lock held: what is under way is waited for, and it is the caller's. */
static foil_picture_t *early_take(void)
{
    while (early.wanted && !early.over) pthread_cond_wait(&early.moved, &early.lock);
    foil_picture_t *p = early.wanted ? early.picture : NULL;
    early.wanted = early.over = false;
    early.picture = NULL;
    return p;
}

static void early_drop(void)
{
    pthread_mutex_lock(&early.lock);
    foil_picture_close(early_take());
    pthread_mutex_unlock(&early.lock);
}

static int n_picture_ahead(wasm_exec_env_t e, const char *name)
{
    app_t *a = of(e);
    const piece_t *p = find(a, name);
    if (!p || a->is_card) return 1;
    int good = 1;
    pthread_mutex_lock(&early.lock);
    if (!early.wanted || early.piece.at != p->at) {
        if (early.wanted && !early.over) good = 0;
        else {
            foil_picture_close(early_take());
            if (!early.up) early.up = music_thread_of(unpack_early, SOUND_BRINGS, 6 * 1024);
            if (early.up) {
                snprintf(early.path, sizeof early.path, "%s", a->file.path);
                early.piece = *p;
                early.wanted = true, good = 0;
                pthread_cond_broadcast(&early.moved);
            }
        }
    } else good = early.over;
    pthread_mutex_unlock(&early.lock);
    return good;
}

static foil_picture_t *early_of(const piece_t *p)
{
    foil_picture_t *is = NULL;
    pthread_mutex_lock(&early.lock);
    if (early.wanted && early.piece.at == p->at) is = early_take();
    pthread_mutex_unlock(&early.lock);
    return is;
}
#else
static void early_drop(void) {}
static int n_picture_ahead(wasm_exec_env_t e, const char *name) { of(e), (void) name; return 1; }
static foil_picture_t *early_of(const piece_t *p) { (void) p; return NULL; }
#endif

/* A handle, or 0 when there is no such picture or no room for it. */
static int n_picture_open(wasm_exec_env_t e, const char *name)
{
    app_t *a = of(e);
    const piece_t *p = find(a, name);
    for (int i = 0; p && i < PICTURES; i++) {
        if (a->pictures[i]) continue;
        if (!a->is_card && (a->pictures[i] = early_of(p))) return i + 1;
        uint8_t *data = take(a, p);
        if (!data && !a->is_card) early_drop(), data = take(a, p);
        a->pictures[i] = data ? foil_picture_open(data, p->size) : NULL;
        return a->pictures[i] ? i + 1 : 0;
    }
    return 0;
}
static void n_picture_close(wasm_exec_env_t e, int h)
{
    app_t *a = of(e);
    if (!a->is_card) foil_sketch_settle(); /* it may be among what is still to be drawn */
    foil_picture_close(picture(a, h));
    if (picture(a, h)) a->pictures[h - 1] = NULL;
}
static int n_picture_frames(wasm_exec_env_t e, int h) { app_t *a = of(e); return picture(a, h) ? foil_picture_frames(picture(a, h)) : 0; }
static int n_picture_size(wasm_exec_env_t e, int h)
{
    app_t *a = of(e);
    int w = 0, high = 0;
    if (picture(a, h)) foil_picture_size(picture(a, h), &w, &high);
    return high << 16 | w;
}
static void n_picture(wasm_exec_env_t e, int h, int frame, int x, int y, int scale, int flip, int tint)
{
    app_t *a = of(e);
    drawing(a);
    if (a->is_card) foil_canvas_picture(&a->canvas, picture(a, h), frame, x, y, scale, flip != 0, tint);
    else foil_sketch_picture(picture(a, h), frame, x, y, scale, flip != 0, tint);
}

static int n_letters_open(wasm_exec_env_t e, const char *name)
{
    app_t *a = of(e);
    const piece_t *p = find(a, name);
    for (int i = 0; p && i < LETTERS; i++) {
        if (a->letters[i]) continue;
        uint8_t *data = take(a, p);
        a->letters[i] = data ? foil_letters_open(data, p->size) : NULL;
        return a->letters[i] ? i + 1 : 0;
    }
    return 0;
}
static int n_letters_height(wasm_exec_env_t e, int h) { app_t *a = of(e); return font(a, h) ? foil_letters_height(font(a, h)) : 0; }
static int n_letters_width(wasm_exec_env_t e, int h, const char *text, int scale) { app_t *a = of(e); return font(a, h) ? foil_letters_width(font(a, h), text, scale) : 0; }
static void n_text(wasm_exec_env_t e, int h, const char *text, int x, int y, int scale, int color)
{
    app_t *a = of(e);
    drawing(a);
    if (a->is_card) foil_canvas_text(&a->canvas, font(a, h), text, x, y, scale, (uint16_t) color);
    else foil_sketch_text(font(a, h), text, x, y, scale, (uint16_t) color);
}

static int n_data_size(wasm_exec_env_t e, const char *name)
{
    app_t *a = of(e);
    if (!strcmp(name, "#api")) return FOIL_API;
    const piece_t *p = find(a, name);
    return p ? (int) p->size : 0;
}
/* The number of bytes copied: all of the piece, or none when it does not fit. */
static int n_data(wasm_exec_env_t e, const char *name, uint8_t *out, uint32_t max)
{
    app_t *a = of(e);
    const piece_t *p = find(a, name);
    if (!p || p->size > max) return 0;
    uint8_t *data = take(a, p);
    if (data) memcpy(out, data, p->size);
    foil_big_free(data);
    return data ? (int) p->size : 0;
}

static void n_tone(wasm_exec_env_t e, int hertz, int ms, int volume, int shape) { if (!of(e)->is_card) foil_sounds_tone(hertz, ms, volume, shape); }
static int n_sound(wasm_exec_env_t e, int which, const char *name, int volume, int again)
{
    app_t *a = of(e);
    const piece_t *p = find(a, name);
    return p && !a->is_card && p->packed == p->size && foil_sounds_play(which, &a->file, p->at, p->size, volume, again != 0);
}
static void n_sound_stop(wasm_exec_env_t e, int which) { if (!of(e)->is_card) foil_sounds_stop(which); }
static int n_sound_on(wasm_exec_env_t e, int which) { return !of(e)->is_card && foil_sounds_playing(which); }

/* y << 16 | x, or -1 with no finger on the glass. */
static int n_touch(wasm_exec_env_t e) { app_t *a = of(e); return a->input.x < 0 || a->input.y < 0 ? -1 : a->input.y << 16 | a->input.x; }
static int n_pad(wasm_exec_env_t e) { app_t *a = of(e); return (int) a->input.pad; }

#if defined(CONFIG_IDF_TARGET_ESP32P4)
static int open_album(app_t *a,int protocol);
static int forget_album(app_t *a,int protocol);
int gallery_listing(void);
#endif
static int n_gallery(wasm_exec_env_t e, int op, int index, int x, int y)
{
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    app_t *a = of(e);
    if (!a->viewer || a->is_card) return -3;
    if (op == 7) {
        if (!a->dav) {
            a->dav=foil_big_alloc(sizeof *a->dav);
            if (!a->dav) return -2;
            memset(a->dav,0,sizeof *a->dav);
        }
        char *pw=a->dav->password;
        size_t n=strlen(pw);
        if (!index) memset(pw,0,sizeof a->dav->password);
        else if (index==-1 && n) pw[n-1]=0;
        else if (index>=32 && index<=126 && n<sizeof a->dav->password-1) pw[n]=(char)index;
        return (int)strlen(pw);
    }
    if (op == 0) return gallery_scan();
    if (op == 1 || op == 2) return gallery_load(index,op-1);
    if (op == 3) return gallery_poll();
    if (op == 5) return open_album(a,index);
    if (op == 6) return gallery_listing();
    if (op == 9) return gallery_item(index);
    if (op == 10) return gallery_navigate(index);
    if (op == 11) return gallery_filter(index);
    if (op == 12 || op == 13) return gallery_mark(index,op==12);
    if (op == 14) return gallery_resume();
    if (op == 15) return gallery_depth();
    if (op == 16) return gallery_standby(index);
    if (op == 17) return gallery_bookmark(index);
    if (op == 18) return gallery_load(index,2);
    if (op == 19) return gallery_scroll(index);
    if (op == 20) return gallery_archive();
    if (op == 21) return gallery_load(index,3);
    if (op == 22) return gallery_sync(index);
    if (op == 23) return gallery_sync_poll(index);
    if (op == 24) return gallery_progress();
    if (op == 25) return gallery_prefetch(index);
    if (op == 26) return gallery_starred(index);
    if (op == 27) return forget_album(a,index);
    if (op == 28) return gallery_read_percent(index);
    if (op == 30) return gallery_album_options();
    if (op == 32) return gallery_text(index,x);
    if (op == 34) return gallery_next_title();
    if (op == 36) return gallery_clear_cache();
    if (op == 35) return gallery_frame(index);
    if (op == 33 && x>=4 && x<=6) return gallery_load(index,x);
    if (op == 29) {
        if (!a->dav || index<0 || index>=9) return -1;
        a->dav->slot=index;
        return 0;
    }
    if (op == 8 || op == 31) {
        foil_canvas_t *c=&a->canvas;
        int w=0,h=0;
        const uint16_t *src=gallery_tile(0,&w,&h);
        bool rotated=w==600 && h==1024;
        if (!src || !c->px || (!rotated && (w!=1024 || h!=600)) || c->w!=1024 || c->h!=600 ||
            (index!=2 && index!=3) || x<0 || y<0 || x>1024*(index-1) || y>600*(index-1)) return 0;
        drawing(a);
        foil_sketch_settle();
        for (int row=c->y0;row<c->y1;row++) {
            gallery_scale_row(c->px+row*1024,src,c->x0,c->x1,x,row+y,index,rotated,op==31);
        }
        return 1;
    }
    if (op == 4) {
        foil_canvas_t *c = &a->canvas;
        int w, h;
        const uint16_t *src = gallery_tile(index,&w,&h);
        if (src && c->px && w==600 && h==1024 && c->w==1024 && c->h==600 && !x && !y) {
            drawing(a);
            foil_sketch_settle();
            for (int row=c->y0;row<c->y1;row++)
                for (int col=c->x0;col<c->x1;col++) c->px[row*1024+col]=src[(1023-col)*600+row];
            return 1;
        }
        if (!src || !c->px || x<0 || y<0 || x>c->w-w || y>c->h-h) return 0;
        int left = x<c->x0 ? c->x0 : x, right = x+w>c->x1 ? c->x1 : x+w;
        if (left >= right) return 0;
        drawing(a);
        foil_sketch_settle();
        for (int row=y; row<y+h; row++) if (row>=c->y0 && row<c->y1)
            memcpy(c->px+row*c->w+left,src+(row-y)*w+(left-x),(right-left)*2);
        return 1;
    }
#endif
    return -3;
}

static int n_gallery_name(wasm_exec_env_t e,int index,char *dest,uint32_t size)
{
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (of(e)->viewer && !of(e)->is_card && size>0 && size<=100)
        return snprintf(dest,size,"%s",gallery_name(index));
#endif
    return -1;
}
static int n_pad_profile(wasm_exec_env_t e, int op, uint8_t *data, uint32_t size)
{
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (of(e)->pad_editor && !of(e)->is_card && size == sizeof(foil_profile_t)) {
        foil_profile_t profile;
        memcpy(&profile, data, size);
        static char selected[112];
        int result;
        if(op==PP_GAME_READ) {
            selected[0]=0;
            if(profile.down>=(uint32_t)foil_plays())return 0;
            const foil_game_t *game=&foil_games[profile.down];
            result=profiles_scoped(op,&profile,game->file);
            if(result<0)return result;
            strcpy(selected,game->file);
            profile.saved=result==1;
            size_t n=strlen(game->name);
            if(n>=sizeof profile.device){
                n=sizeof profile.device-1;
                while(n && (game->name[n]&192)==128)n--;
            }
            memcpy(profile.device,game->name,n);
            profile.device[n]=0;
            result=1;
        }else if(op==PP_GAME_SAVE || op==PP_GAME_DELETE)
            result=profiles_scoped(op,&profile,selected);
        else result=profiles_request(op, &profile);
        if (result > 0) memcpy(data, &profile, size);
        return result;
    }
#endif
    return -3;
}

/* The clock on the wall, in seconds: midnight is a whole number of days. */
static int64_t n_now(wasm_exec_env_t e)
{
    of(e);
    const time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    /* Days since 1970 of a local date, after Howard Hinnant. */
    const int y = tm.tm_year + 1900 - (tm.tm_mon < 2), m = tm.tm_mon + 1;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + tm.tm_mday - 1;
    const int64_t days = (int64_t) era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return days * 86400 + tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
}
/* Time as the program lives it: it stands still while the game is paused. */
static int n_ms(wasm_exec_env_t e) { app_t *a = of(e); return (int) ((uint64_t) a->ticks * 100 / 3); }
static int n_random(wasm_exec_env_t e)
{
    static uint32_t s;
    of(e);
    if (!s) s = (uint32_t) time(NULL) * 2654435761u | 1;
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return (int) (s >> 1);
}

static int n_keep(wasm_exec_env_t e, const uint8_t *data, uint32_t size)
{
    app_t *a = of(e);
    if (size > KEPT_MAX || (!a->kept && !(a->kept = foil_big_alloc(KEPT_MAX)))) return 0;
    if (size == a->kept_size && !memcmp(a->kept, data, size)) return 1;
    memcpy(a->kept, data, size);
    a->kept_size = size;
    return a->kept_dirty = true;
}
static int n_kept(wasm_exec_env_t e, uint8_t *out, uint32_t max)
{
    app_t *a = of(e);
    if (!a->kept || a->kept_size > max) return 0;
    memcpy(out, a->kept, a->kept_size);
    return (int) a->kept_size;
}
static void n_note(wasm_exec_env_t e, const char *text) { of(e); printf("app: %.200s\n", text); }

/* How many bytes were written: a program built for a later system asks for more than there is. */
static int n_slot_info(wasm_exec_env_t e, uint8_t *out, uint32_t size)
{
    const app_t *a = of(e);
    if (size > sizeof a->slot) size = sizeof a->slot;
    memcpy(out, &a->slot, size);
    return (int) size;
}
static void n_done(wasm_exec_env_t e) { of(e)->done = true; }
static void n_request_refresh(wasm_exec_env_t e, int after_sec) { of(e)->after_sec = after_sec > 0 ? after_sec : 0; }

/* ---- the owner's answers and the network */

static const foil_app_net_t *net;
void foil_app_net(const foil_app_net_t *n) { net = n; }

static foil_conf_t *conf_of(app_t *a)
{
    const piece_t *p = a->conf ? NULL : find(a, "app.json");
    if (!p || p->size > FOIL_ABOUT_MAX) return a->conf;
    uint8_t *data = take(a, p);
    char *text = data ? foil_big_alloc(p->size + 1) : NULL;
    if (text) {
        memcpy(text, data, p->size);
        text[p->size] = 0;
        a->conf = foil_conf_open(a->name, text);
    }
    foil_big_free(text);
    foil_big_free(data);
    return a->conf;
}

#if defined(CONFIG_IDF_TARGET_ESP32P4)
#include "mbedtls/base64.h"
int gallery_webdav(const foil_app_net_t *net,const char *base,const char *auth);
static const char *const album_keys[]={"dav_url","smb_folder","ftp_folder","dav_url2","smb_folder2","ftp_folder2","dav_url3","smb_folder3","ftp_folder3"};
static int forget_album(app_t *a,int protocol)
{
    if (!a->conf || protocol<0 || protocol>=9 || !foil_conf_permits(a->conf,"net.local")) return -3;
    if(gallery_frame(-1)<0)return -1;
    if (!foil_conf_set(a->conf,album_keys[protocol],"")) return -1;
    if (a->dav) {
        if (a->dav->active==protocol) {
            gallery_close();
            memset(a->dav,0,sizeof *a->dav);
        }
    }
    return 0;
}
static int open_album(app_t *a,int protocol)
{
    const foil_conf_t *c=conf_of(a);
    char base[512];
    gallery_close();
    if (!c || protocol<0 || protocol>=9 || !foil_conf_permits(c,"net.local") ||
        foil_conf_get(c,album_keys[protocol],base,sizeof base)<1) return -5;
    int type=protocol%3;
    if (!type && (strncmp(base,"https://",8) || !foil_conf_owns(c,base))) return -5;
    if (type && strncmp(base,type==1?"smb://":"ftp://",6)) return -5;
    return gallery_webdav(net,base,a->dav && a->dav->active==protocol && !strcmp(a->dav->base,base)?a->dav->auth:"");
}
#endif

/* The app supplies a URL and username. Password edits are write-only, and
 * only the folder URL is persisted by the OS. */
static int n_dav_login(wasm_exec_env_t e,const char *url,const char *user)
{
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    app_t *a=of(e);
    if (!a->viewer || a->is_card || !a->dav || !a->conf || !foil_conf_permits(a->conf,"net.local")) return -3;
    struct dav_session *s=a->dav;
    int protocol=!strncmp(url,"smb://",6)?1:!strncmp(url,"ftp://",6)?2:0;
    if (strlen(url)>=sizeof s->base || strpbrk(url,"?#@") ||
        strlen(user)>128 || strpbrk(user,":\r\n") || (!!*user!=!!*s->password)) return -5;
    if (protocol) {
        int rc=gallery_lan_check(url);
        if (rc) return rc;
    } else if (strncmp(url,"https://",8) || !foil_guard_url(url)) return -5;
    char line[400]={0};
    if (*user && protocol) {
        snprintf(line,sizeof line,"%s:%s",user,s->password);
    } else if (*user) {
        char pair[260];
        int len=snprintf(pair,sizeof pair,"%s:%s",user,s->password);
        size_t n=0;
        strcpy(line,"Authorization: Basic ");
        size_t at=strlen(line);
        int rc=mbedtls_base64_encode((unsigned char *)line+at,sizeof line-at,&n,(const unsigned char *)pair,len);
        for (volatile char *p=pair;p<pair+sizeof pair;p++) *p=0;
        if (rc) return -5;
    }
    int selected=s->slot/3*3+protocol;
    bool saved=foil_conf_set(a->conf,album_keys[selected],url);
    if (saved) {
        s->active=selected;
        strcpy(s->base,url);
        memcpy(s->auth,line,sizeof line);
        memset(s->password,0,sizeof s->password);
    }
    for (volatile char *p=line;p<line+sizeof line;p++) *p=0;
    return saved?0:-1;
#else
    return -3;
#endif
}

static int n_config_get(wasm_exec_env_t e, const char *key, char *out, uint32_t max)
{
    const foil_conf_t *c = conf_of(of(e));
    return c ? foil_conf_get(c, key, out, max) : -1;
}
static int n_config_has_auth(wasm_exec_env_t e, const char *key)
{
    const foil_conf_t *c = conf_of(of(e));
    return c && foil_conf_has_auth(c, key);
}

/* ---- a radio station: what plays is the network's (core/stream.c) */

static uint64_t sum_of(const char *text, size_t size)
{
    foil_sha256_t sha;
    uint8_t sum[32];
    uint64_t v;
    foil_sha256_begin(&sha);
    foil_sha256_add(&sha, (const uint8_t *) text, size);
    foil_sha256_end(&sha, sum);
    memcpy(&v, sum, sizeof v);
    return v;
}
static bool was_heard(const app_t *a, uint64_t sum)
{
    for (int i = 0; i < a->heards; i++) if (a->heard[i] == sum) return true;
    return false;
}

/* Every address in a list of the owner's may be listened to, whoever has it. One that is cut off at the end is none. */
static void hear(app_t *a, const char *text, size_t size, bool whole)
{
    for (size_t at = 0; at + 8 < size; at++) {
        if ((text[at] | 32) != 'h' || (strncasecmp(text + at, "http://", 7) && strncasecmp(text + at, "https://", 8))) continue;
        size_t n = 0;
        while (at + n < size && (unsigned char) text[at + n] > ' ' && !strchr("\"<>\\", text[at + n])) n++;
        if (n > URL_MAX || (at + n == size && !whole)) return;
        const uint64_t sum = sum_of(text + at, n);
        at += n - 1;
        if (was_heard(a, sum)) continue;
        if (a->heards == a->heard_room) {
            const int room = a->heard_room ? a->heard_room * 2 : 64;
            uint64_t *more = room <= HEARD_MOST ? foil_big_alloc((size_t) room * sizeof *more) : NULL;
            if (!more) return;
            if (a->heards) memcpy(more, a->heard, (size_t) a->heards * sizeof *more);
            foil_big_free(a->heard);
            a->heard = more, a->heard_room = room;
        }
        a->heard[a->heards++] = sum;
    }
}

static int n_stream_start(wasm_exec_env_t e, const char *url)
{
    app_t *a = of(e);
    const foil_conf_t *c = conf_of(a);
    char line[8], *hosts = NULL;
    if (a->is_card || !c || !foil_conf_permits(c, "net.stream") || strlen(url) > URL_MAX || !foil_guard_url(url)) return FOIL_STREAM_DENIED;
    if (!was_heard(a, sum_of(url, strlen(url))) && !foil_conf_owns(c, url)) {
        if (!foil_conf_may(c, url, "", "", line, sizeof line)) return FOIL_STREAM_DENIED;
        if (!(hosts = foil_conf_hosts(c))) return FOIL_STREAM_ERROR;
    }
    const bool good = net && net->tune && net->tune(url, hosts);
    foil_big_free(hosts);
    return good ? 0 : FOIL_STREAM_ERROR;
}
static void n_stream_stop(wasm_exec_env_t e) { if (!of(e)->is_card && net && net->tune) net->tune_off(); }
static int n_stream_state(wasm_exec_env_t e) { return !of(e)->is_card && net && net->tune ? net->tune_state() : FOIL_STREAM_OFF; }

static int n_http_begin(wasm_exec_env_t e, const char *method, const char *url, const char *auth, const char *lines, const uint8_t *body, uint32_t size, bool stream)
{
    static const char *const METHODS[] = {"GET", "POST", "PUT", "PATCH", "DELETE"};
    app_t *a = of(e);
    const foil_conf_t *c = conf_of(a);
    char line[700];
    bool known = false;
    for (size_t i = 0; i < sizeof METHODS / sizeof *METHODS; i++) known |= !strcmp(method, METHODS[i]);
    if (!c || !known || strlen(url) > URL_MAX || strlen(lines) > LINES_MAX || size > BODY_MAX || !foil_conf_may(c, url, auth, lines, line, sizeof line)) return FOIL_HTTP_DENIED;
    int h = 0;
    for (int i = 0; net && i < FETCHES && !h; i++) if (!a->fetches[i] && (a->fetches[i] = net->start(method, url, lines, line, body, size, stream))) h = i + 1;
    if (h) a->owned[h - 1] = foil_conf_owns(c, url) && foil_conf_permits(c, "net.stream"), a->looked[h - 1] = 0;
    memset(line, 0, sizeof line);
    return h;
}
static int n_http_start(wasm_exec_env_t e, const char *method, const char *url, const char *auth, const char *lines, const uint8_t *body, uint32_t size)
{
    return n_http_begin(e, method, url, auth, lines, body, size, false);
}
static int n_http_open(wasm_exec_env_t e, const char *method, const char *url, const char *auth, const char *lines, const uint8_t *body, uint32_t size)
{
    return n_http_begin(e, method, url, auth, lines, body, size, true);
}
static foil_fetch_t *fetch(const app_t *a, int h) { return h >= 1 && h <= FETCHES ? a->fetches[h - 1] : NULL; }
static int n_http_poll(wasm_exec_env_t e, int h, uint8_t *res, uint32_t res_size, uint8_t *body, uint32_t max)
{
    app_t *a = of(e);
    foil_fetch_t *f = fetch(a, h);
    foil_http_res_t out = {.state = FOIL_HTTP_ERROR};
    if (f) net->look(f, &out, body, max);
    if (f && a->owned[h - 1] && out.copied_len > a->looked[h - 1]) {
        a->looked[h - 1] = out.copied_len;
        hear(a, (const char *) body, (size_t) out.copied_len, out.copied_len == out.total_len);
    }
    memcpy(res, &out, res_size < sizeof out ? res_size : sizeof out);
    return out.state;
}
static void n_http_close(wasm_exec_env_t e, int h)
{
    app_t *a = of(e);
    foil_fetch_t *f = fetch(a, h);
    if (f) net->end(f), a->fetches[h - 1] = NULL;
}

/* "AA:BB:CC:DD:EE:FF" */
static int n_wol(wasm_exec_env_t e, const char *text)
{
    const foil_conf_t *c = conf_of(of(e));
    uint8_t mac[6];
    if (!c || !net || !foil_conf_permits(c, "net.wol") || strlen(text) != 17) return 0;
    for (int i = 0; i < 17; i++) {
        const char ch = text[i];
        const int v = ch >= '0' && ch <= '9' ? ch - '0' : (ch | 32) >= 'a' && (ch | 32) <= 'f' ? (ch | 32) - 'a' + 10 : -1;
        if (i % 3 == 2 ? ch != ':' : v < 0) return 0;
        if (i % 3 != 2) mac[i / 3] = (uint8_t) (i % 3 ? mac[i / 3] << 4 | v : v);
    }
    return net->wake(mac);
}

#define NATIVE(name, function, signature) {name, (void *) function, signature, NULL}
static NativeSymbol natives[] = {
    NATIVE("clip", n_clip, "(iiii)"),
    NATIVE("box", n_box, "(iiiiiii)"),
    NATIVE("frame", n_frame, "(iiiiiii)"),
    NATIVE("triangle", n_triangle, "(iiiiiii)"),
    NATIVE("line", n_line, "(iiiiii)"),
    NATIVE("arc", n_arc, "(iiiiiii)"),
    NATIVE("picture_open", n_picture_open, "($)i"),
    NATIVE("picture_ahead", n_picture_ahead, "($)i"),
    NATIVE("picture_close", n_picture_close, "(i)"),
    NATIVE("picture_frames", n_picture_frames, "(i)i"),
    NATIVE("picture_size", n_picture_size, "(i)i"),
    NATIVE("picture", n_picture, "(iiiiiii)"),
    NATIVE("letters_open", n_letters_open, "($)i"),
    NATIVE("letters_height", n_letters_height, "(i)i"),
    NATIVE("letters_width", n_letters_width, "(i$i)i"),
    NATIVE("text", n_text, "(i$iiii)"),
    NATIVE("data_size", n_data_size, "($)i"),
    NATIVE("data", n_data, "($*~)i"),
    NATIVE("tone", n_tone, "(iiii)"),
    NATIVE("sound", n_sound, "(i$ii)i"),
    NATIVE("sound_stop", n_sound_stop, "(i)"),
    NATIVE("sound_on", n_sound_on, "(i)i"),
    NATIVE("touch", n_touch, "()i"),
    NATIVE("pad", n_pad, "()i"),
    NATIVE("pad_profile", n_pad_profile, "(i*~)i"),
    NATIVE("dav_login", n_dav_login, "($$)i"),
    NATIVE("gallery", n_gallery, "(iiii)i"),
    NATIVE("gallery_name", n_gallery_name, "(i*~)i"),
    NATIVE("now", n_now, "()I"),
    NATIVE("ms", n_ms, "()i"),
    NATIVE("random", n_random, "()i"),
    NATIVE("keep", n_keep, "(*~)i"),
    NATIVE("kept", n_kept, "(*~)i"),
    NATIVE("note", n_note, "($)"),
    NATIVE("slot_info", n_slot_info, "(*~)i"),
    NATIVE("done", n_done, "()"),
    NATIVE("request_refresh", n_request_refresh, "(i)"),
    NATIVE("config_get", n_config_get, "($*~)i"),
    NATIVE("config_has_auth", n_config_has_auth, "($)i"),
    NATIVE("http_start", n_http_start, "($$$$*~)i"),
    NATIVE("http_open", n_http_open, "($$$$*~)i"),
    NATIVE("http_poll", n_http_poll, "(i*~*~)i"),
    NATIVE("http_close", n_http_close, "(i)"),
    NATIVE("wol", n_wol, "($)i"),
    NATIVE("stream_start", n_stream_start, "($)i"),
    NATIVE("stream_stop", n_stream_stop, "()"),
    NATIVE("stream_state", n_stream_state, "()i"),
};

/* ----------------------------------------------------------------------- app.json */

static bool lists(const char *array, const char *word)
{
    char text[16];
    for (const char *v = foil_json_first(array); v; v = foil_json_next(v)) if (foil_json_string(v, text, sizeof text) && !strcmp(text, word)) return true;
    return false;
}

bool foil_app_about(const char *path, foil_about_app_t *out)
{
    uint8_t head[12];
    uint16_t count = 0;
    piece_t p;
    memset(out, 0, sizeof *out);
    out->api = 1;
    out->round = true;
    FILE *f = fopen(path, "rb");
    const bool good = f && fread(head, 1, 12, f) == 12 && !memcmp(head, "FOILAPP1", 8);
    if (good) memcpy(&count, head + 8, 2);
    for (int i = 0; i < count && i < ABOUT_AMONG && fread(&p, sizeof p, 1, f) == 1; i++) {
        if (strncmp(p.name, "app.json", sizeof p.name)) continue;
        if (!p.size || p.size > FOIL_ABOUT_MAX || p.packed > p.size) break;
        foil_source_t from = {.file = f, .size = UINT32_MAX};
        uint8_t *data = take_once(&from, &p);
        char *text = foil_big_alloc(p.size + 1), word[16] = "";
        if (data && text) {
            memcpy(text, data, p.size);
            out->api = (int) foil_json_number(foil_json_member(text, "api"));
            foil_json_string(foil_json_member(text, "kind"), word, sizeof word);
            out->widget = !strcmp(word, "widget");
            foil_json_string(foil_json_member(text, "category"), word, sizeof word);
            out->shelf = foil_shelf_of(word);
            out->compact = lists(foil_json_member(text, "views"), "compact");
            const char *shapes = foil_json_member(text, "shapes");
            out->rect = lists(shapes, "rect");
            out->round = !out->rect || lists(shapes, "round");
            const long long every = foil_json_number(foil_json_member(text, "refresh_sec"));
            out->refresh_sec = every < 0 ? 0 : every > 86400 ? 86400 : (int) every;
            const char *name = foil_json_member(text, "name");
            if (!foil_json_string(name, out->name[0], sizeof out->name[0])) {
                foil_json_string(foil_json_member(name, "ko"), out->name[0], sizeof out->name[0]);
                foil_json_string(foil_json_member(name, "en"), out->name[1], sizeof out->name[1]);
            }
            for (int k = 0; k < 2; k++) if (!out->name[k][0]) memcpy(out->name[k], out->name[!k], sizeof out->name[k]);
        }
        foil_big_free(data);
        foil_big_free(text);
        break;
    }
    if (f) fclose(f);
    return good;
}

/* ----------------------------------------------------------------------- one program */

static void shut(app_t *a)
{
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (a->pad_editor) profiles_editing(false);
    if (a->viewer) gallery_close();
    if (a->dav) {
        volatile unsigned char *bytes=(volatile unsigned char *)a->dav;
        for (size_t i=0;i<sizeof *a->dav;i++) bytes[i]=0;
        foil_big_free(a->dav);
    }
#endif
    if (a->exec) wasm_runtime_destroy_exec_env(a->exec);
    if (a->instance) wasm_runtime_deinstantiate(a->instance);
    if (a->module) wasm_runtime_unload(a->module);
    /* It reads from the file that is closed here. */
    if (!a->is_card) foil_sounds_reset(), early_drop();
    if (!a->is_card && net && net->tune) net->tune_off();
    foil_big_free(a->heard);
    for (int i = 0; i < PICTURES; i++) foil_picture_close(a->pictures[i]);
    for (int i = 0; i < LETTERS; i++) foil_letters_close(a->letters[i]);
    foil_big_free(a->program);
    foil_big_free(a->pieces);
    foil_big_free(a->kept);
    for (int i = 0; i < FETCHES; i++) if (a->fetches[i]) net->end(a->fetches[i]);
    foil_conf_close(a->conf);
    foil_source_close(&a->file);
    const foil_slot_t slot = a->slot;
    memset(a, 0, sizeof *a);
    a->slot = slot;
}

static bool run(app_t *a, wasm_function_inst_t f)
{
    if (!f) return true;
#if WASM_ENABLE_INSTRUCTION_METERING != 0
    wasm_runtime_set_instruction_count_limit(a->exec, INSTRUCTIONS_MAX);
#endif
    if (wasm_runtime_call_wasm(a->exec, f, 0, NULL)) return true;
    snprintf(a->why, sizeof a->why, "%s", wasm_runtime_get_exception(a->instance));
    return false;
}

static wasm_function_inst_t export(const app_t *a, const char *name)
{
    wasm_function_inst_t f = wasm_runtime_lookup_function(a->instance, name);
    return f && !wasm_func_get_param_count(f, a->instance) && !wasm_func_get_result_count(f, a->instance) ? f : NULL;
}

static bool know_natives(void)
{
    static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
    static bool known;
    pthread_mutex_lock(&once);
    const bool good = known || (known = foil_wasm_natives(MODULE, natives, sizeof natives / sizeof *natives));
    pthread_mutex_unlock(&once);
    return good;
}

/* The rest of `a` says how. On failure the reason is in why. */
static bool begin(app_t *a, const char *path)
{
    foil_about_app_t about;
    const char *name = strrchr(path, '/');
    a->why[0] = 0;
    snprintf(a->name, sizeof a->name, "%s", name ? name + 1 : path);
    if (!foil_wasm_up() || !know_natives()) return snprintf(a->why, sizeof a->why, "Out of memory"), false;
    if (!foil_app_about(path, &about) || !open_pack(a, path)) return snprintf(a->why, sizeof a->why, "The app file could not be read"), false;
    if (about.api > FOIL_API) return snprintf(a->why, sizeof a->why, "This needs a newer system"), false;

    char why[128] = "";
    const piece_t *p = find(a, "app.wasm");
    if (p && p->size <= PROGRAM_MAX) a->program = take(a, p);
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (a->program && !a->is_card && !strcmp(a->name, "ImageViewer.foil")) {
        const foil_conf_t *c = conf_of(a);
        a->viewer = c && foil_conf_permits(c, "photos.read") && viewer_trusted(a->program, p->size);
    }
    if (a->program && !a->is_card && !strcmp(a->name, "PadProfiles.foil")) {
        const foil_conf_t *c = conf_of(a);
        a->pad_editor = c && foil_conf_permits(c, "pad.manage") && profiles_trusted(a->program, p->size);
    }
#endif
    if (a->program) a->module = wasm_runtime_load(a->program, p->size, why, sizeof why);
    if (a->module && foil_wasm_imports_only(a->module, MODULE)) a->instance = wasm_runtime_instantiate(a->module, WASM_STACK, 0, why, sizeof why);
    if (a->instance) a->exec = wasm_runtime_create_exec_env(a->instance, WASM_STACK);
    if (!a->exec || !(a->f_update = export(a, "update")) || !(a->f_draw = export(a, "draw"))) {
        (void) snprintf(a->why, sizeof a->why, "This app cannot run%s%s", why[0] ? ": " : "", why);
        return false;
    }
    a->f_resized = export(a, "resized");
    wasm_runtime_set_user_data(a->exec, a);
#if defined(CONFIG_IDF_TARGET_ESP32P4)
    if (a->pad_editor) profiles_editing(true);
#endif
    return run(a, export(a, "_initialize")) && run(a, export(a, "start"));
}

/* ------------------------------------------------------------------------ the glass */

/* What a program keeps while it is played goes to the disk beside it: flash can take a second, and
 * the pictures would wait for it. One at a time, and of the game's thread alone but for the writing. */
enum { APART_STACK = 6 * 1024 };
static struct {
    pthread_t thread;
    bool up, good;
    _Atomic bool over;
    char path[280];
    uint8_t *data;
    uint32_t size;
} apart;

static void *write_apart(void *ctx)
{
    apart.good = foil_write_file(apart.path, apart.data, apart.size);
    atomic_store(&apart.over, true);
    return ctx;
}

/* Nothing is being written any more. False when the last one failed. */
static bool settle(void)
{
    if (!apart.up) return true;
    pthread_join(apart.thread, NULL);
    apart.up = false;
    foil_big_free(apart.data);
    apart.data = NULL;
    return apart.good;
}

/* False when it could not begin, or the last one is still at it. */
static bool store_apart(const app_t *a)
{
    if (apart.up && !atomic_load(&apart.over)) return false;
    foil_sounds_ahead();
    settle();
    if (!(apart.data = foil_big_alloc(a->kept_size ? a->kept_size : 1))) return false;
    memcpy(apart.data, a->kept, a->kept_size);
    apart.size = a->kept_size;
    snprintf(apart.path, sizeof apart.path, "%s", a->kept_path);
    atomic_store(&apart.over, false);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, APART_STACK);
#endif
    apart.up = pthread_create(&apart.thread, &attr, write_apart, NULL) == 0;
    pthread_attr_destroy(&attr);
    if (apart.up) return true;
    foil_big_free(apart.data);
    apart.data = NULL;
    return false;
}

/* What the program had kept when it was opened, for the one who leaves it without saving. */
static struct { uint8_t *data; size_t size; bool known; } before;

static void app_close(void)
{
    settle(), shut(&front), foil_engine_rows = NULL;
    foil_big_free(before.data);
    memset(&before, 0, sizeof before);
}

/* A pause has written the sitting already, and so has each minute of it. */
static void app_forget(void)
{
    app_t *a = &front;
    settle();
    a->kept_dirty = false;
    if (!before.known || (before.size == a->kept_size && (!before.size || !memcmp(before.data, a->kept, before.size)))) return;
    if (before.size) foil_write_file(a->kept_path, before.data, before.size);
    else remove(a->kept_path);
}

static bool fail(void)
{
    if (front.instance && wasm_runtime_get_exception(front.instance)) foil_engine_fail("The app stopped: %s", front.why);
    else foil_engine_fail("%s", front.why);
    return false;
}

/* So that nothing that is read while it is played waits for the storage. A piece that is stored as it is is a sound:
 * these are read the moment they are heard, and a picture only when the scene changes. */
static void bring_in(app_t *a)
{
    foil_part_t *sounds = foil_big_alloc((size_t) a->piece_count * sizeof *sounds);
    int n = 0;
    for (int i = 0; sounds && i < a->piece_count; i++)
        if (a->pieces[i].packed == a->pieces[i].size) sounds[n++] = (foil_part_t) {.at = a->pieces[i].at, .size = a->pieces[i].size};
    foil_source_load(&a->file, sounds, n);
    foil_big_free(sounds);
}

static bool open_front(const char *path, const char *save)
{
    foil_sounds_reset();
    snprintf(front.kept_path, sizeof front.kept_path, "%s.disk", save);
    size_t size = 0;
    uint8_t *saved = foil_read_file(front.kept_path, KEPT_MAX, &size);
    if (saved && (front.kept = foil_big_alloc(KEPT_MAX)) != NULL) {
        memcpy(front.kept, saved, size);
        front.kept_size = (uint32_t) size;
    }
    /* A file that is there and could not be read is not taken for an empty one. */
    before.known = saved || access(front.kept_path, F_OK) != 0;
    before.data = saved;
    before.size = saved ? size : 0;
    if (begin(&front, path)) return bring_in(&front), true;
    fail();
    app_close();
    return false;
}

static bool app_open(const char *path, const char *save)
{
    front.slot = (foil_slot_t){.width = SIDE, .height = SIDE, .shape = FOIL_SHAPE_ROUND, .view = FOIL_VIEW_FULL, .safe_radius = SAFE_RADIUS};
    return open_front(path, save);
}

static void app_mix(int16_t *stereo, int frames)
{
    foil_sounds_mix(stereo, frames);
    if (net && net->tune) net->tune_mix(stereo, frames);
}

static struct { int count, drawn; int64_t update, draw, paint; } spent;
void foil_app_spent(int *update_us, int *draw_us, int *paint_us)
{
    *update_us = spent.count ? (int) (spent.update / spent.count) : 0;
    *draw_us = spent.drawn ? (int) (spent.draw / spent.drawn) : 0;
    *paint_us = spent.drawn ? (int) (spent.paint / spent.drawn) : 0;
    memset(&spent, 0, sizeof spent);
}

static int app_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    app_t *a = &front;
    if (!a->instance) return -1;
    a->input = *in;
    a->ticks++;
    if (a->moved && !run(a, a->f_resized)) return fail(), -1;
    a->moved = false;
    int64_t from = now_us();
    if (!run(a, a->f_update)) return fail(), -1;
    spent.update += now_us() - from, spent.count++;
    a->drew = a->marked = false;
    foil_engine_rows = NULL;
    if (fb) {
        memset(rows.from, 0xff, sizeof rows.from), memset(rows.to, 0, sizeof rows.to);
        a->canvas = (foil_canvas_t){fb, a->slot.width, a->slot.height, 0, 0, a->slot.width, a->slot.height};
        foil_sketch_begin(fb, a->slot.width, a->slot.height);
        from = now_us();
        const bool good = run(a, a->f_draw);
        const int64_t drew_at = now_us();
        foil_sketch_end();
        spent.draw += drew_at - from, spent.paint += now_us() - drew_at, spent.drawn++;
        a->canvas.px = NULL;
        if (!good) return fail(), -1;
        foil_engine_rows = a->slot.height <= FOIL_ROWS_MAX ? &rows : NULL;
    }
    if (apart.up && atomic_load(&apart.over) && !settle()) a->kept_dirty = true;
    if (a->kept_dirty && a->ticks % KEEP_EVERY == 0 && store_apart(a)) a->kept_dirty = false;
    /* 32000 / 30 is not whole. */
    const int frames = a->ticks % 3 ? 1067 : 1066;
    foil_sounds_feed();
    if (!audio) return 0;
    app_mix(audio, frames);
    return frames;
}

/* The program is asked to keep() what it wants before it is left. */
static bool app_store(bool spot)
{
    app_t *a = &front;
    if (!a->instance) return false;
    if (spot && !run(a, export(a, "leave"))) return fail();
    if (!settle()) a->kept_dirty = true;
    if (!a->kept_dirty) return true;
    if (!foil_write_file(a->kept_path, a->kept, a->kept_size)) return false;
    a->kept_dirty = false;
    return true;
}

static bool app_changed(void) { return front.drew; }
static bool app_resume(void) { return false; }

/* A page has only so many threads, and its speaker a longer ring of its own. */
#ifdef __EMSCRIPTEN__
#define MIX NULL
#else
#define MIX app_mix
#endif
#define ENGINE \
    .id = "app", .label = "App", .extensions = "foil", .frame_us = 33333, .uses_touch = true, .frame = app_frame, .mix = MIX, .changed = app_changed, \
    .store = app_store, .resume = app_resume, .forget = app_forget, .close = app_close
const foil_engine_t foil_engine_app = {ENGINE, .width = SIDE, .height = SIDE, .open = app_open};

/* The same over a whole glass with corners, whatever way that stands. */
static void glass_fit(int w, int h);
static bool glass_open(const char *path, const char *save) { return open_front(path, save); }
static foil_engine_t glass = {ENGINE, .width = 1024, .height = 600, .open = glass_open, .fit = glass_fit};

static void glass_fit(int w, int h)
{
    if (front.slot.width == w && front.slot.height == h && front.slot.shape == FOIL_SHAPE_RECT) return;
    glass.width = w;
    glass.height = h;
    /* A program lies beside the key or under it, as it likes; this keeps it clear of both. */
    front.slot = (foil_slot_t){.width = w, .height = h, .shape = FOIL_SHAPE_RECT, .view = FOIL_VIEW_FULL,
                               .safe_left = w > h ? KEY_SIDE : 0, .safe_top = w > h ? 0 : KEY_SIDE};
    front.moved = front.instance != NULL;
}

static bool has_corners;
void foil_app_has_corners(bool corners) { has_corners = corners; }
bool foil_app_is_foreign(const char *path)
{
    foil_about_app_t about;
    return !has_corners && foil_engine_for(path) == &foil_engine_app && foil_app_about(path, &about) && !about.round;
}

const foil_engine_t *foil_engine_of(const char *path)
{
    const foil_engine_t *e = foil_engine_for(path);
    foil_about_app_t about;
    if (e != &foil_engine_app) return e;
    return has_corners && foil_app_about(path, &about) && about.rect ? &glass : e;
}

/* ------------------------------------------------------------------- a card on the home */

static bool draw_card(app_t *a, uint16_t *px)
{
    a->canvas = (foil_canvas_t){px, a->slot.width, a->slot.height, 0, 0, a->slot.width, a->slot.height};
    const bool good = run(a, a->f_draw);
    a->canvas.px = NULL;
    return good;
}

bool foil_app_card(const char *path, const char *save, int w, int h, uint16_t *px, foil_card_state_t *state,
                   foil_card_answer_t *out, const _Atomic bool *give_up)
{
    app_t *a = foil_big_alloc(sizeof *a);
    memset(out, 0, sizeof *out);
    if (!a) return false;
    a->is_card = true;
    a->input.x = a->input.y = -1;
    a->slot = (foil_slot_t){.width = w, .height = h, .shape = FOIL_SHAPE_RECT, .view = FOIL_VIEW_COMPACT};
    if (!state->kept) {
        /* The first one begins with what the program kept when it had the glass. */
        size_t size = 0;
        snprintf(a->kept_path, sizeof a->kept_path, "%s.disk", save);
        uint8_t *saved = foil_read_file(a->kept_path, KEPT_MAX, &size);
        if (saved && (state->kept = foil_big_alloc(KEPT_MAX)) != NULL) {
            memcpy(state->kept, saved, size);
            state->kept_size = (uint32_t) size;
        }
        foil_big_free(saved);
    }
    a->kept = state->kept;
    a->kept_size = state->kept_size;
    a->give_up = give_up;
    const int64_t began = now_us();
    a->until = began + CARD_US;
    bool good = begin(a, path), shown = false;
    while (good) {
        a->ticks++;
        if (!(good = run(a, a->f_update))) break;
        if (a->done || a->ticks % CARD_DRAWS == 1) {
            shown = good = draw_card(a, px); /* half a picture is none */
            if (!good) break;
        }
        const int64_t now = now_us(), next = began + (int64_t) a->ticks * CARD_FRAME_US;
        if (a->done || now > a->until || *give_up) break;
        if (next > now) usleep((useconds_t) (next - now));
    }
    /* Out of time is no fault: what it drew by then stands. */
    const bool late = now_us() > a->until;
    if (good) {
        a->until = now_us() + 1000000;
        run(a, export(a, "leave"));
    } else {
        snprintf(out->why, sizeof out->why, "%s", a->why);
    }
    out->after_sec = a->after_sec;
    state->kept = a->kept;
    state->kept_size = a->kept_size;
    a->kept = NULL;
    shut(a);
    foil_big_free(a);
    return shown && (good || late) && !*give_up;
}
