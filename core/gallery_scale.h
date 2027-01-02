#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Linear interpolation in RGB565, separating the three lanes before
 * weighting. During a drag the caller can use a single nearest sample. */
static inline uint16_t gallery_mix(uint16_t a,uint16_t b,int t)
{
    if(!t || a==b) return a;
    unsigned x=((unsigned)a|((unsigned)a<<16))&0x07e0f81fu;
    unsigned y=((unsigned)b|((unsigned)b<<16))&0x07e0f81fu;
    unsigned r=((x*(32u-t)+y*t)>>5)&0x07e0f81fu;
    return (uint16_t)(r|(r>>16));
}
static inline void gallery_scale_row(uint16_t *dst,const uint16_t *src,int left,int right,
                                     int x,int y,int zoom,bool rotated,bool fast)
{
    int sy=y/zoom, fy=(y%zoom)*32/zoom;
    int down=sy==599?0:rotated?1:1024;
    int step=rotated?-600:1;
    const uint16_t *row=src+(rotated?1023*600+sy:sy*1024);
    for(int col=left;col<right;col++) {
        int sx=(x+col)/zoom;
        const uint16_t *p=row+sx*step;
        if (fast) {dst[col]=*p;continue;}
        int fx=(x+col)%zoom*32/zoom;
        int next=sx==1023?0:step;
        dst[col]=gallery_mix(gallery_mix(p[0],p[next],fx),
                             gallery_mix(p[down],p[down+next],fx),fy);
    }
}
