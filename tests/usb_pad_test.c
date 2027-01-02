#include "usb_decode.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    uint8_t rpt[20]={0,20};
    unsigned stick=0;
    for(unsigned b=0;b<65536;b++) {
        rpt[2]=b; rpt[3]=b>>8;
        unsigned h=usb_y04(rpt,20,&stick,0,0);
        assert((h&15)==(b&15));
        assert((h&0xf0)==((b>>8)&0xf0));
        assert((h&0x300)==(b&0x300));
        assert(!!(h&FOIL_HOLD_START)==!!(b&16));
        assert(!!(h&FOIL_HOLD_SELECT)==!!(b&32));
        assert(!!(h&FOIL_HOLD_HOME)==!!(b&1024));
    }
    rpt[2]=rpt[3]=0;
    rpt[4]=255; rpt[5]=30;
    assert(usb_y04(rpt,20,&stick,0,0)==FOIL_HOLD_L2);
    rpt[4]=30; rpt[5]=255;
    assert(usb_y04(rpt,20,&stick,0,0)==FOIL_HOLD_R2);
    rpt[5]=0;
    assert(usb_y04(rpt,3,&stick,16,0)==16);
    rpt[7]=64;rpt[9]=128;
    assert(usb_y04(rpt,20,&stick,0,0)==10);
    rpt[7]=40;rpt[9]=0;
    assert(usb_y04(rpt,20,&stick,0,0)==8);
    rpt[7]=12;
    assert(!usb_y04(rpt,20,&stick,0,0));
    rpt[7]=48;
    assert(!usb_y04(rpt,20,&stick,0,60));
    assert(usb_y04(rpt,20,&stick,0,30)==FOIL_HOLD_RIGHT);
    rpt[7]=29;
    assert(usb_y04(rpt,20,&stick,0,30)==FOIL_HOLD_RIGHT);
    rpt[7]=24;
    assert(!usb_y04(rpt,20,&stick,0,30));
    uint8_t desc[]={5,1,9,5,0xa1,1,0x85,7,5,9,0x19,1,0x29,8,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,0xc0};
    foil_pad_t pad={0};
    assert(usb_game_descriptor(desc,sizeof desc));
    assert(foil_pad_learn(&pad,0,desc,sizeof desc));
    uint8_t val=1;
    assert(foil_pad_hear(&pad,0,7,&val,1)==FOIL_HOLD_SOUTH);
    val=0;
    assert(!foil_pad_hear(&pad,0,7,&val,1));
    desc[3]=6;
    assert(!usb_game_descriptor(desc,sizeof desc));
    assert(!usb_game_descriptor(desc,1));
    puts("PASS: 65536 masks, triggers, stick hysteresis and HID filters");
}
