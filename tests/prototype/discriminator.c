/* SPDX-License-Identifier: GPL-3.0-only
 * Independent wrapped-phase reference checks for flash/RAM A/B paths. */
#include <assert.h>
#include <stdio.h>
#ifdef __APPLE__
#define VF_DUMP_ATTR __attribute__((section("__TEXT,__fpv_hot,regular,pure_instructions")))
#else
#define VF_DUMP_ATTR __attribute__((section(".text.fpv_hot_test")))
#endif
#include "families/c5_c6_c61/demod_dsp.h"

static uint32_t rng=0x19870819;
static uint32_t next_word(void) {
    rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng;
}
static unsigned phase(uint32_t w,unsigned shift) {
    unsigned i=(w>>shift)&63u, q=(w>>(shift+10))&63u;
    return vf_atan_tab[i+64*q];
}
int main(void) {
    uint32_t words[8192]; int16_t flash[2048],hot[2048],dispatched[2048];
    for(unsigned pattern=0;pattern<32;pattern++) {
        for(unsigned j=0;j<8192;j++) words[j]=pattern==0?0:pattern==1?~0u:next_word();
        for(unsigned shift=0;shift<=4;shift++) {
            for(unsigned nb=1;nb<=2048;nb=nb==1?17:nb==17?2048:2049) {
                vf_disc_42(words,nb,vf_atan_tab,shift,flash);
                vf_disc_42_hot(words,nb,vf_atan_tab,shift,hot);
                unsigned previous=phase(words[0],shift);
                for(unsigned b=0;b<nb;b++) {
                    int acc=0;
                    for(unsigned j=0;j<4;j+=2) {
                        unsigned p=phase(words[4*b+j],shift);
                        int d=(int)p-(int)previous;
                        if(d>=128)d-=256;
                        if(d< -128)d+=256;
                        acc+=d;previous=p;
                    }
                    assert(flash[b]==acc && hot[b]==acc);
                }
                vf_t s={.B=4,.D=2,.tab=vf_atan_tab,.qs=shift};
                for(s.dump_hot=0;s.dump_hot<=1;s.dump_hot++) {
                    vf_disc(&s,words,nb,dispatched);
                    assert(!memcmp(dispatched,flash,nb*sizeof(*flash)));
                }
            }
        }
    }
    puts("PASS discriminator reference, RAM/control and dispatch");
    return 0;
}
