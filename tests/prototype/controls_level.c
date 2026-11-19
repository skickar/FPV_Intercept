/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include "fpv_controls.h"
#include "fpv_level.h"
static int settle(fpv_keys_t *s,unsigned raw,uint32_t at) {
    assert(fpv_keys_poll(s,raw,at)==FPV_KEY_NONE);
    return fpv_keys_poll(s,raw,at+30);
}
static uint32_t pack(int i,int q) {return ((uint32_t)i&1023)|(((uint32_t)q&1023)<<10)|0xfff00000;}
int main(void) {
    fpv_keys_t s=FPV_KEYS_INITIALIZER;
    assert(settle(&s,3,100)==0); // BOOT held, not a save yet
    assert(fpv_keys_poll(&s,3,199)==0);
    assert(settle(&s,7,240)==FPV_KEY_SNAP);
    assert(settle(&s,3,400)==0);
    assert(fpv_keys_poll(&s,3,1629)==0);
    assert(fpv_keys_poll(&s,3,1630)==FPV_KEY_AUTO);
    assert(fpv_keys_poll(&s,3,3000)==0); // no repeated toggles
    assert(settle(&s,7,3100)==0); // long release cannot save
    assert(settle(&s,6,4000)==0);
    assert(settle(&s,7,4100)==FPV_KEY_PREV);
    assert(settle(&s,5,4200)==0);
    assert(settle(&s,7,4300)==FPV_KEY_NEXT);
    assert(settle(&s,6,4400)==0);
    assert(fpv_keys_poll(&s,6,5630)==FPV_KEY_SCAN);
    assert(settle(&s,7,5700)==0);
    // Contact bounce, chords and a key released just before the hold deadline.
    assert(fpv_keys_poll(&s,3,6000)==0);
    assert(fpv_keys_poll(&s,7,6010)==0);
    assert(fpv_keys_poll(&s,7,6040)==0);
    assert(settle(&s,2,6100)==0);
    assert(settle(&s,3,6200)==0);
    assert(settle(&s,7,6300)==0);
    assert(settle(&s,3,6400)==0);
    assert(fpv_keys_poll(&s,7,7620)==0);
    assert(fpv_keys_poll(&s,7,7650)==FPV_KEY_SNAP);
    s=(fpv_keys_t)FPV_KEYS_INITIALIZER;
    assert(settle(&s,3,UINT32_MAX-100)==0);
    assert(fpv_keys_poll(&s,3,1130)==FPV_KEY_AUTO); // timer wrap
    uint32_t w[2048];
    assert(fpv_iq_ac_power(w,0)==0);
    for(unsigned j=0;j<2048;j++)w[j]=pack(400,-200);
    assert(fpv_iq_ac_power(w,2048)==0); // DC is not RF AC power
    for(unsigned j=0;j<2048;j++)w[j]=pack(j&1?256:-256,0);
    assert(fpv_iq_ac_power(w,2048)==65536);
    for(unsigned j=0;j<2048;j++)w[j]=pack(j&1?511:-512,j&1?511:-512);
    assert(fpv_iq_ac_power(w,2048)==523264);
    for(unsigned j=0;j<1024;j++)w[j]=pack((int)(j*37%1024)-512,(int)(j*71%1024)-512);
    for(unsigned n=1;n<=1024;n++) {
        long double si=0,sq=0,p=0;
        for(unsigned j=0;j<n;j++) {
            long double i=(int)(j*37%1024)-512,q=(int)(j*71%1024)-512;
            si+=i;sq+=q;p+=i*i+q*q;
        }
        uint32_t ref=(uint32_t)floorl((p*n-si*si-sq*sq)/((long double)n*n));
        assert(fpv_iq_ac_power(w,n)==ref);
    }
    puts("PASS key gestures, debounce, hold/release, chords, wrap and IQ variance reference");
}
