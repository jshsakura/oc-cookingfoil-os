/* Large non-interlaced comics. Keep the DEFLATE history, two scanlines
 * and a short input buffer in PSRAM, never a full RGBA source bitmap. */
#include "miniz.h"
static uint32_t png_word(const uint8_t *p)
{
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static bool png_take(raster_source_t *s,uint8_t *p,int n)
{
    return raster_read(s,(char *)p,n)==n;
}
static int png_predict(int l,int u,int ul)
{
    int a=abs(u-ul),b=abs(l-ul),c=abs(l+u-2*ul);
    return a<=b && a<=c?l:b<=c?u:ul;
}
static bool png_rows(raster_source_t *s,const uint8_t *header,uint16_t *out,int w,int h)
{
    unsigned sw=png_word(header+16),sh=png_word(header+20);
    if (!sw || !sh || sw>4096 || sh>4096 || header[26] || header[27]) return false;
    int channels=header[25]==0?1:header[25]==2?3:header[25]==4?2:4;
    int stride=sw*channels+1, dw=w,dh=h;
    if (sw*h>sh*w) dh=(sh*w+sw-1)/sw;
    else dw=(sw*h+sh-1)/sh;
    if (gallery.comic) gallery.decoded_height=dh;
    memset(out,0,(size_t)w*h*2);
    tinfl_decompressor *t=foil_big_alloc(sizeof *t);
    uint8_t *buf=foil_big_alloc(32768+4096+stride*2);
    bool ok=false;
    if (!t || !buf) goto done;
    tinfl_init(t);
    uint8_t *input=buf+32768,*row=input+4096,*prev=row+stride;
    memset(prev,0,stride);
    int offset=0,used=0,y=0;
    unsigned sy=0;
    for (int chunk=0;chunk<8192;chunk++) {
        uint8_t head[8];
        if (!png_take(s,head,8)) break;
        uint32_t left=png_word(head);
        if (left>(32u<<20) || !memcmp(head+4,"IEND",4)) break;
        bool data=!memcmp(head+4,"IDAT",4);
        while (left) {
            unsigned n=left>4096?4096:left;
            if (!png_take(s,input,n)) goto done;
            left-=n;
            if (!data) continue;
            unsigned at=0;
            for (;;) {
                size_t in=n-at,produced=32768-offset;
                tinfl_status rc=tinfl_decompress(t,input+at,&in,buf,buf+offset,&produced,
                    TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_HAS_MORE_INPUT);
                if (rc<0 || atomic_load(&gallery.cancel)) goto done;
                at+=in;
                for (size_t k=0;k<produced;k++) {
                    row[used++]=buf[offset+k];
                    if (used!=stride) continue;
                    if (sy>=sh || row[0]>4) goto done;
                    for (int i=1;i<stride;i++) {
                        int l=i>channels?row[i-channels]:0,u=prev[i],ul=i>channels?prev[i-channels]:0;
                        row[i]+=row[0]==1?l:row[0]==2?u:row[0]==3?(l+u)/2:row[0]==4?png_predict(l,u,ul):0;
                    }
                    while (y<dh && (unsigned)y*sh/dh==sy) {
                        uint16_t *dst=out+(y+(h-dh)/2)*w+(w-dw)/2;
                        for (int x=0;x<dw;x++) {
                            const uint8_t *p=row+1+(x*sw/dw)*channels;
                            int a=channels%2?255:p[channels-1];
                            int r=p[0],g=channels>2?p[1]:r,b=channels>2?p[2]:r;
                            dst[x]=((r*a/255)>>3)<<11 | ((g*a/255)>>2)<<5 | ((b*a/255)>>3);
                        }
                        y++;
                    }
                    uint8_t *tmp=prev;prev=row;row=tmp;
                    used=0;sy++;
                }
                offset=(offset+produced)&32767;
                if (rc==TINFL_STATUS_DONE) { ok=sy==sh && !used && y==dh; goto done; }
                if (rc==TINFL_STATUS_NEEDS_MORE_INPUT && at==n) break;
                if (!in && !produced) goto done;
            }
        }
        if (!png_take(s,head,4)) break;
    }
done:
    foil_big_free(buf);
    foil_big_free(t);
    return ok;
}
