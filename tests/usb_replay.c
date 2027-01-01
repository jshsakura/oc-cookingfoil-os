/* Replay host diagnostic IN lines with the real CookingFoil mapping. */
#include "usb_decode.h"
#include <stdio.h>
#include <string.h>
int main(void) {
    char line[256],hex[41];
    unsigned tick,stick=0,held=0,total=0,mask=0;
    while(fgets(line,sizeof line,stdin)) {
        if(!strncmp(line,"CLOSED",6)) {stick=held=0; continue;}
        if(sscanf(line,"IN %u 20 %40s",&tick,hex)!=2 || strlen(hex)!=40) continue;
        uint8_t b[20];
        for(int i=0;i<20;i++) {
            unsigned v;
            if(sscanf(hex+2*i,"%2x",&v)!=1) return 2;
            b[i]=v;
        }
        unsigned next=usb_y04(b,20,&stick,held);
        if(next!=held) printf("%u %04x %04x\n",tick,next,(unsigned)foil_pad_game(next));
        total++;
        mask|=next;
        held=next;
    }
    printf("reports=%u union=%04x last=%04x\n",total,mask,held);
    return (total==0 || held || (mask&0x3fff)!=0x3fff);
}