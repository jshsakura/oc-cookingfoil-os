#include "photo.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifdef ESP_PLATFORM
#include "esp_pthread.h"
#include "esp_heap_caps.h"
#endif

#include "engine.h"
#include "port.h"
#include "src/libs/tjpgd/tjpgd.h"

enum { ROOM = 16 * 1024 };
#ifdef FOIL_TABLET
enum { FILES = 300, NAME = 100, STACK = 6144 };
#define FILE_MOST (8u << 20)
#define STAYS_US (25 * 1000000ll)
#define WANTED_US (3 * 1000000ll)
#endif

/* ------------------------------------------------------------------ unpacking */

typedef struct {
    const uint8_t *data;
    size_t size, at;
    uint16_t *sum; /* three for every cell of `by` x `by` dots */
    unsigned by, wide, high;
} jpeg_t;

static size_t jpeg_in(JDEC *jd, uint8_t *to, size_t size)
{
    jpeg_t *j = jd->device;
    if (size > j->size - j->at) size = j->size - j->at;
    if (to) memcpy(to, j->data + j->at, size);
    j->at += size;
    return size;
}

static int jpeg_out(JDEC *jd, void *pixels, JRECT *r)
{
    jpeg_t *j = jd->device;
    const uint8_t *from = pixels;
    for (unsigned y = r->top; y <= r->bottom; y++) {
        const unsigned row = y / j->by;
        for (unsigned x = r->left; x <= r->right; x++, from += 3) {
            const unsigned cell = x / j->by;
            if (row >= j->high || cell >= j->wide) continue;
            uint16_t *to = j->sum + ((size_t) row * j->wide + cell) * 3;
            /* LVGL's copy of the reader writes blue first. */
            to[0] = (uint16_t) (to[0] + from[2]), to[1] = (uint16_t) (to[1] + from[1]), to[2] = (uint16_t) (to[2] + from[0]);
        }
    }
    return 1;
}

/* How it was held, 1 to 8 as Exif tells it: 3 is upside down, 6 and 8 lie on a side. The rest are taken for upright. */
static int held(const uint8_t *d, size_t size)
{
    for (size_t at = 2; at + 4 < size && d[at] == 0xff && d[at + 1] != 0xda;) {
        const size_t n = (size_t) d[at + 2] << 8 | d[at + 3];
        if (d[at + 1] == 0xe1 && n >= 24 && at + 2 + n <= size && !memcmp(d + at + 4, "Exif\0", 6)) {
            const uint8_t *e = d + at + 10;
            const size_t all = n - 8;
            const bool little = e[0] == 'I';
#define TWO(p) (little ? (unsigned) ((p)[0] | (p)[1] << 8) : (unsigned) ((p)[0] << 8 | (p)[1]))
            const size_t dir = little ? (size_t) e[4] | (size_t) e[5] << 8 | (size_t) e[6] << 16 : (size_t) e[7] | (size_t) e[6] << 8 | (size_t) e[5] << 16;
            if (dir > all - 2) return 1;
            const unsigned count = TWO(e + dir);
            for (unsigned i = 0; i < count && dir + 2 + (i + 1) * 12 <= all; i++) {
                const uint8_t *tag = e + dir + 2 + i * 12;
                if (TWO(tag) == 0x0112) return (int) TWO(tag + 8);
            }
#undef TWO
            return 1;
        }
        at += 2 + n;
    }
    return 1;
}

