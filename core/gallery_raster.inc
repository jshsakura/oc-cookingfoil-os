/* The single gallery worker owns the non-JPEG decoder. Use the LVGL-bundled
 * stb_image and cap live workspace including decompression and conversion. */
enum { RASTER_LIMIT = 6*1024*1024 };
static size_t raster_used;
typedef union { size_t size; uint64_t align; } raster_header_t;

static void *raster_alloc(size_t n)
{
    if (!n || n>RASTER_LIMIT-raster_used) return NULL;
    raster_header_t *p=foil_big_alloc(sizeof *p+n);
    if (!p) return NULL;
    raster_used+=n;
    p->size=n;
    return p+1;
}
static void raster_free(void *data)
{
    if (!data) return;
    raster_header_t *p=(raster_header_t *)data-1;
    raster_used-=p->size;
    foil_big_free(p);
}
static void *raster_resize(void *old,size_t n)
{
    void *p=raster_alloc(n);
    if (old && p) {
        size_t was=((raster_header_t *)old)[-1].size;
        memcpy(p,old,n<was?n:was);
        raster_free(old);
    }
    return p;
}
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 4096
#define STBI_MALLOC(n) raster_alloc(n)
#define STBI_FREE(p) raster_free(p)
#define STBI_REALLOC_SIZED(p,old,n) raster_resize(p,n)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "src/libs/gltf/stb_image/stb_image.h"
#pragma GCC diagnostic pop

typedef struct { FILE *file; bool eof; uint8_t prefix[33]; int replay; } raster_source_t;
static int raster_read(void *ctx,char *dest,int n)
{
    raster_source_t *s=ctx;
    if (s->eof || n<=0 || atomic_load(&gallery.cancel)) return 0;
    int cached=s->replay<n?s->replay:n;
    if (cached) {
        memcpy(dest,s->prefix+33-s->replay,cached);
        s->replay-=cached;
        n-=cached;
        dest+=cached;
        if (!n) return cached;
    }
    size_t got=packed_page?packed_read(dest,n):s->file?fread(dest,1,n,s->file):dav_read(remote,(uint8_t *)dest,n);
    if (got<(size_t)n) s->eof=true;
    return cached+(int)got;
}
static void raster_skip(void *ctx,int n)
{
    raster_source_t *s=ctx;
    if (n<0) { s->eof=true; return; }
    if (s->replay>=n) {s->replay-=n;return;}
    n-=s->replay;
    s->replay=0;
    if (packed_page) { if (packed_read(NULL,n)!=(size_t)n) s->eof=true; }
    else if (s->file) {
        if (fseek(s->file,n,SEEK_CUR)) s->eof=true;
    } else if (dav_read(remote,NULL,n)!=(size_t)n) s->eof=true;
}
static int raster_eof(void *ctx) { return ((raster_source_t *)ctx)->eof || atomic_load(&gallery.cancel); }

#ifdef ESP_PLATFORM
#include "gallery_png.inc"
#endif

static bool raster_decode(FILE *f,uint16_t *out,int w,int h)
{
    raster_source_t source={.file=f};
#ifdef ESP_PLATFORM
    uint8_t *head=source.prefix;
    if (!png_take(&source,head,33)) return false;
    if (!memcmp(head,"\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR",16) &&
        head[24]==8 && !head[28] && (head[25]==0 || head[25]==2 || head[25]==4 || head[25]==6) &&
        (uint64_t)png_word(head+16)*png_word(head+20)>700000)
        return png_rows(&source,head,out,w,h);
    source.replay=33;
#endif
    stbi_io_callbacks io={raster_read,raster_skip,raster_eof};
    int sw,sh,comp;
    uint8_t *data=stbi_load_from_callbacks(&io,&source,&sw,&sh,&comp,4);
    if (!data) return false;
    int dw=w,dh=h;
    if (sw*h>sh*w) dh=(sh*w+sw-1)/sw;
    else dw=(sw*h+sh-1)/sh;
    if (gallery.comic) gallery.decoded_height=dh;
    memset(out,0,(size_t)w*h*2);
    for (int y=0;y<dh;y++) {
        const uint8_t *row=data+(y*sh/dh)*sw*4;
        uint16_t *dst=out+(y+(h-dh)/2)*w+(w-dw)/2;
        for (int x=0;x<dw;x++) {
            const uint8_t *c=row+4*(x*sw/dw);
            int a=c[3];
            dst[x]=((c[0]*a/255)>>3)<<11 | ((c[1]*a/255)>>2)<<5 | ((c[2]*a/255)>>3);
        }
    }
    stbi_image_free(data);
    return true;
}
