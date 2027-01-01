#include "q36_k.h"
#include <stdio.h>
int main(void) {
    foil_pad_t pad={0};
    if (!q36_add_x(&pad,"Q36 Pro for KM",0,2)) return 1;
    unsigned n=0, down=0, up=0, motion=0, before=0, raw;
    while (scanf("%8x",&raw)==1) {
        uint8_t r[]={raw>>24,raw>>16,raw>>8,raw};
        unsigned h=foil_pad_hear(&pad,0,2,r,sizeof r);
        if(h!=((r[0]&1)?FOIL_HOLD_NORTH:0)) return 2;
        if(!before && h) down++;
        if(before && !h) up++;
        if(!h && (raw&0xffffff)) motion++;
        before=h;
        n++;
    }
    printf("KM reports=%u presses=%u releases=%u motion_without_X=%u learns=%u\n",n,down,up,motion,(unsigned)pad.says);
    return (!down || down!=up || pad.says!=down || !motion);
}