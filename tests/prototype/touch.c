/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "fpv_controls.h"
#include "fpv_touch.h"
static int settle(fpv_keys_t *s,unsigned raw,uint32_t at) {
    assert(fpv_keys_poll(s,raw,at)==FPV_KEY_NONE);
    return fpv_keys_poll(s,raw,at+30);
}
int main(void) {
    uint16_t x=9,y=9;
    uint8_t r[9]={0};
    assert(!fpv_touch_point(r,&x,&y)); // no contact
    r[3]=1;r[4]=0x34;r[5]=0x21;r[7]=0x10;r[8]=0x10; // press, x=0x034, y=0x121
    assert(fpv_touch_point(r,&x,&y)&&x==52&&y==289);
    r[8]=0x20;assert(fpv_touch_point(r,&x,&y)); // hold
    r[8]=0x00;assert(!fpv_touch_point(r,&x,&y)); // lifted
    r[8]=0x10;r[3]=6;assert(!fpv_touch_point(r,&x,&y)); // impossible contact count
    r[3]=1;r[7]=0x11;assert(!fpv_touch_point(r,&x,&y)); // x=308 is off the 240-wide glass
    r[7]=0x20;r[5]=0;assert(!fpv_touch_point(r,&x,&y)); // y=512 is off the 320-long glass
    r[7]=0x10;r[5]=0x3f;assert(fpv_touch_point(r,&x,&y)&&y==319);
    // Thirds of the long axis, and the same finger position after a half turn.
    assert(fpv_touch_zone(0,false)==FPV_ZONE_LEFT&&fpv_touch_zone(106,false)==FPV_ZONE_LEFT);
    assert(fpv_touch_zone(107,false)==FPV_ZONE_MIDDLE&&fpv_touch_zone(212,false)==FPV_ZONE_MIDDLE);
    assert(fpv_touch_zone(213,false)==FPV_ZONE_RIGHT&&fpv_touch_zone(319,false)==FPV_ZONE_RIGHT);
    assert(fpv_touch_zone(0,true)==FPV_ZONE_RIGHT&&fpv_touch_zone(319,true)==FPV_ZONE_LEFT);
    assert(fpv_touch_zone(160,true)==FPV_ZONE_MIDDLE);
    // Zones drive the same gestures as the LCD-2.73 keys.
    assert(fpv_touch_keys(FPV_ZONE_NONE,1)==7&&fpv_touch_keys(FPV_ZONE_LEFT,1)==6);
    assert(fpv_touch_keys(FPV_ZONE_RIGHT,1)==5&&fpv_touch_keys(FPV_ZONE_MIDDLE,1)==7);
    assert(fpv_touch_keys(FPV_ZONE_NONE,0)==3);
    fpv_keys_t s=FPV_KEYS_INITIALIZER;
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_LEFT,1),100)==0);
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_NONE,1),200)==FPV_KEY_PREV);
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_RIGHT,1),300)==0);
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_NONE,1),400)==FPV_KEY_NEXT);
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_LEFT,1),500)==0);
    assert(fpv_keys_poll(&s,fpv_touch_keys(FPV_ZONE_LEFT,1),1730)==FPV_KEY_SCAN);
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_NONE,1),1800)==0);
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_NONE,0),1900)==0); // BOOT
    assert(settle(&s,fpv_touch_keys(FPV_ZONE_NONE,1),2000)==FPV_KEY_SNAP);
    puts("PASS touch report parsing, bounds, zones in both directions and zone gestures");
    return 0;
}