bool foil_photo_unpack(const uint8_t *data, size_t size, int w, int h, uint16_t *out)
{
    JDEC jd;
    jpeg_t j = {.data = data, .size = size};
    bool good = false;
    void *room = foil_big_alloc(ROOM);
    if (!room || size < 4 || w < 1 || h < 1 || jd_prepare(&jd, jpeg_in, room, ROOM, &j) != JDR_OK || !jd.width || !jd.height) {
        foil_big_free(room);
        return false;
    }
    const int way = held(data, size);
    const bool is_side = way == 6 || way == 8;
    /* The frame as the stored picture sees it. */
    const unsigned fw = (unsigned) (is_side ? h : w), fh = (unsigned) (is_side ? w : h);
    j.by = jd.width / fw < jd.height / fh ? jd.width / fw : jd.height / fh;
    j.by = j.by < 1 ? 1 : j.by > 16 ? 16 : j.by; /* sixteen of a side is as much as a sum holds */
    j.wide = jd.width / j.by, j.high = jd.height / j.by;
    const size_t bytes = (size_t) j.wide * j.high * 6;
    if (bytes <= (12u << 20) && (j.sum = foil_big_alloc(bytes))) {
        memset(j.sum, 0, bytes);
        good = jd_decomp(&jd, jpeg_out, 0) == JDR_OK;
    }
    foil_big_free(room);
    if (good) {
        /* The same scale both ways, the larger of the two, and the middle of what is left over. */
        const float across = (float) j.wide / (float) fw, down = (float) j.high / (float) fh, step = across < down ? across : down;
        const float left = ((float) j.wide - step * (float) fw) / 2, top = ((float) j.high - step * (float) fh) / 2, full = 1.0f / (float) (j.by * j.by);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const int sx = way == 6 ? y : way == 8 ? h - 1 - y : way == 3 ? w - 1 - x : x, sy = way == 6 ? w - 1 - x : way == 8 ? x : way == 3 ? h - 1 - y : y;
                float u = left + ((float) sx + 0.5f) * step - 0.5f, v = top + ((float) sy + 0.5f) * step - 0.5f;
                u = u < 0 ? 0 : u, v = v < 0 ? 0 : v;
                const unsigned iu = (unsigned) u, iv = (unsigned) v, u1 = iu + 1 < j.wide ? iu + 1 : j.wide - 1, v1 = iv + 1 < j.high ? iv + 1 : j.high - 1;
                const unsigned u0 = iu < j.wide ? iu : j.wide - 1, v0 = iv < j.high ? iv : j.high - 1;
                const float a = u - (float) iu, b = v - (float) iv;
                const uint16_t *p = j.sum + ((size_t) v0 * j.wide + u0) * 3, *q = j.sum + ((size_t) v0 * j.wide + u1) * 3,
                               *r = j.sum + ((size_t) v1 * j.wide + u0) * 3, *s = j.sum + ((size_t) v1 * j.wide + u1) * 3;
                int c[3];
                for (int i = 0; i < 3; i++) {
                    c[i] = (int) ((((float) p[i] * (1 - a) + (float) q[i] * a) * (1 - b) + ((float) r[i] * (1 - a) + (float) s[i] * a) * b) * full);
                }
                out[y * w + x] = (uint16_t) ((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
            }
        }
    }
    foil_big_free(j.sum);
    return good;
}

#ifdef FOIL_TABLET
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
#include "gallery.inc"
#endif
/* ------------------------------------------------------------------ one after another */

static struct {
    char dir[512];
    char (*name)[NAME];
    int count, at; /* the thread's while it works */
    int w, h;
    uint16_t *shown, *next;
    int shown_w, shown_h, next_w, next_h;
    int64_t wanted_at, came_at;
    bool is_known, is_asked;
    int seen, reveal_rows, transition;
    char last[NAME];
} photo;
static _Atomic bool busy, ready;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
#include "gallery_frame.inc"
#endif

static void folder(char *out, size_t size) { snprintf(out, size, "%s/photos", port_bulk_dir()); }

static void look(void)
{
    char *dir=photo.dir;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
    if (!album_path(dir,sizeof photo.dir))
#endif
    {
        folder(dir,sizeof photo.dir);
#ifdef _WIN32
        _mkdir(dir);
#else
        mkdir(dir,0775);
#endif
    }
    if (!photo.name) photo.name = foil_big_alloc(FILES * NAME);
    photo.count = 0;
    DIR *d = photo.name ? opendir(dir) : NULL;
    for (struct dirent *e; d && photo.count < FILES && (e = readdir(d)) != NULL;) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || e->d_name[0] == '.' || strlen(e->d_name) >= NAME || (strcasecmp(dot, ".jpg") && strcasecmp(dot, ".jpeg"))) continue;
        strcpy(photo.name[photo.count++], e->d_name);
    }
    if (d) closedir(d);
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
    if (photo.count>1) qsort(photo.name,photo.count,NAME,by_name);
    if (album_random) {
        uint32_t seed=(uint32_t)port_us();
        for (int i=photo.count-1;i>0;i--) {
            seed=seed*1664525u+1013904223u;
            int j=seed%(i+1);
            if (i==j) continue;
            char tmp[NAME];
            strcpy(tmp,photo.name[i]);
            memmove(photo.name[i],photo.name[j],NAME);
            strcpy(photo.name[j],tmp);
        }
        if (photo.count>1 && !strcmp(photo.name[0],photo.last)) {
            strcpy(photo.name[0],photo.name[1]);
            strcpy(photo.name[1],photo.last);
        }
    }
