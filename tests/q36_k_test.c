#include "q36_k.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    foil_pad_t pad={0};
    assert(!q36_add_x(&pad,"ShanWan Q36 Pro",0,2));
    assert(!q36_add_x(&pad,"Q36 Pro for KM",0,3));
    assert(q36_add_x(&pad,"Q36 Pro for KM",0,2));
    uint8_t click[]={1,0,0,0},move[]={0,255,60,1};
    assert(foil_pad_hear(&pad,0,2,click,4)==FOIL_HOLD_NORTH);
    assert(pad.said==(FOIL_KEY_BUTTON|4) && pad.says==1);
    assert(!foil_pad_hear(&pad,0,2,move,4));
    assert(foil_pad_assign(pad.key,&pad.keys,pad.said,FOIL_HOLD_EAST));
    assert(foil_pad_hear(&pad,0,2,click,4)==FOIL_HOLD_EAST);
    assert(!q36_add_x(&pad,"Q36 Pro for KM",0,2));
    puts("PASS: KM X, motion, model guard and reassignment");
}