#endif
}

static void *work(void *unused)
{
    char path[640];
    (void) unused;
    /* New ones are found when all were shown. */
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
    if(folders) {
        int mode=frame_mode;
        album_seconds=(int[]){25,5,10,60}[mode&3];
        album_random=(mode&4)!=0;
        album_effect=mode>>3;
        if(!photo.is_known || photo.at>=total_frames)frame_shuffle(),photo.at=0;
        photo.count=total_frames;
    } else
#endif
    if (!photo.is_known || photo.at >= photo.count) look(), photo.at = 0;
    uint16_t *out = photo.count ? foil_big_alloc((size_t) photo.w * (size_t) photo.h * 2) : NULL;
    bool good = false;
    for (int tries = 0; out && !good && tries < photo.count; tries++) {
        size_t size = 0;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
        if(folders){
            if(tries>=3 || photo.at>=total_frames)break;
            uint8_t *data=frame_read(frame_order[photo.at++],&size);
            good=data && foil_photo_unpack(data,size,photo.w,photo.h,out);
            foil_big_free(data);
            continue;
        }
#endif
        snprintf(path,sizeof path,"%s/%s",photo.dir, photo.name[photo.at++ % photo.count]);
        uint8_t *data = foil_read_file(path, FILE_MOST, &size);
        good = data && foil_photo_unpack(data, size, photo.w, photo.h, out);
        if (good) strcpy(photo.last,photo.name[(photo.at-1)%photo.count]);
        foil_big_free(data);
    }
    if (!good) foil_big_free(out), out = NULL;
    photo.next = out, photo.next_w = photo.w, photo.next_h = photo.h;
    atomic_store(&ready, true);
    return NULL;
}

void foil_photo_want(int w, int h)
{
    photo.wanted_at = port_us();
    if (atomic_load(&busy)) return;
    if (photo.w != w || photo.h != h) photo.is_asked = true;
    photo.w = w, photo.h = h;
}
const uint16_t *foil_photo(int w, int h) { return photo.shown && photo.shown_w == w && photo.shown_h == h ? photo.shown : NULL; }
int foil_photo_count(void) { return photo.is_known ? photo.shown ? photo.count : 0 : -1; }
void foil_photo_next(void) { photo.is_asked = true; }
int foil_photo_seen(void) { return photo.seen; }

void foil_photo_tick(void)
{
    const int64_t now = port_us();
    if (atomic_load(&ready)) {
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
        /* Reuse both decode buffers. Copy each row once over 600 ms. */
        if (album_effect!=3 && photo.next && photo.shown && photo.shown_w==photo.next_w &&
            photo.shown_h==photo.next_h && !atomic_load(&album_changed) &&
            now-photo.wanted_at<WANTED_US && !photo.is_asked) {
            if (!photo.reveal_rows) {
                photo.came_at=now;
                if (album_effect==6) {
                    int next=(int)((uint64_t)now%5);
                    if (next>=3) next++;
                    if (photo.transition==next) next=next==5?0:next==2?4:next+1;
                    photo.transition=next;
                } else photo.transition=album_effect;
            }
            const int effect=photo.transition;
            const int extent=effect>=7?16:effect>=4?photo.shown_w:photo.shown_h;
            int64_t elapsed=now-photo.came_at;
            if (elapsed<600000) {
                int t=(int)(elapsed/600);
                int rows=1+(int)((int64_t)(extent-1)*t*t*(3000-2*t)/1000000000);
                if (rows>photo.reveal_rows) {
                    int old=photo.reveal_rows;
                    if (effect>=7) {
                        int alpha=32*(rows-old)/(16-old);
                        for(int y=0;y<photo.shown_h;y++)for(int x=0;x<photo.shown_w;x++){
                            int k=y*photo.shown_w+x;
                            if(effect==8) {
                                if((int)(((unsigned)k*2654435761u)>>28)<rows)photo.shown[k]=photo.next[k];
                            }else{
                                int j=k;
                                if(effect==9){
                                    int u=x+(photo.shown_w-x)*(16-rows)/128;
                                    int v=y+(photo.shown_h/2-y)*(16-rows)/128;
                                    j=v*photo.shown_w+u;
                                }
                                unsigned a=photo.shown[k],b=photo.next[j];
                                unsigned rb=((a&0xf81f)*(32-alpha)+(b&0xf81f)*alpha)>>5;
                                unsigned g=((a&0x07e0)*(32-alpha)+(b&0x07e0)*alpha)>>5;
                                photo.shown[k]=(uint16_t)((rb&0xf81f)|(g&0x07e0));
                            }
                        }
                    } else if (effect>=4) {
                        int x=effect==4?old:extent-rows;
                        for (int y=0;y<photo.shown_h;y++) {
                            size_t start=(size_t)y*extent+x;
                            memcpy(photo.shown+start,photo.next+start,(rows-old)*sizeof *photo.shown);
                        }
                    } else {
                    int top=effect==1?extent-rows:effect==2?(extent-rows)/2:0;
                    int previous=effect==1?extent-old:effect==2?(extent-old)/2:0;
                    size_t start=(size_t)top*photo.shown_w;
                    size_t stride=photo.shown_w*sizeof *photo.shown;
                    if (previous>top)
                        memcpy(photo.shown+start,photo.next+start,(previous-top)*stride);
                    start=(size_t)(previous+old)*photo.shown_w;
                    if (top+rows>previous+old)
                        memcpy(photo.shown+start,photo.next+start,(top+rows-previous-old)*stride);
                    }
                    photo.reveal_rows=rows;
                    photo.seen++;
                }
                return;
            }
        }
        photo.reveal_rows=0;
#endif
        atomic_store(&ready, false);
        atomic_store(&busy, false);
        foil_big_free(photo.shown);
        photo.shown = photo.next, photo.shown_w = photo.next_w, photo.shown_h = photo.next_h;
        photo.next = NULL;
        photo.is_known = true;
        photo.came_at = now;
        photo.seen++;
    }
    const bool is_wanted = photo.wanted_at && now - photo.wanted_at < WANTED_US;
    if (atomic_load(&busy)) return;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
    if (atomic_exchange(&album_changed,false)) {
        photo.is_known=false;
        foil_big_free(photo.shown);
        photo.shown=NULL;
        photo.seen++;
    }
#endif
    if (!is_wanted) {
        /* Nobody looks: the room is given back. */
        if (photo.shown) foil_big_free(photo.shown), photo.shown = NULL, photo.is_known = false, photo.seen++;
        return;
    }
    int64_t interval=STAYS_US;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
    interval=album_seconds*1000000ll;
#endif
    if (photo.is_known && !photo.is_asked && now - photo.came_at < (photo.count > 1 || !photo.shown ? interval : INT64_MAX)) return;
    photo.is_asked = false;
    atomic_store(&busy, true);
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    int stack=STACK;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(GALLERY_TEST)
    if(folders)stack=16384;
#endif
    pthread_attr_setstacksize(&attr, stack);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
#ifdef ESP_PLATFORM
    /* Behind everything that somebody waits for. */
    esp_pthread_cfg_t was, mine = esp_pthread_get_default_config();
    const bool had = esp_pthread_get_cfg(&was) == ESP_OK;
    mine.prio = 1;
    mine.stack_size = stack;
    mine.thread_name = "photo";
    esp_pthread_set_cfg(&mine);
#endif
    if (pthread_create(&thread, &attr, work, NULL) != 0) atomic_store(&busy, false), photo.came_at = now;
#ifdef ESP_PLATFORM
    if (had) esp_pthread_set_cfg(&was);
    else mine = esp_pthread_get_default_config(), esp_pthread_set_cfg(&mine);
#endif
    pthread_attr_destroy(&attr);
}
#endif
